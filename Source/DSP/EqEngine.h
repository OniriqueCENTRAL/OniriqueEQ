#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "ParametricEQ.h"
#include "FirEQ.h"
#include "PitchTracker.h"
#include "Common.h"

namespace onirique
{
/*  ONIRIQUE EQ : le chemin audio.

    entrée -> [ ZERO LATENCY : 8 bandes IIR appariées à l'analogique (ParametricEQ, le même EQ que la VOCALBOX)
              | NATURAL / LINEAR PHASE : FIR (bandes statiques) puis IIR (bandes dynamiques seulement) ]
           -> écoute d'une bande (casque) -> EQ ON / BYPASS en fondu (signal direct aligné sur la latence) -> OUTPUT

    Le mode change la latence : il est choisi dans prepare() (l'hôte arrête l'audio le temps du changement), puis le
    son revient en fondu (20 ms). Tout le reste se règle en temps réel, sans clic.

    FOLLOW (par bande) : la bande se place sur la fondamentale de la voix (ou F0 / 2, ou une harmonique) et la suit,
    note après note (PitchTracker, sur l'entrée : en NATURAL / LINEAR PHASE, la latence du FIR sert d'anticipation).
    Son GAIN et son RANGE ne s'appliquent que quand la voix chante une note (souffles, consonnes, silences : la bande
    s'efface en douceur, sa fréquence reste sur la dernière note). En SIDECHAIN EXT, elle suit la voix de l'entrée
    sidechain (creuser la fondamentale de la voix dans la prod, pendant qu'elle chante). Ces bandes restent en IIR.
*/
class EqEngine
{
public:
    using Bands = FirEQ::Bands;

    struct Params
    {
        Bands bands {};
        bool eqOn = true, bypass = false;
        bool listen = false; int listenBand = 2;
        float outputDb = 0.0f;
    };

    void prepare (int phaseMode, double sampleRate, int maxBlock, int numChannels, const Params& p)
    {
        mode = juce::jlimit (0, 2, phaseMode);
        fs = sampleRate;
        trackIn.prepare (fs);
        trackSc.prepare (fs);
        voicingIn = voicingSc = 0.0f;
        clock = 0; histWrite = 0; histCount = 0;
        for (int b = 0; b < ParametricEQ::kBands; ++b) liveFreq[(size_t) b].store (p.bands[(size_t) b].freq, std::memory_order_relaxed);
        iir.prepare (fs);
        iir.setBands (iirBands (p.bands), true);
        if (mode != 0)
            fir.prepare (mode == 2 ? FirEQ::linearPhase : FirEQ::naturalPhase, fs, maxBlock, numChannels, p.bands);
        else
            fir.release();
        latency = mode == 0 ? 0 : fir.getLatency();
        for (auto& d : dryDelay) d.prepare (latency);
        for (auto& d : scDelay) d.prepare (latency);   // le sidechain, retardé comme le son (FIR) : les bandes dynamiques restent calées
        scBuf.setSize (2, juce::jmax (1, maxBlock), false, true, true);
        dryBuf.setSize (2, juce::jmax (1, maxBlock), false, true, true);

        wetMix.reset (fs, 0.03);
        wetMix.setCurrentAndTargetValue (p.eqOn && ! p.bypass ? 1.0f : 0.0f);
        out.reset (fs, 0.03);
        out.setCurrentAndTargetValue (dbToGain (p.outputDb));
        fadeIn.reset (fs, 0.02);
        fadeIn.setCurrentAndTargetValue (0.0f);
        fadeIn.setTargetValue (1.0f);
        listenMix.reset (fs, 0.03);
        listenMix.setCurrentAndTargetValue (0.0f);
        listenA.reset(); listenB.reset();
        listenF = -1.0f;
    }

    void release() { fir.release(); }
    int getLatency() const noexcept { return latency; }
    int getMode() const noexcept { return mode; }
    int getFirTaps() const noexcept { return mode == 0 ? 0 : fir.getTaps(); }
    float getBandGainDb (int b) const noexcept { return iir.getBandGainDb (b); }
    /** La fréquence où est la bande en ce moment (FOLLOW : elle suit la voix), pour l'affichage. */
    float getBandFreq (int b) const noexcept { return liveFreq[(size_t) juce::jlimit (0, ParametricEQ::kBands - 1, b)].load (std::memory_order_relaxed); }
    /** La note chantée (Hz) et si la voix chante en ce moment : l'entrée (sc = false) ou le sidechain. */
    float getVoiceHz (bool sc) const noexcept { return (sc ? hzSc : hzIn).load (std::memory_order_relaxed); }
    bool isVoiced (bool sc) const noexcept { return (sc ? onSc : onIn).load (std::memory_order_relaxed); }

