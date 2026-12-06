// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  Voice.h : une voix = 4 oscillateurs × U unissons -> MIXER (niveaux par rangée, bruit,
//            rétroaction) -> filtre stéréo -> VCA (loudness contour).
//
//  Ordre de calcul : OSC 4, OSC 1 (maître), OSC 2 (X-MOD, SYNC, RING), OSC 3 (SYNC, RING).
//
//  Bus de modulation (à la Model D) :
//    source périodique = LFO 1, ou OSC 4 si « OSC 4 CTRL » est actif
//    MOD MIX mélange cette source (0) et le bruit blanc (1)
//    la profondeur vient de la molette MOD (courbe quadratique) :
//      OSC MOD    -> hauteur des oscillateurs (jusqu'à 12 demi-tons)
//      FILTER MOD -> coupure du filtre (jusqu'à 5 octaves)
//    Quand OSC 4 est la source, il ne module pas sa propre hauteur.
//
//  PWM · SHAPE MOD : pour chaque rangée dont l'interrupteur PWM est actif,
//    SHAPE effectif = SHAPE + INTENSITY × (1 − SHAPE) × source, source ∈ {MAN : 0, ENV,
//    LFO 1, LFO 2} ramenée à 0..1. Sur les impulsions c'est la largeur ; sur les autres
//    formes, ce que fait SHAPE (repli du triangle / tri-scie, 2e dent de scie).
//
//  AUTO DAMP : une voix volée ou redéclenchée est amortie en 4 ms (rampe linéaire) à sa
//    hauteur d'origine, puis la nouvelle note démarre à enveloppe nulle : pas de clic.
// =============================================================================
#pragma once
#include "SynthParams.h"

namespace plexis
{
struct GlobalMods
{
    float pitchBend = 0.0f;   // -1..+1
    float modWheel  = 0.0f;   // 0..1
};

// Bruit rose (filtre à 7 pôles de Paul Kellet, version économique)
struct PinkFilter
{
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    void reset() { b0 = b1 = b2 = b3 = b4 = b5 = b6 = 0.0f; }
    inline float process (float white)
    {
        b0 = 0.99886f * b0 + white * 0.0555179f;
        b1 = 0.99332f * b1 + white * 0.0750759f;
        b2 = 0.96900f * b2 + white * 0.1538520f;
        b3 = 0.86650f * b3 + white * 0.3104856f;
        b4 = 0.55000f * b4 + white * 0.5329522f;
        b5 = -0.7616f * b5 - white * 0.0168980f;
        const float pink = b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362f;
        b6 = white * 0.115926f;
        return pink;
    }
};

class Voice
{
public:
    static constexpr float kQuickRelease = 0.004f;   // RELEASE éteint : 4 ms (évite le clic)
    static constexpr float kPinkGain     = 0.14f;    // égalise le niveau efficace rose / blanc
    static constexpr float kNoiseGain    = 0.7f;
    static constexpr float kDampTime     = 0.004f;   // AUTO DAMP : durée de l'amortissement
    static constexpr float kXmodSpan     = 2.0f;     // X-MOD à 100 % : facteur de fréquence 1 ± 2 × OSC 1 (borné à 0..3)

    void prepare (float sr, uint32_t seed)
    {
        sampleRate = sr;
        rng = Rng (seed);
        filterEnv.setSampleRate (sr);
        loudEnv.setSampleRate (sr);
        smoothCoef = onePoleCoef (0.008f, sr);
        fbHpCoef = std::exp (-kTwoPi * 10.0f / sr);   // passe-haut 10 Hz sur la rétroaction
        dampStep = 1.0f / (kDampTime * sr);
        reset();
    }

    void reset()
    {
        filterEnv.kill(); loudEnv.kill();
        filterL.reset(); filterR.reset();
        note = -1; kbdNote = -1; gate = false;
        for (int u = 0; u < kMaxUnison; ++u)
            for (int o = 0; o < kNumOscillators; ++o) { driftRatio[u][o] = 1.0f; driftCurrent[u][o] = 0.0f; driftTarget[u][o] = 0.0f; }
        pinkL.reset(); pinkR.reset();
        lastOutL = lastOutR = 0.0f;
        fbXL = fbYL = fbXR = fbYR = 0.0f;
        mixPeak = 0.0f;
        primed = false;
        damping = false; pendingCancel = false; dampGain = 1.0f;
    }

