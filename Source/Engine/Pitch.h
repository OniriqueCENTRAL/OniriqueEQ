#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>
#include "../DSP/Biquad.h"

#include "Fft.h"

namespace onirique
{
/*  LA NOTE JOUÉE, avec 2048 échantillons d'avance (à 44,1 / 48 kHz) : le suivi « Precise ».

    Trois fenêtres d'analyse, courtes pour l'aigu et longues pour le grave (30 Hz à 5 kHz) ; dans chacune, la corrélation
    normalisée (McLeod) donne plusieurs hauteurs possibles. Le chemin est choisi sur 1024 échantillons d'avenir (Viterbi) :
    un saut d'octave isolé, un souffle ou une consonne ne suffisent pas à le faire quitter la note.
    Accord, silence, bruit : pas de note, la dernière est gardée. SENSITIVITY : la preuve qu'il faut pour changer de note. */
class PreciseTracker
{
public:
    void prepare (double rate)
    {
        fs = rate; const int R = fs > 120000 ? 4 : fs > 60000 ? 2 : 1; full = R; quarter = 4 * R; hop = 256 * R; latency = 2048 * R; base = fs / R;
        for (auto& f : aaFull) f.setCoeffs (BiquadCoeffs::lowpass (fs, 9000.0, 0.7)); aaLow[0].setCoeffs (BiquadCoeffs::lowpass (fs, 2600.0, 0.54)); aaLow[1].setCoeffs (BiquadCoeffs::lowpass (fs, 2600.0, 1.31));
        high.assign (4096, 0.0f); low.assign (4096, 0.0f); work.assign (8192, 0.0f); nsdf.assign (2048, 0.0f); reset();
    }
    void reset() noexcept
    {
        for (auto& f : aaFull) f.reset(); for (auto& f : aaLow) f.reset(); std::fill (high.begin(), high.end(), 0.0f); std::fill (low.begin(), low.end(), 0.0f);
        wHigh = wLow = 0; pHigh = pLow = 0; toHop = hop; for (auto& f : path) f = {}; at = 0; frames = 0; note = 0; on = false; pending = 0; pendingCount = 0; dc = 0;
    }
    int getLatency() const noexcept { return latency; }
    int getHop() const noexcept { return hop; }
    float hz() const noexcept { return note; }            // 0 : aucune note encore ; sinon la dernière, gardée pendant les silences
    bool voiced() const noexcept { return on; }

    /** Un échantillon (mono). Rend vrai quand la note vient d'être réévaluée. */
    bool push (float x, float sensitivity) noexcept
    {
        dc += 0.0005f * (x - dc); x -= dc;
        const float h = aaFull[0].process (x, 0), l = aaLow[1].process (aaLow[0].process (x, 0), 0);
        if (++pHigh >= full) { pHigh = 0; high[(size_t) wHigh] = h; wHigh = (wHigh + 1) & 4095; }
        if (++pLow >= quarter) { pLow = 0; low[(size_t) wLow] = l; wLow = (wLow + 1) & 4095; }
        if (--toHop > 0) return false;
        toHop = hop; analyse (juce::jlimit (0.0f, 1.0f, sensitivity * 0.01f)); return true;
    }

private:
    static constexpr int kCand = 14, kFrames = 5;          // 4 pas d'avenir de 256 = 1024
    struct Cand { float hz = 0, strength = 0, score = 0; int from = 0; };
    struct Frame { std::array<Cand, kCand + 1> c {}; int n = 1; };      // la dernière place : pas de note

