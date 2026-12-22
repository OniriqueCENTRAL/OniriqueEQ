#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <complex>
#include <vector>

#if JUCE_INTEL
 #include <emmintrin.h>
#elif JUCE_ARM
 #include <arm_neon.h>
#endif

namespace onirique
{
/** Quatre nombres à la fois : SSE2 sur PC et Mac Intel, NEON sur Apple Silicon. */
struct Four
{
#if JUCE_INTEL
    __m128 v;
    static Four load (const float* p) noexcept { return { _mm_loadu_ps (p) }; }
    static Four all (float x) noexcept { return { _mm_set1_ps (x) }; }
    void store (float* p) const noexcept { _mm_storeu_ps (p, v); }
    Four operator+ (Four o) const noexcept { return { _mm_add_ps (v, o.v) }; }
    Four operator- (Four o) const noexcept { return { _mm_sub_ps (v, o.v) }; }
    Four operator* (Four o) const noexcept { return { _mm_mul_ps (v, o.v) }; }
    Four operator/ (Four o) const noexcept { return { _mm_div_ps (v, o.v) }; }
    static Four max (Four a, Four b) noexcept { return { _mm_max_ps (a.v, b.v) }; }
    static Four min (Four a, Four b) noexcept { return { _mm_min_ps (a.v, b.v) }; }
    /** x = m · 2^e, m entre 0,707 et 1,414. */
    static void apart (Four x, Four& m, Four& e) noexcept { const __m128i i = _mm_castps_si128 (x.v), k = _mm_srai_epi32 (_mm_sub_epi32 (i, _mm_set1_epi32 (0x3f3504f3)), 23); m.v = _mm_castsi128_ps (_mm_sub_epi32 (i, _mm_slli_epi32 (k, 23))); e.v = _mm_cvtepi32_ps (k); }
    /** L'entier le plus proche, et 2 à cette puissance. */
    static void whole (Four x, Four& n, Four& power) noexcept { const __m128i i = _mm_cvtps_epi32 (x.v); n.v = _mm_cvtepi32_ps (i); power.v = _mm_castsi128_ps (_mm_slli_epi32 (_mm_add_epi32 (i, _mm_set1_epi32 (127)), 23)); }
    Four reversed() const noexcept { return { _mm_shuffle_ps (v, v, _MM_SHUFFLE (0, 1, 2, 3)) }; }
    float sum() const noexcept { const __m128 a = _mm_add_ps (v, _mm_movehl_ps (v, v)); return _mm_cvtss_f32 (_mm_add_ss (a, _mm_shuffle_ps (a, a, 1))); }
    /** r0 i0 r1 i1 | r2 i2 r3 i3 -> r0 r1 r2 r3 | i0 i1 i2 i3 */
    static void split (const float* p, Four& re, Four& im) noexcept { const __m128 a = _mm_loadu_ps (p), b = _mm_loadu_ps (p + 4); re.v = _mm_shuffle_ps (a, b, _MM_SHUFFLE (2, 0, 2, 0)); im.v = _mm_shuffle_ps (a, b, _MM_SHUFFLE (3, 1, 3, 1)); }
    static void join (float* p, Four re, Four im) noexcept { _mm_storeu_ps (p, _mm_unpacklo_ps (re.v, im.v)); _mm_storeu_ps (p + 4, _mm_unpackhi_ps (re.v, im.v)); }
    static void turn (Four& a, Four& b, Four& c, Four& d) noexcept { _MM_TRANSPOSE4_PS (a.v, b.v, c.v, d.v); }
#elif JUCE_ARM
    float32x4_t v;
    static Four load (const float* p) noexcept { return { vld1q_f32 (p) }; }
    static Four all (float x) noexcept { return { vdupq_n_f32 (x) }; }
    void store (float* p) const noexcept { vst1q_f32 (p, v); }
    Four operator+ (Four o) const noexcept { return { vaddq_f32 (v, o.v) }; }
    Four operator- (Four o) const noexcept { return { vsubq_f32 (v, o.v) }; }
    Four operator* (Four o) const noexcept { return { vmulq_f32 (v, o.v) }; }
    Four operator/ (Four o) const noexcept { return { vdivq_f32 (v, o.v) }; }
    static Four max (Four a, Four b) noexcept { return { vmaxq_f32 (a.v, b.v) }; }
    static Four min (Four a, Four b) noexcept { return { vminq_f32 (a.v, b.v) }; }
    static void apart (Four x, Four& m, Four& e) noexcept { const int32x4_t i = vreinterpretq_s32_f32 (x.v), k = vshrq_n_s32 (vsubq_s32 (i, vdupq_n_s32 (0x3f3504f3)), 23); m.v = vreinterpretq_f32_s32 (vsubq_s32 (i, vshlq_n_s32 (k, 23))); e.v = vcvtq_f32_s32 (k); }
    static void whole (Four x, Four& n, Four& power) noexcept { const int32x4_t i = vcvtnq_s32_f32 (x.v); n.v = vcvtq_f32_s32 (i); power.v = vreinterpretq_f32_s32 (vshlq_n_s32 (vaddq_s32 (i, vdupq_n_s32 (127)), 23)); }
    Four reversed() const noexcept { const float32x4_t r = vrev64q_f32 (v); return { vcombine_f32 (vget_high_f32 (r), vget_low_f32 (r)) }; }
    float sum() const noexcept { const float32x2_t a = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v)); return vget_lane_f32 (vpadd_f32 (a, a), 0); }
    static void split (const float* p, Four& re, Four& im) noexcept { const float32x4x2_t q = vld2q_f32 (p); re.v = q.val[0]; im.v = q.val[1]; }
    static void join (float* p, Four re, Four im) noexcept { float32x4x2_t q; q.val[0] = re.v; q.val[1] = im.v; vst2q_f32 (p, q); }
    static void turn (Four& a, Four& b, Four& c, Four& d) noexcept
    {
        const float32x4x2_t p = vtrnq_f32 (a.v, b.v), q = vtrnq_f32 (c.v, d.v);
        a.v = vcombine_f32 (vget_low_f32 (p.val[0]), vget_low_f32 (q.val[0])); b.v = vcombine_f32 (vget_low_f32 (p.val[1]), vget_low_f32 (q.val[1]));
        c.v = vcombine_f32 (vget_high_f32 (p.val[0]), vget_high_f32 (q.val[0])); d.v = vcombine_f32 (vget_high_f32 (p.val[1]), vget_high_f32 (q.val[1]));
    }