    bool  isActive() const   { return loudEnv.isActive(); }
    bool  isGateOn() const   { return gate; }
    int   getNote() const    { return note; }
    uint64_t getAge() const  { return age; }
    float getLevel() const   { return loudEnv.getValue(); }

    // Crête du mélangeur depuis le dernier appel (voyant OVERLOAD)
    float consumeMixPeak() { const float p = mixPeak; mixPeak = 0.0f; return p; }

    // fromPitch < 0 : pas de portamento (départ direct sur la note)
    void start (int midiNote, float vel, float fromPitch, bool retrigger, uint64_t stamp,
                const SynthParams& p, double globalLfoPhase, double globalLfo2Phase)
    {
        const bool wasActive = isActive();
        note = midiNote; gate = true; age = stamp;

        if (wasActive && retrigger && p.autoDamp)
        {
            // AUTO DAMP : on mémorise la nouvelle note ; elle démarre quand la rampe atteint zéro
            pendNote = midiNote; pendVel = vel; pendFrom = fromPitch;
            pendLfo1 = globalLfoPhase; pendLfo2 = globalLfo2Phase;
            pendingCancel = false;
            damping = true;
            return;
        }
        damping = false; dampGain = 1.0f;
        beginNote (midiNote, vel, fromPitch, retrigger, wasActive, false, p, globalLfoPhase, globalLfo2Phase);
    }

    // Changement de note sans redéclenchement (mono legato / retour de pile)
    void glideTo (int midiNote, float vel, bool retrigger, bool instant)
    {
        note = midiNote; gate = true;
        if (damping) { pendNote = midiNote; pendVel = vel; pendingCancel = false; return; }
        kbdNote = midiNote; targetPitch = (float) midiNote; velocity = vel;
        if (instant) currentPitch = targetPitch;
        if (retrigger) { loudEnv.noteOn (true); filterEnv.noteOn (true); }
    }

    void release()
    {
        gate = false;
        if (damping) { pendingCancel = true; return; }   // la note en attente n'aura jamais sonné : elle est annulée
        loudEnv.noteOff(); filterEnv.noteOff();
    }
    void kill()    { reset(); }