    // sc / scCh : l'entrée sidechain du plugin (nullptr s'il n'y en a pas), écoutée par les bandes dynamiques en mode EXT
    void process (juce::AudioBuffer<float>& buffer, const Params& p, const float* const* sc = nullptr, int scCh = 0) noexcept
    {
        const int numCh = juce::jmin (2, buffer.getNumChannels()), n = buffer.getNumSamples();
        if (n <= 0 || numCh <= 0) return;

        // FOLLOW : la fondamentale de la voix (l'entrée, ou le sidechain), puis les bandes qui la suivent
        const Bands bands = follow (p.bands, buffer, numCh, n, sc, scCh);
        iir.setBands (iirBands (bands), false);
        if (mode != 0) fir.setBands (bands);
        wetMix.setTargetValue (p.eqOn && ! p.bypass ? 1.0f : 0.0f);
        out.setTargetValue (dbToGain (p.outputDb));
        setListen (p, bands);

        // signal direct, aligné sur la latence du mode (bypass, EQ coupé, écoute)
        for (int c = 0; c < numCh; ++c)
        {
            const float* x = buffer.getReadPointer (c);
            float* d = dryBuf.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[i] = dryDelay[c].process (x[i]);
        }

        if (mode != 0)
        {
            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);
            fir.process (block);
        }
        // le sidechain aligné sur la latence du mode (en ZERO LATENCY, tel quel)
        const float* scPtr[2] { nullptr, nullptr };
        const int nSc = sc != nullptr ? juce::jmin (2, scCh) : 0;
        for (int c = 0; c < nSc; ++c)
        {
            float* d = scBuf.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[i] = scDelay[c].process (sc[c][i]);
            scPtr[c] = d;
        }
        iir.process (buffer.getArrayOfWritePointers(), numCh, n, nSc > 0 ? scPtr : nullptr, nSc);

        const bool listening = listenMix.isSmoothing() || listenMix.getTargetValue() > 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float w = wetMix.getNextValue(), g = out.getNextValue() * fadeIn.getNextValue();
            const float lm = listening ? listenMix.getNextValue() : 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                const float dry = dryBuf.getSample (c, i);
                float y = dry + w * (buffer.getSample (c, i) - dry);
                if (listening) y += lm * (listenGain * listenB.process (listenA.process (dry, c), c) - y);
                buffer.setSample (c, i, sanitize (y * g));
            }
        }
    }

