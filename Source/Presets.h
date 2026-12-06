// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  Presets.h : banque d'usine (valeurs en unités réelles). « Mono Brass » = valeurs par
//  défaut de la maquette. Les autres partent d'un patch « Init » propre (4 oscillateurs,
//  effets éteints) puis appliquent leurs réglages.
//  Index des choix : voir Parameters.h  (waves : 0 Tri, 1 Tri-Saw, 2 Saw, 3 Square,
//  4 Wide, 5 Narrow ; ranges : 0 LO, 1 32', 2 16', 3 8', 4 4', 5 2' ; voiceMode : 0 MONO,
//  1 POLY ; pwmSource : 0 MAN, 1 ENV, 2 LFO 1, 3 LFO 2 ; polyphony / unison : nombre - 1 ;
//  transpose : 0..4 = -2..+2 octaves ; bendRange : index dans 0,1,2,3,5,7,12,24 st).
// =============================================================================
#pragma once
#include "Parameters.h"
#include <vector>
#include <utility>

struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

namespace PresetBuild
{
    using Values = std::vector<std::pair<const char*, float>>;

    // Une rangée d'oscillateurs (n = 1..4) : forme, plage, SHAPE, niveau, FREQUENCY (OSC 2-4), PWM, ON
    inline Values osc (int n, int wave, int range, float shape, float level, float freq = 0.0f, bool pwm = false, bool on = true)
    {
        using namespace ParamID;
        static const char* R[] = { osc1Range, osc2Range, osc3Range, osc4Range };
        static const char* W[] = { osc1Wave, osc2Wave, osc3Wave, osc4Wave };
        static const char* S[] = { osc1Shape, osc2Shape, osc3Shape, osc4Shape };
        static const char* L[] = { osc1Level, osc2Level, osc3Level, osc4Level };
        static const char* O[] = { osc1On, osc2On, osc3On, osc4On };
        static const char* P[] = { osc1Pwm, osc2Pwm, osc3Pwm, osc4Pwm };
        static const char* F[] = { nullptr, osc2Freq, osc3Freq, osc4Freq };
        const int i = n - 1;
        Values v { { R[i], (float) range }, { W[i], (float) wave }, { S[i], shape }, { L[i], level }, { O[i], on ? 1.0f : 0.0f }, { P[i], pwm ? 1.0f : 0.0f } };
        if (F[i]) v.push_back ({ F[i], freq });
        return v;
    }

    // Patch « Init » : propre, OSC 1 seul, aucun effet
    inline Values init()
    {
        using namespace ParamID;
        Values v {
            { sync2, 0 }, { ring2, 0 }, { sync3, 0 }, { ring3, 0 }, { osc4Lo, 0 }, { osc4Kbd, 1 },
            { oscMod, 0 }, { osc4Ctrl, 0 }, { modMix, 0 }, { xmod, 0 }, { pwmSource, 0 }, { pwmIntensity, 0.5f },
            { noiseOn, 0 }, { noiseLevel, 0 }, { fbOn, 0 }, { filterMod, 0 }, { kbd1, 0 }, { kbd2, 0 },
            { cutoff, 6000 }, { emphasis, 0.15f }, { contourAmt, 0.25f },
            { fltA, 0.002f }, { fltD, 0.5f }, { fltS, 0.2f }, { fltR, 0.3f }, { fltVel, 0 },
            { ldA, 0.003f }, { ldD, 0.4f }, { ldS, 0.75f }, { ldR, 0.25f }, { ldVel, 0 },
            { glideOn, 0 }, { velAmp, 0 }, { drift, 0.25f }, { uniDetune, 0.2f }, { unison, 0 },
            { voiceMode, 1 }, { legato, 0 }, { autoDamp, 1 }, { transpose, 2 },
            { distOn, 0 }, { chorus1, 0 }, { chorus2, 0 }, { lfoSync, 0 }, { lfoRate, 5.5f }, { lfoWave, 0 }, { lfoDelay, 0.3f } };
        for (auto& x : osc (1, 2, 3, 0.0f, 0.8f)) v.push_back (x);
        for (int n = 2; n <= 4; ++n) for (auto& x : osc (n, 2, 3, 0.0f, 0.0f, 0.0f, false, false)) v.push_back (x);
        return v;
    }