    // Ajoute la sortie de la voix aux tampons L/R
    void render (float* outL, float* outR, int numSamples, const SynthParams& p, const GlobalMods& gm)
    {
        if (! isActive()) return;

        AdsrSettings fe = p.filterEnv, le = p.loudEnv;
        if (! p.releaseOn)
        {
            fe.release = std::min (fe.release, kQuickRelease);
            le.release = std::min (le.release, kQuickRelease);
        }
        filterEnv.setSettings (fe);
        loudEnv.setSettings (le);

        const int   U       = std::max (1, std::min (kMaxUnison, p.unisonVoices));
        const float uniNorm = 1.0f / std::sqrt ((float) U);
        const float glideCoef = (p.glide > 0.0005f) ? onePoleCoef (p.glide * 0.4f, sampleRate) : 1.0f;
        const double lfoIncr  = (double) p.lfoRateHz / sampleRate;
        const double lfo2Incr = (double) p.lfo2RateHz / sampleRate;
        const float lfoDelaySamples = p.lfoDelay * sampleRate;
        const float bendSemis     = gm.pitchBend * p.bendRange;
        const float tuneSemis     = p.masterTune * 0.01f;
        const float transSemis    = 12.0f * (float) std::max (-2, std::min (2, p.transpose));
        const float kbdAmount     = (p.kbd1 ? (1.0f / 3.0f) : 0.0f) + (p.kbd2 ? (2.0f / 3.0f) : 0.0f);
        const float contourOct    = 8.0f * p.contourAmount;
        const float pwmI          = clampf (p.pwmIntensity, 0.0f, 1.0f);
        const bool  xmodOn        = p.xmod > 0.0005f;
        const float xmodDepth     = p.xmod * kXmodSpan;

        // grandeurs qui dépendent de la note / vélocité (recalculées si une note en attente démarre)
        float filterVelGain = 1.0f, loudVelGain = 1.0f, mixVelGain = 1.0f;
        auto refreshVelocity = [&]
        {
            filterVelGain = 1.0f - p.filterVel * (1.0f - velocity);
            loudVelGain   = 1.0f - p.loudVel   * (1.0f - velocity);
            mixVelGain    = 1.0f - p.velAmp    * (1.0f - velocity);
        };
        refreshVelocity();

        // profondeur du bus de modulation (molette MOD, courbe quadratique)
        const float wheel         = clampf (gm.modWheel, 0.0f, 1.0f);
        const float pitchDepth    = 12.0f * wheel * wheel;       // demi-tons
        const float filterDepth   = 5.0f * wheel * wheel;        // octaves
        const bool  pitchModOn    = p.oscMod && pitchDepth > 1.0e-4f;
        const bool  filterModOn   = p.filterMod && filterDepth > 1.0e-4f;

        // décalage fixe par oscillateur : plage + fréquence
        float oscOffset[kNumOscillators];
        for (int o = 0; o < kNumOscillators; ++o)
        {
            int r = p.osc[o].range;
            if (o == 3 && p.osc4Lo) r = 0;
            oscOffset[o] = rangeSemitones (r) + p.osc[o].freq;
        }

        // ---- rapports d'unisson et panoramique (constants sur le bloc) --------
        float uniRatio[kMaxUnison], panL[kMaxUnison], panR[kMaxUnison];
        const float maxCents = 50.0f * p.unisonDetune * p.unisonDetune + 6.0f * p.unisonDetune;
        for (int u = 0; u < U; ++u)
        {
            const float pos = (U == 1) ? 0.0f : (2.0f * (float) u / (float) (U - 1) - 1.0f); // -1..+1
            uniRatio[u] = std::exp2 (pos * maxCents / 1200.0f);
            const float pan = 0.5f + 0.5f * pos * p.spread;     // 0..1
            panL[u] = std::cos (pan * 0.5f * kPi) * 1.41421356f;
            panR[u] = std::sin (pan * 0.5f * kPi) * 1.41421356f;
        }

        // ---- cibles de lissage ---------------------------------------------------
        const float tgtLogCut = std::log2 (std::max (20.0f, p.cutoff));
        const float tgtRes    = p.resonance;
        float tgtVol[kNumOscillators];
        for (int o = 0; o < kNumOscillators; ++o) tgtVol[o] = p.osc[o].on ? p.osc[o].level * p.osc[o].level : 0.0f;
        const float tgtNoise = p.noiseOn ? p.noiseLevel * p.noiseLevel : 0.0f;
        const float tgtFb    = p.feedbackOn ? 1.2f * p.feedback * p.feedback : 0.0f;

        // dérive analogique (DRIFT = 0 : désactivée)
        updateDrift (p.drift, U, numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            // AUTO DAMP : rampe vers zéro, puis démarrage de la note en attente
            if (damping)
            {
                dampGain -= dampStep;
                if (dampGain <= 0.0f)
                {
                    if (pendingCancel) { const bool g = gate; reset(); gate = g; return; }
                    damping = false; dampGain = 1.0f;
                    beginNote (pendNote, pendVel, pendFrom, true, true, true, p, pendLfo1, pendLfo2);
                    refreshVelocity();
                }
            }

            // lissages
            sLogCut += (tgtLogCut - sLogCut) * smoothCoef;
            sRes    += (tgtRes - sRes) * smoothCoef;
            for (int o = 0; o < kNumOscillators; ++o) sVol[o] += (tgtVol[o] - sVol[o]) * smoothCoef;
            sNoise  += (tgtNoise - sNoise) * smoothCoef;
            sFb     += (tgtFb - sFb) * smoothCoef;

            currentPitch += (targetPitch - currentPitch) * glideCoef;

            const float lfoVal = lfo.process (p.lfoWave, lfoIncr, lfoDelaySamples);
            const float lfo2Val = lfo2.process (LfoWave::Triangle, lfo2Incr, 0.0f);
            const float fenv   = filterEnv.process() * filterVelGain;
            const float lenv   = loudEnv.process();
            const float modNoise = rng.bipolar();

            // SHAPE : manuel, plus modulation PWM · SHAPE MOD sur les rangées dont l'interrupteur PWM est actif
            float modU = 0.0f;
            switch (p.pwmSource)
            {
                case PwmSource::Env:  modU = fenv; break;
                case PwmSource::Lfo1: modU = 0.5f + 0.5f * lfoVal; break;
                case PwmSource::Lfo2: modU = 0.5f + 0.5f * lfo2Val; break;
                default: break;
            }
            float shape[kNumOscillators];
            for (int o = 0; o < kNumOscillators; ++o)
            {
                const float base = p.osc[o].shape;
                shape[o] = p.osc[o].pwm ? clampf (base + pwmI * (1.0f - base) * clampf (modU, 0.0f, 1.0f), 0.0f, 1.0f) : base;
            }

            // incréments de base (sans modulation) de chaque oscillateur
            const float kbdPitch = currentPitch + transSemis;
            const float common = kbdPitch + bendSemis + tuneSemis;
            double baseIncr[kNumOscillators];
            for (int o = 0; o < 3; ++o) baseIncr[o] = (double) midiToHz (common + oscOffset[o]) / (double) sampleRate;
            const float pitch4 = (p.osc4Kbd ? kbdPitch : 60.0f) + bendSemis + tuneSemis + oscOffset[3];
            baseIncr[3] = (double) midiToHz (pitch4) / (double) sampleRate;

            // suivi de clavier du filtre : suit la note jouée (transposition comprise)
            const float kbdOct = kbdAmount * ((float) kbdNote + transSemis - 60.0f) / 12.0f;

            // bus de modulation partagé (source = LFO 1) et son effet sur la hauteur
            const float busShared = lerp (lfoVal, modNoise, p.modMix);
            float factorShared = 1.0f;
            if (pitchModOn && ! p.osc4Ctrl) factorShared = std::exp2 (busShared * pitchDepth * (1.0f / 12.0f));

            float sumL = 0.0f, sumR = 0.0f, osc4Src = 0.0f;
            for (int u = 0; u < U; ++u)
            {
                const double uni = (double) uniRatio[u];
                float oscOut[kNumOscillators];

                // OSC 4 d'abord : il peut être la source de modulation de OSC 1-3
                {
                    double inc = baseIncr[3] * uni * (double) driftRatio[u][3];
                    if (! p.osc4Ctrl) inc *= (double) factorShared;     // pas d'auto-modulation
                    bool w4 = false; double f4 = 0.0;
                    oscOut[3] = osc[u][3].process (p.osc[3].source, p.osc[3].wave, shape[3], inc, w4, f4);
                    if (u == 0) osc4Src = oscOut[3];
                }

                float factor = factorShared;
                if (p.osc4Ctrl && pitchModOn)
                    factor = std::exp2 (lerp (oscOut[3], modNoise, p.modMix) * pitchDepth * (1.0f / 12.0f));
                const double fac = (double) factor;

                // OSC 1 : maître (référence d'accord, SYNC / RING / X-MOD)
                bool w1 = false; double f1 = 0.0;
                const double inc0 = baseIncr[0] * uni * (double) driftRatio[u][0] * fac;
                oscOut[0] = osc[u][0].process (p.osc[0].source, p.osc[0].wave, shape[0], inc0, w1, f1);

                // OSC 2 : X-MOD (FM par OSC 1), synchro dure et/ou modulation en anneau
                double inc1 = baseIncr[1] * uni * (double) driftRatio[u][1] * fac;
                if (xmodOn) inc1 *= (double) clampf (1.0f + xmodDepth * oscOut[0], 0.0f, 3.0f);
                bool w2 = false; double f2 = 0.0;
                if (p.sync[1] && w1) osc[u][1].hardSync (f1, inc1);
                oscOut[1] = osc[u][1].process (p.osc[1].source, p.osc[1].wave, shape[1], inc1, w2, f2);
                if (p.ring[1]) oscOut[1] *= oscOut[0];

                // OSC 3 : synchro dure et/ou modulation en anneau sur OSC 1
                const double inc2 = baseIncr[2] * uni * (double) driftRatio[u][2] * fac;
                bool w3 = false; double f3 = 0.0;
                if (p.sync[2] && w1) osc[u][2].hardSync (f1, inc2);
                oscOut[2] = osc[u][2].process (p.osc[2].source, p.osc[2].wave, shape[2], inc2, w3, f3);
                if (p.ring[2]) oscOut[2] *= oscOut[0];

                float mix = 0.0f;
                for (int o = 0; o < kNumOscillators; ++o) mix += oscOut[o] * sVol[o];
                sumL += mix * panL[u];
                sumR += mix * panR[u];
            }
            sumL *= uniNorm; sumR *= uniNorm;

            // bruit stéréo : blanc (0) -> rose (1)
            if (sNoise > 1.0e-6f)
            {
                const float wl = rng.bipolar();
                const float wr = lerp (wl, rng.bipolar(), p.spread);
                float nl = wl, nr = wr;
                if (p.noiseColor > 0.001f)
                {
                    nl = lerp (wl, pinkL.process (wl) * kPinkGain, p.noiseColor);
                    nr = lerp (wr, pinkR.process (wr) * kPinkGain, p.noiseColor);
                }
                sumL += nl * sNoise * kNoiseGain;
                sumR += nr * sNoise * kNoiseGain;
            }

            // vélocité -> niveau du mélangeur (avant le filtre : plus de vélocité = plus de saturation)
            sumL *= mixVelGain; sumR *= mixVelGain;

            // rétroaction : sortie (après VCA) -> entrée du mélangeur, passe-haut + saturation douce
            if (sFb > 1.0e-5f)
            {
                const float hl = lastOutL - fbXL + fbHpCoef * fbYL; fbXL = lastOutL; fbYL = hl;
                const float hr = lastOutR - fbXR + fbHpCoef * fbYR; fbXR = lastOutR; fbYR = hr;
                sumL += fastTanh (hl) * sFb;
                sumR += fastTanh (hr) * sFb;
            }
            else { fbXL = fbYL = fbXR = fbYR = 0.0f; }

            // voyant OVERLOAD : crête du mélangeur avant le filtre
            mixPeak = std::max (mixPeak, std::max (std::abs (sumL), std::abs (sumR)));

            // filtre : coupure = réglage + contour + (bus de modulation) + suivi de clavier
            float busFilter = 0.0f;
            if (filterModOn)
            {
                const float busVal = p.osc4Ctrl ? lerp (osc4Src, modNoise, p.modMix) : busShared;
                busFilter = busVal * filterDepth;
            }
            const float cutHz = std::exp2 (clampf (sLogCut + fenv * contourOct + busFilter + kbdOct, 3.3f, 14.6f));
            const float yl = filterL.process (p.filterType, sumL, cutHz, sRes, sampleRate);
            const float yr = filterR.process (p.filterType, sumR, cutHz, sRes, sampleRate);

            const float gain = lenv * loudVelGain * dampGain;
            lastOutL = yl * gain;
            lastOutR = yr * gain;
            outL[i] += lastOutL;
            outR[i] += lastOutR;
        }
    }

private:
    // Démarrage effectif d'une note (immédiat, ou différé par AUTO DAMP)
    void beginNote (int midiNote, float vel, float fromPitch, bool retrigger, bool wasActive, bool fresh,
                    const SynthParams& p, double lfo1Phase, double lfo2Phase)
    {
        kbdNote = midiNote; velocity = vel;
        targetPitch  = (float) midiNote;
        currentPitch = (fromPitch >= 0.0f) ? fromPitch : targetPitch;

        if (! wasActive)
        {
            // phases d'oscillateur aléatoires : épaisseur naturelle (sauf DRIFT = 0 : accord déterministe)
            for (int u = 0; u < kMaxUnison; ++u)
                for (int o = 0; o < kNumOscillators; ++o)
                    osc[u][o].reset (p.drift <= 0.0005f && u == 0 ? 0.0 : (double) rng.unipolar());
            filterL.reset(); filterR.reset();
            lastOutL = lastOutR = 0.0f;
            fbXL = fbYL = fbXR = fbYR = 0.0f;
        }

        if (fresh) { loudEnv.kill(); filterEnv.kill(); }   // après AUTO DAMP : la nouvelle note part de zéro

        if (retrigger || ! wasActive)
        {
            lfo.start (lfo1Phase, rng.next());
            lfo2.start (lfo2Phase, rng.next());
        }
        loudEnv.noteOn (retrigger);
        filterEnv.noteOn (retrigger);

        if (! primed) { primeSmoothers (p); primed = true; }
    }