    void analyse (float sens) noexcept
    {
        Frame f; f.n = 0; const double lowRate = fs / quarter;
        // au centre commun « maintenant - 1024 » : 1024 points à 12 kHz pour le grave (son centre est plus vieux), 512, et 1024 à 48 kHz
        look (f, low, wLow, 1024, 0, lowRate, 28.0, 115.0); look (f, low, wLow, 512, 0, lowRate, 75.0, 900.0); look (f, high, wHigh, 1024, 512, base, 450.0, 5300.0);
        const int silent = f.n; f.c[(size_t) silent].hz = 0; f.c[(size_t) silent].strength = quiet ? 1.2f : 0.70f - 0.16f * (sens - 0.5f); ++f.n;

        const auto& prev = path[(size_t) ((at + kFrames - 1) % kFrames)]; const float jump = 1.6f - 1.2f * sens, change = 0.20f - 0.10f * sens;
        for (int i = 0; i < f.n; ++i)
        {
            auto& c = f.c[(size_t) i]; float best = -1e9f; int from = 0;
            for (int j = 0; j < prev.n; ++j)
            {
                const auto& p = prev.c[(size_t) j]; float cost = 0;
                if ((p.hz > 0) != (c.hz > 0)) cost = change; else if (c.hz > 0) { const float o = std::abs (std::log2 (c.hz / p.hz)); cost = o < 0.03f ? o * 0.4f : juce::jmin (0.012f + jump * o, 0.25f + 0.5f * jump); }
                const float s = p.score - cost; if (s > best) { best = s; from = j; }
            }
            c.score = best + c.strength; c.from = from;
        }
        float top = -1e9f; int end = 0; for (int i = 0; i < f.n; ++i) if (f.c[(size_t) i].score > top) { top = f.c[(size_t) i].score; end = i; }
        for (int i = 0; i < f.n; ++i) f.c[(size_t) i].score -= top;
        path[(size_t) at] = f; frames = juce::jmin (frames + 1, kFrames);
        int k = end, idx = at; for (int b = 0; b < kFrames - 1; ++b) { k = path[(size_t) idx].c[(size_t) k].from; idx = (idx + kFrames - 1) % kFrames; }
        at = (at + 1) % kFrames; if (frames < kFrames) return;

        const float now = path[(size_t) idx].c[(size_t) k].hz; on = now > 0;
        if (! on) { pendingCount = 0; return; }
        if (note <= 0) { if (++pendingCount >= 2) note = now; return; }
        const float o = std::abs (std::log2 (now / note));
        if (o < 0.06f) { note = now; pendingCount = 0; }
        else
        {
            // une nouvelle note : elle doit tenir un peu, d'autant plus que SENSITIVITY est basse
            if (pending > 0 && std::abs (std::log2 (now / pending)) < 0.05f) ++pendingCount; else pendingCount = 1;
            pending = now; if (pendingCount > (int) std::lround ((1.0f - sens) * 9.0f) - 2) { note = now; pendingCount = 0; }
        }
    }

    void look (Frame& f, const std::vector<float>& ring, int write, int W, int back, double rate, double lo, double hi) noexcept
    {
        std::fill (work.begin(), work.begin() + 4 * W, 0.0f); double energy = 0; const int start = write - W - back;
        for (int i = 0; i < W; ++i) { const float v = ring[(size_t) ((start + i) & 4095)]; work[(size_t) i] = v; energy += (double) v * v; }
        if (W == 512) quiet = energy / W < 1.0e-7;
        if (energy / W < 1.0e-7) return;
        // m(tau) avant que la transformée n'écrase le signal
        auto& m = sums; double left = energy, right = energy; const int maxLag = juce::jmin (W - 8, (int) std::ceil (rate / lo) + 2, 2047), minLag = juce::jmax (2, (int) std::floor (rate / hi));
        m[0] = (float) (2 * energy); for (int t = 1; t <= maxLag; ++t) { left -= (double) work[(size_t) (W - t)] * work[(size_t) (W - t)]; right -= (double) work[(size_t) (t - 1)] * work[(size_t) (t - 1)]; m[(size_t) t] = (float) (left + right); }
        auto& fft = W == 512 ? fft10 : fft11; const int N = 2 * W; fft.performRealOnlyForwardTransform (work.data(), true);
        for (int i = 0; i <= N / 2; ++i) { const float a = work[(size_t) (2 * i)], b = work[(size_t) (2 * i + 1)]; work[(size_t) (2 * i)] = a * a + b * b; work[(size_t) (2 * i + 1)] = 0; }
        fft.performRealOnlyInverseTransform (work.data());
        for (int t = 0; t <= maxLag; ++t) nsdf[(size_t) t] = m[(size_t) t] > 1e-12f ? 2.0f * work[(size_t) t] / m[(size_t) t] : 0.0f;

        auto peak = [&] (int t, float& v) { const float a = nsdf[(size_t) t - 1], b = nsdf[(size_t) t], c = nsdf[(size_t) t + 1], d = a - 2 * b + c; if (std::abs (d) < 1e-9f) { v = b; return (double) t; } const float o = juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / d); v = b - 0.25f * (a - c) * o; return (double) t + o; };
        // les sommets, après le premier passage sous zéro
        int t = 1; while (t < maxLag && nsdf[(size_t) t] > 0) ++t;
        Cand found[24]; int count = 0;
        for (t = juce::jmax (t, 2); t < maxLag && count < 24; ++t)
            if (nsdf[(size_t) t] > 0.45f && nsdf[(size_t) t] >= nsdf[(size_t) t - 1] && nsdf[(size_t) t] > nsdf[(size_t) t + 1] && t >= minLag)
            {
                float v; double T = peak (t, v);
                // un multiple de la période, plus loin, donne la hauteur bien plus finement
                for (int k = 2; k <= 8 && T * k < maxLag - 2 && T < 120; ++k)
                {
                    int u = (int) std::lround (T * k), best = u; for (int d = -2; d <= 2; ++d) if (u + d < maxLag && nsdf[(size_t) (u + d)] > nsdf[(size_t) best]) best = u + d;
                    if (std::abs (best - T * k) > 1.6) break;
                    float w; const double U = peak (best, w); if (w < 0.82f * v) break; T = U / k;
                }
                auto& c = found[count++]; c.hz = (float) (rate / T); c.strength = juce::jmin (1.0f, v) - 0.025f * (float) std::log2 (1500.0 / c.hz);
            }
        for (int take = 0; take < 5 && f.n < kCand; ++take)
        {
            int best = -1; for (int i = 0; i < count; ++i) if (found[i].hz >= lo && found[i].hz <= hi && (best < 0 || found[i].strength > found[best].strength)) best = i;
            if (best < 0 || found[best].strength < -1) break;
            bool twin = false; for (int i = 0; i < f.n; ++i) if (std::abs (f.c[(size_t) i].hz / found[best].hz - 1) < 0.01f) { twin = true; f.c[(size_t) i].strength = juce::jmax (f.c[(size_t) i].strength, found[best].strength); }
            if (! twin) f.c[(size_t) f.n++] = found[best];
            found[best].strength = -10;
        }
    }