    // Init + modifications (les dernières valeurs l'emportent à l'application)
    inline FactoryPreset make (const char* name, std::initializer_list<Values> parts)
    {
        FactoryPreset p { name, init() };
        for (const auto& part : parts) p.values.insert (p.values.end(), part.begin(), part.end());
        return p;
    }
    inline Values cat (std::initializer_list<Values> parts)
    {
        Values v; for (const auto& part : parts) v.insert (v.end(), part.begin(), part.end()); return v;
    }
}

inline const std::vector<FactoryPreset>& getFactoryPresets()
{
    using namespace ParamID;
    using namespace PresetBuild;
    static const std::vector<FactoryPreset> presets {
        { "Mono Brass", {} },   // = valeurs par défaut (maquette, prise 5)

        { "Init", init() },

        make ("PWM Strings", { osc (1, 3, 3, 0.0f, 0.55f, 0, true), osc (2, 3, 3, 0.0f, 0.55f, 0.09f, true), osc (3, 2, 3, 0.0f, 0.35f, -0.08f), osc (4, 3, 2, 0.0f, 0.0f, 0, false, false),
                               Values { { pwmSource, 3 }, { pwmIntensity, 0.7f }, { lfo2Rate, 0.7f }, { unison, 1 }, { uniDetune, 0.22f }, { spread, 0.85f },
                                        { cutoff, 2600 }, { emphasis, 0.1f }, { contourAmt, 0.15f }, { fltA, 0.5f }, { fltD, 1.0f }, { fltS, 0.7f }, { fltR, 1.0f },
                                        { ldA, 0.45f }, { ldD, 0.8f }, { ldS, 0.9f }, { ldR, 1.1f }, { chorus1, 1 }, { chorusMix, 0.5f }, { drift, 0.3f } } }),

        make ("Mono/Poly Choir", { osc (1, 5, 3, 0.0f, 0.5f, 0, true), osc (2, 5, 3, 0.0f, 0.5f, 0.1f, true), osc (3, 5, 4, 0.0f, 0.4f, -0.1f, true), osc (4, 5, 2, 0.0f, 0.4f, 0.05f, true),
                                   Values { { pwmSource, 3 }, { pwmIntensity, 0.45f }, { lfo2Rate, 0.35f }, { cutoff, 1500 }, { emphasis, 0.2f }, { contourAmt, 0.2f },
                                            { fltA, 0.35f }, { fltS, 0.5f }, { ldA, 0.3f }, { ldS, 0.9f }, { ldR, 0.9f }, { chorus1, 1 }, { chorus2, 1 }, { chorusMix, 0.45f }, { spread, 0.9f } } }),

        make ("Warm Bass", { osc (1, 2, 2, 0.0f, 0.8f), osc (2, 4, 4, 0.0f, 0.5f, 0.0f), osc (3, 3, 1, 0.0f, 0.6f), osc (4, 2, 2, 0.0f, 0.0f, 0, false, false),
                             Values { { voiceMode, 0 }, { legato, 0 }, { fbOn, 1 }, { fbLevel, 0.2f }, { cutoff, 380 }, { emphasis, 0.3f }, { contourAmt, 0.42f },
                                      { fltD, 0.28f }, { fltS, 0.0f }, { ldA, 0.001f }, { ldD, 0.6f }, { ldS, 0.8f }, { ldR, 0.08f }, { glideOn, 1 }, { glide, 0.03f }, { distOn, 1 }, { distAmt, 0.15f } } }),

        make ("Moog Lead", { osc (1, 2, 3, 0.0f, 0.8f), osc (2, 2, 3, 0.0f, 0.8f, 0.08f), osc (3, 3, 2, 0.0f, 0.5f, -0.06f), osc (4, 0, 3, 0.0f, 0.0f, 0, false, false),
                             Values { { voiceMode, 0 }, { legato, 1 }, { fbOn, 1 }, { fbLevel, 0.3f }, { cutoff, 1800 }, { emphasis, 0.35f }, { contourAmt, 0.4f }, { kbd1, 1 }, { kbd2, 1 },
                                      { fltD, 0.5f }, { fltS, 0.3f }, { ldS, 0.9f }, { glideOn, 1 }, { glide, 0.12f }, { oscMod, 1 }, { lfoWave, 0 }, { lfoRate, 5.5f }, { lfoDelay, 0.4f }, { chorus1, 1 }, { chorusMix, 0.25f } } }),

        make ("Fat Unison Lead", { osc (1, 2, 3, 0.0f, 0.55f), osc (2, 2, 3, 0.0f, 0.55f, 0.05f), osc (3, 2, 3, 0.0f, 0.45f, -0.05f), osc (4, 3, 4, 0.0f, 0.0f, 0, false, false),
                                   Values { { voiceMode, 0 }, { legato, 1 }, { unison, 3 }, { uniDetune, 0.35f }, { cutoff, 2400 }, { emphasis, 0.25f }, { contourAmt, 0.3f },
                                            { glideOn, 1 }, { glide, 0.08f }, { oscMod, 1 }, { lfoWave, 0 }, { lfoRate, 5.5f }, { lfoDelay, 0.3f }, { spread, 0.8f }, { distOn, 1 }, { distAmt, 0.3f }, { chorus1, 1 } } }),

        make ("Analog Pad", { osc (1, 2, 3, 0.0f, 0.5f), osc (2, 2, 3, 0.3f, 0.5f, 0.12f, true), osc (3, 1, 3, 0.0f, 0.4f, -0.1f), osc (4, 3, 2, 0.0f, 0.3f, 0.0f, true),
                              Values { { pwmSource, 3 }, { pwmIntensity, 0.55f }, { lfo2Rate, 0.3f }, { unison, 1 }, { uniDetune, 0.2f }, { cutoff, 1100 }, { emphasis, 0.2f }, { contourAmt, 0.25f },
                                       { fltA, 1.2f }, { fltD, 2.0f }, { fltS, 0.5f }, { fltR, 2.0f }, { ldA, 0.8f }, { ldD, 1.0f }, { ldS, 0.9f }, { ldR, 1.8f }, { ldVel, 0.2f },
                                       { spread, 0.9f }, { chorus1, 1 }, { chorus2, 1 }, { chorusMix, 0.4f } } }),

        make ("Sync Lead", { osc (1, 2, 3, 0.0f, 0.3f), osc (2, 2, 3, 0.0f, 0.85f, 5.0f), osc (3, 2, 3, 0.0f, 0.0f, 0, false, false), osc (4, 3, 2, 0.0f, 0.0f, 0, false, false),
                             Values { { voiceMode, 0 }, { legato, 1 }, { sync2, 1 }, { fbOn, 1 }, { fbLevel, 0.15f }, { fltD, 0.35f }, { fltS, 0.0f }, { cutoff, 5000 }, { contourAmt, 0.1f },
                                      { glideOn, 1 }, { glide, 0.05f }, { chorus1, 1 }, { chorusMix, 0.3f } } }),

        make ("Sync Sweep PWM", { osc (1, 2, 3, 0.0f, 0.2f), osc (2, 2, 3, 0.0f, 0.6f, 7.0f), osc (3, 3, 3, 0.0f, 0.5f, 0.1f, true), osc (4, 2, 2, 0.0f, 0.0f, 0, false, false),
                                  Values { { sync2, 1 }, { sync3, 1 }, { pwmSource, 1 }, { pwmIntensity, 0.8f }, { cutoff, 3000 }, { emphasis, 0.2f }, { contourAmt, 0.2f },
                                           { fltD, 0.6f }, { fltS, 0.3f }, { ldS, 0.85f }, { chorus1, 1 }, { chorusMix, 0.3f } } }),

        make ("X-MOD Bell", { osc (1, 0, 2, 0.0f, 0.0f), osc (2, 0, 4, 0.0f, 0.8f, 0.0f), osc (3, 0, 3, 0.0f, 0.0f, 0, false, false), osc (4, 0, 3, 0.0f, 0.0f, 0, false, false),
                              Values { { xmod, 0.35f }, { cutoff, 9000 }, { contourAmt, 0.0f }, { ldA, 0.001f }, { ldD, 1.8f }, { ldS, 0.0f }, { ldR, 1.4f }, { ldVel, 0.4f }, { spread, 0.7f }, { chorus1, 1 }, { chorusMix, 0.35f } } }),

        make ("X-MOD Growl", { osc (1, 2, 1, 0.0f, 0.0f), osc (2, 2, 2, 0.0f, 0.8f, 0.0f), osc (3, 3, 2, 0.0f, 0.4f, 0.0f), osc (4, 2, 2, 0.0f, 0.0f, 0, false, false),
                               Values { { voiceMode, 0 }, { legato, 0 }, { xmod, 0.6f }, { cutoff, 700 }, { emphasis, 0.35f }, { contourAmt, 0.4f }, { fltD, 0.3f }, { fltS, 0.1f },
                                        { distOn, 1 }, { distAmt, 0.45f }, { distTone, 0.45f } } }),

        make ("Ring Bells", { osc (1, 0, 3, 0.0f, 0.4f), osc (2, 0, 5, 0.0f, 0.8f, 3.86f), osc (3, 0, 3, 0.0f, 0.0f, 0, false, false), osc (4, 0, 3, 0.0f, 0.0f, 0, false, false),
                              Values { { ring2, 1 }, { cutoff, 12000 }, { contourAmt, 0.0f }, { ldA, 0.001f }, { ldD, 1.5f }, { ldS, 0.0f }, { ldR, 1.2f }, { spread, 0.7f }, { chorus1, 1 }, { chorusMix, 0.3f } } }),

        make ("Brass Section", { osc (1, 2, 3, 0.0f, 0.6f), osc (2, 2, 3, 0.0f, 0.6f, 0.15f), osc (3, 2, 3, 0.0f, 0.5f, -0.12f), osc (4, 2, 2, 0.0f, 0.4f, 0.04f),
                                 Values { { cutoff, 650 }, { emphasis, 0.1f }, { contourAmt, 0.45f }, { fltA, 0.06f }, { fltD, 0.6f }, { fltS, 0.45f },
                                          { ldA, 0.04f }, { ldS, 0.85f }, { ldR, 0.25f }, { fbOn, 1 }, { fbLevel, 0.2f }, { chorus1, 1 }, { chorusMix, 0.3f } } }),

        make ("Pluck", { osc (1, 5, 3, 0.3f, 0.7f), osc (2, 2, 3, 0.0f, 0.4f, 0.0f), osc (3, 3, 4, 0.0f, 0.0f, 0, false, false), osc (4, 2, 3, 0.0f, 0.0f, 0, false, false),
                         Values { { cutoff, 300 }, { contourAmt, 0.6f }, { fltD, 0.25f }, { fltS, 0.0f }, { ldD, 0.6f }, { ldS, 0.0f }, { ldR, 0.3f }, { ldVel, 0.7f }, { fltVel, 0.5f }, { chorus1, 1 }, { chorusMix, 0.3f } } }),

        make ("Acid Line", { osc (1, 2, 3, 0.0f, 0.8f), osc (2, 2, 3, 0.0f, 0.0f, 0, false, false), osc (3, 2, 3, 0.0f, 0.0f, 0, false, false), osc (4, 2, 3, 0.0f, 0.0f, 0, false, false),
                             Values { { voiceMode, 0 }, { legato, 1 }, { cutoff, 240 }, { emphasis, 0.82f }, { contourAmt, 0.55f }, { fltD, 0.2f }, { fltS, 0.0f },
                                      { glideOn, 1 }, { glide, 0.06f }, { ldR, 0.05f }, { drift, 0.0f }, { distOn, 1 }, { distAmt, 0.35f } } }),

        make ("Supersaw", { osc (1, 2, 3, 0.0f, 0.5f), osc (2, 2, 3, 0.0f, 0.5f, 0.03f), osc (3, 2, 3, 0.0f, 0.45f, -0.03f), osc (4, 2, 4, 0.0f, 0.3f, 0.0f),
                            Values { { unison, 5 }, { uniDetune, 0.45f }, { cutoff, 9000 }, { emphasis, 0.05f }, { contourAmt, 0.0f }, { spread, 1.0f }, { ldR, 0.5f }, { chorus1, 1 }, { chorusMix, 0.35f }, { polyphony, 5 } } }),

        make ("Sub Thump", { osc (1, 0, 2, 0.0f, 0.8f), osc (2, 3, 1, 0.0f, 0.7f, 0.0f), osc (3, 3, 3, 0.0f, 0.0f, 0, false, false), osc (4, 3, 3, 0.0f, 0.0f, 0, false, false),
                             Values { { voiceMode, 0 }, { legato, 0 }, { cutoff, 200 }, { emphasis, 0.1f }, { contourAmt, 0.3f }, { fltD, 0.15f }, { fltS, 0.0f }, { ldD, 0.3f }, { ldS, 0.0f }, { ldR, 0.15f } } }),

        make ("Wobble", { osc (1, 2, 3, 0.0f, 0.8f), osc (2, 3, 2, 0.2f, 0.7f, 0.0f), osc (3, 3, 3, 0.0f, 0.0f, 0, false, false), osc (4, 3, 3, 0.0f, 0.0f, 0, false, false),
                          Values { { voiceMode, 0 }, { legato, 0 }, { filterMod, 1 }, { lfoWave, 1 }, { lfoSync, 7 }, { cutoff, 350 }, { emphasis, 0.55f }, { contourAmt, 0.1f }, { distOn, 1 }, { distAmt, 0.4f } } }),

        make ("Crunch Lead", { osc (1, 3, 3, 0.0f, 0.6f, 0, true), osc (2, 2, 3, 0.0f, 0.5f, 0.07f), osc (3, 3, 4, 0.0f, 0.3f, -0.07f, true), osc (4, 2, 3, 0.0f, 0.0f, 0, false, false),
                               Values { { voiceMode, 0 }, { legato, 1 }, { pwmSource, 3 }, { pwmIntensity, 0.5f }, { lfo2Rate, 2.5f }, { cutoff, 2200 }, { emphasis, 0.3f }, { contourAmt, 0.3f },
                                        { glideOn, 1 }, { glide, 0.06f }, { distOn, 1 }, { distAmt, 0.7f }, { distTone, 0.55f }, { chorus2, 1 }, { chorusMix, 0.3f } } }),

        make ("Ensemble", { osc (1, 2, 3, 0.0f, 0.5f), osc (2, 2, 3, 0.0f, 0.5f, 0.1f), osc (3, 1, 4, 0.0f, 0.35f, -0.1f), osc (4, 2, 3, 0.0f, 0.0f, 0, false, false),
                            Values { { cutoff, 3500 }, { emphasis, 0.1f }, { contourAmt, 0.15f }, { fltA, 0.15f }, { ldA, 0.2f }, { ldS, 0.9f }, { ldR, 0.7f }, { unison, 2 },
                                     { chorus1, 1 }, { chorus2, 1 }, { chorusMix, 0.6f }, { spread, 0.9f } } }),
    };
    return presets;
}
