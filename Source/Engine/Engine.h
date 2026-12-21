#pragma once

#include "Band.h"
#include "Layers.h"
#include "Linear.h"
#include "Pitch.h"
#include "../DSP/PitchTracker.h"
#include "../DSP/SpectrumTap.h"

namespace onirique
{
constexpr int kBands = 24;

/** Ce qu'on écoute : une seule chose à la fois. */
struct Monitor
{
    enum Kind { none, solo, bandDelta, globalDelta, channelListen, splitListen, sidechainListen };
    int kind = none, band = 0, what = 0;           // what : canal (channelListen) ou couche (splitListen : 1 TRANSIENT, 2 BODY)
    float hz = 0, q = 0;                           // écoute en balayage (Hold to Listen) : 0 = la bande telle quelle
    bool operator== (const Monitor& o) const noexcept { return kind == o.kind && band == o.band && what == o.what && hz == o.hz && q == o.q; }
};

struct EngineSettings
{
    std::array<BandSettings, kBands> bands;
    int phase = 0, quality = 1;                    // 0 Zero Latency, 1 Natural, 2 Linear ; Low .. Maximum
    SplitSettings split; bool hq = false, autoGain = false, spectralLinear = false, on = true, bypass = false, soft = true; float output = 0, sensitivity = 50; int root = 0, scale = 0, custom = 4095;
    Monitor monitor;
};

/** Ce qui fixe le retard : si cela change, le moteur se reprépare. */
struct Plan
{
    int phase = 0, quality = 1; bool track = false, spectral = false, split = false; int hqNormal = 0, hqLayer = 0;
    bool operator== (const Plan& o) const noexcept { return phase == o.phase && quality == o.quality && track == o.track && spectral == o.spectral && split == o.split && hqNormal == o.hqNormal && hqLayer == o.hqLayer; }
    bool operator!= (const Plan& o) const noexcept { return ! (*this == o); }
    static Plan from (const EngineSettings& s) noexcept
    {
        Plan p; p.phase = s.phase; p.quality = s.phase == 2 ? s.quality : 0; int t = 0, b = 0;
        for (const auto& v : s.bands)
        {
            if (! v.used) continue; if (v.track && ! v.live) p.track = true; if (v.spectral && shapes::hasGain (v.type) && ! v.track) p.spectral = true; const int l = v.layerNow(); if (l > 0) p.split = true;
            if (s.hq && v.saturates()) { if (l == 1) ++t; else if (l == 2) ++b; else ++p.hqNormal; }
        }
        if (s.monitor.kind == Monitor::splitListen || (s.monitor.kind == Monitor::channelListen && s.monitor.what > 4)) p.split = true;
        p.hqLayer = juce::jmax (t, b); return p;
    }
    int latency (double fs) const noexcept
    {
        int n = (hqNormal + hqLayer) * Saturator::kDelay; if (track) n += 2048 << rateOrder (fs); if (spectral) n += SpectralStage::latencyFor (fs); if (split) n += SplitStage::latencyFor (fs);
        if (phase == 2) n += quality < 3 ? LinearStage::latencyFor (quality, fs) : LongStage::latencyFor (quality == 3 ? LongStage::veryHigh : LongStage::maximum, fs);
        return n;
    }
};

/** AUTO GAIN : la différence de volume perçu entre l'entrée et la sortie (pondération K), mesurée puis tenue. */
class AutoGain
{
public:
    void prepare (double rate)
    {
        fs = rate; for (auto& c : k) { c[0].setCoeffs (BiquadCoeffs::highShelf (fs, 1681.0, 4.0, 0.707)); c[1].setCoeffs (BiquadCoeffs::highpass (fs, 38.0, 0.5)); c[0].reset(); c[1].reset(); } gain.reset (fs, 0.15); gain.setCurrentAndTargetValue (0.0f); restart();
    }
    void restart() noexcept { in = out = 0; heard = 0; block = 0; n = 0; bIn = bOut = 0; }
    /** Un réglage a bougé : l'estimation tirée de la courbe d'abord, puis la mesure. */
    void estimate (float db) noexcept { restart(); gain.setTargetValue (juce::jlimit (-18.0f, 12.0f, -db)); }
    void feed (const float* const* dry, const float* const* wet, int channels, int count) noexcept
    {
        const int size = (int) (0.1 * fs);
        for (int i = 0; i < count; ++i)
        {
            for (int c = 0; c < channels; ++c) { const float a = k[0][1].process (k[0][0].process (dry[c][i], c), c), b = k[1][1].process (k[1][0].process (wet[c][i], c), c); bIn += (double) a * a; bOut += (double) b * b; }
            if (++n < size) continue;
            const double a = bIn / n, b = bOut / n; n = 0; bIn = bOut = 0; if (a < 1e-7 || heard > 60) continue;      // sous -70 : rien à mesurer ; au bout de six secondes, le gain est tenu
            in += a; out += b; ++heard; if (heard < 4) continue;
            const float db = (float) (10 * std::log10 ((in + 1e-12) / (out + 1e-12))); if (std::abs (db - gain.getTargetValue()) > 0.08f) gain.setTargetValue (juce::jlimit (-18.0f, 12.0f, db));
        }
    }
    float next() noexcept { return gain.getNextValue(); }
    bool moving() const noexcept { return gain.isSmoothing(); }
    void skip (int count) noexcept { gain.skip (count); }
    float now() const noexcept { return gain.getCurrentValue(); }
private:
    double fs = 48000, in = 0, out = 0, bIn = 0, bOut = 0; int heard = 0, block = 0, n = 0; Biquad k[2][2]; juce::SmoothedValue<float> gain;
};

/*  LE MOTEUR.

    entrée -> [suivi de hauteur : 2048 d'avance] -> [spectral] -> [TRANSIENT | BODY, chacun ses bandes, puis la somme]
           -> [phase linéaire ou naturelle] -> bandes normales (stéréo, L, R, puis M, S) -> écoute -> AUTO GAIN, OUTPUT

    Les étages entre crochets n'existent (et ne retardent) que s'ils servent. Quand la liste change, le moteur se reprépare
    et le son revient en fondu. Tout le reste se règle en marche, sans clic. */
class Engine
{
public:
    void prepare (const Plan& p, double sampleRate, int maxBlock, int channelsIn, const EngineSettings& s)
    {
        plan = p; fs = sampleRate; channels = juce::jlimit (1, 2, channelsIn); maxN = juce::jmax (64, maxBlock); latency = plan.latency (fs); const int order = rateOrder (fs); stft = (plan.spectral ? SpectralStage::latencyFor (fs) : 0) + (plan.split ? SplitStage::latencyFor (fs) : 0);
        firLatency = plan.phase == 2 ? (plan.quality < 3 ? LinearStage::latencyFor (plan.quality, fs) : LongStage::latencyFor (plan.quality == 3 ? LongStage::veryHigh : LongStage::maximum, fs)) : 0; pitchLatency = plan.track ? 2048 << order : 0; layerLatency = plan.hqLayer * Saturator::kDelay;
        for (auto& b : bands) b.prepare (fs); liveIn.prepare (fs); liveSc.prepare (fs); preciseIn.prepare (fs); preciseSc.prepare (fs); for (auto& h : history) h = {}; for (auto& f : followers) f = {}; clock = 0;
        if (plan.spectral) spectral.prepare (fs, kBands); if (plan.split) split.prepare (fs); if (plan.phase == 2 && plan.quality < 3) linear.prepare (fs, plan.quality, kBands);
        fir.assign (kBands, {}); gains.assign (kBands, {}); hopCount = 0; collect (s, fir);
        if (plan.phase == 1 || (plan.phase == 2 && plan.quality >= 3)) { if (! longer) longer = std::make_unique<LongStage>(); longer->prepare (plan.phase == 1 ? LongStage::natural : plan.quality == 3 ? LongStage::veryHigh : LongStage::maximum, fs, maxN, channels, fir); } else if (longer) longer->release();
        for (auto& d : dryDelay) d.prepare (latency); for (auto& d : pitchDelay) d.prepare (pitchLatency); for (auto& d : scPitch) d.prepare (pitchLatency); for (auto& d : scStft) d.prepare (stft); for (auto& d : scRest) d.prepare (layerLatency + firLatency); for (auto& l : pad) for (auto& d : l) d.prepare (Saturator::kDelay * juce::jmax (1, plan.hqLayer));
        for (auto* b : { &dry, &sc, &scMid, &scEnd, &layerT, &tap, &tapDry, &aux }) b->setSize (2, maxN, false, true, true);
        for (int i = 0; i < kBands; ++i) { bands[(size_t) i].set (s.bands[(size_t) i], true, inFir (s.bands[(size_t) i])); liveFreq[(size_t) i].store (s.bands[(size_t) i].freq); }
        wet.reset (fs, 0.03); wet.setCurrentAndTargetValue (s.on && ! s.bypass ? 1.0f : 0.0f); out.reset (fs, 0.03); out.setCurrentAndTargetValue (dbToGain (s.output)); fade.reset (fs, 0.02); fade.setCurrentAndTargetValue (0.0f); fade.setTargetValue (1.0f); listen.reset (fs, 0.03); listen.setCurrentAndTargetValue (0.0f); spectrum = {}; autoGain.prepare (fs); autoWanted = false; curveKey = -1; monitor = {};
    }
    const Plan& getPlan() const noexcept { return plan; }
    int getLatency() const noexcept { return latency; }
    int channelCount() const noexcept { return channels; }

