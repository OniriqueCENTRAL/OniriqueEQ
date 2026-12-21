#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <vector>
#include "../DSP/ParametricEQ.h"

namespace onirique
{
/*  LES DIX FORMES DE FILTRE, à pente continue.

    Chaque forme est d'abord décrite en analogique, comme une suite de sections du second ordre (ASection) : la même
    description sert au son sans latence (chaque section est appariée à l'analogique, méthode de Vicanek, celle de l'EQ
    d'origine), aux filtres à phase linéaire (son amplitude exacte) et à la courbe dessinée.

    BELL           12 dB/oct : la cloche d'origine. Plus raide : cloche de Butterworth d'ordre N (N = pente / 12), sommet plat.
    SHELF, TILT    ordre n = pente / 6, Butterworth ; à 12 dB/oct, exactement le shelf d'origine.
    Entre deux ordres, le gain est partagé entre l'ordre du dessous et celui du dessus : la courbe passe de l'un à l'autre
    sans saut, et vaut exactement GAIN au sommet.
    COUPES, BAND PASS   Butterworth d'ordre n + t : les résonances glissent d'un ordre à l'autre et la part fractionnaire de
    la pente est une échelle de pôles et de zéros (une vraie pente de 30, 31, 32 dB/oct sur toute la bande coupée).
    BRICKWALL      elliptique d'ordre 12 (0,1 dB d'ondulation, -90 dB).
    FLAT TILT      une droite en dB par octave, pivot sur FREQ.
    ALL PASS       la phase seule. */
enum class Shape { bell, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tiltShelf, flatTilt, allPass };
constexpr int kNumShapes = 10;
constexpr float kBrickwall = 102.0f;      // la valeur de SLOPE qui veut dire « brickwall » (juste après 96)

namespace shapes
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kButter = 0.70710678118;             // Q = 1.00 à l'écran : une coupe ou un shelf parfaitement plats

inline bool hasGain (int s) noexcept      { const auto t = (Shape) s; return t == Shape::bell || t == Shape::lowShelf || t == Shape::highShelf || t == Shape::tiltShelf || t == Shape::flatTilt; }
inline bool isCut (int s) noexcept        { return (Shape) s == Shape::lowCut || (Shape) s == Shape::highCut; }
inline bool isShelf (int s) noexcept      { return (Shape) s == Shape::lowShelf || (Shape) s == Shape::highShelf || (Shape) s == Shape::tiltShelf; }
inline bool canSaturate (int s) noexcept  { return (Shape) s == Shape::bell || (Shape) s == Shape::lowShelf || (Shape) s == Shape::highShelf; }
inline bool canSolo (int s) noexcept      { const auto t = (Shape) s; return t != Shape::tiltShelf && t != Shape::flatTilt && t != Shape::allPass; }
inline bool hasSlope (int s) noexcept     { return (Shape) s != Shape::notch && (Shape) s != Shape::flatTilt; }
inline float minSlope (int s) noexcept    { return (Shape) s == Shape::bell || (Shape) s == Shape::bandPass ? 12.0f : 6.0f; }
inline float maxSlope (int s) noexcept    { return isCut (s) ? kBrickwall : 96.0f; }
/** La pente que cette forme joue vraiment : dans sa plage, par pas de 6 pour ALL PASS, brickwall pour les coupes. */
inline float slopeFor (int s, float v) noexcept
{
    v = juce::jlimit (minSlope (s), maxSlope (s), v);
    if ((Shape) s == Shape::allPass) return 6.0f * std::round (v / 6.0f);
    return isCut (s) && v > 96.0f ? (v > 97.0f ? kBrickwall : 96.0f) : v;
}
/** Q agit-il ? (pas à 6 dB/oct, ni en brickwall, ni sur FLAT TILT) */
inline bool hasQ (int s, float slope) noexcept
{
    if ((Shape) s == Shape::flatTilt) return false;
    if ((Shape) s == Shape::bell || (Shape) s == Shape::notch || (Shape) s == Shape::bandPass) return true;
    const float v = slopeFor (s, slope); return v > 6.001f && v <= 96.0f;
}
}

