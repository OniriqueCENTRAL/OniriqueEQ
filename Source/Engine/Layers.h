#pragma once

#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <complex>
#include <vector>
#include "Band.h"

#include "Fft.h"

namespace onirique
{
/** Une transformée glissante : N points, un pas de N / 8, fenêtres racine de Hann. Retard : N échantillons, exactement. */
class Stft
{
public:
    using C = std::complex<float>;
    void prepare (int order, int channelsIn, int channelsOut)
    {
        N = 1 << order; hop = N / 8; fft = std::make_unique<Fft> (order); in.assign ((size_t) channelsIn, std::vector<float> ((size_t) N, 0.0f)); out.assign ((size_t) channelsOut, std::vector<float> ((size_t) N, 0.0f));
        window.resize ((size_t) N); double s = 0; for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * shapes::kPi * i / N); window[(size_t) i] = (float) std::sqrt (w); if (i % hop == 0) s += w; } norm = (float) (1.0 / s);
        work.assign ((size_t) N * 2 + 2, 0.0f); spec.assign ((size_t) channelsIn, std::vector<C> ((size_t) N / 2 + 1)); result.assign ((size_t) channelsOut, std::vector<C> ((size_t) N / 2 + 1)); reset();
    }
    void reset() noexcept { for (auto& v : in) std::fill (v.begin(), v.end(), 0.0f); for (auto& v : out) std::fill (v.begin(), v.end(), 0.0f); at = 0; count = 0; }
    int size() const noexcept { return N; }
    int step() const noexcept { return hop; }
    /** x : ce qui entre ; y : ce qui sort (N échantillons plus tard). `work` remplit `result` à partir de `spec`, à chaque pas. */
    template <class F> void process (const float* const* x, float* const* y, int n, F&& frame) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            for (size_t c = 0; c < in.size(); ++c) { in[c][(size_t) at] = x[c] != nullptr ? x[c][i] : 0.0f; }
            for (size_t c = 0; c < out.size(); ++c) { y[c][i] = out[c][(size_t) at]; out[c][(size_t) at] = 0; }
            if (++at >= N) at = 0;
            if (++count < hop) continue;
            count = 0;
            for (size_t c = 0; c < in.size(); ++c)
            {
                const int tail = N - at; for (int k = 0; k < tail; ++k) work[(size_t) k] = in[c][(size_t) (at + k)] * window[(size_t) k]; for (int k = tail; k < N; ++k) work[(size_t) k] = in[c][(size_t) (k - tail)] * window[(size_t) k];
                std::fill (work.begin() + N, work.end(), 0.0f); fft->performRealOnlyForwardTransform (work.data(), true); std::memcpy (spec[c].data(), work.data(), (size_t) (N / 2 + 1) * sizeof (C));
            }
            frame();
            for (size_t c = 0; c < out.size(); ++c)
            {
                std::memcpy (work.data(), result[c].data(), (size_t) (N / 2 + 1) * sizeof (C)); std::fill (work.begin() + N + 2, work.end(), 0.0f); fft->performRealOnlyInverseTransform (work.data());
                const int tail = N - at; auto& o = out[c]; for (int k = 0; k < tail; ++k) o[(size_t) (at + k)] += work[(size_t) k] * window[(size_t) k] * norm; for (int k = tail; k < N; ++k) o[(size_t) (k - tail)] += work[(size_t) k] * window[(size_t) k] * norm;
            }
        }
    }
    std::vector<std::vector<C>> spec, result; std::unique_ptr<Fft> fft; std::vector<float> work;
private:
    int N = 0, hop = 0, at = 0, count = 0; float norm = 1; std::vector<std::vector<float>> in, out; std::vector<float> window;
};

inline int rateOrder (double fs) noexcept { return fs > 120000.0 ? 2 : fs > 60000.0 ? 1 : 0; }

/*  LA DYNAMIQUE SPECTRALE : fréquence par fréquence, à l'intérieur de la bande.

    Chaque raie est comparée à ses voisines (pas à un niveau absolu) : ce qui dépasse de THRESHOLD est rabaissé, d'autant plus
    que ça dépasse, sans jamais aller plus loin que RANGE. SELECTIVITY : la finesse de ce qui compte comme un pic. SMOOTHNESS :
    la largeur du creux. En phase minimale (la phase d'un EQ), ou sans déphasage. Retard : 2048 à 44,1 / 48 kHz. */