    double fs = 48000, base = 48000; int full = 1, quarter = 4, hop = 256, latency = 2048;
    Biquad aaFull[1], aaLow[2]; std::vector<float> high, low, work, nsdf; std::array<float, 2048> sums {};
    int wHigh = 0, wLow = 0, pHigh = 0, pLow = 0, toHop = 256, at = 0, frames = 0, pendingCount = 0; std::array<Frame, kFrames> path {};
    float note = 0, pending = 0, dc = 0; bool on = false, quiet = true;
    Fft fft10 { 10 }, fft11 { 11 };
};

/** Les gammes de SNAP, en masques de douze notes (bit 0 : la fondamentale). */
namespace scales
{
constexpr int count = 13;
inline const char* name (int i) noexcept { static const char* n[count] { "Major", "Natural Minor", "Harmonic Minor", "Melodic Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian", "Major Pentatonic", "Minor Pentatonic", "Minor Blues", "Chromatic" }; return n[juce::jlimit (0, count - 1, i)]; }
inline int mask (int i) noexcept
{
    auto m = [] (std::initializer_list<int> l) { int v = 0; for (int x : l) v |= 1 << x; return v; };
    switch (i)
    {
        case 0: return m ({ 0, 2, 4, 5, 7, 9, 11 }); case 1: return m ({ 0, 2, 3, 5, 7, 8, 10 }); case 2: return m ({ 0, 2, 3, 5, 7, 8, 11 }); case 3: return m ({ 0, 2, 3, 5, 7, 9, 11 });
        case 4: return m ({ 0, 2, 3, 5, 7, 9, 10 }); case 5: return m ({ 0, 1, 3, 5, 7, 8, 10 }); case 6: return m ({ 0, 2, 4, 6, 7, 9, 11 }); case 7: return m ({ 0, 2, 4, 5, 7, 9, 10 });
        case 8: return m ({ 0, 1, 3, 5, 6, 8, 10 }); case 9: return m ({ 0, 2, 4, 7, 9 }); case 10: return m ({ 0, 3, 5, 7, 10 }); case 11: return m ({ 0, 3, 5, 6, 7, 10 }); default: return 4095;
    }
}
/** root 0..11 : C..B ; 12 : `custom` (les notes choisies, bit 0 = do). */
inline int notes (int root, int scale, int custom) noexcept { if (root >= 12) return custom & 4095; const int m = mask (scale); return ((m << root) | (m >> (12 - root))) & 4095; }
/** La note permise la plus proche (numéro MIDI), avec un peu d'attache à celle d'avant ; -1 : aucune dans les limites. */
inline int nearest (double midi, int notes, int previous, double lo = 0, double hi = 160) noexcept
{
    int best = -1; double d = 1e9; for (int n = juce::jmax (0, (int) midi - 13); n <= (int) midi + 14; ++n) { if (! ((notes >> (n % 12)) & 1) || n < lo - 0.01 || n > hi + 0.01) continue; const double e = std::abs (n - midi) - (n == previous ? 0.15 : 0.0); if (e < d) { d = e; best = n; } } return best;
}
}
} // namespace onirique