/** Une section analogique : N(s) / D(s), coefficients [s^0, s^1, s^2], s en unités de 2 pi f0. fm : où l'apparier (Hz). */
struct ASection
{
    double n[3] { 1, 0, 0 }, d[3] { 1, 0, 0 }, fm = 1000.0;
    enum Kind : char { matched, notchPair, bilinear, allpass2, allpass1 } kind = matched;
    double q = 1.0;                        // passe-tout
    int slot = 0;                          // sa place dans la chaîne : une section garde ses mémoires quand la pente glisse
};

struct Curve                               // une bande, prête à être mise en numérique
{
    static constexpr int kMax = 32;
    std::array<ASection, kMax> s; int n = 0; double f0 = 1000.0, gain = 1.0; bool normalise = false; int structure = 0;
    void add (const ASection& a) noexcept { if (n < kMax) s[(size_t) n++] = a; }

    /** Réponse analogique exacte (l'amplitude pour la phase linéaire). */
    std::complex<double> analog (double hz) const noexcept
    {
        const std::complex<double> x (0.0, hz / f0); std::complex<double> h (gain, 0.0);
        for (int i = 0; i < n; ++i)
        {
            const auto& a = s[(size_t) i];
            if (a.kind == ASection::allpass2) h *= (x * x - x / a.q + 1.0) / (x * x + x / a.q + 1.0);
            else if (a.kind == ASection::allpass1) h *= (1.0 - x) / (1.0 + x);
            else h *= (a.n[0] + a.n[1] * x + a.n[2] * x * x) / (a.d[0] + a.d[1] * x + a.d[2] * x * x);
        }
        return h;
    }
};

struct Digital                             // les mêmes sections, en numérique
{
    std::array<BiquadCoeffs, Curve::kMax + 1> c; std::array<signed char, Curve::kMax + 1> slot {};      // + la section de correction
    int n = 0, structure = 0;
    std::complex<double> response (double fs, double hz) const noexcept
    {
        const std::complex<double> z1 = std::polar (1.0, -2.0 * shapes::kPi * hz / fs), z2 = z1 * z1; std::complex<double> h (1.0, 0.0);
        for (int i = 0; i < n; ++i) { const auto& k = c[(size_t) i]; h *= (k.b0 + k.b1 * z1 + k.b2 * z2) / (1.0 + k.a1 * z1 + k.a2 * z2); }
        return h;
    }
};