    void process (juce::AudioBuffer<float>& buffer, const EngineSettings& s, const float* const* key = nullptr, int keyChannels = 0) noexcept
    {
        const int total = buffer.getNumSamples(), ch = juce::jmin (channels, buffer.getNumChannels()); if (ch <= 0) return;
        for (int at = 0; at < total;)      // l'hôte peut dépasser la taille annoncée
        {
            const int n = juce::jmin (maxN, total - at); float* x[2] { buffer.getWritePointer (0, at), ch > 1 ? buffer.getWritePointer (1, at) : nullptr }; const float* k[2] { keyChannels > 0 ? key[0] + at : nullptr, keyChannels > 1 ? key[1] + at : keyChannels > 0 ? key[0] + at : nullptr };
            run (x, ch, n, s, k, keyChannels > 0 ? 2 : 0); at += n;
        }
    }

    // ---- ce que l'interface lit
    float bandGain (int b) const noexcept { return bands[(size_t) b].gainNow(); }
    float bandLevel (int b) const noexcept { return bands[(size_t) b].levelNow(); }
    float bandFreq (int b) const noexcept { return liveFreq[(size_t) b].load (std::memory_order_relaxed); }
    float bandHeat (int b) const noexcept { return bands[(size_t) b].sat.heat.load (std::memory_order_relaxed); }
    float note (bool external) const noexcept { return shownNote[external ? 1 : 0].load (std::memory_order_relaxed); }
    bool noteOn (bool external) const noexcept { return shownOn[external ? 1 : 0].load (std::memory_order_relaxed); }
    float autoGainDb() const noexcept { return shownAuto.load (std::memory_order_relaxed); }
    float splitStrength() const noexcept { return split.strength.load (std::memory_order_relaxed); }
    bool hasSpectral() const noexcept { return plan.spectral; }
    const SpectralStage::View& spectralView (int b) const noexcept { return spectral.view (b); }
    std::atomic<float> peak[2] {};
    SpectrumTap pre[2], post[2], side;
    /** Cette bande reste-t-elle sans latence, à côté du filtre à phase linéaire ? */
    static bool staysOut (const BandSettings& b, int phase, int quality) noexcept { return b.layerNow() != 0 || b.saturates() || (Shape) b.type == Shape::allPass || b.track || (b.broadband() && (phase == 1 || quality >= 3 || b.zeroLatency || b.classic)); }

private:
    bool inFir (const BandSettings& b) const noexcept { return plan.phase != 0 && ! staysOut (b, plan.phase, plan.quality); }
    void collect (const EngineSettings& s, std::vector<FirBand>& to) const noexcept
    {
        for (int i = 0; i < kBands; ++i) { const auto& b = s.bands[(size_t) i]; auto& f = to[(size_t) i]; f.on = b.active() && inFir (b); if (! f.on) continue; f.type = b.type; f.channel = channels > 1 ? b.channel : 0; f.freq = b.freq; f.gain = b.gain; f.q = b.q; f.slope = shapes::slopeFor (b.type, b.slope); }
    }

