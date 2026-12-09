// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  WavetableSource.h : source Wavetable derrière ISource.
//
//  P1 POSITION (0..1 : trame 0..63) · P2 WARP MODE · P3 WARP AMT (M4 : pas encore appliqués)
//  P4 PHASE (degrés) · P5 SMOOTH (interpolation entre trames) · P6 CHARACTER (0 = SMOOTH, 1 = PPG)
//  P7 TABLE (choix de la table : lu par le plugin, pas par le moteur ; la table arrive par SourceData).
//
//  SMOOTH : fraction f entre deux trames voisines -> mélange t = clamp (0,5 + (f - 0,5) / SMOOTH) :
//           SMOOTH = 100 % = fondu linéaire ; SMOOTH -> 0 = saut net à mi-chemin entre deux trames.
//  PPG    : trame la plus proche (aucune interpolation entre trames), phase tenue par paliers de 1/128 de
//           cycle, amplitude arrondie à 8 bits : le crénelage vient de cette quantification (rendu « PPG Wave »).
//  Anti-repliement : mipmaps limités en bande (voir Wavetable.h), niveau choisi par l'incrément de phase ;
//           lecture dans la trame par interpolation cubique (Hermite).
//  SYNC : la source peut être MAÎTRE (bouclages signalés). Esclave, la remise de phase est brute, sans
//           correction de discontinuité (M4 : correction + tests d'aliasing dédiés).
// =============================================================================
#pragma once
#include "ISource.h"
#include "wavetable/Wavetable.h"

namespace plexis
{
class WavetableSource final : public ISource
{
public:
    SourceType getType() const override { return SourceType::Wavetable; }
    void prepare (double) override {}
    void reset (double p) override { phase = p - std::floor (p); }
    void noteOn (const NoteOnInfo& info) override { if (info.resetPhase) reset (info.startPhase); }
    void noteOff() override {}

    void render (const SourceRenderIO& io) override
    {
        const WaveTable* tab = io.data != nullptr ? io.data->wavetable.load (std::memory_order_acquire) : nullptr;
        const bool ppg = io.paramConst[WavetableParam::Character] >= 0.5f;

        for (int i = 0; i < io.n; ++i)
        {
            const double incr = io.incr[i];
            if (io.syncIn != nullptr && io.syncIn[i]) phase = io.syncFrac[i] * incr;

            float y = 0.0f;
            if (tab != nullptr)
            {
                const float pos = clampf (io.param (WavetableParam::Position, i), 0.0f, 1.0f);
                const float smooth = clampf (io.param (WavetableParam::Smooth, i), 0.0f, 1.0f);
                const double ph = phase + (double) io.param (WavetableParam::Phase, i) * (1.0 / 360.0);
                const double phw = ph - std::floor (ph);

                const float fp = pos * (float) (kWtFrames - 1);
                int f0 = std::min (kWtFrames - 2, (int) fp);
                const float fr = fp - (float) f0;
                const int level = WaveTable::levelForIncrement (incr);

                if (ppg)
                {
                    const int f = (fr < 0.5f) ? f0 : f0 + 1;
                    const double held = std::floor (phw * 128.0) * (1.0 / 128.0);
                    y = read (tab->frame (level, f), kWtMipLen[level], held);
                    y = std::floor (y * 128.0f + 0.5f) * (1.0f / 128.0f);          // 8 bits
                    y = std::min (y, 127.0f / 128.0f);
                }
                else
                {
                    const float t = clampf (0.5f + (fr - 0.5f) / std::max (smooth, 0.001f), 0.0f, 1.0f);
                    const float a = read (tab->frame (level, f0), kWtMipLen[level], phw);
                    y = (t <= 0.0f) ? a : lerp (a, read (tab->frame (level, f0 + 1), kWtMipLen[level], phw), t);
                }
            }
            io.out[i] = y;

            phase += incr;
            bool wrapped = false; double frac = 0.0;
            if (phase >= 1.0) { phase -= 1.0; wrapped = true; frac = (incr > 0.0) ? phase / incr : 0.0; }
            if (io.wrapOut != nullptr)     io.wrapOut[i] = wrapped ? 1 : 0;
            if (io.wrapFracOut != nullptr) io.wrapFracOut[i] = frac;
        }
    }

private:
    // Lecture cubique (Hermite) d'une trame de n échantillons (puissance de 2), phase dans [0, 1[
    static inline float read (const float* t, int n, double ph)
    {
        const double x = ph * n; const int i = (int) x; const float f = (float) (x - i); const int m = n - 1;
        const float y0 = t[(i - 1) & m], y1 = t[i & m], y2 = t[(i + 1) & m], y3 = t[(i + 2) & m];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    double phase = 0.0;
};
} // namespace plexis