namespace shapes
{
using C = std::complex<double>;

inline void quad (double (&o)[3], C root) noexcept { o[0] = std::norm (root); o[1] = -2.0 * root.real(); o[2] = 1.0; }
/** Q de la paire k (k = 0 : la plus pointue) d'un Butterworth d'ordre n. */
inline double butterQ (int n, int k) noexcept { return 1.0 / (2.0 * std::cos ((double) (n - 1 - 2 * k) * kPi / (2.0 * n))); }

// ---- le filtre elliptique du brickwall (fonctions de Jacobi par la transformation de Landen)
struct Elliptic
{
    static constexpr int N = 12; C pole[N / 2], zero[N / 2]; double dc = 1.0;
    static std::vector<double> landen (double k) { std::vector<double> v; for (int i = 0; i < 12 && k > 1e-15; ++i) { k = k / (1.0 + std::sqrt (1.0 - k * k)); k *= k; v.push_back (k); } return v; }
    static C cde (C u, double k) { const auto v = landen (k); C w = std::cos (u * (kPi / 2)); for (int i = (int) v.size(); --i >= 0;) w = (1.0 + v[(size_t) i]) * w / (1.0 + v[(size_t) i] * w * w); return w; }
    static C sne (C u, double k) { const auto v = landen (k); C w = std::sin (u * (kPi / 2)); for (int i = (int) v.size(); --i >= 0;) w = (1.0 + v[(size_t) i]) * w / (1.0 + v[(size_t) i] * w * w); return w; }
    static C asne (C w, double k)
    {
        const auto v = landen (k); double before = k;
        for (double x : v) { w = 2.0 * w / ((1.0 + x) * (1.0 + std::sqrt (1.0 - w * w * before * before))); before = x; }
        return 1.0 - 2.0 / kPi * std::acos (w);
    }
    Elliptic()
    {
        const double ep = std::sqrt (std::pow (10.0, 0.01) - 1.0), es = std::sqrt (std::pow (10.0, 9.0) - 1.0), k1 = ep / es, k1p = std::sqrt (1.0 - k1 * k1);
        double kp = std::pow (k1p, N); for (int i = 1; i <= N / 2; ++i) kp *= std::pow (sne ((2.0 * i - 1.0) / N, k1p).real(), 4.0);
        const double k = std::sqrt (1.0 - kp * kp); const C j (0, 1), v0 = -j * asne (j / ep, k1) / (double) N;
        for (int i = 1; i <= N / 2; ++i) { const double u = (2.0 * i - 1.0) / N; zero[i - 1] = j / (k * cde (u, k)); pole[i - 1] = j * cde (u - j * v0, k); if (pole[i - 1].real() > 0) pole[i - 1] = -std::conj (pole[i - 1]); }
        dc = 1.0 / std::sqrt (1.0 + ep * ep);      // ordre pair : l'ondulation touche le bas de la bande à 0 Hz
    }
    static const Elliptic& get() { static const Elliptic e; return e; }
};

/** Prototype passe-bas d'ordre réel : des paires (q), des pôles simples, une échelle (la part fractionnaire). */
struct LowPass
{
    double q[10]; int pairs = 0; bool single = false; double pole[14], zero[14]; int rungs = 0; int structure = 0;
    LowPass (double order, double Q, double reach) noexcept
    {
        int n = juce::jmax (1, (int) std::floor (order + 1e-6)); double t = order - n; if (t < 1e-4) t = 0;
        structure = 2 * n + (t > 0 ? 1 : 0);
        double e = 0;                       // exposant de l'échelle : + t (pente en plus), ou -(1 - t) (pente en moins)
        if (t == 0) { pairs = n / 2; single = (n & 1) != 0; for (int k = 0; k < pairs; ++k) q[k] = butterQ (n, k); if (pairs > 0) q[0] *= Q; }
        else if ((n & 1) == 0) { pairs = n / 2; for (int k = 0; k < pairs; ++k) q[k] = butterQ (n, k) + t * (butterQ (n + 1, k) - butterQ (n, k)); q[0] *= Q; e = t; }
        else
        {
            pairs = (n + 1) / 2; for (int k = 0; k < pairs; ++k) { const double a = k < pairs - 1 ? butterQ (n, k) : 0.5; q[k] = a + t * (butterQ (n + 1, k) - a); }
            q[0] *= n == 1 ? 1.0 + t * (Q - 1.0) : Q; e = t - 1.0;
        }
        if (e != 0)
        {
            const double a = std::abs (e), r = 2.6, c = std::pow (r, 0.5 * (1.0 - a)); rungs = juce::jlimit (1, 14, (int) std::ceil (std::log (juce::jmax (2.0, reach)) / std::log (r)) + 1);
            for (int i = 0; i < rungs; ++i) { const double p = c * std::pow (r, i), z = p * std::pow (r, a); pole[i] = e > 0 ? p : z; zero[i] = e > 0 ? z : p; }
        }
    }
};

inline void addShelf (Curve& c, bool high, int order, double db, double Q, int slot, double fs) noexcept
{
    juce::ignoreUnused (fs); const double part = db * 2.0 / order;
    for (int k = 0; k < order / 2; ++k)
    {
        const double q = (order == 2 ? kButter : butterQ (order, k)) * (k == 0 ? Q : 1.0), A = std::pow (10.0, part / 40.0), sA = std::sqrt (A); ASection s; s.fm = c.f0; s.slot = slot++;
        if (high) { s.n[0] = A; s.n[1] = A * sA / q; s.n[2] = A * A; s.d[0] = A; s.d[1] = sA / q; s.d[2] = 1; } else { s.n[0] = A * A; s.n[1] = A * sA / q; s.n[2] = A; s.d[0] = 1; s.d[1] = sA / q; s.d[2] = A; }
        c.add (s);
    }
    if (order & 1)
    {
        const double r = std::pow (10.0, db / (40.0 * order)); ASection s; s.fm = c.f0; s.slot = slot; // gain G^(1/n) : zéro et pôle de part et d'autre de f0
        if (high) { s.n[0] = 1; s.n[1] = r; s.d[0] = 1; s.d[1] = 1 / r; } else { s.n[0] = r; s.n[1] = 1; s.d[0] = 1 / r; s.d[1] = 1; }
        c.add (s);
    }
}

inline void addBell (Curve& c, int N, double db, double Q, int slot) noexcept
{
    const double B = 1.0 / Q;
    if (N == 1) { const double A = std::pow (10.0, db / 40.0); ASection s; s.n[1] = A / Q; s.n[2] = 1; s.d[1] = 1.0 / (A * Q); s.d[2] = 1; s.fm = c.f0; s.slot = slot; c.add (s); return; }
    const double r = std::pow (10.0, db / (40.0 * N));
    auto up = [B] (C p) { const C h = 0.5 * B * p, w = std::sqrt (h * h - 1.0); const C a = h + w, b = h - w; return std::abs (a) >= std::abs (b) ? a : b; };    // la racine du dessus ; celle du dessous est son inverse
    for (int k = 0; k < N / 2; ++k)
    {
        const double th = (double) (N - 1 - 2 * k) * kPi / (2.0 * N); const C e = -std::polar (1.0, th), z = up (e * r), p = up (e / r);
        for (int side = 0; side < 2; ++side) { ASection s; quad (s.n, side ? 1.0 / z : z); quad (s.d, side ? 1.0 / p : p); s.fm = c.f0 * std::abs (side ? 1.0 / p : p); s.slot = slot++; c.add (s); }
    }
    if (N & 1) { ASection s; s.n[1] = r * B; s.n[2] = 1; s.d[1] = B / r; s.d[2] = 1; s.fm = c.f0; s.slot = slot; c.add (s); }
}

/** La bande, en sections analogiques. Q : 1.00 = plat pour les coupes et les shelfs, comme à l'écran. */
inline Curve build (int shape, double f0, double db, double Q, double slope, double fs)
{
    Curve c; c.f0 = juce::jlimit (5.0, 40000.0, f0); Q = juce::jlimit (0.02, 60.0, Q); slope = slopeFor (shape, (float) slope); const auto t = (Shape) shape; const double nyq = 0.5 * fs;
    if (t == Shape::bell)
    {
        const double N = slope / 12.0; const int n = (int) std::floor (N + 1e-6); const double x = N - n;
        if (x < 1e-4) addBell (c, n, db, Q, (n & 1) ? 0 : 8);
        else { addBell (c, n, (1 - x) * db, Q, (n & 1) ? 0 : 8); addBell (c, n + 1, x * db, Q, (n & 1) ? 8 : 0); }
    }
    else if (isShelf (shape))
    {
        const double N = slope / 6.0; const int n = (int) std::floor (N + 1e-6); const double x = N - n, g = t == Shape::tiltShelf ? 2 * db : db; const bool high = t != Shape::lowShelf;
        if (x < 1e-4) addShelf (c, high, n, g, Q, (n & 1) ? 0 : 8, fs);
        else { addShelf (c, high, n, (1 - x) * g, Q, (n & 1) ? 0 : 8, fs); addShelf (c, high, n + 1, x * g, Q, (n & 1) ? 8 : 0, fs); }
        if (t == Shape::tiltShelf) c.gain = std::pow (10.0, -db / 20.0);
    }
    else if (isCut (shape) && slope > 97.0)
    {
        const auto& e = Elliptic::get(); c.gain = e.dc; c.structure = 1000;
        for (int k = 0; k < Elliptic::N / 2; ++k)
        {
            ASection s; s.kind = ASection::bilinear; s.fm = c.f0; s.slot = k; const double z2 = std::norm (e.zero[k]), p2 = std::norm (e.pole[k]);
            s.n[0] = p2 / z2 * z2; s.n[2] = p2 / z2; s.d[0] = p2; s.d[1] = -2 * e.pole[k].real(); s.d[2] = 1;
            if (t == Shape::lowCut) { std::swap (s.n[0], s.n[2]); std::swap (s.d[0], s.d[2]); }
            c.add (s);
        }
    }
    else if (isCut (shape))
    {
        const bool low = t == Shape::lowCut; const LowPass p (slope / 6.0, Q, low ? c.f0 / 4.0 : 2.0 * nyq / c.f0); c.structure = p.structure; int slot = 0;
        auto put = [&] (ASection s) { if (low) { std::swap (s.n[0], s.n[2]); std::swap (s.d[0], s.d[2]); } s.slot = slot++; c.add (s); };
        for (int k = 0; k < p.pairs; ++k) { ASection s; s.d[1] = 1.0 / p.q[k]; s.d[2] = 1; s.fm = c.f0; put (s); }
        slot = 10;
        if (p.single) { ASection s; s.d[1] = 1; s.fm = c.f0; if (low) { s.n[0] = 0; s.n[1] = 1; s.slot = slot++; c.add (s); } else put (s); }
        for (int i = 0; i < p.rungs; i += 2)
        {
            ASection s; const bool two = i + 1 < p.rungs; const double z0 = 1 / p.zero[i], p0 = 1 / p.pole[i], z1 = two ? 1 / p.zero[i + 1] : 0, p1 = two ? 1 / p.pole[i + 1] : 0;
            s.n[1] = z0 + z1; s.n[2] = z0 * z1; s.d[1] = p0 + p1; s.d[2] = p0 * p1; const double at = two ? std::sqrt (p.pole[i] * p.pole[i + 1]) : p.pole[i];
            if (low && ! two) { ASection h; h.n[0] = z0; h.n[1] = 1; h.d[0] = p0; h.d[1] = 1; h.fm = c.f0 / at; h.slot = slot++; c.add (h); continue; }
            s.fm = low ? c.f0 / at : c.f0 * at; put (s);
        }
    }
    else if (t == Shape::notch) { ASection s; s.kind = ASection::notchPair; s.n[2] = 1; s.d[1] = 1.0 / Q; s.d[2] = 1; s.fm = c.f0; c.add (s); }
    else if (t == Shape::bandPass)
    {
        const double B = 1.0 / Q; const LowPass p (slope / 6.0, 1.0, juce::jmax (4.0, 60.0 / B)); c.structure = p.structure; int slot = 0;
        for (int k = 0; k < p.pairs; ++k)
        {
            const double re = -0.5 / p.q[k]; const C e (re, std::sqrt (juce::jmax (0.0, 1.0 - re * re))), h = 0.5 * B * e, w = std::sqrt (h * h - 1.0); C a = h + w; if (std::abs (a) < 1) a = h - w;
            for (int side = 0; side < 2; ++side) { ASection s; s.n[0] = 0; s.n[1] = B; quad (s.d, side ? 1.0 / a : a); s.fm = c.f0 * std::abs (side ? 1.0 / a : a); s.slot = slot++; c.add (s); }
        }
        slot = 20;
        if (p.single) { ASection s; s.n[0] = 0; s.n[1] = B; s.d[1] = B; s.d[2] = 1; s.fm = c.f0; s.slot = slot++; c.add (s); }
        for (int i = 0; i < p.rungs; ++i) { ASection s; const double g = p.pole[i] / p.zero[i]; s.n[0] = g; s.n[1] = g * p.zero[i] * B; s.n[2] = g; s.d[1] = p.pole[i] * B; s.d[2] = 1; s.fm = c.f0; s.slot = juce::jmin (31, slot++); c.add (s); }
    }
    else if (t == Shape::flatTilt)
    {
        // la droite : une échelle de 2,5 Hz à six fois Nyquist, puis 0 dB exactement à FREQ
        const double slopeN = db / (5.0 * 6.0206), r = 2.6, lo = 2.5; const int K = juce::jlimit (4, 24, (int) std::ceil (std::log (6.0 * nyq / lo) / std::log (r))); c.normalise = true;
        for (int i = 0; i < K; i += 2)
        {
            ASection s; s.slot = i / 2; const double z0 = c.f0 / (lo * std::pow (r, i)), z1 = z0 / r, k = std::pow (r, -slopeN); const double p0 = z0 * k, p1 = z1 * k;
            s.n[1] = z0 + z1; s.n[2] = z0 * z1; s.d[1] = p0 + p1; s.d[2] = p0 * p1; s.fm = lo * std::pow (r, i + 0.5 + slopeN * 0.5); c.add (s);
        }
        c.gain = 1.0; c.gain = 1.0 / std::abs (c.analog (c.f0));
    }
    else
    {
        const int n = juce::roundToInt (slope / 6.0); c.structure = n; int slot = 0;
        for (int k = 0; k < n / 2; ++k) { ASection s; s.kind = ASection::allpass2; s.q = kButter * Q; s.fm = c.f0; s.slot = slot++; c.add (s); }
        if (n & 1) { ASection s; s.kind = ASection::allpass1; s.fm = c.f0; s.slot = 16; c.add (s); }
    }
    return c;
}

/** Une section en numérique, comme dans l'EQ d'origine : pôles appariés, numérateur calé sur la courbe analogique à 0 Hz, à fm et à Nyquist. */
inline BiquadCoeffs digitise (const ASection& s, double fs, double f0) noexcept
{
    BiquadCoeffs c;
    if (s.kind == ASection::notchPair) return ParametricEQ::designNotch (fs, f0, 1.0 / s.d[1]);
    if (s.kind == ASection::allpass2 || s.kind == ASection::allpass1 || s.kind == ASection::bilinear)
    {
        const double K = 1.0 / std::tan (kPi * juce::jmin (f0, 0.49 * fs) / fs); double n0 = s.n[0], n1 = s.n[1], n2 = s.n[2], d0 = s.d[0], d1 = s.d[1], d2 = s.d[2];
        if (s.kind == ASection::allpass2) { n0 = d0 = 1; d1 = 1 / s.q; n1 = -d1; n2 = d2 = 1; }
        if (s.kind == ASection::allpass1) return BiquadCoeffs::make (1 - K, 1 + K, 0, 1 + K, 1 - K, 0);
        return BiquadCoeffs::make (n0 + n1 * K + n2 * K * K, 2 * (n0 - n2 * K * K), n0 - n1 * K + n2 * K * K, d0 + d1 * K + d2 * K * K, 2 * (d0 - d2 * K * K), d0 - d1 * K + d2 * K * K);
    }
    auto mag2 = [&] (double hz) { const C x (0.0, hz / f0); return std::norm ((s.n[0] + s.n[1] * x + s.n[2] * x * x) / (s.d[0] + s.d[1] * x + s.d[2] * x * x)); };
    if (s.d[2] == 0)      // premier ordre : le pôle apparié, 0 Hz et Nyquist exacts
    {
        const double a = std::exp (-2.0 * kPi * f0 / fs * s.d[0] / s.d[1]), lo = std::sqrt (mag2 (0.0)) * (1 - a), hi = std::sqrt (mag2 (0.5 * fs)) * (1 + a);
        c.b0 = 0.5 * (lo + hi); c.b1 = 0.5 * (lo - hi); c.a1 = -a; return c;
    }
    const double wp = 2.0 * kPi * f0 * std::sqrt (s.d[0] / s.d[2]) / fs, qp = s.d[1] / (2.0 * std::sqrt (s.d[0] * s.d[2])); double a1; const double a2 = std::exp (-2.0 * qp * wp);
    if (qp <= 1.0) a1 = -2.0 * std::exp (-qp * wp) * std::cos (std::sqrt (1.0 - qp * qp) * wp);
    else { const double w = std::sqrt (qp * qp - 1.0) * wp; a1 = -(std::exp (w - qp * wp) + std::exp (-w - qp * wp)); }
    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2), A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2), A2 = -4.0 * a2, fm = std::min (s.fm, 0.45 * fs),
                 p1 = std::pow (std::sin (kPi * fm / fs), 2.0), p0 = 1.0 - p1, p2 = 4.0 * p0 * p1, B0 = A0 * mag2 (0.0), B1 = A1 * mag2 (0.5 * fs), B2 = (mag2 (fm) * (A0 * p0 + A1 * p1 + A2 * p2) - B0 * p0 - B1 * p1) / p2,
                 r0 = std::sqrt (std::max (0.0, B0)), r1 = std::sqrt (std::max (0.0, B1)), W = 0.5 * (r0 + r1);
    c.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2))); c.b1 = 0.5 * (r0 - r1); c.b2 = c.b0 > 1.0e-12 ? -B2 / (4.0 * c.b0) : 0.0; c.a1 = a1; c.a2 = a2;
    return c;
}