private:
    // IIR : toutes les bandes en ZERO LATENCY ; en NATURAL / LINEAR PHASE, celles que le FIR ne fait pas (dynamiques, FOLLOW)
    Bands iirBands (const Bands& b) const noexcept
    {
        if (mode == 0) return b;
        Bands r = b;
        for (auto& x : r) x.on = x.on && ! FirEQ::inFir (x);
        return r;
    }

    /** Les bandes en FOLLOW placées sur la voix : la fréquence suit la note (gardée quand la voix s'arrête), le gain et
        le RANGE s'effacent quand elle ne chante pas (15 ms pour revenir, 80 ms pour partir). */
    Bands follow (const Bands& in, const juce::AudioBuffer<float>& buffer, int numCh, int n, const float* const* sc, int scCh) noexcept
    {
        bool wantIn = false, wantSc = false;
        for (const auto& b : in)
            if (b.on && b.follow > 0) { if (b.scExt && sc != nullptr && scCh > 0) wantSc = true; else wantIn = true; }
        auto glide = [this, n] (float& v, bool on)
        {
            const float tau = on ? 0.015f : 0.080f;
            v += (1.0f - std::exp (-(float) n / (tau * (float) fs))) * ((on ? 1.0f : 0.0f) - v);
        };
        if (wantIn)
        {
            const float* x[2] { buffer.getReadPointer (0), numCh > 1 ? buffer.getReadPointer (1) : nullptr };
            trackIn.process (x, numCh, n);
            glide (voicingIn, trackIn.isVoiced());
            hzIn.store (trackIn.f0(), std::memory_order_relaxed);
            onIn.store (trackIn.isVoiced(), std::memory_order_relaxed);
        }
        else { voicingIn = 0.0f; onIn.store (false, std::memory_order_relaxed); }
        if (wantSc)
        {
            trackSc.process (sc, juce::jmin (2, scCh), n);
            glide (voicingSc, trackSc.isVoiced());
            hzSc.store (trackSc.f0(), std::memory_order_relaxed);
            onSc.store (trackSc.isVoiced(), std::memory_order_relaxed);
        }
        else { voicingSc = 0.0f; onSc.store (false, std::memory_order_relaxed); }

        // en NATURAL / LINEAR PHASE, le son arrive aux bandes avec la latence du FIR : la note suivie est celle de ce
        // moment-là (l'analyse a elle-même ~12 ms de retard : c'est autant d'anticipation en moins)
        clock += n;
        hist[(size_t) histWrite] = { clock, trackIn.f0(), voicingIn, trackSc.f0(), voicingSc };
        histWrite = (histWrite + 1) % (int) hist.size();
        histCount = juce::jmin (histCount + 1, (int) hist.size());
        const juce::int64 lookBack = juce::jmax (0, latency - juce::roundToInt (0.012 * fs));
        Moment now = hist[(size_t) ((histWrite + (int) hist.size() - 1) % (int) hist.size())];
        if (lookBack > 0)
            for (int k = 1; k <= histCount; ++k)
            {
                const auto& h = hist[(size_t) ((histWrite + (int) hist.size() - k) % (int) hist.size())];
                now = h;
                if (h.at <= clock - lookBack) break;
            }

        Bands out = in;
        for (int i = 0; i < ParametricEQ::kBands; ++i)
        {
            auto& b = out[(size_t) i];
            if (b.on && b.follow > 0)
            {
                const bool useSc = b.scExt && sc != nullptr && scCh > 0;
                const float hz = useSc ? now.hzSc : now.hzIn, v = useSc ? now.vSc : now.vIn;
                if (hz > 0.0f) b.freq = juce::jlimit (20.0f, 20000.0f, hz * followMultiplierOf (b.follow));   // avant la 1re note : FREQ
                b.gainDb *= v;
                b.rangeDb *= v;
            }
            liveFreq[(size_t) i].store (b.freq, std::memory_order_relaxed);
        }
        return out;
    }

    static float followMultiplierOf (int index) noexcept
    {
        static const float m[9] { 0.0f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f };
        return m[juce::jlimit (0, 8, index)];
    }

    // écoute (casque) : la zone de la bande tenue, prise sur le signal d'entrée
    void setListen (const Params& p, const Bands& bands) noexcept
    {
        listenMix.setTargetValue (p.listen ? 1.0f : 0.0f);
        const auto& b = bands[(size_t) juce::jlimit (0, ParametricEQ::kBands - 1, p.listenBand)];
        if (b.freq == listenF && b.q == listenQ && b.type == listenType) return;
        listenF = b.freq; listenQ = b.q; listenType = b.type;
        const double f = juce::jlimit (25.0, 0.45 * fs, (double) b.freq);
        listenGain = (b.type == ParametricEQ::bell || b.type == ParametricEQ::notch) ? 1.6f : 1.0f;   // une bande étroite paraît plus faible
        if (b.type == ParametricEQ::lowShelf || b.type == ParametricEQ::lowCut)
        { listenA.setCoeffs (BiquadCoeffs::lowpass (fs, f, 0.707)); listenB.setCoeffs (BiquadCoeffs::lowpass (fs, f, 0.707)); }
        else if (b.type == ParametricEQ::highShelf || b.type == ParametricEQ::highCut)
        { listenA.setCoeffs (BiquadCoeffs::highpass (fs, f, 0.707)); listenB.setCoeffs (BiquadCoeffs::highpass (fs, f, 0.707)); }
        else
        {
            const double q = juce::jlimit (0.5, 12.0, (double) b.q);
            listenA.setCoeffs (BiquadCoeffs::bandpass (fs, f, q)); listenB.setCoeffs (BiquadCoeffs::bandpass (fs, f, q));
        }
    }

    ParametricEQ iir;
    FirEQ fir;
    int mode = 0, latency = 0;
    double fs = 48000.0;
    DelayLine dryDelay[2], scDelay[2];
    juce::AudioBuffer<float> dryBuf, scBuf;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> wetMix, out, fadeIn, listenMix;
    Biquad listenA, listenB;
    PitchTracker trackIn, trackSc;
    struct Moment { juce::int64 at = 0; float hzIn = 0.0f, vIn = 0.0f, hzSc = 0.0f, vSc = 0.0f; };
    std::array<Moment, 1024> hist {};          // la note suivie, bloc après bloc (assez pour la latence du FIR)
    juce::int64 clock = 0;
    int histWrite = 0, histCount = 0;
    float voicingIn = 0.0f, voicingSc = 0.0f;
    std::array<std::atomic<float>, ParametricEQ::kBands> liveFreq {};
    std::atomic<float> hzIn { 0.0f }, hzSc { 0.0f };
    std::atomic<bool> onIn { false }, onSc { false };
    float listenF = -1.0f, listenQ = -1.0f, listenGain = 1.0f;
    int listenType = -1;
};
} // namespace onirique