    // ---- la hauteur : quatre pistes (entrée / sidechain, précise / directe) et leur passé
    struct Moment { juce::int64 at = 0; float hz = 0; };
    struct History { std::array<Moment, 1024> m {}; int write = 0, count = 0; void push (juce::int64 t, float hz) noexcept { m[(size_t) write] = { t, hz }; write = (write + 1) & 1023; count = juce::jmin (count + 1, 1024); } float at (juce::int64 t) const noexcept { float hz = 0; for (int k = 1; k <= count; ++k) { const auto& v = m[(size_t) ((write + 1024 - k) & 1023)]; hz = v.hz; if (v.at <= t) break; } return hz; } };
    struct Follower { double log = 0; int snapped = -1; };

    void listenToPitch (const float* const* x, int ch, int n, const EngineSettings& s, const float* const* key, bool hasKey) noexcept
    {
        bool want[2][2] {}; for (const auto& b : s.bands) if (b.used && b.track) want[b.trackExt && hasKey ? 1 : 0][b.live ? 1 : 0] = true;      // [source][directe]
        const juce::int64 start = clock; clock += n;
        for (int src = 0; src < 2; ++src)
        {
            const float* const* in = src ? key : x; const int c = src ? 2 : ch; auto& live = src ? liveSc : liveIn; auto& precise = src ? preciseSc : preciseIn;
            if (want[src][1]) { live.process (in, c, n); history[src * 2 + 1].push (clock, live.f0()); }
            if (want[src][0]) for (int i = 0; i < n; ++i) { const float v = c > 1 ? 0.5f * (in[0][i] + in[1][i]) : in[0][i]; if (precise.push (v, s.sensitivity)) history[src * 2].push (start + i, precise.hz()); }
            const bool p = want[src][0]; shownOn[src].store (p ? precise.voiced() : want[src][1] && live.isVoiced(), std::memory_order_relaxed); shownNote[src].store (p ? precise.hz() : want[src][1] ? live.f0() : 0.0f, std::memory_order_relaxed);
        }
    }
    /** Où va la bande en ce moment (0 : elle garde FREQ). `behind` : le retard entre l'entrée et l'endroit où elle agit. */
    float target (const EngineSettings& s, int i, juce::int64 when, int behind, bool hasKey) noexcept
    {
        const auto& b = s.bands[(size_t) i]; const int src = b.trackExt && hasKey ? 1 : 0; const auto& h = history[src * 2 + (b.live ? 1 : 0)];
        const juce::int64 back = b.live ? juce::jmax (0, behind - juce::roundToInt (0.012 * fs)) : behind - pitchLatency; const float hz = h.at (when - back); if (hz <= 0) return 0;
        const double ratio = b.harmonic * std::pow (2.0, b.cents / 1200.0); auto& f = followers[(size_t) i]; double want = hz * ratio;
        if (b.snap)
        {
            const int notes = scales::notes (s.root, s.scale, s.custom); const bool own = b.snapBand; const double midi = 69 + 12 * std::log2 ((own ? want : (double) hz) / 440.0); double lo = 0, hi = 160;
            if (b.trackRange) { const double k = own ? 1.0 : ratio; lo = 69 + 12 * std::log2 (b.trackLow / k / 440.0); hi = 69 + 12 * std::log2 (b.trackHigh / k / 440.0); }
            const int n = scales::nearest (midi, notes, f.snapped, lo, hi); if (n < 0) return -1; f.snapped = n; want = 440.0 * std::pow (2.0, (n - 69) / 12.0) * (own ? 1.0 : ratio);
        }
        else f.snapped = -1;
        if (b.trackRange && (want < b.trackLow * 0.999 || want > b.trackHigh * 1.001)) return -1;      // hors de la fenêtre : elle attend sur place
        return (float) juce::jlimit (b.classic ? 20.0 : 10.0, b.classic ? 20000.0 : 30000.0, want);
    }

