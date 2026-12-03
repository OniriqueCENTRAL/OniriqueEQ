#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#include "Biquad.h"

namespace onirique
{
/*  LA FONDAMENTALE DE LA VOIX, en temps réel, pour les bandes en mode FOLLOW.

    YIN (de Cheveigné et Kawahara, 2002) sur la voix ramenée vers 11 kHz (passe-bas à 1,8 kHz puis un échantillon sur
    D) : différence au carré, normalisée par sa moyenne cumulée, premier creux sous le seuil, interpolation parabolique.
    De 60 Hz à 1,1 kHz (basse à soprano), une analyse toutes les ~6 ms sur une fenêtre de ~17 ms : quelques dizaines de
    milliers d'opérations par analyse (toutes les 4 ms), sur le fil audio, sans allocation ni latence ajoutée.

    Sorties : la fondamentale (Hz ; 0 avant la première note), gardée sur la dernière note chantée quand la voix s'arrête,
    et « voisé » (la voix chante une note en ce moment). Une médiane des trois dernières analyses écarte les sauts
    d'octave isolés.
*/
class PitchTracker
{
public:
    static constexpr double minHz = 60.0, maxHz = 1100.0;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        D = juce::jmax (1, juce::roundToInt (fs / 11025.0));
        fd = fs / (double) D;
        tauMin = juce::jmax (2, (int) std::floor (fd / maxHz));
        tauMax = (int) std::ceil (fd / minHz) + 2;
        W = tauMax;                                       // la fenêtre couvre la plus longue période
        hop = juce::jmax (16, juce::roundToInt (fd * 0.004));
        const int need = W + tauMax + 2;
        size = 1;
        while (size < need * 2) size <<= 1;
        ring.assign ((size_t) size, 0.0f);
        frame.assign ((size_t) need, 0.0f);
        diff.assign ((size_t) tauMax + 2, 0.0f);
        const double fc = juce::jmin (1800.0, 0.4 * fd);
        aa[0].setCoeffs (BiquadCoeffs::lowpass (fs, fc, 0.54));
        aa[1].setCoeffs (BiquadCoeffs::lowpass (fs, fc, 1.31));
        reset();
    }

    void reset() noexcept
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        aa[0].reset(); aa[1].reset();
        write = 0; phase = 0; untilHop = hop; filled = 0;
        hist = { 0.0f, 0.0f, 0.0f };
        voiced = false;
        lastHz = 0.0f;
    }

    /** n échantillons (la moyenne des canaux). */
    void process (const float* const* x, int numCh, int n) noexcept
    {
        if (numCh <= 0 || x == nullptr) return;
        const float k = 1.0f / (float) numCh;
        for (int i = 0; i < n; ++i)
        {
            float m = 0.0f;
            for (int c = 0; c < numCh; ++c) if (x[c] != nullptr) m += x[c][i];
            const float v = aa[1].process (aa[0].process (m * k, 0), 0);
            if (++phase < D) continue;
            phase = 0;
            ring[(size_t) write] = v;
            write = (write + 1) & (size - 1);
            if (filled < size) ++filled;
            if (--untilHop <= 0) { untilHop = hop; analyse(); }
        }
    }

    float f0() const noexcept { return lastHz; }
    bool isVoiced() const noexcept { return voiced; }

private:
    void analyse() noexcept
    {
        const int need = W + tauMax;
        if (filled < need) { voiced = false; return; }
        // la fenêtre, dans l'ordre (la plus ancienne d'abord)
        int r = (write - need + size) & (size - 1);
        double energy = 0.0;
        for (int j = 0; j < need; ++j)
        {
            const float v = ring[(size_t) r];
            frame[(size_t) j] = v;
            if (j >= need - W) energy += (double) v * v;
            r = (r + 1) & (size - 1);
        }
        // trop faible : pas de note (≈ −55 dBFS)
        if (energy / (double) W < 3.0e-6) { voiced = false; return; }

        // la différence, normalisée par sa moyenne cumulée. La référence : les W derniers échantillons (la note
        // d'il y a ~10 ms, pas celle d'il y a 25), comparés aux mêmes, une période plus tôt
        double cum = 0.0;
        diff[0] = 1.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double d = 0.0;
            const float* a = frame.data() + need - W;
            const float* b = frame.data() + need - W - tau;
            for (int j = 0; j < W; ++j) { const double e = (double) a[j] - (double) b[j]; d += e * e; }
            cum += d;
            diff[(size_t) tau] = cum > 0.0 ? (float) (d * tau / cum) : 1.0f;
        }

        // le premier creux sous le seuil (la période la plus courte : pas d'octave en dessous)
        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (diff[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        if (best < 0)
        {
            // pas sous le seuil : le plus bas creux, s'il reste net
            float lo = 1.0f;
            for (int tau = tauMin; tau < tauMax; ++tau) if (diff[(size_t) tau] < lo) { lo = diff[(size_t) tau]; best = tau; }
            if (lo > 0.30f) { voiced = false; return; }
        }
        // interpolation parabolique autour du creux
        double t = (double) best;
        if (best > 1 && best < tauMax)
        {
            const double a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const double den = a - 2.0 * b + c;
            if (std::abs (den) > 1.0e-9) t += juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / den);
        }
        const float hz = (float) (fd / t);
        if (hz < minHz * 0.95 || hz > maxHz * 1.05) { voiced = false; return; }

        // la médiane des trois dernières : un saut d'octave isolé ne passe pas
        hist = { hist[1], hist[2], hz };
        const float a = hist[0] > 0.0f ? hist[0] : hz, b = hist[1] > 0.0f ? hist[1] : hz, c = hz;
        lastHz = std::max (std::min (a, b), std::min (std::max (a, b), c));
        voiced = true;
    }

    double fs = 48000.0, fd = 12000.0;
    int D = 4, tauMin = 10, tauMax = 200, W = 200, hop = 70, size = 1024;
    std::vector<float> ring, frame, diff;
    Biquad aa[2];
    int write = 0, phase = 0, untilHop = 70, filled = 0;
    std::array<float, 3> hist {};
    float lastHz = 0.0f;                       // 0 : pas encore de note (la bande reste sur FREQ)
    bool voiced = false;
};
} // namespace onirique