#endif
};

/** Logarithme naturel (x > 0) et exponentielle, quatre à la fois, justes au dernier chiffre ou presque. */
inline Four logOf (Four x) noexcept
{
    Four m, e; Four::apart (x, m, e); const auto one = Four::all (1), s = (m - one) / (m + one), q = s * s;
    return e * Four::all (0.693147181f) + s * (Four::all (2.0f) + q * (Four::all (0.666666667f) + q * (Four::all (0.4f) + q * Four::all (0.285714286f))));
}
inline Four expOf (Four x) noexcept
{
    Four n, p; const auto y = Four::max (Four::all (-87.0f), Four::min (Four::all (87.0f), x)); Four::whole (y * Four::all (1.44269504f), n, p); const auto r = y - n * Four::all (0.693359375f) + n * Four::all (2.12194440e-4f), one = Four::all (1);
    return p * (one + r * (one + r * (Four::all (0.5f) + r * (Four::all (0.166666667f) + r * (Four::all (0.0416666667f) + r * (Four::all (0.00833333333f) + r * Four::all (0.00138888889f)))))));
}
/** Une fonction appliquée à tout un tableau (in et out peuvent être le même). */
template <class F> inline void onAll (const float* in, float* out, int n, F&& f) noexcept
{
    int i = 0; for (; i + 4 <= n; i += 4) f (Four::load (in + i)).store (out + i);
    if (i < n) { float t[4] { 1, 1, 1, 1 }; for (int j = i; j < n; ++j) t[j - i] = in[j]; f (Four::load (t)).store (t); for (int j = i; j < n; ++j) out[j] = t[j - i]; }
}
inline void decibels (const float* in, float* out, int n) noexcept { onAll (in, out, n, [] (Four x) { return logOf (x) * Four::all (8.68588964f); }); }
inline void exponential (const float* in, float* out, int n) noexcept { onAll (in, out, n, [] (Four x) { return expOf (x); }); }