    void primeSmoothers (const SynthParams& p)
    {
        sLogCut = std::log2 (std::max (20.0f, p.cutoff));
        sRes = p.resonance;
        for (int o = 0; o < kNumOscillators; ++o) sVol[o] = p.osc[o].on ? p.osc[o].level * p.osc[o].level : 0.0f;
        sNoise = p.noiseOn ? p.noiseLevel * p.noiseLevel : 0.0f;
        sFb    = p.feedbackOn ? 1.2f * p.feedback * p.feedback : 0.0f;
    }

    // Dérive analogique : chaque oscillateur de chaque unisson dérive lentement (± 8 cents × DRIFT)
    void updateDrift (float drift, int U, int numSamples)
    {
        driftCounter += numSamples;
        const bool newTarget = driftCounter > (int) (sampleRate * 0.25f);
        if (newTarget) driftCounter = 0;
        const float k = std::min (1.0f, (float) numSamples / (sampleRate * 0.4f));
        const float maxCents = 8.0f * drift;
        for (int u = 0; u < U; ++u)
            for (int o = 0; o < kNumOscillators; ++o)
            {
                if (drift <= 0.0005f) { driftCurrent[u][o] = 0.0f; driftTarget[u][o] = 0.0f; driftRatio[u][o] = 1.0f; continue; }
                if (newTarget) driftTarget[u][o] = rng.bipolar() * maxCents;
                driftCurrent[u][o] += (driftTarget[u][o] - driftCurrent[u][o]) * k;
                driftRatio[u][o] = std::exp2 (driftCurrent[u][o] / 1200.0f);
            }
    }