class SpectralStage
{
public:
    static constexpr int kView = 160;
    using C = Stft::C;
    struct View { std::array<std::atomic<float>, kView> db {}; };      // la crête du creux, pour l'écran (20 Hz .. 20 kHz)

    void prepare (double rate, int maxBands)
    {
        fs = rate; stft.prepare (11 + rateOrder (fs), 4, 2); bins = stft.size() / 2 + 1; hz = fs / stft.size(); states.clear(); states.resize ((size_t) maxBands);
        for (auto& s : states) { s.depth.assign ((size_t) bins, 0.0f); s.memory.assign ((size_t) bins, 0.0f); s.slow.assign ((size_t) bins, -100.0f); s.weight.assign ((size_t) bins, 0.0f); for (auto* v : { &s.rises, &s.falls, &s.flank }) v->assign ((size_t) bins, 0.0f); for (auto& p : s.spans) { p.a.assign ((size_t) bins, 0); p.b.assign ((size_t) bins, 0); p.one.assign ((size_t) bins, 0.0f); } }
        for (int i = 0; i < kView; ++i) seen[(size_t) i] = viewHz (i) / (float) hz;
        for (auto* v : { &level, &sum, &target, &blur, &gain[0], &gain[1], &gain[2], &gain[3], &logs, &around, &wish, &power }) v->assign ((size_t) bins + 1, 0.0f); phase.assign ((size_t) bins, C (1, 0)); views = std::vector<View> ((size_t) maxBands); reset();
    }
    void reset() noexcept { stft.reset(); for (auto& s : states) { std::fill (s.depth.begin(), s.depth.end(), 0.0f); std::fill (s.memory.begin(), s.memory.end(), 0.0f); std::fill (s.slow.begin(), s.slow.end(), -100.0f); s.ref = 14; s.key = -1; } }
    int latency() const noexcept { return stft.size(); }
    static int latencyFor (double fs) noexcept { return 2048 << rateOrder (fs); }

    /** x : le son, modifié sur place. ext : l'entrée sidechain (nulle s'il n'y en a pas). */
    void process (float* const* x, int channels, int n, const float* const* ext, int extChannels, const BandSettings* bands, int count, bool linear) noexcept
    {
        const float* in[4] { x[0], channels > 1 ? x[1] : x[0], extChannels > 0 ? ext[0] : nullptr, extChannels > 1 ? ext[1] : extChannels > 0 ? ext[0] : nullptr };
        float other[1]; juce::ignoreUnused (other); float* out[2] { x[0], channels > 1 ? x[1] : spare };
        if (channels > 1) { stft.process (in, out, n, [&] { frame (bands, count, linear); }); return; }
        for (int i = 0; i < n; i += kSpare) { const int m = juce::jmin (kSpare, n - i); const float* p[4] { in[0] + i, in[1] + i, in[2] ? in[2] + i : nullptr, in[3] ? in[3] + i : nullptr }; float* o[2] { x[0] + i, spare }; stft.process (p, o, m, [&] { frame (bands, count, linear); }); }
    }
    const View& view (int band) const noexcept { return views[(size_t) band]; }
    static float viewHz (int i) noexcept { return 20.0f * std::pow (1000.0f, (float) i / (kView - 1)); }

private:
    static constexpr int kSpare = 256;
    /** Une moyenne glissante préparée : pour chaque fréquence, où elle commence, où elle finit, et l'inverse du nombre de points. */
    struct Span { float octaves = -1; int least = -1; std::vector<int> a, b; std::vector<float> one; };
    /** Une bande : ce qu'elle retient d'une trame à l'autre, et les tables qui ne dépendent que de ses réglages. */
    struct State { std::vector<float> depth, memory, slow, weight, rises, falls, flank; float ref = 14, key = -1, attack = -1, release = -1, wide = -1; Span spans[3]; };