/** La somme des a[i] * b[i] ; n multiple de 16. */
inline float dot (const float* a, const float* b, int n) noexcept
{
    auto s0 = Four::all (0), s1 = s0, s2 = s0, s3 = s0;
    for (int i = 0; i < n; i += 16) { s0 = s0 + Four::load (a + i) * Four::load (b + i); s1 = s1 + Four::load (a + i + 4) * Four::load (b + i + 4); s2 = s2 + Four::load (a + i + 8) * Four::load (b + i + 8); s3 = s3 + Four::load (a + i + 12) * Four::load (b + i + 12); }
    return ((s0 + s1) + (s2 + s3)).sum();
}

/** to += a * b, en nombres complexes (n nombres, réel et imaginaire côte à côte). */
inline void addProduct (std::complex<float>* to, const std::complex<float>* a, const std::complex<float>* b, int n) noexcept
{
    auto* o = reinterpret_cast<float*> (to); auto* x = reinterpret_cast<const float*> (a); auto* y = reinterpret_cast<const float*> (b); int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        Four ar, ai, br, bi, r, m; Four::split (x + 2 * i, ar, ai); Four::split (y + 2 * i, br, bi); Four::split (o + 2 * i, r, m);
        Four::join (o + 2 * i, r + (ar * br - ai * bi), m + (ar * bi + ai * br));
    }
    for (; i < n; ++i) { const float ar = x[2 * i], ai = x[2 * i + 1], br = y[2 * i], bi = y[2 * i + 1]; o[2 * i] += ar * br - ai * bi; o[2 * i + 1] += ar * bi + ai * br; }
}

/*  LA TRANSFORMÉE DE FOURIER, quatre nombres à la fois.

    Celle de JUCE va un nombre à la fois sous Windows (elle n'est rapide que sur Mac). Ici : Stockham, base 4, sans
    réarrangement. Aucune allocation après la construction ; un objet par fil d'exécution (il garde ses brouillons).
    Mêmes conventions que JUCE : l'aller ne change pas l'échelle, le retour divise par la taille. */
class Fft
{
public:
    using C = std::complex<float>;
    explicit Fft (int order) : size (1 << order), whole (size), half (juce::jmax (16, size / 2))
    {
        jassert (order >= 5); const int h = size / 2; twist.resize ((size_t) (h / 2 + 5) * 2);
        for (int k = 0; k < h / 2 + 5; ++k) { const double a = -juce::MathConstants<double>::twoPi * k / size; twist[(size_t) k] = (float) std::cos (a); twist[(size_t) (h / 2 + 5 + k)] = (float) std::sin (a); }
    }
    int getSize() const noexcept { return size; }

    /** Nombres complexes ; `in` et `out` peuvent être le même tableau. */
    void perform (const C* in, C* out, bool inverse) noexcept { whole.run (reinterpret_cast<const float*> (in), reinterpret_cast<float*> (out), inverse, inverse ? 1.0f / (float) size : 1.0f); }

