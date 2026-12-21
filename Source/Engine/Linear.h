#pragma once

#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <complex>
#include <vector>
#include "Band.h"

namespace onirique
{
/** Une bande vue par un filtre à phase linéaire ou naturelle : sa courbe analogique, et le canal qu'elle touche. */
struct FirBand
{
    bool on = false; int type = 0, channel = 0; float freq = 1000, gain = 0, q = 1, slope = 12;
    bool operator== (const FirBand& o) const noexcept { return on == o.on && (! on || (type == o.type && channel == o.channel && freq == o.freq && gain == o.gain && q == o.q && slope == o.slope)); }
    bool operator!= (const FirBand& o) const noexcept { return ! (*this == o); }
};

/*  PHASE LINÉAIRE, qualités Low, Medium, High (4096, 8192, 16384 points à 44,1 / 48 kHz).

    Convolution par blocs de 512, filtre recalculé à chaque bloc si une bande a bougé et passé en fondu sur le bloc : les
    bandes dynamiques y sont donc aussi en phase linéaire. Les cinq routages (stéréo, L, R, M, S) font une matrice 2 × 2.
    Retard : la moitié du filtre + 512. */
class LinearStage
{
public:
    using C = std::complex<float>;
    static constexpr int kGrid = 3072;
    static int tapsFor (int quality, double fs) noexcept { return (4096 << juce::jlimit (0, 2, quality)) << rate (fs); }
    static int latencyFor (int quality, double fs) noexcept { return tapsFor (quality, fs) / 2 + (512 << rate (fs)); }

    void prepare (double sampleRate, int quality, int maxBands)
    {
        fs = sampleRate; taps = tapsFor (quality, fs); B = 512 << rate (fs); parts = taps / B; const int M = 2 * taps;
        big = std::make_unique<juce::dsp::FFT> ((int) std::lround (std::log2 ((double) M))); small = std::make_unique<juce::dsp::FFT> ((int) std::lround (std::log2 (2.0 * B)));
        curves.assign ((size_t) maxBands, {}); for (auto& c : curves) c.gain.assign (kGrid, 1.0f); powers.assign (kGrid, 1.0); squares.resize (kGrid); for (int i = 0; i < kGrid; ++i) { const double hz = std::pow (0.5 * fs, i / (kGrid - 1.0)); squares[(size_t) i] = hz * hz; }
        for (auto& t : total) t.assign (kGrid, 0.0f); index.resize ((size_t) taps + 1); frac.resize ((size_t) taps + 1);
        const double top = std::log2 (0.5 * fs); for (int i = 0; i <= taps; ++i) { const double p = juce::jlimit (0.0, kGrid - 1.001, std::log2 (juce::jmax (1.0, i * fs / M)) / top * (kGrid - 1)); index[(size_t) i] = (int) p; frac[(size_t) i] = (float) (p - (int) p); }
        window.resize ((size_t) taps); for (int n = 0; n < taps; ++n) { const double r = std::abs (n - taps / 2) / (taps * 0.5); window[(size_t) n] = (float) (r <= 0.7 ? 1.0 : 0.5 + 0.5 * std::cos (shapes::kPi * (r - 0.7) / 0.3)); }
        from.assign ((size_t) M, C()); to.assign ((size_t) M, C()); bitA.assign ((size_t) B * 2, C()); bitB.assign ((size_t) B * 2, C()); units = 0; block.assign ((size_t) B * 4 + 2, 0.0f); for (auto& f : filters) for (auto& e : f.h) e.assign ((size_t) (parts * (B + 1)), C());
        for (auto& c : line) c.assign ((size_t) (parts * (B + 1)), C()); for (auto& v : input) v.assign ((size_t) B * 2, 0.0f); for (auto& v : output) v.assign ((size_t) B, 0.0f); for (auto& v : acc) v.assign ((size_t) B + 1, C()); reset();
    }
    void reset() noexcept { for (auto& c : line) std::fill (c.begin(), c.end(), C()); for (auto& v : input) std::fill (v.begin(), v.end(), 0.0f); for (auto& v : output) std::fill (v.begin(), v.end(), 0.0f); at = head = 0; units = 0; fresh = true; for (auto& c : curves) c.band = {}; }
    int hop() const noexcept { return B; }
    int getTaps() const noexcept { return taps; }

