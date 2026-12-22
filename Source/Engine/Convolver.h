#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>
#include "Fft.h"

namespace onirique
{
/*  CONVOLUTION SANS RETARD pour les longs filtres (Natural Phase, Very High, Maximum).

    Deux tailles de blocs : les premiers points du filtre par petits blocs de 64, tout le reste par grands blocs de 1024.
    Le petit bloc en cours est recalculé à chaque appel : le son sort tout de suite, quelle que soit la taille des blocs du DAW.
    Un nouveau filtre arrive préparé par un autre fil ; il entre en fondu sur un grand bloc. Les spectres de l'entrée servent aux
    deux filtres. Rien n'est alloué ni attendu pendant que le son joue. */
class Convolver
{
public:
    using C = std::complex<float>;
    static constexpr int kSmall = 64;

    /** Un filtre prêt à jouer : [0] L vers L, [1] R vers R, [2] R vers L, [3] L vers R. */
    struct Filter { std::vector<C> head[4], tail[4]; bool cross = false, twin = true; };

    ~Convolver() { clear(); }
    void prepare (int length, int large, int channelsIn)
    {
        clear(); taps = length; B = large; channels = channelsIn; heads = B / kSmall; tails = juce::jmax (0, (taps - B + B - 1) / B); little = std::make_unique<Fft> (order (2 * kSmall)); big = std::make_unique<Fft> (order (2 * B));
        for (int c = 0; c < 2; ++c) { inA[c].assign (2 * kSmall, 0.0f); lineA[c].assign ((size_t) (heads * (kSmall + 1)), C()); inB[c].assign ((size_t) B * 2, 0.0f); lineB[c].assign ((size_t) (juce::jmax (1, tails) * (B + 1)), C()); for (int f = 0; f < 2; ++f) { rest[f][c].assign (kSmall + 1, C()); late[f][c].assign ((size_t) B, 0.0f); } }
        work.assign ((size_t) B * 2 + 2, 0.0f); sum.assign ((size_t) B + 1, C()); at = headA = headB = atB = 0; fade = false; begun = false;
    }
    /** Prépare un filtre. À appeler hors du fil audio. direct et cross : un canal (le même des deux côtés) ou deux. */
    std::unique_ptr<Filter> make (const juce::AudioBuffer<float>& direct, const juce::AudioBuffer<float>* cross) const
    {
        auto f = std::make_unique<Filter>(); f->cross = cross != nullptr && channels > 1; f->twin = direct.getNumChannels() < 2; Fft a (order (2 * kSmall)), b (order (2 * B)); std::vector<float> w ((size_t) B * 2 + 2);
        for (int r = 0; r < 4; ++r)
        {
            if ((r == 1 && f->twin) || (r > 1 && ! f->cross)) continue; const auto& from = r < 2 ? direct : *cross; const int ch = juce::jmin (r & 1, from.getNumChannels() - 1), n = juce::jmin (taps, from.getNumSamples()); const float* h = from.getReadPointer (ch);
            auto cut = [&] (Fft& fft, int size, int start, C* to) { std::fill (w.begin(), w.end(), 0.0f); for (int i = 0; i < size && start + i < n; ++i) w[(size_t) i] = h[start + i]; fft.performRealOnlyForwardTransform (w.data(), true); std::memcpy (to, w.data(), sizeof (C) * (size_t) (size + 1)); };
            f->head[r].resize ((size_t) (heads * (kSmall + 1))); f->tail[r].resize ((size_t) (tails * (B + 1)));
            for (int p = 0; p < heads; ++p) cut (a, kSmall, p * kSmall, f->head[r].data() + p * (kSmall + 1)); for (int p = 0; p < tails; ++p) cut (b, B, B + p * B, f->tail[r].data() + p * (B + 1));
        }
        return f;
    }
    /** Le filtre de départ : tout de suite, sans fondu. À appeler avant que le son joue. */
    void start (std::unique_ptr<Filter> f) { delete now; now = f.release(); }
    /** Le filtre suivant, donné par l'autre fil ; il remplace celui qui attendait. */
    void send (std::unique_ptr<Filter> f) { delete waiting.exchange (f.release(), std::memory_order_acq_rel); }
    /** L'autre fil rend la mémoire du filtre qui ne sert plus. */
    void sweep() { delete used.exchange (nullptr, std::memory_order_acq_rel); }

