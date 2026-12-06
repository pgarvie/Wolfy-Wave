// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  OscSource.h : source d'un oscillateur = module interchangeable.
//
//  Phase 1 : une seule source, « Analog » (PolyBLEP). La feuille de route prévoit
//  des sources wavetable, PCM (échantillons) puis FM (à la manière de Reality) :
//  chacune s'ajoutera ici comme une valeur de OscSourceKind et un cas dans process(),
//  sans toucher à la voix (SYNC, RING, X-MOD, unisson, dérive, mélangeur restent communs).
//  Contrat d'une source : produire un échantillon dans [-1, 1] à partir d'un incrément
//  de phase, signaler le bouclage (pour SYNC) et accepter une remise de phase (hardSync).
// =============================================================================
#pragma once
#include "Oscillator.h"

namespace plexis
{
enum class OscSourceKind : int { Analog = 0 /*, Wavetable, Pcm, Fm*/ };

class OscSource
{
public:
    void reset (double startPhase = 0.0)                      { analog.reset (startPhase); }
    void hardSync (double fractionAfterWrap, double incr)     { analog.hardSync (fractionAfterWrap, incr); }

    inline float process (OscSourceKind kind, Waveform w, float shape, double incr, bool& wrapped, double& wrapFrac)
    {
        switch (kind)
        {
            case OscSourceKind::Analog:
            default:
                return analog.process (w, shape, incr, wrapped, wrapFrac);
        }
    }

private:
    Oscillator analog;
};
} // namespace plexis