    /** À chaque bloc de 512, `ask (FirBand*)` donne les bandes de ce moment. */
    template <class F> void process (float* const* x, int channels, int n, F&& ask) noexcept
    {
        for (int i = 0; i < n;)
        {
            const int m = juce::jmin (n - i, B - at);
            for (int c = 0; c < channels; ++c) for (int k = 0; k < m; ++k) { input[c][(size_t) (B + at + k)] = x[c][i + k]; x[c][i + k] = output[c][(size_t) (at + k)]; }
            at += m; i += m; if (at < B) { advance (units * at / B); continue; }
            at = 0; turn (channels, ask);
        }
    }

private:
    static int rate (double fs) noexcept { return fs > 120000.0 ? 2 : fs > 60000.0 ? 1 : 0; }
    struct Filter { std::vector<C> h[4]; bool cross = false, same = true; };       // LL, RR, R vers L, L vers R
    struct CurveOf { FirBand band; std::vector<float> gain; };

    template <class F> void turn (int channels, F&& ask) noexcept
    {
        // le filtre demandé au bloc d'avant est prêt : son calcul a été étalé sur tout le bloc
        const int older = live; bool swapped = false; if (units > 0) { advance (units); live ^= 1; units = 0; swapped = true; }
        FirBand now[32]; const int count = (int) curves.size(); ask (now); bool changed = fresh;
        for (int b = 0; b < count; ++b) if (now[b] != curves[(size_t) b].band) { changed = true; auto& c = curves[(size_t) b]; c.band = now[b]; if (now[b].on) draw (c); }
        if (fresh) { begin (filters[live], channels); advance (units); units = 0; }

        head = (head + parts - 1) % parts;
        for (int c = 0; c < channels; ++c)
        {
            std::copy (input[c].begin(), input[c].end(), block.begin()); std::fill (block.begin() + 2 * B, block.end(), 0.0f); small->performRealOnlyForwardTransform (block.data(), true);
            std::memcpy (line[c].data() + head * (B + 1), block.data(), (size_t) (B + 1) * sizeof (C)); std::copy (input[c].begin() + B, input[c].end(), input[c].begin());
        }
        for (int c = 0; c < channels; ++c)
        {
            render (filters[live], c, channels); std::copy (block.begin() + B, block.begin() + 2 * B, output[c].begin());
            if (swapped) { render (filters[older], c, channels); for (int i = 0; i < B; ++i) { const float w = (i + 0.5f) / (float) B; output[c][(size_t) i] = block[(size_t) (B + i)] + w * (output[c][(size_t) i] - block[(size_t) (B + i)]); } }
        }
        if (changed && ! fresh) begin (filters[live ^ 1], channels); fresh = false;
    }
    void render (const Filter& f, int c, int channels) noexcept
    {
        auto& a = acc[0]; std::fill (a.begin(), a.end(), C()); add (a, line[c], f.h[f.same ? 0 : c]); if (f.cross && channels > 1) add (a, line[1 - c], f.h[2 + c]);
        std::memcpy (block.data(), a.data(), (size_t) (B + 1) * sizeof (C)); std::fill (block.begin() + 2 * (B + 1), block.end(), 0.0f); small->performRealOnlyInverseTransform (block.data());
    }
    void add (std::vector<C>& to, const std::vector<C>& x, const std::vector<C>& h) noexcept
    {
        float* o = reinterpret_cast<float*> (to.data()); const int n = 2 * (B + 1);
        for (int p = 0; p < parts; ++p)
        {
            const float *a = reinterpret_cast<const float*> (x.data() + ((head + p) % parts) * (B + 1)), *b = reinterpret_cast<const float*> (h.data() + p * (B + 1));
            for (int i = 0; i < n; i += 2) { o[i] += a[i] * b[i] - a[i + 1] * b[i + 1]; o[i + 1] += a[i] * b[i + 1] + a[i + 1] * b[i]; }
        }
    }
    void draw (CurveOf& c) noexcept      // l'amplitude analogique au carré, sur la grille
    {
        const auto k = shapes::build (c.band.type, c.band.freq, c.band.gain, c.band.q, c.band.slope, fs); auto& p = powers; std::fill (p.begin(), p.end(), k.gain * k.gain); const double inv = 1 / (k.f0 * k.f0);
        for (int j = 0; j < k.n; ++j)
        {
            const auto& s = k.s[(size_t) j]; const double n0 = s.n[0] * s.n[0], n1 = (s.n[1] * s.n[1] - 2 * s.n[0] * s.n[2]) * inv, n2 = s.n[2] * s.n[2] * inv * inv, d0 = s.d[0] * s.d[0], d1 = (s.d[1] * s.d[1] - 2 * s.d[0] * s.d[2]) * inv, d2 = s.d[2] * s.d[2] * inv * inv;
            for (int i = 0; i < kGrid; ++i) { const double w = squares[(size_t) i]; p[(size_t) i] *= (n0 + w * (n1 + w * n2)) / (d0 + w * (d1 + w * d2)); }
        }
        for (int i = 0; i < kGrid; ++i) c.gain[(size_t) i] = (float) std::sqrt (std::max (0.0, p[(size_t) i]));
    }
    void begin (Filter& f, int channels) noexcept
    {
        // l'amplitude de L, R, M, S ; puis la matrice
        bool used[4] {}; for (auto& t : total) std::fill (t.begin(), t.end(), 1.0f);
        for (const auto& c : curves) if (c.band.on)
        {
            auto put = [&] (int k) { used[k] = true; for (int i = 0; i < kGrid; ++i) total[k][(size_t) i] *= c.gain[(size_t) i]; };
            switch ((Channel) c.band.channel) { case Channel::left: put (0); break; case Channel::right: put (1); break; case Channel::mid: put (2); break; case Channel::side: put (3); break; case Channel::stereo: default: put (0); put (1); break; }
        }
        const bool sides = channels > 1 && (used[2] || used[3]); f.cross = sides; f.same = channels < 2 || total[0] == total[1];
        jobs = 0; auto add = [&] (std::vector<C>& h, int side, float sign) { job[jobs++] = { &h, side, sides, sign }; };
        add (f.h[0], 0, 1); if (! f.same) add (f.h[1], 1, 1); if (sides) { add (f.h[2], 1, -1); if (! f.same) add (f.h[3], 0, -1); } target = &f;
        for (int i = jobs; i < 4; ++i) job[i] = {}; done = 0; units = ((jobs + 1) / 2) * (kInverse + (jobs == 1 ? parts / 2 : parts));
    }
    /** Le calcul du filtre, par petits morceaux : deux réponses à la fois dans une même transformée complexe. */
    void advance (int until) noexcept
    {
        const int each = kInverse + (jobs == 1 ? parts / 2 : parts);
        while (done < juce::jmin (until, units))
        {
            const int pair = done / each, step = done % each; const auto &a = job[2 * pair], &b = job[2 * pair + 1];
            if (step < kInverse) { if (step == 0) inverse (a, b); ++done; continue; }
            const int p = step - kInverse; if (b.to != nullptr) both (p, false, *a.to, p, *b.to, p); else both (2 * p, true, *a.to, 2 * p, *a.to, 2 * p + 1); ++done;
            if (done == units && target->cross && target->same) target->h[3] = target->h[2];
        }
    }
    struct Job { std::vector<C>* to = nullptr; int side = 0; bool sides = false; float sign = 1; };
    void inverse (const Job& a, const Job& b) noexcept
    {
        const int M = 2 * taps; auto value = [&] (const Job& j, int i) { if (j.to == nullptr) return 0.0f; const auto k = (size_t) index[(size_t) i]; const float f = frac[(size_t) i]; auto read = [&] (const std::vector<float>& t) { return t[k] + f * (t[k + 1] - t[k]); }; float v = read (total[j.side]); if (j.sides) v *= 0.5f * (read (total[2]) + j.sign * read (total[3])); return (i & 1) ? -v : v; };      // le signe alterné centre la réponse
        for (int i = 0; i <= taps; ++i) { const C v (value (a, i), value (b, i)); from[(size_t) i] = v; if (i > 0 && i < taps) from[(size_t) (M - i)] = v; } big->perform (from.data(), to.data(), true);
    }
    void both (int p, bool next, std::vector<C>& h1, int p1, std::vector<C>& h2, int p2) noexcept
    {
        const int N = 2 * B, off = taps - taps / 2;
        for (int i = 0; i < B; ++i) { const int n = p * B + i; const C v = to[(size_t) (n + off)]; bitA[(size_t) i] = next ? C (v.real() * window[(size_t) n], to[(size_t) (n + B + off)].real() * window[(size_t) (n + B)]) : v * window[(size_t) n]; } std::fill (bitA.begin() + B, bitA.end(), C());
        small->perform (bitA.data(), bitB.data(), false); C *o1 = h1.data() + p1 * (B + 1), *o2 = h2.data() + p2 * (B + 1);
        for (int k = 0; k <= B; ++k) { const C z = bitB[(size_t) k], y = std::conj (bitB[(size_t) ((N - k) & (N - 1))]), d = z - y; o1[k] = 0.5f * (z + y); o2[k] = C (0.5f * d.imag(), -0.5f * d.real()); }
    }

