#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>
#include <vector>
#include "Fft.h"

namespace onirique
{
/*  LA SATURATION D'UNE BANDE.

    Seule la région de la bande est poussée ; le reste du son ne passe pas dans le saturateur. La sortie s'écrit
        x + (niveau - 1) · région + niveau · harmoniques
    où « harmoniques » est ce que la courbe ajoute une fois retirée sa part linéaire (suivie en continu). Un signal qui
    ne sature pas ressort donc intact, sans filtre en peigne, et les harmoniques sont les seules à passer par
    l'antialiasing (primitive de la courbe, « ADAA »).
    Sans latence : 4 fois la cadence (2 fois à 88 / 96 kHz) par des filtres à phase minimale ; seules les harmoniques y passent.
    HQ : 8 fois la cadence jusqu'à 48 kHz, 4 fois jusqu'à 96, 2 fois au-dessus, filtres à phase linéaire de 64 échantillons
    de retard en tout ; le signal direct est retardé d'autant. */
/** Doubleur / demi-cadence en passe-tout (polyphase elliptique) : très raide, presque sans retard. */
struct HalfBand
{
    int n = 0; double c[12] {}, x[12] {}, y[12] {};
    void design (int coefs, double transition) noexcept
    {
        constexpr double pi = 3.14159265358979323846; n = coefs; const int order = n * 2 + 1; double k = std::tan ((1 - 2 * transition) * pi / 4); k *= k; const double kk = std::pow (1 - k * k, 0.25), e = 0.5 * (1 - kk) / (1 + kk), e4 = e * e * e * e, q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
        for (int i = 0; i < n; ++i)
        {
            double num = 0, den = 0.5; const double w = (i + 1) * pi / order;
            for (int m = 0, j = 1; m < 12; ++m, j = -j) num += std::pow (q, m * (m + 1)) * std::sin ((2 * m + 1) * w) * j;
            for (int m = 1, j = -1; m < 12; ++m, j = -j) den += std::pow (q, m * m) * std::cos (2 * m * w) * j;
            const double ww = num * std::pow (q, 0.25) / den, sq = ww * ww, v = std::sqrt ((1 - sq * k) * (1 - sq / k)) / (1 + sq); c[i] = (1 - v) / (1 + v);
        }
        reset();
    }
    void reset() noexcept { for (int i = 0; i < 12; ++i) x[i] = y[i] = 0; }
    void paths (double& a, double& b) noexcept { for (int i = 0; i < n; ++i) { double& v = (i & 1) ? b : a; const double o = c[i] * (v - y[i]) + x[i]; x[i] = v; y[i] = o; v = o; } }
    void up (double in, double& first, double& second) noexcept { first = second = in; paths (first, second); }
    double down (double first, double second) noexcept { double a = second, b = first; paths (a, b); return 0.5 * (a + b); }
};

class Saturator
{
public:
    enum Style { warm, tape, soft, crush };
    static constexpr int kDelay = 64, kTaps = 64;

