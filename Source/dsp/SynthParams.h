// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  SynthParams.h : instantané des réglages, en unités physiques, lu par le moteur.
//  Le processeur JUCE remplit cette structure une fois par bloc audio.
// =============================================================================
#pragma once
#include "DspCommon.h"
#include "Oscillator.h"
#include "SourceTypes.h"
#include "Filters.h"
#include "Envelope.h"
#include "Lfo.h"

namespace plexis
{
// Source de la modulation de SHAPE (bande « PWM · SHAPE MOD »)
enum class PwmSource : int { Manual = 0, Env, Lfo1, Lfo2 };
// MONO / POLY ; en MONO, l'interrupteur LEGATO choisit entre redéclenchement et legato.
enum class VoiceMode : int { Mono = 0, Poly };

// Sélecteur RANGE (identique pour les 4 oscillateurs) : LO, 32', 16', 8', 4', 2'
constexpr int kNumRanges = 6;
constexpr int kRange8    = 3;
constexpr float kLoRangeSemitones = -84.0f;   // LO : 7 octaves sous 8' (plage sub-audio / LFO)

// Décalage de hauteur de la plage, en demi-tons, par rapport à 8'
inline float rangeSemitones (int idx)
{
    static const float st[kNumRanges] = { kLoRangeSemitones, -24.0f, -12.0f, 0.0f, 12.0f, 24.0f };
    return st[idx < 0 ? 0 : (idx >= kNumRanges ? kNumRanges - 1 : idx)];
}

struct OscSettings
{
    // Source générique : type + P1..P8 (+ bloc de données). Pour une source Analog : P1 = forme d'onde, P2 = SHAPE.
    SourceSettings src;
    int      range = kRange8;   // 0..5 (LO, 32', 16', 8', 4', 2')
    float    freq  = 0.0f;      // demi-tons, ±7 (OSC 2-4 ; OSC 1 = référence d'accord)
    float    level = 0.8f;      // 0..1 (potentiomètre du mélangeur, courbe quadratique)
    bool     on    = true;      // interrupteur ON de la rangée
    bool     pwm   = false;     // interrupteur PWM : le paramètre « shape » du type (SourceTypeInfo::pwmParam) reçoit la modulation PWM · SHAPE MOD

    // Accès commodes pour une source Analog (VA)
    Waveform wave() const              { return (Waveform) (int) std::lround (src.p[AnalogParam::Waveform]); }
    void     setWave (Waveform w)      { src.p[AnalogParam::Waveform] = (float) (int) w; }
    float    shape() const             { return src.p[AnalogParam::Shape]; }
    void     setShape (float s)        { src.p[AnalogParam::Shape] = s; }
};

struct SynthParams
{
    // ---- OSCILLATOR BANK -----------------------------------------------------
    OscSettings osc[kNumOscillators];
    // SYNC et RING : maître = OSC 1. Seuls les indices 1 (OSC 2) et 2 (OSC 3) sont utilisés.
    bool     sync[kNumOscillators] {};
    bool     ring[kNumOscillators] {};
    bool     osc4Lo   = false;             // OSC 4 : force la plage LO (raccourci)
    bool     osc4Kbd  = true;              // OSC 4 suit le clavier (sinon hauteur fixe = do central)

    // PWM · SHAPE MOD : SHAPE effectif = SHAPE + INTENSITY × (1 − SHAPE) × source (0..1),
    // pour les rangées dont l'interrupteur PWM est actif. MAN : SHAPE manuel seul.
    PwmSource pwmSource    = PwmSource::Manual;
    float     pwmIntensity = 0.5f;         // 0..1
    float     lfo2RateHz   = 0.8f;         // LFO 2 (triangle, dédié au PWM)
    // X-MOD : FM linéaire de OSC 2 par OSC 1 (OSC 1 → OSC 2 seulement)
    float     xmod         = 0.0f;         // 0..1

    // ---- CONTROLLERS ---------------------------------------------------------
    float masterTune = 0.0f;               // cents (-100..+100)
    float glide      = 0.0f;               // secondes (déjà nul si l'interrupteur GLIDE est éteint)
    float modMix     = 0.0f;               // 0 = OSC 4 / LFO 1, 1 = bruit (bus de modulation)
    bool  oscMod     = false;              // le bus de modulation attaque la hauteur des oscillateurs
    bool  osc4Ctrl   = false;              // OSC 4 devient la source périodique (à la place du LFO 1)
    float bendRange  = 2.0f;               // demi-tons (molette de hauteur)
    int   transpose  = 0;                  // octaves, -2..+2 (décale le clavier)
    LfoWave lfoWave   = LfoWave::Triangle;
    float   lfoRateHz = 4.0f;              // fréquence effective (après synchro tempo)
    float   lfoDelay  = 0.0f;              // secondes

    // ---- MIXER ---------------------------------------------------------------
    float noiseLevel  = 0.0f;              // 0..1
    float noiseColor  = 0.0f;              // 0 = blanc, 1 = rose
    bool  noiseOn     = true;
    float feedback    = 0.0f;              // 0..1 : sortie -> entrée du mélangeur
    bool  feedbackOn  = true;

    // ---- MODIFIERS -----------------------------------------------------------
    FilterType filterType    = FilterType::LP24;
    float      cutoff        = 8000.0f;    // Hz
    float      resonance     = 0.0f;       // 0..1 (EMPHASIS, ≈1 = auto-oscillation)
    float      contourAmount = 0.0f;       // 0..1 -> 0..8 octaves (AMOUNT OF CONTOUR)
    bool       kbd1          = false;      // suivi de clavier : 1/3
    bool       kbd2          = false;      //                    + 2/3 (les deux = 100 %)
    bool       filterMod     = false;      // le bus de modulation attaque la coupure du filtre
    AdsrSettings filterEnv, loudEnv;       // FILTER CONTOUR / LOUDNESS CONTOUR
    float filterVel = 0.0f, loudVel = 0.0f;
    bool  releaseOn = true;                // interrupteur RELEASE (éteint : relâchement quasi nul)

    // ---- VOICES --------------------------------------------------------------
    VoiceMode voiceMode = VoiceMode::Poly;
    bool  legato       = false;            // MONO seulement : true = legato, false = redéclenchement
    int   polyphony    = 8;                // 1..12 (mode POLY)
    int   unisonVoices = 1;                // 1..7
    float unisonDetune = 0.2f;             // 0..1
    float spread       = 0.5f;             // largeur stéréo 0..1
    float drift        = 0.0f;             // 0..1 (dérive analogique : 0 = accord parfaitement stable)
    float velAmp       = 0.0f;             // sensibilité de la vélocité au niveau du mélangeur
    bool  autoDamp     = true;             // voix volée / redéclenchée : amortie en 4 ms avant la nouvelle note

    // ---- EFFECTS -------------------------------------------------------------
    bool  distOn    = false;
    float distAmount = 0.0f;               // DIST 0..1
    float distTone   = 0.5f;               // TONE 0..1
    float distLevel  = 0.5f;               // LEVEL 0..1 (0,5 = gain unitaire, +12 dB à fond)
    bool  chorus1   = false;               // CHORUS I
    bool  chorus2   = false;               // CHORUS II (les deux = I+II)
    float chorusRate = 0.5f;               // Hz (mode I ; II et I+II en sont des multiples)
    float chorusMix  = 0.5f;               // 0..1

    // ---- OUTPUT --------------------------------------------------------------
    float volume  = 0.5f;                  // gain linéaire
    bool  a440    = false;                 // tonalité de référence 440 Hz
    bool  limiter = true;
};
} // namespace plexis
