// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  Voice.h : une voix = 4 oscillateurs × U unissons -> MIXER (niveaux par rangée, bruit,
//            rétroaction) -> filtre stéréo -> VCA (loudness contour).
//
//  Rendu par blocs en trois passes :
//    A) contrôle, par échantillon : lissages, LFO, enveloppes, hauteurs, SHAPE/PWM, bruit
//    B) sources, par unisson, dans l'ordre de dépendance : OSC 4, OSC 1 (maître), OSC 2
//       (X-MOD, SYNC, RING), OSC 3 (SYNC, RING) ; chaque rangée est rendue par son ISource
//    C) mélangeur, rétroaction, filtre et VCA, par échantillon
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
#include "OscSource.h"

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

// Tampons de travail du rendu par blocs : un seul jeu, partagé par toutes les voix du moteur
// (les voix sont rendues l'une après l'autre). Alloué une fois, hors du fil audio.
struct VoiceScratch
{
    static constexpr int kBlock = 512;       // taille maximale d'un bloc (= kMaxChunk × suréchantillonnage)
    // passe A
    double baseIncr[kNumOscillators][kBlock];
    float  shape[kNumOscillators][kBlock], vol[kNumOscillators][kBlock];
    float  busShared[kBlock], factorShared[kBlock], modNoise[kBlock], fenv[kBlock], kbdOct[kBlock];
    float  logCut[kBlock], res[kBlock], noiseGain[kBlock], noiseW1[kBlock], noiseW2[kBlock], fb[kBlock], mixVel[kBlock], gain[kBlock];
    // passe B
    double incr[kNumOscillators][kBlock], fac[kBlock], wrapFrac[kBlock];
    float  out[kNumOscillators][kBlock], osc4Src[kBlock], sumL[kBlock], sumR[kBlock];
    uint8_t wrap1[kBlock], syncIn[kBlock];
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
        for (auto& row : osc) for (auto& o : row) o.prepare (sr);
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
        if (retrigger)
        {
            loudEnv.noteOn (true); filterEnv.noteOn (true);
            sourcesNoteOn (velocity, targetPitch, false);
        }
    }

    void release()
    {
        gate = false;
        if (damping) { pendingCancel = true; return; }   // la note en attente n'aura jamais sonné : elle est annulée
        loudEnv.noteOff(); filterEnv.noteOff();
        for (auto& row : osc) for (auto& o : row) o.noteOff();
    }
    void kill()    { reset(); }

    // Ajoute la sortie de la voix aux tampons L/R (découpe en blocs de VoiceScratch::kBlock au plus)
    void render (float* outL, float* outR, int numSamples, const SynthParams& p, const GlobalMods& gm, VoiceScratch& sc)
    {
        while (numSamples > 0)
        {
            const int n = std::min (numSamples, VoiceScratch::kBlock);
            renderChunk (outL, outR, n, p, gm, sc);
            outL += n; outR += n; numSamples -= n;
        }
    }