    static constexpr int kInverse = 8; Job job[4]; int jobs = 0, units = 0, done = 0; Filter* target = nullptr; std::vector<C> from, to, bitA, bitB;
    double fs = 48000; int taps = 8192, B = 512, parts = 16, at = 0, head = 0, live = 0; bool fresh = true;
    std::unique_ptr<juce::dsp::FFT> big, small; std::vector<CurveOf> curves; std::vector<double> powers, squares; std::vector<float> total[4], frac, window, block, input[2], output[2]; std::vector<int> index; Filter filters[2]; std::vector<C> line[2], acc[1];
};

/*  LES FILTRES LONGS : NATURAL PHASE (celui de l'EQ d'origine), et la phase linéaire en Very High (32768, exactement celui de
    l'EQ d'origine) et Maximum (65536). Calculés sur un fil à part, passés en fondu ; les bandes dynamiques restent hors du filtre. */
class LongStage : private juce::Thread
{
public:
    enum Kind { natural, veryHigh, maximum };
    LongStage() : juce::Thread ("ONIRIQUE EQ FIR") {}
    ~LongStage() override { stopThread (3000); }
    static int factor (double fs) noexcept { return fs > 120000.0 ? 4 : fs > 60000.0 ? 2 : 1; }
    static int tapsFor (Kind k, double fs) noexcept { return (k == natural ? 16384 : k == veryHigh ? 32768 : 65536) * factor (fs); }
    static int latencyFor (Kind k, double fs) noexcept { return k == natural ? 0 : tapsFor (k, fs) / 2; }