    void run (float* const* x, int ch, int n, const EngineSettings& s, const float* const* key, int keyChannels) noexcept
    {
        const bool hasKey = keyChannels > 0; listenToPitch (x, ch, n, s, key, hasKey);
        for (int c = 0; c < ch; ++c) { auto* d = dry.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] = dryDelay[c].process (x[c][i]); if (pitchLatency > 0) for (int i = 0; i < n; ++i) x[c][i] = pitchDelay[c].process (x[c][i]); }
        if (hasKey) for (int c = 0; c < 2; ++c) { auto *a = sc.getWritePointer (c), *b = scMid.getWritePointer (c), *e = scEnd.getWritePointer (c); for (int i = 0; i < n; ++i) { a[i] = scPitch[c].process (key[c][i]); b[i] = scStft[c].process (a[i]); e[i] = scRest[c].process (b[i]); } }
        const float *kA[2] { sc.getReadPointer (0), sc.getReadPointer (1) }, *kB[2] { scMid.getReadPointer (0), scMid.getReadPointer (1) }, *kC[2] { scEnd.getReadPointer (0), scEnd.getReadPointer (1) };
        chooseMonitor (s); const auto& m = monitor; const auto& mb = s.bands[(size_t) juce::jlimit (0, kBands - 1, m.band)]; const bool delta = m.kind == Monitor::bandDelta;
        const bool one = delta && mb.isSpectral(); if (delta) tap.clear (0, n); if (delta) tap.clear (juce::jmin (1, 1), 0, n);