    void prepare (double rate)
    {
        fs = rate; L = fs <= 50000 ? 8 : fs <= 100000 ? 4 : 2;
        const int N = kTaps * L;
        proto.assign ((size_t) N + 1, 0.0f);
        double sum = 0;
        auto bessel = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= x * x / (4.0 * k * k); s += t; } return s; };
        for (int i = 0; i <= N; ++i)
        {
            const double u = i - N / 2.0, a = kPi * u / L, w = bessel (9.6 * std::sqrt (juce::jmax (0.0, 1.0 - 4.0 * u * u / ((double) N * N)))) / bessel (9.6),
                         h = (u == 0 ? 1.0 : std::sin (a) / a) * w;
            proto[(size_t) i] = (float) h; sum += h;
        }
        for (auto& h : proto) h = (float) (h * L / sum);
        phases.assign ((size_t) (L * kTaps), 0.0f);
        for (int p = 0; p < L; ++p) for (int k = 0; k < kTaps; ++k) phases[(size_t) (p * kTaps + kTaps - 1 - k)] = proto[(size_t) (p + k * L)];      // rangés dans l'ordre du passé
        fast4 = fs <= 50000 ? 2 : fs <= 100000 ? 1 : 0;
        for (auto& c : ch) { c.u1.design (9, 0.03); c.d1.design (9, 0.03); c.u2.design (5, 0.2); c.d2.design (5, 0.2); }
        for (auto& c : ch) { c.up.assign ((size_t) kTaps * 2, 0.0f); c.down.assign ((size_t) (N * 2), 0.0f); }
        reset();
    }
    void reset() noexcept
    {
        for (auto& c : ch)
        {
            std::fill (c.up.begin(), c.up.end(), 0.0f); std::fill (c.down.begin(), c.down.end(), 0.0f);
            c.wait = c.waitDry = c.waitRegion = {}; c.u1.reset(); c.d1.reset(); c.u2.reset(); c.d2.reset(); c.u0 = c.dc = c.dcIn = c.sh = 0; c.known = -1; c.upAt = c.downAt = 0;
        }
        waitOther = {}; slow = steady = fast = 1e-3; uu = fu = in2 = out2 = 1e-6; slopeNow = 1; makeupNow = 1; for (auto& v : slopes) v = 1; slopeAt = 0; gain = 1; seen = 0; harm = 0;
        heat.store (0.0f);
    }

    /** x : le signal (modifié sur place). z : sa région. */
    void process (double* const* x, double* const* z, int channels, int n, Style style, float driveDb, float compansion, bool hq, juce::SmoothedValue<float>& mix) noexcept
    {
        // le niveau de la région : lent (le saturateur est réglé pour la piste) et rapide (COMPANSION : les passages
        // forts ne saturent pas plus que les doux)
        double e = 0;
        for (int c = 0; c < channels; ++c) for (int i = 0; i < n; ++i) e += z[c][i] * z[c][i];
        e /= channels * n;
        const double dt = n / fs;
        if (e > 1e-9) { seen += dt; const double ts = juce::jmin (1.2, 0.02 + seen); slow += (e - slow) * (1 - std::exp (-dt / ts)); }
        steady += (slow - steady) * (1 - std::exp (-dt / juce::jmin (0.06, 0.004 + seen * 0.1)));
        fast += (e - fast) * (1 - std::exp (-dt / (e > fast ? 0.008 : 0.09)));
        const double lv = juce::jlimit (-60.0, 0.0, 10 * std::log10 (steady + 1e-9)), fv = juce::jlimit (-60.0, 6.0, 10 * std::log10 (fast + 1e-9)),
                     pre = std::pow (10.0, (kRef - lv - compansion * juce::jlimit (-24.0, 24.0, fv - lv) + driveDb) / 20.0), step = (pre - gain) / n,
                     track = 1 - std::exp (-dt / 0.03), trackLevel = 1 - std::exp (-dt / 0.25),
                     lift = style == tape ? juce::jmin (1.0, driveDb / 15.0) * 0.30 : 0.0, pole = 1 - std::exp (-2 * kPi * 6000.0 / fs), dcPole = std::exp (-2 * kPi * 6.0 / fs);
        // la part linéaire et le niveau, lissés deux fois : sur un son tenu ils ne bougent plus du tout
        const double slope0 = slopeNow, makeup0 = makeupNow; slopeNow += (1 - std::exp (-dt / 0.03)) * (juce::jlimit (0.02, 1.2, fu / (uu + 1e-12)) - slopeNow); makeupNow += (1 - std::exp (-dt / 0.06)) * (juce::jlimit (0.7, 5.0, std::sqrt ((in2 + 1e-12) / (out2 + 1e-12))) - makeupNow);
        double sUU = 0, sFU = 0, sIn = 0, sOut = 0, sH = 0;
        for (int i = 0; i < n; ++i)
        {
            const double g = gain + step * (i + 1), inv = 1.0 / g, m = mix.getNextValue(), at = (i + 1.0) / n, slope = slope0 + at * (slopeNow - slope0), makeup = makeup0 + at * (makeupNow - makeup0);
            const double late = slopes[slopeAt]; slopes[slopeAt] = slope; if (++slopeAt >= kDelay) slopeAt = 0;
            for (int c = 0; c < channels; ++c)
            {
                auto& k = ch[c];
                const double r = z[c][i], u = r * g;
                double h, dry = x[c][i], reg = r;
                if (hq) { h = oversampled (k, (float) u, style, slope, sUU, sFU); dry = k.wait.swap (dry); reg = k.waitRegion.swap (r); }
                else h = quick (k, u, style, slope, sUU, sFU);
                k.dc = h - k.dcIn + dcPole * k.dc; k.dcIn = h;                     // les harmoniques, sans composante continue
                const double hh = k.dc * inv;
                double region = (hq ? late : slope) * reg + hh;
                sIn += reg * reg; sOut += region * region; sH += hh * hh;
                if (lift > 0) { k.sh += pole * (region - k.sh); region += lift * (region - k.sh); }
                x[c][i] = dry + m * (makeup * region - reg);
            }
        }
        gain = pre;
        const double w = 1.0 / (channels * n), os = 1.0 / (hq ? L : 1 << fast4);
        uu += track * (sUU * w * os - uu); fu += track * (sFU * w * os - fu);
        in2 += trackLevel * (sIn * w - in2); out2 += trackLevel * (sOut * w - out2);
        harm += (sH * w - harm) * track;
        heat.store ((float) std::sqrt (harm), std::memory_order_relaxed);
    }
    /** Le signal d'avant la bande, et l'autre canal (M/S, L/R), retardés comme elle en HQ. */
    void align (double* dry, int n, int c) noexcept { for (int i = 0; i < n; ++i) dry[i] = ch[c].waitDry.swap (dry[i]); }
    double other (double v) noexcept { return waitOther.swap (v); }

    /** Les quatre courbes (gain 1 pour un petit signal) et leur primitive. */
    static double shape (Style s, double u) noexcept
    {
        switch (s)
        {
            case warm: return (std::tanh (u + kBias) - kTanh) * kWarm;
            case tape: { const double a = 3 * u; return std::abs (a) < 1e-3 ? u - 0.6 * u * u * u : 1.0 / std::tanh (a) - 1.0 / a; }
            case soft: return u / (1 + std::abs (u));
            case crush: default: return juce::jlimit (-1.0, 1.0, u);
        }
    }
    static double primitive (Style s, double u) noexcept
    {
        auto lncosh = [] (double v) { v = std::abs (v); return v + std::log1p (std::exp (-2 * v)) - kLn2; };
        const double a = std::abs (u);
        switch (s)
        {
            case warm: return (lncosh (u + kBias) - kTanh * u) * kWarm;
            case tape: { const double b = 3 * a; return b < 1e-2 ? 0.5 * u * u : (b + std::log1p (-std::exp (-2 * b)) - kLn2 - std::log (b)) / 3.0; }
            case soft: return a - std::log1p (a);
            case crush: default: return a <= 1 ? 0.5 * u * u : a - 0.5;
        }
    }
    static double adaa (Style s, double a, double b) noexcept { const double d = b - a; return std::abs (d) < 1e-3 ? shape (s, 0.5 * (a + b)) : (primitive (s, b) - primitive (s, a)) / d; }

    std::atomic<float> heat { 0.0f };       // le niveau des harmoniques, pour la lueur à l'écran