    void prepare (Kind k, double sampleRate, int maxBlock, int channelsIn, const std::vector<FirBand>& bands)
    {
        stopThread (3000); kind = k; fs = sampleRate; channels = channelsIn; taps = tapsFor (k, fs); { const juce::SpinLock::ScopedLockType sl (lock); pending = bands; } sent = bands; dirty.store (false);
        const juce::dsp::ProcessSpec spec { fs, (juce::uint32) juce::jmax (1, maxBlock), (juce::uint32) channels }; swap.setSize (2, juce::jmax (1, maxBlock)); crossed = needsCross (bands); load (bands); straight.prepare (spec); across.prepare (spec); straight.reset(); across.reset(); startThread (juce::Thread::Priority::normal);
    }
    void release() { stopThread (3000); }
    int getTaps() const noexcept { return taps; }
    void setBands (const std::vector<FirBand>& b) noexcept
    {
        if (b == sent) return; const juce::SpinLock::ScopedTryLockType sl (lock); if (! sl.isLocked()) return;
        std::copy (b.begin(), b.end(), pending.begin()); std::copy (b.begin(), b.end(), sent.begin()); dirty.store (true, std::memory_order_release);
    }
    void process (float* const* x, int n) noexcept
    {
        const bool cross = channels > 1 && crossed.load (std::memory_order_acquire); if (cross) { swap.copyFrom (0, 0, x[1], n); swap.copyFrom (1, 0, x[0], n); }
        juce::dsp::AudioBlock<float> b (x, (size_t) channels, (size_t) n); juce::dsp::ProcessContextReplacing<float> ctx (b); straight.process (ctx);
        if (cross) { juce::dsp::AudioBlock<float> s (swap.getArrayOfWritePointers(), 2, (size_t) n); juce::dsp::ProcessContextReplacing<float> cs (s); across.process (cs); b.add (s); }
    }
    /** Les réponses de ces réglages : [0] L et R directs, [1] les croisées. */
    void design (const std::vector<FirBand>& bands, juce::AudioBuffer<float>& direct, juce::AudioBuffer<float>& cross) const
    {
        const int N = taps, M = N * (kind == natural ? 8 : 4); juce::dsp::FFT fft (juce::roundToInt (std::log2 ((double) M))); using D = std::complex<double>;
        std::vector<D> h[4]; bool used[4] {}; for (const auto& b : bands) if (b.on) { switch ((Channel) b.channel) { case Channel::left: used[0] = true; break; case Channel::right: used[1] = true; break; case Channel::mid: used[2] = true; break; case Channel::side: used[3] = true; break; case Channel::stereo: default: break; } }
        const bool split = channels > 1 && (used[0] || used[1]), sides = channels > 1 && (used[2] || used[3]);
        for (int k = 0; k < 4; ++k)
        {
            if ((k == 1 && ! split) || (k > 1 && ! sides)) continue; h[k].assign ((size_t) M, D()); std::vector<Curve> c;
            for (const auto& b : bands) if (b.on && ((k < 2 && b.channel == 0) || b.channel == k + 1)) c.push_back (shapes::build (b.type, b.freq, b.gain, b.q, b.slope, fs));
            for (int i = 0; i <= M / 2; ++i) { const double hz = juce::jmax (fs * i / M, 1.0e-3); double a = 1; for (const auto& v : c) a *= std::abs (v.analog (hz)); h[k][(size_t) i] = a; }
            if (kind == natural) minimum (fft, h[k], M);
        }
        const auto& L = h[0]; const auto& R = split ? h[1] : h[0]; const int outs = split ? 2 : 1; direct.setSize (juce::jmax (1, channels), N); cross.setSize (2, sides ? N : 1); cross.clear();
        auto mix = [&] (const std::vector<D>& a, double sign) { if (! sides) return a; std::vector<D> r ((size_t) M); for (int i = 0; i <= M / 2; ++i) r[(size_t) i] = a[(size_t) i] * 0.5 * (h[2][(size_t) i] + sign * h[3][(size_t) i]); return r; };
        for (int o = 0; o < outs; ++o) time (fft, mix (o ? R : L, 1), M, N, direct.getWritePointer (o)); for (int o = outs; o < channels; ++o) direct.copyFrom (o, 0, direct, 0, 0, N);
        if (sides) { time (fft, mix (R, -1), M, N, cross.getWritePointer (0)); if (split) time (fft, mix (L, -1), M, N, cross.getWritePointer (1)); else cross.copyFrom (1, 0, cross, 0, 0, N); }
    }

private:
    static bool needsCross (const std::vector<FirBand>& b) noexcept { for (const auto& v : b) if (v.on && v.channel >= (int) Channel::mid) return true; return false; }
    static std::vector<double> inverse (juce::dsp::FFT& fft, const std::vector<std::complex<double>>& half, int M)
    {
        std::vector<std::complex<float>> in ((size_t) M), o ((size_t) M); for (int k = 0; k <= M / 2; ++k) in[(size_t) k] = std::complex<float> (half[(size_t) k]); for (int k = 1; k < M / 2; ++k) in[(size_t) (M - k)] = std::conj (in[(size_t) k]);
        fft.perform (in.data(), o.data(), true); std::vector<double> r ((size_t) M); for (int n = 0; n < M; ++n) r[(size_t) n] = o[(size_t) n].real(); return r;
    }
    static void minimum (juce::dsp::FFT& fft, std::vector<std::complex<double>>& H, int M)
    {
        std::vector<std::complex<double>> L ((size_t) M); for (int k = 0; k <= M / 2; ++k) L[(size_t) k] = std::log (std::max (1.0e-9, H[(size_t) k].real())); const auto c = inverse (fft, L, M);
        std::vector<std::complex<float>> in ((size_t) M), spec ((size_t) M); in[0] = (float) c[0]; for (int n = 1; n < M / 2; ++n) in[(size_t) n] = (float) (2.0 * c[(size_t) n]); in[(size_t) M / 2] = (float) c[(size_t) M / 2];
        fft.perform (in.data(), spec.data(), false); for (int k = 0; k <= M / 2; ++k) H[(size_t) k] = std::exp (std::complex<double> (spec[(size_t) k]));
    }
    void time (juce::dsp::FFT& fft, const std::vector<std::complex<double>>& H, int M, int N, float* out) const
    {
        const auto h = inverse (fft, H, M);
        if (kind != natural) { const double flat = 0.70; for (int n = 0; n < N; ++n) { const int m = n - N / 2; const double r = std::abs ((double) m) / (double) (N / 2), w = r <= flat ? 1.0 : 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (r - flat) / (1.0 - flat)); out[n] = (float) (h[(size_t) ((m + M) % M)] * w); } return; }
        const int fade = N / 8; for (int n = 0; n < N; ++n) { double w = 1.0; if (n >= N - fade) w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (double) (n - (N - fade)) / (double) fade); out[n] = (float) (h[(size_t) n] * w); }
    }
    void load (const std::vector<FirBand>& b)
    {
        juce::AudioBuffer<float> d, c; design (b, d, c); using Conv = juce::dsp::Convolution; const auto wide = channels > 1 ? Conv::Stereo::yes : Conv::Stereo::no;
        straight.loadImpulseResponse (std::move (d), fs, wide, Conv::Trim::no, Conv::Normalise::no);
        if (channels > 1 && (needsCross (b) || crossed.load())) { across.loadImpulseResponse (std::move (c), fs, wide, Conv::Trim::no, Conv::Normalise::no); crossed.store (true, std::memory_order_release); }
    }
    void run() override
    {
        std::vector<FirBand> b (pending.size());
        while (! threadShouldExit()) { wait (8); if (! dirty.exchange (false, std::memory_order_acquire)) continue; { const juce::SpinLock::ScopedLockType sl (lock); b = pending; } load (b); }
    }
    juce::dsp::Convolution straight { juce::dsp::Convolution::NonUniform { 512 } }, across { juce::dsp::Convolution::NonUniform { 512 } }; juce::AudioBuffer<float> swap;
    Kind kind = natural; double fs = 48000; int taps = 16384, channels = 2; juce::SpinLock lock; std::vector<FirBand> pending, sent; std::atomic<bool> dirty { false }, crossed { false };
};
} // namespace onirique