    /** Un signal réel (N nombres) devient N / 2 + 1 raies, sur place : il faut N + 2 places. */
    void performRealOnlyForwardTransform (float* d, bool = true) noexcept
    {
        const int h = size / 2; half.run (d, d, false, 1.0f); const float r = d[0], m = d[1]; fold (d, false); d[0] = r + m; d[1] = 0; d[2 * h] = r - m; d[2 * h + 1] = 0;
    }
    /** N / 2 + 1 raies redeviennent N nombres réels, sur place. */
    void performRealOnlyInverseTransform (float* d) noexcept
    {
        const int h = size / 2; const float a = d[0], b = d[2 * h]; fold (d, true); d[0] = 0.5f * (a + b); d[1] = 0.5f * (a - b); half.run (d, d, true, 1.0f / (float) h);
    }

private:
    /** Le passage entre la transformée de N / 2 nombres complexes et celle de N nombres réels. */
    void fold (float* d, bool inverse) const noexcept
    {
        const int h = size / 2; const float *cs = twist.data(), *sn = cs + h / 2 + 5; const float sign = inverse ? -1.0f : 1.0f; int k = 1;
        // raies k et h - k ensemble
        for (; k + 3 < h - k - 3; k += 4)
        {
            Four ar, ai, br, bi; Four::split (d + 2 * k, ar, ai); Four::split (d + 2 * (h - k - 3), br, bi); br = br.reversed(); bi = bi.reversed(); const auto w = Four::load (cs + k), s = Four::load (sn + k) * Four::all (sign), o = Four::all (0.5f);
            const auto er = (ar + br) * o, ei = (ai - bi) * o, fr = (ar - br) * o, fi = (ai + bi) * o;
            // aller : -i w f ; retour : +i conj (w) f
            const auto gr = (w * fi + s * fr) * Four::all (sign), gi = (s * fi - w * fr) * Four::all (sign);
            Four::join (d + 2 * k, er + gr, ei + gi); Four::join (d + 2 * (h - k - 3), (er - gr).reversed(), (gi - ei).reversed());
        }
        for (; k <= h - k; ++k)
        {
            float *a = d + 2 * k, *b = d + 2 * (h - k); const float ar = a[0], ai = a[1], br = b[0], bi = b[1], w = cs[k], s = sn[k] * sign, er = 0.5f * (ar + br), ei = 0.5f * (ai - bi), fr = 0.5f * (ar - br), fi = 0.5f * (ai + bi);
            const float gr = (w * fi + s * fr) * sign, gi = (s * fi - w * fr) * sign; a[0] = er + gr; a[1] = ei + gi; if (k != h - k) { b[0] = er - gr; b[1] = gi - ei; }
        }
    }

