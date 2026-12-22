#pragma once

#include "../Engine/Fft.h"
#include <juce_dsp/juce_dsp.h>
#include "../DSP/SpectrumTap.h"

namespace onirique::view
{
/*  L'ANALYSEUR : gauche et droite passent dans une seule transformée (l'une réelle, l'autre imaginaire) ; on en tire
    stéréo, gauche, droite, milieu et côté. Deux longueurs : une longue pour le grave, une courte pour l'aigu, fondues entre
    400 Hz et 1,6 kHz : le grave est précis, l'aigu est rapide. */
class Analyzer
{
public:
    using C = std::complex<float>;
    static constexpr int kPoints = 420;
    static constexpr float kLow = 10.0f, kHigh = 30000.0f;
    static float hzAt (float x) noexcept { return kLow * std::pow (kHigh / kLow, x); }

    void setRate (double rate)
    {
        if (rate == fs || rate <= 0) return; fs = rate; const int k = rate > 150000 ? 2 : rate > 70000 ? 1 : 0; big = 13 + k; small = 11 + k;
        ffts[0] = std::make_unique<Fft> (big); ffts[1] = std::make_unique<Fft> (small);
        for (int j = 0; j < 2; ++j) { const int n = 1 << (j ? small : big); window[j].resize ((size_t) n); for (int i = 0; i < n; ++i) window[j][(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n); }
        for (auto& r : ring) r.assign ((size_t) 1 << big, 0.0f); in.resize ((size_t) 1 << big); out.resize ((size_t) 1 << big); power.assign (((size_t) 1 << (big - 1)) + 2, 0.0f); reset();
        for (int i = 0; i < kPoints; ++i) { const float hz = hzAt ((float) i / (kPoints - 1)); hertz[(size_t) i] = hz; weight[(size_t) i] = juce::jlimit (0.0f, 1.0f, std::log2 (hz / 400.0f) / 2.0f); octaves[(size_t) i] = std::log2 (hz / 1000.0f); }
    }
    void reset() { smooth.fill (-150.0f); at = 0; }
    /** Prend ce que le moteur a joué. */
    void pull (SpectrumTap& l, SpectrumTap& r)
    {
        const int size = (int) ring[0].size(); if (size == 0) return; float a[1024], b[1024]; int total = 0;
        for (;;) { const int n = l.pull (a, 1024); if (n <= 0) break; const int m = &r == &l ? 0 : r.pull (b, n); for (int i = 0; i < n; ++i) { ring[0][(size_t) at] = a[i]; ring[1][(size_t) at] = i < m ? b[i] : a[i]; at = (at + 1) % size; } total += n; if (n < 1024) break; }
        if (total > 0) fresh = true;
    }
    void drop (SpectrumTap& t) { float a[1024]; while (t.pull (a, 1024) > 0) {} }
    /** channel : 0 stéréo, 1 gauche, 2 droite, 3 milieu, 4 côté. speed 0..1, tilt en dB par octave autour de 1 kHz. */
    void update (int channel, float speed, float tilt, float dt)
    {
        if (ffts[0] == nullptr) return; idle = fresh ? 0.0f : juce::jmin (100.0f, idle + dt); if (fresh) { fresh = false; analyse (0, channel); analyse (1, channel); }
        const float fall = std::exp (-dt / (0.65f * std::pow (0.08f, speed))), rise = std::exp (-dt / (0.035f * std::pow (0.25f, speed)));
        for (int i = 0; i < kPoints; ++i)
        {
            const float w = weight[(size_t) i], v = idle > 0.3f ? -150.0f : raw[0][(size_t) i] + w * (raw[1][(size_t) i] - raw[0][(size_t) i]) + tilt * octaves[(size_t) i];
            float& s = smooth[(size_t) i]; s = v + (s - v) * (v > s ? rise : fall); if (! std::isfinite (s)) s = -150;
        }
    }
    const std::array<float, kPoints>& get() const noexcept { return smooth; }
    bool silent() const noexcept { for (float v : smooth) if (v > -118) return false; return true; }
private:
    void analyse (int j, int channel)
    {
        const int order = j ? small : big, n = 1 << order, size = (int) ring[0].size(); const float k = 4.0f / (float) n;
        for (int i = 0; i < n; ++i) { const auto p = (size_t) ((at + size - n + i) % size); const float w = window[j][(size_t) i] * k * 0.5f; in[(size_t) i] = { ring[0][p] * w, ring[1][p] * w }; }
        ffts[j]->perform (in.data(), out.data(), false); const int half = n / 2;
        for (int i = 1; i < half; ++i)
        {
            const C z = out[(size_t) i], y = std::conj (out[(size_t) (n - i)]), l = 0.5f * (z + y), d = z - y, r (0.5f * d.imag(), -0.5f * d.real()); float e = 0;
            switch (channel) { case 1: e = std::norm (l); break; case 2: e = std::norm (r); break; case 3: e = std::norm (0.5f * (l + r)); break; case 4: e = std::norm (0.5f * (l - r)); break; default: e = 0.5f * (std::norm (l) + std::norm (r)); break; } power[(size_t) i] = e;
        }
        power[0] = power[1]; power[(size_t) half] = power[(size_t) half - 1]; const float hzPerBin = (float) fs / (float) n;
        for (int i = 0; i < kPoints; ++i)
        {
            // un douzième d'octave de large au moins : la courbe reste lisible, sans créneaux dans le grave
            const float hz = hertz[(size_t) i], a = hz * 0.972f / hzPerBin, b = hz * 1.029f / hzPerBin; float e = 0;
            if (hz >= 0.499f * (float) fs) { raw[j][(size_t) i] = -150; continue; }
            if (b - a < 2.0f) { const float c = hz / hzPerBin; const int m = (int) c; const float f = c - (float) m; auto v = [&] (int q) { return std::log (power[(size_t) juce::jlimit (0, half, q)] + 1e-16f); }; const float y0 = v (m - 1), y1 = v (m), y2 = v (m + 1), y3 = v (m + 2); e = std::exp (y1 + 0.5f * f * (y2 - y0 + f * (2 * y0 - 5 * y1 + 4 * y2 - y3 + f * (3 * (y1 - y2) + y3 - y0)))); }
            else { const int lo = juce::jmax (1, (int) a), hi = juce::jmin (half, (int) b + 1); for (int q = lo; q <= hi; ++q) e = juce::jmax (e, power[(size_t) q]); }
            raw[j][(size_t) i] = 10 * std::log10 (e + 1e-15f);
        }
        // arrondi : deux moyennes glissantes d'un sixième d'octave, sans déborder au-delà de la bande utile
        for (int pass = 0; pass < 2; ++pass) { const auto from = raw[j]; for (int i = 0; i < kPoints; ++i) { float sum = 0; int n2 = 0; for (int q = juce::jmax (0, i - 3); q <= juce::jmin (kPoints - 1, i + 3); ++q) if (from[(size_t) q] > -149) { sum += from[(size_t) q]; ++n2; } if (n2 > 0 && from[(size_t) i] > -149) raw[j][(size_t) i] = sum / (float) n2; } }
    }
    double fs = 0; int big = 13, small = 11, at = 0; float idle = 100; bool fresh = false; std::unique_ptr<Fft> ffts[2]; std::vector<float> window[2], ring[2], power; std::vector<C> in, out;
    std::array<float, kPoints> raw[2] {}, smooth {}, hertz {}, weight {}, octaves {};
};
} // namespace onirique::view