        if (plan.spectral)
        {
            if (one) { focus = s.bands; for (int i = 0; i < kBands; ++i) if (i != m.band) focus[(size_t) i].on = false; for (int c = 0; c < ch; ++c) tapDry.copyFrom (c, 0, x[c], n); }
            spectral.process (x, ch, n, kA, hasKey ? 2 : 0, one ? focus.data() : s.bands.data(), kBands, s.spectralLinear || plan.phase == 2);
            if (one) for (int c = 0; c < ch; ++c) for (int i = 0; i < n; ++i) tap.setSample (c, i, x[c][i] - spectrum.line[c].process (tapDry.getSample (c, i), SpectralStage::latencyFor (fs)));
        }
        if (plan.split)
        {
            float* t[2] { layerT.getWritePointer (0), layerT.getWritePointer (1) }; split.process (x, t, ch, n, s.split); const int behind = pitchLatency + stft;
            if (m.kind == Monitor::solo && mb.layerNow() > 0) for (int c = 0; c < ch; ++c) aux.copyFrom (c, 0, mb.layerNow() == 1 ? t[c] : x[c], n);
            stage (t, ch, n, s, 1, kB, hasKey, behind); stage (x, ch, n, s, 2, kB, hasKey, behind); padTo (t, ch, n, s, 1); padTo (x, ch, n, s, 2);
            const int layer = m.kind == Monitor::splitListen ? m.what : m.kind == Monitor::channelListen && m.what > 4 ? m.what - 4 : 0;
            if (layer > 0) for (int c = 0; c < ch; ++c) tapDry.copyFrom (c, 0, layer == 1 ? t[c] : x[c], n);
            for (int c = 0; c < ch; ++c) juce::FloatVectorOperations::add (x[c], t[c], n);
        }
        if (plan.phase == 2 && plan.quality < 3) linearPhase (x, ch, n, s, kB, hasKey);
        else if (plan.phase != 0) { collect (s, fir); longer->setBands (fir); longer->process (x, n); }
        stage (x, ch, n, s, 0, kC, hasKey, pitchLatency + stft + layerLatency + firLatency);

        // une bande faite par la phase linéaire : sa différence se calcule à part, sur le son d'entrée
        if (delta && inFir (mb) && ! mb.isSpectral()) { for (int c = 0; c < ch; ++c) tap.copyFrom (c, 0, dry, c, 0, n); for (int c = 0; c < ch; ++c) tapDry.copyFrom (c, 0, dry, c, 0, n); auto b = mb; b.classic = false; spare.set (b, false, false); float* p[2] { tap.getWritePointer (0), tap.getWritePointer (1) }; spare.process (p, ch, n, kC, hasKey ? 2 : 0, false); for (int c = 0; c < ch; ++c) tap.addFrom (c, 0, tapDry, c, 0, n, -1.0f); }
        finish (x, ch, n, s, mb, kC, hasKey);
    }