private:
    static constexpr double kPi = 3.14159265358979323846, kLn2 = 0.69314718055994531, kRef = -12.0, kBias = 0.42, kTanh = 0.39693043200507755, kWarm = 1.0 / (1.0 - kTanh * kTanh);
    struct Wait { double b[kDelay] {}; int at = 0; double swap (double v) noexcept { const double o = b[at]; b[at] = v; if (++at >= kDelay) at = 0; return o; } };
    struct Chan { std::vector<float> up, down; Wait wait, waitDry, waitRegion; int upAt = 0, downAt = 0; double u0 = 0, area0 = 0, dc = 0, dcIn = 0, sh = 0; HalfBand u1, d1, u2, d2; int known = -1; };
    /** La courbe entre le point d'avant et celui-ci. La primitive du point d'avant est déjà connue : on ne la recalcule pas. */
    static double adaa (Chan& k, Style s, double v) noexcept
    {
        const double d = v - k.u0; if (std::abs (d) < 1e-3) { k.known = -1; return shape (s, 0.5 * (k.u0 + v)); }
        const double before = k.known == (int) s ? k.area0 : primitive (s, k.u0), now = primitive (s, v); k.area0 = now; k.known = (int) s; return (now - before) / d;
    }
    double one (Chan& k, double v, Style style, double slope, double& sUU, double& sFU) noexcept { const double f = adaa (k, style, v); sUU += v * v; sFU += v * f; const double o = f - slope * 0.5 * (v + k.u0); k.u0 = v; return o; }
    double quick (Chan& k, double u, Style style, double slope, double& sUU, double& sFU) noexcept
    {
        if (fast4 == 0) return one (k, u, style, slope, sUU, sFU);
        double a, b; k.u1.up (u, a, b);
        auto twice = [&] (double v) { if (fast4 == 1) return one (k, v, style, slope, sUU, sFU); double p, q; k.u2.up (v, p, q); p = one (k, p, style, slope, sUU, sFU); q = one (k, q, style, slope, sUU, sFU); return k.d2.down (p, q); };
        a = twice (a); b = twice (b); return k.d1.down (a, b);
    }

    double oversampled (Chan& k, float u, Style style, double slope, double& sUU, double& sFU) noexcept
    {
        // chaque échantillon est écrit deux fois : le passé est toujours d'un seul tenant
        k.up[(size_t) k.upAt] = k.up[(size_t) (k.upAt + kTaps)] = u; if (++k.upAt >= kTaps) k.upAt = 0;
        const float* past = k.up.data() + k.upAt; const int N = kTaps * L; float out = 0;
        for (int p = 0; p < L; ++p)
        {
            const float* h = phases.data() + p * kTaps; const double v = dot (h, past, kTaps), f = adaa (k, style, v);
            sUU += v * v; sFU += v * f;
            const float o = (float) (f - slope * 0.5 * (v + k.u0)); k.u0 = v;
            k.down[(size_t) k.downAt] = k.down[(size_t) (k.downAt + N)] = o; if (++k.downAt >= N) k.downAt = 0;
            if (p == 0)      // la sortie tombe pile sur un échantillon : 64 de retard, ni plus ni moins
            {
                const float *q = k.down.data() + k.downAt, *c = proto.data() + 1; out = dot (c, q, N) / (float) L;
            }
        }
        return out;
    }

    double fs = 48000; int L = 8; std::vector<float> proto, phases; Chan ch[2]; Wait waitOther;
    int fast4 = 2, slopeAt = 0; double slopes[kDelay], slopeNow = 1, makeupNow = 1, steady = 1e-3, slow = 1e-3, fast = 1e-3, uu = 1e-6, fu = 1e-6, in2 = 1e-6, out2 = 1e-6, gain = 1, seen = 0, harm = 0;
};
} // namespace onirique