    void average (Span& p, const std::vector<float>& from, std::vector<float>& to, float octaves, int least) noexcept
    {
        // moyenne glissante sur une largeur musicale (en octaves), par sommes cumulées
        if (p.octaves != octaves || p.least != least)
        {
            p.octaves = octaves; p.least = least; const float r = std::pow (2.0f, octaves) - 1.0f;
            for (int i = 0; i < bins; ++i) { const int w = juce::jmax (least, (int) (r * (float) i)), a = juce::jmax (0, i - (int) (w / (1 + r))), b = juce::jmin (bins - 1, i + w); p.a[(size_t) i] = a; p.b[(size_t) i] = b + 1; p.one[(size_t) i] = 1.0f / (float) (b - a + 1); }
        }
        sum[0] = 0; float all = 0; for (int i = 0; i < bins; ++i) sum[(size_t) i + 1] = all += from[(size_t) i];
        const float* c = sum.data(); const int *a = p.a.data(), *b = p.b.data(); const float* one = p.one.data(); float* o = to.data(); for (int i = 0; i < bins; ++i) o[i] = (c[b[i]] - c[a[i]]) * one[i];
    }

    void frame (const BandSettings* bands, int count, bool linear) noexcept
    {
        for (auto& g : gain) std::fill (g.begin(), g.end(), 0.0f); bool any = false, sides = false; const float dt = (float) (stft.step() / fs);
        for (int b = 0; b < count; ++b)
        {
            const auto& s = bands[b]; auto& st = states[(size_t) b]; if (! s.used || ! s.isSpectral()) continue;
            const float key = s.freq + 13.0f * s.q + 7001.0f * (float) s.type + 0.37f * s.slope;
            if (key != st.key) { st.key = key; const auto c = shapes::build (s.type, s.freq, 6.0, s.q, s.slope, fs); for (int i = 0; i < bins; ++i) st.weight[(size_t) i] = juce::jlimit (0.0f, 1.0f, (float) (std::abs (20 * std::log10 (std::abs (c.analog (juce::jmax (1.0, i * hz))) + 1e-12)) / 6.0)); }

            // ce que la bande écoute
            const bool ext = s.scExt; const auto from = (Channel) (s.scChannel == 0 ? (ext ? 0 : s.channel) : s.scChannel - 1); const auto &A = stft.spec[ext ? 2 : 0], &B = stft.spec[ext ? 3 : 1];
            for (int i = 0; i < bins; ++i)
            {
                const C a = A[(size_t) i], c = B[(size_t) i]; float p; switch (from) { case Channel::left: p = std::norm (a); break; case Channel::right: p = std::norm (c); break; case Channel::mid: p = 0.25f * std::norm (a + c); break; case Channel::side: p = 0.25f * std::norm (a - c); break; case Channel::stereo: default: p = 0.5f * (std::norm (a) + std::norm (c)); break; }
                level[(size_t) i] = std::sqrt (p) + 1e-6f;
            }
            const float sel = s.selectivity * 0.01f; average (st.spans[0], level, target, 0.16f * (1 - sel) * (1 - sel), 0 + (sel < 0.7f)); average (st.spans[1], level, blur, 1.1f - 0.55f * sel, 7);
            decibels (target.data(), logs.data(), bins); decibels (blur.data(), around.data(), bins); const float hit = 1 - std::exp (-dt / 0.09f);
            const float smooth = s.smoothness * 0.01f, range = std::abs (s.range), aim = s.active() ? 1.0f : 0.0f; float most = 0;
            for (int i = 1; i < bins; ++i)
            {
                const float w = st.weight[(size_t) i]; auto& t = target[(size_t) i]; if (w < 0.02f || t < 3e-4f) { t = 0; continue; }      // sous -90 dB environ : du souffle, pas une résonance
                const float now = logs[(size_t) i]; float over = now - around[(size_t) i];
                if (s.transientFocus) { auto& l = st.slow[(size_t) i]; const float rise = juce::jlimit (0.0f, 1.0f, (now - l - 2.0f) / 9.0f); l += (now - l) * hit; over = over * (0.35f + 0.65f * rise) + 7.0f * rise; }
                t = over; if (w > 0.5f) most = juce::jmax (most, over * w);
            }
            st.ref += (most - st.ref) * (1 - std::exp (-dt / (most > st.ref ? 0.12f : 1.5f)));
            const float thr = s.autoThr ? juce::jmax (2.0f, st.ref - 0.62f * (24.0f - s.specThr)) : s.specThr;
            for (int i = 1; i < bins; ++i)
            {
                const float over = target[(size_t) i] - thr, o = over < -2 ? 0.0f : over < 2 ? (over + 2) * (over + 2) * 0.125f : over; power[(size_t) i] = -o / 4.5f;
            }
            exponential (power.data(), power.data(), bins); for (int i = 1; i < bins; ++i) target[(size_t) i] = st.weight[(size_t) i] * (1 - power[(size_t) i]);
            target[0] = 0;
            // la largeur du creux : des flancs en pente douce de part et d'autre de chaque pic, qui gardent sa profondeur
            const float wide = 0.010f + 0.05f * smooth + 0.24f * smooth * smooth; float e = 0;
            if (wide != st.wide) { st.wide = wide; for (int i = 0; i < bins; ++i) st.flank[(size_t) i] = std::max (0.0f, 1.0f - 1.0f / (0.6f + wide * (float) i)); }
            for (int i = 1; i < bins; ++i) { e *= st.flank[(size_t) i]; e = target[(size_t) i] = std::max (e, target[(size_t) i]); }
            for (int i = bins; --i > 0;) { e *= st.flank[(size_t) i]; e = target[(size_t) i] = std::max (e, target[(size_t) i]); }
            average (st.spans[2], target, level, wide * 0.5f, 0); const float lift = 1.0f + 0.12f * smooth;
            if (s.specAttack != st.attack || s.specRelease != st.release) for (int i = 0; i < bins;)
            {
                st.attack = s.specAttack; st.release = s.specRelease;
                float am, rm; BandDetector::times (juce::jmax (30.0f, (float) (i * hz)), s.specAttack, s.specRelease, am, rm); const float up = 1 - std::exp (-dt / juce::jmax (0.001f, am * 0.001f)), slowest = -dt / (rm * 0.001f / 3);
                for (const int end = juce::jmin (bins, i < 16 ? i + 1 : i + 16); i < end; ++i) { st.rises[(size_t) i] = up; st.falls[(size_t) i] = slowest; }
            }
            for (int i = 0; i < bins; ++i) { const float d = st.depth[(size_t) i]; auto& m = st.memory[(size_t) i]; m += (d - m) * dt / 0.3f; wish[(size_t) i] = aim * std::min (level[(size_t) i] * lift, 1.0f); power[(size_t) i] = st.falls[(size_t) i] / (0.25f + 0.75f * std::min (1.0f, m * 1.6f)); }
            exponential (power.data(), power.data(), bins);
            for (int i = 0; i < bins; ++i) { auto& d = st.depth[(size_t) i]; const float gap = wish[(size_t) i] - d, next = d + (gap > 0 ? st.rises[(size_t) i] : 1 - power[(size_t) i]) * gap; d = next < 1e-4f ? 0.0f : next; }
            const float sign = s.range < 0 ? -1.0f : 0.8f; float *g0, *g1 = nullptr; switch ((Channel) s.channel) { case Channel::left: g0 = gain[0].data(); break; case Channel::right: g0 = gain[1].data(); break; case Channel::mid: g0 = gain[2].data(); sides = true; break; case Channel::side: g0 = gain[3].data(); sides = true; break; case Channel::stereo: default: g0 = gain[0].data(); g1 = gain[1].data(); break; }
            for (int i = 0; i < bins; ++i) { const float v = sign * range * st.depth[(size_t) i]; g0[i] += v; if (g1) g1[i] += v; if (v != 0) any = true; }
            auto& view = views[(size_t) b]; for (int i = 0; i < kView; ++i) { const float p = seen[(size_t) i]; const int k = juce::jlimit (0, bins - 2, (int) p); const float u = juce::jlimit (0.0f, 1.0f, p - (float) k); view.db[(size_t) i].store (sign * range * (st.depth[(size_t) k] * (1 - u) + st.depth[(size_t) k + 1] * u), std::memory_order_relaxed); }
        }
        stft.result[0] = stft.spec[0]; stft.result[1] = stft.spec[1]; if (! any) return;
        bool same = std::equal (gain[0].begin(), gain[0].begin() + bins, gain[1].begin()); apply (gain[0], stft.result[0], linear, false); apply (gain[1], stft.result[1], linear, same);
        if (sides)
        {
            for (int i = 0; i < bins; ++i) { const C a = stft.result[0][(size_t) i], b = stft.result[1][(size_t) i]; stft.result[0][(size_t) i] = 0.5f * (a + b); stft.result[1][(size_t) i] = 0.5f * (a - b); }
            apply (gain[2], stft.result[0], linear, false); apply (gain[3], stft.result[1], linear, false);
            for (int i = 0; i < bins; ++i) { const C m = stft.result[0][(size_t) i], s = stft.result[1][(size_t) i]; stft.result[0][(size_t) i] = m + s; stft.result[1][(size_t) i] = m - s; }
        }
    }
    void apply (const std::vector<float>& db, std::vector<C>& x, bool linear, bool again) noexcept
    {
        constexpr float k = 0.11512925465f; if (linear) { for (int i = 0; i < bins; ++i) x[(size_t) i] *= std::exp (k * db[(size_t) i]); return; }
        if (! again)
        {
            // la phase minimale qui va avec ce gain (repli du cepstre) : le creux se comporte comme un filtre d'EQ
            const int N = stft.size(); auto& w = stft.work; for (int i = 0; i < bins; ++i) { w[(size_t) (2 * i)] = k * db[(size_t) i]; w[(size_t) (2 * i + 1)] = 0; } std::fill (w.begin() + 2 * bins, w.end(), 0.0f);
            stft.fft->performRealOnlyInverseTransform (w.data()); for (int i = 1; i < N / 2; ++i) w[(size_t) i] *= 2; std::fill (w.begin() + N / 2 + 1, w.end(), 0.0f); stft.fft->performRealOnlyForwardTransform (w.data(), true);
            for (int i = 0; i < bins; ++i) phase[(size_t) i] = std::polar (std::exp (w[(size_t) (2 * i)]), w[(size_t) (2 * i + 1)]);
        }
        for (int i = 0; i < bins; ++i) x[(size_t) i] *= phase[(size_t) i];
    }