    float sampleRate = 44100.0f;
    Rng rng;
    int note = -1, kbdNote = -1; float velocity = 1.0f; bool gate = false; uint64_t age = 0;
    float currentPitch = 60.0f, targetPitch = 60.0f;

    // AUTO DAMP
    bool damping = false, pendingCancel = false;
    float dampGain = 1.0f, dampStep = 0.05f;
    int pendNote = -1; float pendVel = 1.0f, pendFrom = -1.0f; double pendLfo1 = 0.0, pendLfo2 = 0.0;

    OscSource osc[kMaxUnison][kNumOscillators];
    float driftRatio[kMaxUnison][kNumOscillators] {}, driftCurrent[kMaxUnison][kNumOscillators] {}, driftTarget[kMaxUnison][kNumOscillators] {};
    int driftCounter = 0;

    VoiceFilter filterL, filterR;
    Envelope filterEnv, loudEnv;
    Lfo lfo, lfo2;
    PinkFilter pinkL, pinkR;

    // rétroaction (état par canal)
    float lastOutL = 0.0f, lastOutR = 0.0f;
    float fbXL = 0.0f, fbYL = 0.0f, fbXR = 0.0f, fbYR = 0.0f, fbHpCoef = 0.9993f;
    float mixPeak = 0.0f;

    float smoothCoef = 0.01f, sLogCut = 13.0f, sRes = 0.0f, sVol[kNumOscillators] {}, sNoise = 0.0f, sFb = 0.0f;
    bool primed = false;
};
} // namespace plexis