/** Un polynôme analogique en numérique : ses racines passent en z par l'exponentielle (elles tombent juste, creux compris).
    Au-delà de Nyquist elles se rangent juste dessous, au lieu de se replier dans le grave. */
inline void matchedRoots (const double c[3], double T, double b[3]) noexcept
{
    b[0] = 1; b[1] = b[2] = 0;
    if (c[2] == 0) { if (c[1] != 0) b[1] = -std::exp (-c[0] / c[1] * T); return; }
    const double h = 0.5 * c[1] / c[2], w2 = c[0] / c[2], q = h * h - w2;
    if (q < 0)
    {
        constexpr double lim = 0.9 * kPi, room = 0.085 * kPi; double im = std::sqrt (-q) * T; if (im > lim) im = lim + room * std::tanh ((im - lim) / room);
        const double r = std::exp (-h * T); b[1] = -2 * r * std::cos (im); b[2] = r * r; return;
    }
    const double e = std::sqrt (q), big = -h - e, a = std::exp (big * T), k = std::exp ((big != 0 ? w2 / big : 0.0) * T); b[1] = -(a + k); b[2] = a * k;
}
inline double power (const double b[3], double c1, double c2) noexcept { return b[0] * b[0] + b[1] * b[1] + b[2] * b[2] + 2 * (b[0] * b[1] + b[1] * b[2]) * c1 + 2 * b[0] * b[2] * c2; }
inline double analogPower (const double c[3], double x) noexcept { const double re = c[0] - c[2] * x * x, im = c[1] * x; return re * re + im * im; }