    double fs = 48000, hz = 23.4; int bins = 1025; Stft stft; std::vector<State> states; std::vector<View> views; std::vector<float> level, sum, target, blur, gain[4], logs, around, wish, power; std::vector<C> phase; float spare[kSpare] {}; std::array<float, kView> seen {};
};

/*  LA SÉPARATION TRANSIENT / BODY.

    Trois analyses en parallèle : des fenêtres longues pour le grave, courtes pour le médium, très courtes pour l'aigu (une
    attaque y reste à sa place, à quelques millièmes de seconde près). Dans chacune, chaque raie est comparée à son propre
    passé récent : ce qui monte d'un coup est une attaque, le temps de DECAY. BODY est le son moins TRANSIENT : les deux
    additionnés redonnent le son d'origine, à l'échantillon près. Retard : 2048 à 44,1 / 48 kHz. */
struct SplitSettings
{
    int preset = 0, detector = 0;      // Full Mix, Drums, Bass, Vocal, Keys, Guitars, Custom ; Precise, Precise+, Classic
    float depth = 50, selLow = 50, selHigh = 50, decayLow = 30, decayHigh = 30, smoothness = 50;
};

class SplitStage
{
public:
    using C = Stft::C;
    void prepare (double rate)
    {
        fs = rate; const int o = rateOrder (fs); total = 2048 << o; static const int orders[3] { 11, 9, 7 };
        for (int r = 0; r < 3; ++r)
        {
            auto& L = layers[r]; L.stft.prepare (orders[r] + o, 2, 2); L.bins = L.stft.size() / 2 + 1; L.hz = fs / L.stft.size(); L.dt = (float) (L.stft.step() / fs);
            for (auto* v : { &L.past, &L.recent, &L.mask, &L.level, &L.raw, &L.share, &L.sel, &L.keep, &L.climb, &L.fall }) v->assign ((size_t) L.bins + 1, 0.0f); std::fill (std::begin (L.key), std::end (L.key), 0.0f);
            for (int i = 0; i < L.bins; ++i)      // qui fait quoi : le partage du spectre entre les trois (de somme 1)
            {
                const double f = i * L.hz; auto fade = [] (double f, double c) { const double u = juce::jlimit (0.0, 1.0, 0.5 + std::log2 (juce::jmax (1.0, f) / c) / 1.4); return u * u * (3 - 2 * u); }; const double a = fade (f, 260), b = fade (f, 2400); L.share[(size_t) i] = (float) (r == 0 ? 1 - a : r == 1 ? a * (1 - b) : b);
            }
            const int back = total - L.stft.size(); for (auto& d : L.wait) d.prepare (back);
        }
        for (auto& d : direct) d.prepare (total); reset();
    }
    void reset() noexcept { for (auto& L : layers) { L.stft.reset(); for (auto* v : { &L.past, &L.recent, &L.mask }) std::fill (v->begin(), v->end(), 0.0f); for (auto& d : L.wait) d.reset(); } for (auto& d : direct) d.reset(); strength.store (0.0f); }
    int latency() const noexcept { return total; }
    static int latencyFor (double fs) noexcept { return 2048 << rateOrder (fs); }