private:
    void renderChunk (float* outL, float* outR, int numSamples, const SynthParams& p, const GlobalMods& gm, VoiceScratch& s)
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
        // paramètre de la source que module l'interrupteur PWM de la rangée (-1 : aucun)
        int pwmTarget[kNumOscillators];
        for (int o = 0; o < kNumOscillators; ++o)
        {
            int r = p.osc[o].range;
            if (o == 3 && p.osc4Lo) r = 0;
            oscOffset[o] = rangeSemitones (r) + p.osc[o].freq;
            pwmTarget[o] = p.osc[o].pwm ? sourceTypeInfo (p.osc[o].src.type).pwmParam : -1;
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

        // type de source de chaque rangée (sans effet si inchangé)
        for (int u = 0; u < U; ++u)
            for (int o = 0; o < kNumOscillators; ++o) osc[u][o].select (p.osc[o].src.type);

        // dérive analogique (DRIFT = 0 : désactivée)
        updateDrift (p.drift, U, numSamples);

        // =============== PASSE A : contrôle, par échantillon ===============
        int n = numSamples;            // nombre d'échantillons rendus (réduit si la note en attente est annulée)
        bool cancelled = false;
        for (int i = 0; i < numSamples; ++i)
        {
            // AUTO DAMP : rampe vers zéro, puis démarrage de la note en attente
            if (damping)
            {
                dampGain -= dampStep;
                if (dampGain <= 0.0f)
                {
                    if (pendingCancel) { cancelled = true; n = i; break; }
                    damping = false; dampGain = 1.0f;
                    beginNote (pendNote, pendVel, pendFrom, true, true, true, p, pendLfo1, pendLfo2);
                    refreshVelocity();
                }
            }

            // lissages
            sLogCut += (tgtLogCut - sLogCut) * smoothCoef;
            sRes    += (tgtRes - sRes) * smoothCoef;
            for (int o = 0; o < kNumOscillators; ++o) { sVol[o] += (tgtVol[o] - sVol[o]) * smoothCoef; s.vol[o][i] = sVol[o]; }
            sNoise  += (tgtNoise - sNoise) * smoothCoef;
            sFb     += (tgtFb - sFb) * smoothCoef;
            s.logCut[i] = sLogCut; s.res[i] = sRes; s.noiseGain[i] = sNoise; s.fb[i] = sFb;

            currentPitch += (targetPitch - currentPitch) * glideCoef;

            const float lfoVal = lfo.process (p.lfoWave, lfoIncr, lfoDelaySamples);
            const float lfo2Val = lfo2.process (LfoWave::Triangle, lfo2Incr, 0.0f);
            const float fenv   = filterEnv.process() * filterVelGain;
            const float lenv   = loudEnv.process();
            const float modNoise = rng.bipolar();
            s.fenv[i] = fenv; s.modNoise[i] = modNoise;

            // SHAPE : manuel, plus modulation PWM · SHAPE MOD sur les rangées dont l'interrupteur PWM est actif
            float modU = 0.0f;
            switch (p.pwmSource)
            {
                case PwmSource::Env:  modU = fenv; break;
                case PwmSource::Lfo1: modU = 0.5f + 0.5f * lfoVal; break;
                case PwmSource::Lfo2: modU = 0.5f + 0.5f * lfo2Val; break;
                default: break;
            }
            for (int o = 0; o < kNumOscillators; ++o)
                if (pwmTarget[o] >= 0)
                {
                    const float base = p.osc[o].src.p[pwmTarget[o]];
                    s.shape[o][i] = clampf (base + pwmI * (1.0f - base) * clampf (modU, 0.0f, 1.0f), 0.0f, 1.0f);
                }

            // incréments de base (sans modulation) de chaque oscillateur
            const float kbdPitch = currentPitch + transSemis;
            const float common = kbdPitch + bendSemis + tuneSemis;
            for (int o = 0; o < 3; ++o) s.baseIncr[o][i] = (double) midiToHz (common + oscOffset[o]) / (double) sampleRate;
            const float pitch4 = (p.osc4Kbd ? kbdPitch : 60.0f) + bendSemis + tuneSemis + oscOffset[3];
            s.baseIncr[3][i] = (double) midiToHz (pitch4) / (double) sampleRate;

            // suivi de clavier du filtre : suit la note jouée (transposition comprise)
            s.kbdOct[i] = kbdAmount * ((float) kbdNote + transSemis - 60.0f) / 12.0f;

            // bus de modulation partagé (source = LFO 1) et son effet sur la hauteur
            const float busShared = lerp (lfoVal, modNoise, p.modMix);
            float factorShared = 1.0f;
            if (pitchModOn && ! p.osc4Ctrl) factorShared = std::exp2 (busShared * pitchDepth * (1.0f / 12.0f));
            s.busShared[i] = busShared; s.factorShared[i] = factorShared;

            // bruit : tirages dans l'ordre d'origine (la séquence pseudo-aléatoire reste identique à Monty)
            if (sNoise > 1.0e-6f) { s.noiseW1[i] = rng.bipolar(); s.noiseW2[i] = rng.bipolar(); }

            s.mixVel[i] = mixVelGain;
            s.gain[i]   = lenv * loudVelGain * dampGain;
        }

        // =============== PASSE B : sources, par unisson, dans l'ordre de dépendance ===============
        if (n > 0)
        {
            std::fill (s.sumL, s.sumL + n, 0.0f);
            std::fill (s.sumR, s.sumR + n, 0.0f);

            // rend la rangée o de l'unisson u ; maître = OSC 1 (bouclages dans wrap1 / wrapFrac), esclave = SYNC
            auto renderRow = [&] (int u, int o, bool master, bool slaveSync)
            {
                SourceRenderIO io;
                io.n = n; io.incr = s.incr[o]; io.out = s.out[o];
                const SourceSettings& src = p.osc[o].src;
                for (int k = 0; k < kNumSourceParams; ++k) io.paramConst[k] = src.p[k];
                io.data = src.data;
                if (pwmTarget[o] >= 0) io.params[pwmTarget[o]] = s.shape[o];
                if (slaveSync) { io.syncIn = s.syncIn; io.syncFrac = s.wrapFrac; }
                if (master)    { io.wrapOut = s.wrap1;  io.wrapFracOut = s.wrapFrac; }
                osc[u][o].render (io);
            };

            for (int u = 0; u < U; ++u)
            {
                const double uni = (double) uniRatio[u];

                // OSC 4 d'abord : il peut être la source de modulation de OSC 1-3 (pas d'auto-modulation)
                for (int i = 0; i < n; ++i)
                {
                    double inc = s.baseIncr[3][i] * uni * (double) driftRatio[u][3];
                    if (! p.osc4Ctrl) inc *= (double) s.factorShared[i];
                    s.incr[3][i] = inc;
                }
                renderRow (u, 3, false, false);
                if (u == 0) std::copy (s.out[3], s.out[3] + n, s.osc4Src);

                // facteur de hauteur du bus de modulation (OSC 4 CTRL : propre à chaque unisson)
                const bool modByOsc4 = p.osc4Ctrl && pitchModOn;
                for (int i = 0; i < n; ++i)
                {
                    float factor = s.factorShared[i];
                    if (modByOsc4) factor = std::exp2 (lerp (s.out[3][i], s.modNoise[i], p.modMix) * pitchDepth * (1.0f / 12.0f));
                    s.fac[i] = (double) factor;
                }

                // OSC 1 : maître (référence d'accord, SYNC / RING / X-MOD)
                for (int i = 0; i < n; ++i) s.incr[0][i] = s.baseIncr[0][i] * uni * (double) driftRatio[u][0] * s.fac[i];
                renderRow (u, 0, true, false);

                // OSC 2 : X-MOD (FM par OSC 1), synchro dure et/ou modulation en anneau
                for (int i = 0; i < n; ++i)
                {
                    double inc1 = s.baseIncr[1][i] * uni * (double) driftRatio[u][1] * s.fac[i];
                    if (xmodOn) inc1 *= (double) clampf (1.0f + xmodDepth * s.out[0][i], 0.0f, 3.0f);
                    s.incr[1][i] = inc1;
                    s.syncIn[i] = (p.sync[1] && s.wrap1[i]) ? 1 : 0;
                }
                renderRow (u, 1, false, p.sync[1]);
                if (p.ring[1]) for (int i = 0; i < n; ++i) s.out[1][i] *= s.out[0][i];

                // OSC 3 : synchro dure et/ou modulation en anneau sur OSC 1
                for (int i = 0; i < n; ++i)
                {
                    s.incr[2][i] = s.baseIncr[2][i] * uni * (double) driftRatio[u][2] * s.fac[i];
                    s.syncIn[i] = (p.sync[2] && s.wrap1[i]) ? 1 : 0;
                }
                renderRow (u, 2, false, p.sync[2]);
                if (p.ring[2]) for (int i = 0; i < n; ++i) s.out[2][i] *= s.out[0][i];

                // mélangeur des oscillateurs et panoramique d'unisson
                for (int i = 0; i < n; ++i)
                {
                    float mix = 0.0f;
                    for (int o = 0; o < kNumOscillators; ++o) mix += s.out[o][i] * s.vol[o][i];
                    s.sumL[i] += mix * panL[u];
                    s.sumR[i] += mix * panR[u];
                }
            }
        }

        // =============== PASSE C : mélangeur, rétroaction, filtre, VCA ===============
        for (int i = 0; i < n; ++i)
        {
            float sumL = s.sumL[i] * uniNorm, sumR = s.sumR[i] * uniNorm;

            // bruit stéréo : blanc (0) -> rose (1)
            if (s.noiseGain[i] > 1.0e-6f)
            {
                const float wl = s.noiseW1[i];
                const float wr = lerp (wl, s.noiseW2[i], p.spread);
                float nl = wl, nr = wr;
                if (p.noiseColor > 0.001f)
                {
                    nl = lerp (wl, pinkL.process (wl) * kPinkGain, p.noiseColor);
                    nr = lerp (wr, pinkR.process (wr) * kPinkGain, p.noiseColor);
                }
                sumL += nl * s.noiseGain[i] * kNoiseGain;
                sumR += nr * s.noiseGain[i] * kNoiseGain;
            }

            // vélocité -> niveau du mélangeur (avant le filtre : plus de vélocité = plus de saturation)
            sumL *= s.mixVel[i]; sumR *= s.mixVel[i];

            // rétroaction : sortie (après VCA) -> entrée du mélangeur, passe-haut + saturation douce
            if (s.fb[i] > 1.0e-5f)
            {
                const float hl = lastOutL - fbXL + fbHpCoef * fbYL; fbXL = lastOutL; fbYL = hl;
                const float hr = lastOutR - fbXR + fbHpCoef * fbYR; fbXR = lastOutR; fbYR = hr;
                sumL += fastTanh (hl) * s.fb[i];
                sumR += fastTanh (hr) * s.fb[i];
            }
            else { fbXL = fbYL = fbXR = fbYR = 0.0f; }

            // voyant OVERLOAD : crête du mélangeur avant le filtre
            mixPeak = std::max (mixPeak, std::max (std::abs (sumL), std::abs (sumR)));

            // filtre : coupure = réglage + contour + (bus de modulation) + suivi de clavier
            float busFilter = 0.0f;
            if (filterModOn)
            {
                const float busVal = p.osc4Ctrl ? lerp (s.osc4Src[i], s.modNoise[i], p.modMix) : s.busShared[i];
                busFilter = busVal * filterDepth;
            }
            const float cutHz = std::exp2 (clampf (s.logCut[i] + s.fenv[i] * contourOct + busFilter + s.kbdOct[i], 3.3f, 14.6f));
            const float yl = filterL.process (p.filterType, sumL, cutHz, s.res[i], sampleRate);
            const float yr = filterR.process (p.filterType, sumR, cutHz, s.res[i], sampleRate);

            lastOutL = yl * s.gain[i];
            lastOutR = yr * s.gain[i];
            outL[i] += lastOutL;
            outR[i] += lastOutR;
        }

        // note en attente annulée (relâchée avant la fin de l'amortissement) : la voix s'éteint
        if (cancelled) { const bool g = gate; reset(); gate = g; }
    }

    // Déclenchement des sources (toutes les rangées, tous les unissons) sans remise de phase
    void sourcesNoteOn (float vel, float pitch, bool resetPhase)
    {
        for (auto& row : osc) for (auto& o : row) o.noteOn ({ vel, pitch, 0.0, resetPhase });
    }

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
                {
                    osc[u][o].select (p.osc[o].src.type);
                    osc[u][o].noteOn ({ vel, (float) midiNote, p.drift <= 0.0005f && u == 0 ? 0.0 : (double) rng.unipolar(), true });
                }
            filterL.reset(); filterR.reset();
            lastOutL = lastOutR = 0.0f;
            fbXL = fbYL = fbXR = fbYR = 0.0f;
        }
        else sourcesNoteOn (vel, (float) midiNote, false);   // redéclenchement : la phase est conservée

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