/** 1 + a x + b x² (x = sin² (w / 2)), positif : le polynôme en z à phase minimale qui a cette puissance, de somme 1. */
inline void factor (double a, double b, double out[3]) noexcept
{
    auto inside = [] (C xi) { const C u = 1.0 - 2.0 * xi, w = std::sqrt (u * u - 1.0), r = u - w; return std::abs (r) <= 1.0 ? r : u + w; };
    C r1 = 0, r2 = 0;
    if (std::abs (b) < 1e-9) { if (std::abs (a) > 1e-12) r1 = inside (-1.0 / a); }
    else { const C d = std::sqrt (C (a * a - 4 * b, 0)), v = -0.5 * (a >= 0 ? a + d : a - d); r1 = inside (v / b); r2 = inside (1.0 / v); }
    const double b1 = -(r1 + r2).real(), b2 = (r1 * r2).real(), g = 1.0 / (1 + b1 + b2); out[0] = g; out[1] = b1 * g; out[2] = b2 * g;
}

/** Le filtre analogique en numérique, sans latence : racines appariées, puis une section de correction calée sur la courbe
    analogique jusqu'à 20 kHz. `classic` : la méthode de l'EQ d'avant le remaster (trois points par section), pour que ses projets sonnent pareil. */
inline Digital digital (int shape, double f0, double db, double Q, double slope, double fs, bool classic = false)
{
    f0 = juce::jlimit (5.0, 0.49 * fs, f0); const auto c = build (shape, f0, db, Q, slope, fs); Digital d; d.n = c.n; d.structure = c.structure + 10000 * shape;
    const auto kind = c.n > 0 ? c.s[0].kind : ASection::matched; const bool fit = ! classic && (kind == ASection::matched || kind == ASection::notchPair);
    for (int i = 0; i < c.n; ++i) { d.slot[(size_t) i] = (signed char) c.s[(size_t) i].slot; if (! fit) d.c[(size_t) i] = digitise (c.s[(size_t) i], fs, c.f0); }
    if (! fit) { if (classic) { d.structure += 200000; std::reverse (d.c.begin(), d.c.begin() + d.n); std::reverse (d.slot.begin(), d.slot.begin() + d.n); }      // la section la plus pointue en dernier, comme avant : pendant un mouvement, l'ordre s'entend
        double g = c.gain; if (c.normalise) g = 1.0 / std::abs (d.response (fs, c.f0)); if (g != 1.0 && d.n > 0) { auto& k = d.c[0]; k.b0 *= g; k.b1 *= g; k.b2 *= g; } return d; }

    constexpr int P = 6; const double top = juce::jmin (20500.0, 0.47 * fs) / fs * 2 * kPi, at[P] { 2e-3, 0.25 * top, 0.5 * top, 0.75 * top, 0.9 * top, top }, T = 2 * kPi * f0 / fs;
    double c1[P], c2[P], x[P], s2[P], R[P]; for (int p = 0; p < P; ++p) { c1[p] = std::cos (at[p]); c2[p] = std::cos (2 * at[p]); x[p] = at[p] / T; const double k = std::sin (0.5 * at[p]); s2[p] = k * k; R[p] = 1; }
    const double mid = 0.6 * top, m1 = std::cos (mid), m2 = std::cos (2 * mid), mx = mid / T;
    for (int i = 0; i < c.n; ++i)
    {
        const auto& s = c.s[(size_t) i]; double n[3], q[3]; matchedRoots (s.n, T, n); matchedRoots (s.d, T, q);
        const int extra = (s.d[2] != 0 ? 2 : 1) - (s.n[2] != 0 ? 2 : s.n[1] != 0 ? 1 : 0);
        if (extra > 0)      // les zéros qui sont à l'infini en analogique : un ou deux zéros doux, calés sur le haut du spectre
        {
            auto want = [&] (double xx, double a, double b) { return analogPower (s.n, xx) / analogPower (s.d, xx) * power (q, a, b) / power (n, a, b); };
            double K = want (x[P - 1], c1[P - 1], c2[P - 1]) / want (mx, m1, m2), z = 0.2222; if (extra == 2) K = std::sqrt (K);
            const double a = 1 - K, b = c1[P - 1] - K * m1, disc = b * b - a * a; if (disc >= 0 && std::abs (a) > 1e-9) z = juce::jlimit (-0.95, 0.95, (-b + (b > 0 ? 1 : -1) * std::sqrt (disc)) / a);
            const double g = 1 / (1 + z); for (int e = 0; e < extra; ++e) { n[2] = (n[2] + z * n[1]) * g; n[1] = (n[1] + z * n[0]) * g; n[0] *= g; }
        }
        auto& k = d.c[(size_t) i]; k.b0 = n[0]; k.b1 = n[1]; k.b2 = n[2]; k.a1 = q[1]; k.a2 = q[2];
        for (int p = 0; p < P; ++p) R[p] *= analogPower (s.n, x[p]) / analogPower (s.d, x[p]) * power (q, c1[p], c2[p]) / power (n, c1[p], c2[p]);
    }
    // la correction : (1 + a x + b x²) / (1 + c x + d x²) sur les cinq points, moindres carrés
    double num[3] { 1, 0, 0 }, den[3] { 1, 0, 0 }; const double g0 = std::sqrt (R[0]);
    auto positive = [] (double a, double b) { double lo = juce::jmin (1.0, 1 + a + b); if (b > 0) { const double v = -a / (2 * b); if (v > 0 && v < 1) lo = juce::jmin (lo, 1 + a * v + b * v * v); } return lo > 1e-3; };
    auto solve = [&] (int half, double* out)
    {
        const int N = 2 * half; double A[4][5] {};
        for (int p = 1; p < P; ++p)
        {
            const double r = R[p] / R[0], w = 1 / juce::jmax (1e-9, r); double row[5]; for (int h = 0; h < half; ++h) { const double v = h ? s2[p] * s2[p] : s2[p]; row[h] = v; row[half + h] = -r * v; } row[N] = r - 1;
            for (int i = 0; i < N; ++i) for (int j = 0; j <= N; ++j) A[i][j] += w * row[i] * row[j];
        }
        for (int i = 0; i < N; ++i) A[i][i] += 1e-12;
        for (int i = 0; i < N; ++i) { int b = i; for (int k = i + 1; k < N; ++k) if (std::abs (A[k][i]) > std::abs (A[b][i])) b = k; if (b != i) std::swap (A[b], A[i]); for (int k = i + 1; k < N; ++k) { const double f = A[k][i] / A[i][i]; for (int j = i; j <= N; ++j) A[k][j] -= f * A[i][j]; } }
        for (int i = N; --i >= 0;) { double v = A[i][N]; for (int j = i + 1; j < N; ++j) v -= A[i][j] * out[j]; out[i] = v / A[i][i]; }
    };
    double v[4]; solve (2, v);
    if (positive (v[0], v[1]) && positive (v[2], v[3])) { factor (v[0], v[1], num); factor (v[2], v[3], den); }
    else { solve (1, v); factor (juce::jmax (-0.999, v[0]), 0, num); factor (juce::jmax (-0.999, v[1]), 0, den); }
    if (d.n < Curve::kMax) { auto& k = d.c[(size_t) d.n]; const double g = g0 * c.gain / den[0]; k.b0 = num[0] * g; k.b1 = num[1] * g; k.b2 = num[2] * g; k.a1 = den[1] / den[0]; k.a2 = den[2] / den[0]; d.slot[(size_t) d.n++] = Curve::kMax; }
    return d;
}
}
} // namespace onirique