    /** x : le son (il ressort en BODY) ; t : reçoit TRANSIENT. */
    void process (float* const* x, float* const* t, int channels, int n, const SplitSettings& s) noexcept
    {
        for (int at = 0; at < n; at += kBlock)
        {
            const int m = juce::jmin (kBlock, n - at); const float* in[2] { x[0] + at, channels > 1 ? x[1] + at : nullptr }; float sum[2][kBlock] {};
            for (auto& L : layers)
            {
                float late[2][kBlock], y[2][kBlock]; const float* p[2] { late[0], channels > 1 ? late[1] : nullptr }; float* o[2] { y[0], y[1] }; for (int c = 0; c < channels; ++c) for (int i = 0; i < m; ++i) late[c][i] = L.wait[c].process (in[c][i]);
                L.stft.process (p, o, m, [&] { frame (L, s, channels); }); for (int c = 0; c < channels; ++c) for (int i = 0; i < m; ++i) sum[c][i] += y[c][i];
            }
            for (int c = 0; c < channels; ++c) for (int i = 0; i < m; ++i) { const float d = direct[c].process (in[c][i]); t[c][at + i] = sum[c][i]; x[c][at + i] = d - sum[c][i]; }
        }
    }
    std::atomic<float> strength { 0.0f };

private:
    static constexpr int kBlock = 64;
    struct Tuning { float selLow, selHigh, decayLow, decayHigh, base, coherence; };
    /** Les réglages d'un matériau, décalés par les glissières (50 / 30 : au milieu). */
    static Tuning tuning (const SplitSettings& s) noexcept
    {
        static const Tuning t[7] { { 9, 9, 60, 26, 70, 0.30f }, { 12, 12, 45, 20, 55, 0.50f }, { 6, 8, 95, 35, 110, 0.10f }, { 12, 8, 40, 45, 80, 0.20f }, { 8, 8, 40, 18, 90, 0.35f }, { 7, 7, 55, 24, 75, 0.30f }, { 9, 9, 60, 26, 70, 0.25f } };
        auto v = t[juce::jlimit (0, 6, s.preset)]; auto sel = [] (float base, float x) { return base * std::pow (3.2f, (x - 50) / 50); }; auto dec = [] (float base, float x) { return base * std::pow (6.0f, (x - 30) / 50); };
        v.selLow = sel (v.selLow, s.selLow); v.selHigh = sel (v.selHigh, s.selHigh); v.decayLow = dec (v.decayLow, s.decayLow); v.decayHigh = dec (v.decayHigh, s.decayHigh); return v;
    }
    struct Layer { Stft stft; int bins = 0; double hz = 0; float dt = 0; std::vector<float> past, recent, mask, level, raw, share, sel, keep, climb, fall; float key[6] {}; DelayLine wait[2]; };