    /** Les bandes d'une couche, dans l'ordre : stéréo, L, R, puis M et S. */
    void stage (float* const* x, int ch, int n, const EngineSettings& s, int layer, const float* const* key, bool hasKey, int behind) noexcept
    {
        bool moving = false; for (const auto& b : s.bands) if (b.used && b.track && ! (b.live && b.classic) && b.layerNow() == layer) moving = true;
        for (int i = 0; i < kBands; ++i)
        {
            const auto& b = s.bands[(size_t) i]; if (b.layerNow() != layer) continue; const bool away = inFir (b);
            if (b.used && b.track && b.live && b.classic) { auto v = b; const float f = target (s, i, clock, behind, hasKey); if (f > 0) v.freq = f; bands[(size_t) i].set (v, false, away); liveFreq[(size_t) i].store (v.freq, std::memory_order_relaxed); }
            else { bands[(size_t) i].set (b, false, away); if (! (b.used && b.track)) { liveFreq[(size_t) i].store (b.freq, std::memory_order_relaxed); followers[(size_t) i] = {}; } }
        }
        const int piece = moving ? 32 : n; const juce::int64 start = clock - n;
        for (int at = 0; at < n; at += piece)
        {
            const int len = juce::jmin (piece, n - at); float* p[2] { x[0] + at, ch > 1 ? x[1] + at : nullptr }; const float* k[2] { key[0] + at, key[1] + at };
            if (moving) for (int i = 0; i < kBands; ++i)
            {
                const auto& b = s.bands[(size_t) i]; if (! b.used || ! b.track || (b.live && b.classic) || b.layerNow() != layer) continue; auto& f = followers[(size_t) i]; const float hz = target (s, i, start + at + len, behind, hasKey);
                if (f.log == 0) f.log = std::log2 ((double) juce::jlimit (10.0f, 30000.0f, b.freq));
                if (hz > 0) { const double aim = std::log2 ((double) hz), tau = 0.25 * std::pow (0.008, b.speed * 0.01); f.log += (aim - f.log) * (1 - std::exp (-len / (tau * fs))); }
                const float now = (float) std::pow (2.0, f.log); bands[(size_t) i].follow (now); liveFreq[(size_t) i].store (now, std::memory_order_relaxed);
            }
            for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < kBands; ++i)
            {
                const auto& b = s.bands[(size_t) i]; if (b.layerNow() != layer || (pass == 0) != (b.channel < (int) Channel::mid)) continue; const bool watch = monitor.kind == Monitor::bandDelta && monitor.band == i && ! b.isSpectral() && ! inFir (b), late = s.hq && b.used && b.saturates();
                if (watch) for (int c = 0; c < ch; ++c) for (int j = 0; j < len; ++j) tapDry.setSample (c, at + j, late ? spectrum.line[c].process (p[c][j], Saturator::kDelay) : p[c][j]);
                bands[(size_t) i].process (p, ch, len, k, hasKey ? 2 : 0, s.hq);
                if (watch) for (int c = 0; c < ch; ++c) for (int j = 0; j < len; ++j) tap.setSample (c, at + j, p[c][j] - tapDry.getSample (c, at + j));
            }
        }
    }
    void padTo (float* const* x, int ch, int n, const EngineSettings& s, int layer) noexcept
    {
        int late = 0; if (s.hq) for (const auto& b : s.bands) if (b.used && b.saturates() && b.layerNow() == layer) ++late; const int missing = (plan.hqLayer - late) * Saturator::kDelay; if (missing <= 0) return;
        if (padded[layer - 1] != missing) { padded[layer - 1] = missing; for (auto& d : pad[layer - 1]) d.setLength (missing); } for (int c = 0; c < ch; ++c) for (int i = 0; i < n; ++i) x[c][i] = pad[layer - 1][c].process (x[c][i]);
    }
    void linearPhase (float* const* x, int ch, int n, const EngineSettings& s, const float* const* key, bool hasKey) noexcept
    {
        // les détecteurs écoutent le son avant le filtre ; leur gain attend que ce son-là arrive au milieu du filtre
        for (int i = 0; i < kBands; ++i) { const auto& b = s.bands[(size_t) i]; if (! b.active() || ! b.broadband() || ! inFir (b)) continue; bands[(size_t) i].set (b, false, true); if (b.scExt) bands[(size_t) i].listen (key, hasKey ? 2 : 0, n, true); else bands[(size_t) i].listen (const_cast<const float* const*> (x), ch, n, false); }
        linear.process (x, ch, n, [&] (FirBand* to)
        {
            collect (s, fir); ++hopCount; const int back = linear.getTaps() / 2 / linear.hop() - 1;      // le filtre demandé ici sert au bloc suivant
            for (int i = 0; i < kBands; ++i)
            {
                to[i] = fir[(size_t) i]; const auto& b = s.bands[(size_t) i]; auto& g = gains[(size_t) i]; const bool dyn = to[i].on && b.broadband(); const float now = dyn ? bands[(size_t) i].gainNow() - b.gain : 0.0f; g.v[(size_t) (hopCount & 31)] = now; if (! dyn) continue;
                const float was = g.v[(size_t) ((hopCount - back) & 31)]; to[i].gain = juce::jlimit (-24.0f, 24.0f, b.gain + 0.05f * std::round (was * 20.0f));
            }
        });
    }

    void chooseMonitor (const EngineSettings& s) noexcept
    {
        const bool on = s.monitor.kind != Monitor::none && ! s.bypass; if (on) { if (s.monitor.kind != monitor.kind || s.monitor.band != monitor.band) { spare.prepare (fs); soloKey = -1; } monitor = s.monitor; }
        listen.setTargetValue (on ? 1.0f : 0.0f); if (! on && ! listen.isSmoothing()) monitor = {};
    }
    void soloFilter (const BandSettings& b, float f, float q, bool scMode) noexcept
    {
        const bool wide = scMode && b.scFree; const float key = f + q * 11 + (float) b.type * 90001.0f + (wide ? b.scLow * 3 + b.scHigh : 0.0f); if (key == soloKey) return; soloKey = key; const double fc = juce::jlimit (25.0, 0.45 * fs, (double) f); const auto t = (Shape) b.type; soloGain = 1;
        if (wide) { soloA.setCoeffs (BiquadCoeffs::highpass (fs, juce::jlimit (10.0, 0.45 * fs, (double) b.scLow), 0.707)); soloB.setCoeffs (BiquadCoeffs::lowpass (fs, juce::jlimit (12.0, 0.45 * fs, (double) b.scHigh), 0.707)); }
        else if (t == Shape::lowShelf || t == Shape::lowCut) { soloA.setCoeffs (BiquadCoeffs::lowpass (fs, fc, 0.707)); soloB.setCoeffs (BiquadCoeffs::lowpass (fs, fc, 0.707)); }
        else if (t == Shape::highShelf || t == Shape::highCut) { soloA.setCoeffs (BiquadCoeffs::highpass (fs, fc, 0.707)); soloB.setCoeffs (BiquadCoeffs::highpass (fs, fc, 0.707)); }
        else { const double qq = juce::jlimit (0.5, 12.0, (double) q); soloGain = 1.6f; soloA.setCoeffs (BiquadCoeffs::bandpass (fs, fc, qq)); soloB.setCoeffs (BiquadCoeffs::bandpass (fs, fc, qq)); }
    }
    static void route (float& l, float& r, Channel c) noexcept { switch (c) { case Channel::left: r = 0; break; case Channel::right: l = 0; break; case Channel::mid: l = r = 0.5f * (l + r); break; case Channel::side: { const float s = 0.5f * (l - r); l = s; r = -s; break; } case Channel::stereo: default: break; } }

    void finish (float* const* x, int ch, int n, const EngineSettings& s, const BandSettings& mb, const float* const* key, bool hasKey) noexcept
    {
        const float* d[2] { dry.getReadPointer (0), dry.getReadPointer (1) }; const bool through = s.on && ! s.bypass; wet.setTargetValue (through ? 1.0f : 0.0f); out.setTargetValue (dbToGain (s.output));
        // AUTO GAIN : la courbe donne un premier chiffre, puis le son mesuré le corrige et le tient
        if (s.autoGain) { const float key2 = curveOf (s); if (! autoWanted || std::abs (key2 - curveKey) > 0.02f) { curveKey = key2; autoWanted = true; autoGain.estimate (key2); } if (through) autoGain.feed (d, x, ch, n); }
        else if (autoWanted) { autoWanted = false; autoGain.estimate (0); }
        const auto m = monitor; const bool listening = m.kind != Monitor::none && (listen.isSmoothing() || listen.getTargetValue() > 0); float* aux2[2] { aux.getWritePointer (0), aux.getWritePointer (1) };
        if (m.kind == Monitor::solo || m.kind == Monitor::sidechainListen) { const bool side = m.kind == Monitor::sidechainListen; const float f = m.hz > 0 ? m.hz : bands[(size_t) m.band].freqNow(), q = m.q > 0 ? m.q : mb.q; soloFilter (mb, f, q, side); for (int c = 0; c < ch; ++c) if (side || mb.layerNow() == 0 || ! plan.split) aux.copyFrom (c, 0, side && mb.scExt ? (hasKey ? key[c] : zeros (n)) : d[c], n); }

        const bool gaining = autoGain.moving(); for (int i = 0; i < n; ++i)
        {
            const float w = wet.getNextValue(), ag = (gaining || autoWanted || autoGain.now() != 0) ? autoGain.next() : 0.0f, g = out.getNextValue() * fade.getNextValue(), a = ag != 0 ? dbToGain (ag * w) : 1.0f, lm = listening ? listen.getNextValue() : 0.0f;
            float y[2] { d[0][i] + w * (x[0][i] - d[0][i]), ch > 1 ? d[1][i] + w * (x[1][i] - d[1][i]) : 0.0f }; const float clean[2] { y[0], y[1] }; y[0] *= a; y[1] *= a;
            if (listening)
            {
                float v[2] { 0, 0 };
                switch (m.kind)
                {
                    case Monitor::solo: case Monitor::sidechainListen: { float l = aux2[0][i], r = ch > 1 ? aux2[1][i] : l; const int from = m.kind == Monitor::solo || mb.scChannel == 0 ? (mb.scExt && m.kind != Monitor::solo ? 0 : mb.channel) : mb.scChannel - 1; if (ch > 1) route (l, r, (Channel) from); v[0] = soloGain * soloB.process (soloA.process (l, 0), 0); v[1] = soloGain * soloB.process (soloA.process (r, 1), 1); break; }
                    case Monitor::bandDelta: v[0] = tap.getSample (0, i); v[1] = tap.getSample (1, i); break;
                    case Monitor::globalDelta: v[0] = clean[0] - d[0][i]; v[1] = ch > 1 ? clean[1] - d[1][i] : 0; break;
                    case Monitor::channelListen: if (m.what > 4) { v[0] = tapDry.getSample (0, i) * a; v[1] = tapDry.getSample (1, i) * a; } else { v[0] = y[0]; v[1] = y[1]; if (ch > 1) route (v[0], v[1], (Channel) m.what); } break;
                    case Monitor::splitListen: v[0] = tapDry.getSample (0, i); v[1] = tapDry.getSample (1, i); break;
                    default: v[0] = y[0]; v[1] = y[1]; break;
                }
                y[0] += lm * (v[0] - y[0]); y[1] += lm * (v[1] - y[1]);
            }
            for (int c = 0; c < ch; ++c) x[c][i] = sanitize (y[c] * g);
        }
        shownAuto.store (autoGain.now(), std::memory_order_relaxed);
        for (int c = 0; c < ch; ++c) { pre[c].push (d[c], nullptr, n); post[c].push (x[c], nullptr, n); const auto r = juce::FloatVectorOperations::findMinAndMax (x[c], n); const float p = juce::jmax (std::abs (r.getStart()), std::abs (r.getEnd())); if (p > peak[c].load (std::memory_order_relaxed)) peak[c].store (p, std::memory_order_relaxed); }
        if (hasKey) side.push (key[0], key[1], n);
    }
    /** Le volume que la courbe ajoute à une musique ordinaire (spectre rose, pondéré par l'oreille), en dB. */
    float curveOf (const EngineSettings& s) noexcept
    {
        float key = 0; for (const auto& b : s.bands) if (b.active()) key += b.freq * 0.001f + b.gain * 3.1f + b.q * 7.7f + b.slope * 0.3f + (float) (b.type * 97 + b.channel * 31 + b.layer * 11) + (b.saturates() ? b.drive * 0.1f + 5 : 0) + (b.dynamic() ? b.range : 0); if (key == lastKey) return lastCurve; lastKey = key;
        double e = 0, w = 0; for (int i = 0; i < 24; ++i) { const double hz = 45 * std::pow (2.0, i * 8.4 / 23); double p = 1; for (const auto& b : s.bands) if (b.active()) { const double g = std::norm (shapes::build (b.type, b.freq, b.gain, b.q, b.slope, fs).analog (hz)); p *= b.channel == 0 && b.layerNow() == 0 ? g : std::pow (g, 0.35); } const double k = hz < 80 ? 0.4 : hz > 2500 ? 0.8 : 1; e += p * k; w += k; } lastCurve = (float) (10 * std::log10 (e / w + 1e-9)); return lastCurve;
    }
    const float* zeros (int n) noexcept { sc.clear (0, 0, n); return sc.getReadPointer (0); }

    struct Tap { struct Line { std::vector<float> b; int at = 0; float process (float v, int len) noexcept { if ((int) b.size() < 8192) return v; const float o = b[(size_t) ((at + 8192 - len) & 8191)]; b[(size_t) at] = v; at = (at + 1) & 8191; return o; } }; Line line[2]; Tap() { for (auto& l : line) l.b.assign (8192, 0.0f); } };
    struct Gains { std::array<float, 32> v {}; };

    Plan plan; double fs = 48000; int channels = 2, maxN = 512, latency = 0, stft = 0, firLatency = 0, pitchLatency = 0, layerLatency = 0; juce::int64 clock = 0; int hopCount = 0, padded[2] { -1, -1 };
    std::array<BandProcessor, kBands> bands; BandProcessor spare; std::array<BandSettings, kBands> focus; SpectralStage spectral; SplitStage split; LinearStage linear; std::unique_ptr<LongStage> longer; std::vector<FirBand> fir; std::vector<Gains> gains;
    PitchTracker liveIn, liveSc; PreciseTracker preciseIn, preciseSc; History history[4]; std::array<Follower, kBands> followers; std::array<std::atomic<float>, kBands> liveFreq {}; std::atomic<float> shownNote[2] {}, shownAuto { 0.0f }; std::atomic<bool> shownOn[2] {};
    DelayLine dryDelay[2], pitchDelay[2], scPitch[2], scStft[2], scRest[2], pad[2][2]; juce::AudioBuffer<float> dry, sc, scMid, scEnd, layerT, tap, tapDry, aux; Tap spectrum; juce::SmoothedValue<float> wet, out, fade, listen;
    AutoGain autoGain; bool autoWanted = false; float curveKey = -1, lastKey = -1, lastCurve = 0; Monitor monitor; Biquad soloA, soloB; float soloKey = -1, soloGain = 1;
};
} // namespace onirique