    void process (float* const* x, int n) noexcept
    {
        if (now == nullptr) return; if (! begun) { begun = true; pile(); }
        for (int i = 0; i < n;)
        {
            const int m = juce::jmin (n - i, kSmall - at); small (x, i, m); at += m; atB += m; i += m;
            if (at < kSmall) continue;
            at = 0; for (int c = 0; c < channels; ++c) { std::copy (inA[c].begin() + kSmall, inA[c].end(), inA[c].begin()); std::fill (inA[c].begin() + kSmall, inA[c].end(), 0.0f); } if (--headA < 0) headA = heads - 1;
            if (atB >= B) { atB = 0; large(); } pile();
        }
    }

private:
    static int order (int n) noexcept { int o = 0; while ((1 << o) < n) ++o; return o; }
    void clear() { delete waiting.exchange (nullptr); delete used.exchange (nullptr); delete now; delete next; now = next = nullptr; }
    /** Ce que donnent toutes les parties d'un filtre, pour une sortie. */
    void gather (C* to, const Filter& f, bool tail, int out, int first, int parts, int size) const noexcept
    {
        std::fill (to, to + size + 1, C()); const auto* lines = tail ? lineB : lineA; const int start = tail ? headB : headA;
        auto route = [&] (const std::vector<C>& h, const std::vector<C>& line) { for (int p = first; p < parts; ++p) { int q = start + p; if (q >= parts) q -= parts; addProduct (to, line.data() + q * (size + 1), h.data() + p * (size + 1), size + 1); } };
        const auto* h = tail ? f.tail : f.head; route (h[f.twin ? 0 : out], lines[out]); if (f.cross) route (h[2 + out], lines[1 - out]);
    }
    /** Au début d'un petit bloc : les petits blocs passés ne changeront plus, on les additionne une fois pour toutes. */
    void pile() noexcept { for (int c = 0; c < channels; ++c) { gather (rest[0][c].data(), *now, false, c, 1, heads, kSmall); if (fade) gather (rest[1][c].data(), *next, false, c, 1, heads, kSmall); } }
    void small (float* const* x, int i, int m) noexcept
    {
        for (int c = 0; c < channels; ++c)
        {
            std::copy (x[c] + i, x[c] + i + m, inA[c].begin() + kSmall + at); std::copy (x[c] + i, x[c] + i + m, inB[c].begin() + B + atB);
            std::copy (inA[c].begin(), inA[c].end(), work.begin()); little->performRealOnlyForwardTransform (work.data(), true); std::memcpy (lineA[c].data() + headA * (kSmall + 1), work.data(), sizeof (C) * (kSmall + 1));
        }
        for (int c = 0; c < channels; ++c) for (int k = 0; k < (fade ? 2 : 1); ++k)
        {
            const auto& f = k ? *next : *now; std::copy (rest[k][c].begin(), rest[k][c].end(), sum.begin()); addProduct (sum.data(), lineA[c].data() + headA * (kSmall + 1), f.head[f.twin ? 0 : c].data(), kSmall + 1); if (f.cross) addProduct (sum.data(), lineA[1 - c].data() + headA * (kSmall + 1), f.head[2 + c].data(), kSmall + 1);
            std::memcpy (work.data(), sum.data(), sizeof (C) * (kSmall + 1)); little->performRealOnlyInverseTransform (work.data()); const float *a = work.data() + kSmall + at, *b = late[k][c].data() + atB; float* o = x[c] + i;
            if (! fade) for (int j = 0; j < m; ++j) o[j] = a[j] + b[j];
            else { const float step = 1.0f / (float) B; for (int j = 0; j < m; ++j) { const float t = (float) (atB + j + 1) * step, v = a[j] + b[j]; o[j] = k == 0 ? (1 - t) * v : o[j] + t * v; } }
        }
    }
    /** Un grand bloc est plein : son spectre, et ce que la suite du filtre jouera pendant le prochain. C'est aussi là qu'un filtre change. */
    void large() noexcept
    {
        if (fade) { used.store (now, std::memory_order_release); now = next; next = nullptr; fade = false; }
        if (used.load (std::memory_order_acquire) == nullptr) { next = waiting.exchange (nullptr, std::memory_order_acq_rel); fade = next != nullptr; }
        if (tails > 0 && --headB < 0) headB = tails - 1;
        for (int c = 0; c < channels; ++c)
        {
            std::copy (inB[c].begin(), inB[c].end(), work.begin()); if (tails > 0) { big->performRealOnlyForwardTransform (work.data(), true); std::memcpy (lineB[c].data() + headB * (B + 1), work.data(), sizeof (C) * (size_t) (B + 1)); } std::copy (inB[c].begin() + B, inB[c].end(), inB[c].begin());
        }
        if (tails > 0) for (int c = 0; c < channels; ++c) for (int k = 0; k < (fade ? 2 : 1); ++k) { gather (sum.data(), k ? *next : *now, true, c, 0, tails, B); std::memcpy (work.data(), sum.data(), sizeof (C) * (size_t) (B + 1)); big->performRealOnlyInverseTransform (work.data()); std::copy (work.begin() + B, work.begin() + 2 * B, late[k][c].begin()); }
    }

    int taps = 0, B = 1024, channels = 2, heads = 16, tails = 0, at = 0, atB = 0, headA = 0, headB = 0; bool fade = false, begun = false; std::unique_ptr<Fft> little, big;
    std::vector<float> inA[2], inB[2], late[2][2], work; std::vector<C> lineA[2], lineB[2], rest[2][2], sum; Filter *now = nullptr, *next = nullptr; std::atomic<Filter*> waiting { nullptr }, used { nullptr };
};
} // namespace onirique