    void frame (Layer& L, const SplitSettings& s, int channels) noexcept
    {
        const auto t = tuning (s); const int N = L.bins; const bool classic = s.detector == 2, plus = s.detector == 1; float peak = 0;
        const float window = (float) (L.stft.size() / fs);
        for (int i = 0; i < N; ++i) { float p = std::norm (L.stft.spec[0][(size_t) i]); if (channels > 1) p = 0.5f * (p + std::norm (L.stft.spec[1][(size_t) i])); L.raw[(size_t) i] = p; }
        // l'énergie, un peu étalée : une raie seule ne tremble pas
        for (int i = 0; i < N; ++i) { const float a = L.raw[(size_t) juce::jmax (0, i - 1)], b = L.raw[(size_t) juce::jmin (N - 1, i + 1)]; L.level[(size_t) i] = 0.25f * a + 0.5f * L.raw[(size_t) i] + 0.25f * b + 1e-7f; } onAll (L.level.data(), L.level.data(), N, [] (Four x) { return logOf (x) * Four::all (4.34294482f); });
        float coherent = 1; if (plus || t.coherence > 0) { int up = 0, n = 0; for (int i = 1; i < N; ++i) if (L.share[(size_t) i] > 0.3f && L.level[(size_t) i] > -50) { ++n; if (L.level[(size_t) i] - L.past[(size_t) i] > 6) ++up; } coherent = n > 0 ? (float) up / (float) n : 0; }
        const float need = (plus ? 0.45f : 0.0f) + t.coherence * (plus ? 0.5f : 0.35f), vote = classic ? 1.0f : juce::jlimit (0.25f, 1.0f, 0.25f + 0.75f * coherent / juce::jmax (0.05f, need));
        // les temps de chaque fréquence ne dépendent que des réglages : calculés quand ils changent
        const float key[6] { t.selLow, t.selHigh, t.decayLow, t.decayHigh, t.base, classic ? 0.6f : 1.0f }; if (! std::equal (key, key + 6, L.key))
        {
            std::copy (key, key + 6, L.key); for (int i = 0; i < N; ++i)
            {
                const float f = juce::jmax (20.0f, (float) (i * L.hz)), u = juce::jlimit (0.0f, 1.0f, (std::log2 (f) - 6.6f) / 6.0f), decay = 0.001f * t.decayLow * std::pow (t.decayHigh / t.decayLow, u), base = 0.001f * t.base * (1.3f - 0.6f * u);
                L.sel[(size_t) i] = t.selLow + u * (t.selHigh - t.selLow); L.keep[(size_t) i] = std::exp (-L.dt / juce::jmax (0.002f, decay)); L.climb[(size_t) i] = 1 - std::exp (-L.dt / (base * key[5])); L.fall[(size_t) i] = 1 - std::exp (-L.dt / (base * 0.35f));
            }
        }
        const float lately = 1 - std::exp (-L.dt / (window * 0.5f));
        for (int i = 0; i < N; ++i)
        {
            const float sel = L.sel[(size_t) i], now = L.level[(size_t) i]; auto &past = L.past[(size_t) i], &recent = L.recent[(size_t) i], &m = L.mask[(size_t) i];
            // recent : le niveau d'il y a une fenêtre environ ; past : la référence, qui monte lentement et redescend vite
            const float rise = now - past, g0 = juce::jlimit (0.0f, 1.0f, (rise - sel * 0.55f) / (sel * 0.9f)), g = g0 * g0 * (3 - 2 * g0) * (classic ? 1.0f : vote);
            m = juce::jmax (g, m * L.keep[(size_t) i]);
            recent += (now - recent) * lately; past += (recent - past) * (recent > past ? L.climb[(size_t) i] : L.fall[(size_t) i]); if (past < -70) past = -70;
            L.raw[(size_t) i] = m; peak = juce::jmax (peak, m * L.share[(size_t) i]);
        }
        // SMOOTHNESS : le masque s'étale entre voisines
        const float w = s.smoothness * 0.01f; sums (L.raw, N); const float r = std::pow (2.0f, 0.02f + 0.45f * w * w) - 1; const float d = s.depth * 0.02f;
        for (int i = 0; i < N; ++i)
        {
            const int k = juce::jmax (w > 0.02f ? 1 : 0, (int) (r * (float) i)), a = juce::jmax (0, i - k), b = juce::jmin (N - 1, i + k); float m = (float) ((acc[(size_t) b + 1] - acc[(size_t) a]) / (b - a + 1)); m = m + (1 - w) * 0.5f * (L.raw[(size_t) i] - m);
            // DEPTH : 0, les deux couches se ressemblent ; 50, le masque tel quel ; 100, tranché
            if (d <= 1) m = 0.5f + d * (m - 0.5f); else { const float e = 1 + 2.5f * (d - 1), p = std::pow (m, e), q = std::pow (1 - m, e); m = p / (p + q + 1e-9f); }
            m *= L.share[(size_t) i]; for (int c = 0; c < channels; ++c) L.stft.result[(size_t) c][(size_t) i] = L.stft.spec[(size_t) c][(size_t) i] * m; if (channels < 2) L.stft.result[1][(size_t) i] = 0;
        }
        if (&L == &layers[1]) strength.store (peak, std::memory_order_relaxed);
    }
    void sums (const std::vector<float>& v, int n) noexcept { acc[0] = 0; for (int i = 0; i < n; ++i) acc[(size_t) i + 1] = acc[(size_t) i] + v[(size_t) i]; }

    double fs = 48000; int total = 2048; Layer layers[3]; DelayLine direct[2]; std::array<double, 8200> acc {};
};
} // namespace onirique