    struct Plan
    {
        explicit Plan (int points) : n (points)
        {
            for (auto& b : room) b.assign ((size_t) n * 2, 0.0f);
            for (int m = n; m >= 4; m /= 4)
            {
                std::vector<float> t ((size_t) (m / 4) * 6);
                for (int p = 0; p < m / 4; ++p) for (int j = 1; j <= 3; ++j) { const double a = -juce::MathConstants<double>::twoPi * j * p / m; t[(size_t) ((2 * j - 2) * (m / 4) + p)] = (float) std::cos (a); t[(size_t) ((2 * j - 1) * (m / 4) + p)] = (float) std::sin (a); }
                stages.push_back (std::move (t));
            }
        }
        void run (const float* in, float* out, bool inverse, float scale) noexcept
        {
            // le retour est un aller où le réel et l'imaginaire échangent leurs places
            float *x = room[0].data(), *y = room[1].data(); const int m = n / 4; const float* w = stages[0].data();
            auto times = [] (Four& r, Four& i, Four wr, Four wi) { const auto t = r * wr - i * wi; i = r * wi + i * wr; r = t; };
            for (int p = 0; p < m; p += 4)
            {
                Four ar, ai, br, bi, cr, ci, dr, di; auto get = [&] (int at, Four& r, Four& i) { if (inverse) Four::split (in + 2 * at, i, r); else Four::split (in + 2 * at, r, i); };
                get (p, ar, ai); get (p + m, br, bi); get (p + 2 * m, cr, ci); get (p + 3 * m, dr, di);
                const auto sr = ar + cr, si = ai + ci, tr = ar - cr, ti = ai - ci, ur = br + dr, ui = bi + di, vr = br - dr, vi = bi - di;
                Four r0 = sr + ur, i0 = si + ui, r1 = tr + vi, i1 = ti - vr, r2 = sr - ur, i2 = si - ui, r3 = tr - vi, i3 = ti + vr;
                times (r1, i1, Four::load (w + p), Four::load (w + m + p)); times (r2, i2, Four::load (w + 2 * m + p), Four::load (w + 3 * m + p)); times (r3, i3, Four::load (w + 4 * m + p), Four::load (w + 5 * m + p));
                Four::turn (r0, r1, r2, r3); Four::turn (i0, i1, i2, i3); float *yr = x + 4 * p, *yi = yr + n;
                r0.store (yr); r1.store (yr + 4); r2.store (yr + 8); r3.store (yr + 12); i0.store (yi); i1.store (yi + 4); i2.store (yi + 8); i3.store (yi + 12);
            }
            int s = 4, left = n / 4;
            for (size_t stage = 1; left >= 4; ++stage, left /= 4, s *= 4)
            {
                const int k = left / 4; const float* t = stages[stage].data();
                for (int p = 0; p < k; ++p)
                {
                    const Four w1r = Four::all (t[p]), w1i = Four::all (t[k + p]), w2r = Four::all (t[2 * k + p]), w2i = Four::all (t[3 * k + p]), w3r = Four::all (t[4 * k + p]), w3i = Four::all (t[5 * k + p]);
                    const float *a = x + s * p, *b = a + s * k, *c = b + s * k, *d = c + s * k; float *o0 = y + s * 4 * p, *o1 = o0 + s, *o2 = o1 + s, *o3 = o2 + s;
                    for (int q = 0; q < s; q += 4)
                    {
                        const auto ar = Four::load (a + q), ai = Four::load (a + n + q), br = Four::load (b + q), bi = Four::load (b + n + q), cr = Four::load (c + q), ci = Four::load (c + n + q), dr = Four::load (d + q), di = Four::load (d + n + q);
                        const auto sr = ar + cr, si = ai + ci, tr = ar - cr, ti = ai - ci, ur = br + dr, ui = bi + di, vr = br - dr, vi = bi - di;
                        Four r1 = tr + vi, i1 = ti - vr, r2 = sr - ur, i2 = si - ui, r3 = tr - vi, i3 = ti + vr; if (p > 0) { times (r1, i1, w1r, w1i); times (r2, i2, w2r, w2i); times (r3, i3, w3r, w3i); }
                        (sr + ur).store (o0 + q); (si + ui).store (o0 + n + q); r1.store (o1 + q); i1.store (o1 + n + q); r2.store (o2 + q); i2.store (o2 + n + q); r3.store (o3 + q); i3.store (o3 + n + q);
                    }
                }
                std::swap (x, y);
            }
            const auto g = Four::all (scale); auto put = [&] (int at, Four r, Four i) { if (inverse) Four::join (out + 2 * at, i * g, r * g); else Four::join (out + 2 * at, r * g, i * g); };
            if (left == 2) for (int q = 0; q < s; q += 4) { const auto ar = Four::load (x + q), ai = Four::load (x + n + q), br = Four::load (x + s + q), bi = Four::load (x + s + n + q); put (q, ar + br, ai + bi); put (q + s, ar - br, ai - bi); }
            else for (int q = 0; q < n; q += 4) put (q, Four::load (x + q), Four::load (x + n + q));
        }
        int n; std::vector<float> room[2]; std::vector<std::vector<float>> stages;
    };

    int size; Plan whole, half; std::vector<float> twist;
};
} // namespace onirique
