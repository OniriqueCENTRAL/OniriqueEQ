#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Shapes.h"
#include "Saturation.h"

namespace onirique
{
enum class Channel { stereo, left, right, mid, side };
enum class Layer { normal, transient, body };

/** Tous les réglages d'une bande, en valeurs réelles. */
struct BandSettings
{
    bool used = false, on = true;
    int type = 0; float freq = 1000.0f, gain = 0.0f, q = 1.0f, slope = 12.0f; int channel = 0, layer = 0;
    // dynamique
    bool dyn = false, spectral = false, autoThr = true, transientFocus = false, zeroLatency = false;
    float thr = -45.0f, range = -6.0f, attack = 50.0f, release = 50.0f;
    float specThr = 12.0f, specAttack = 30.0f, specRelease = 30.0f, smoothness = 50.0f, selectivity = 50.0f;
    bool classic = false;                          // la dynamique de l'EQ d'avant le remaster : même seuil, mêmes temps, même son
    int scChannel = 0;                             // 0 : celui de la bande ; puis St, L, R, M, S
    bool scExt = false, scFree = false; float scLow = 200.0f, scHigh = 5000.0f;
    // saturation
    bool sat = false, satPost = false, drive2 = false; int style = 0; float drive = 20.0f, compansion = 25.0f;
    // suivi de hauteur
    bool track = false, live = false, trackExt = false, trackRange = false, snap = false, snapBand = false;
    int harmonic = 1; float cents = 0.0f, trackLow = 30.0f, trackHigh = 20000.0f, speed = 50.0f;

    bool active() const noexcept     { return used && on; }
    bool dynamic() const noexcept    { return dyn && shapes::hasGain (type); }
    bool isSpectral() const noexcept { return dynamic() && spectral && ! track; }
    bool broadband() const noexcept  { return dynamic() && ! isSpectral(); }
    bool saturates() const noexcept  { return sat && shapes::canSaturate (type); }
    int layerNow() const noexcept    { return (Shape) type == Shape::allPass ? 0 : layer; }
};

/** Une chaîne de biquads (2 canaux, double précision). Changer de structure passe de l'ancienne à la nouvelle en fondu. */
class Cascade
{
    static constexpr int kSlots = Curve::kMax + 1;
public:
    void prepare (double fs) { fadeStep = 1.0 / (0.012 * fs); reset(); }
    void reset() noexcept { std::memset (z, 0, sizeof z); std::memset (zo, 0, sizeof zo); fade = 1.0; now.n = 0; now.structure = -1; }
    void set (const Digital& d) noexcept
    {
        if (now.structure >= 0 && d.structure != now.structure)
        {
            if (fade < 1.0 && fade > 0.0) return;                                      // un fondu à la fois ; la suite au prochain passage
            old = now; std::memcpy (zo, z, sizeof z); std::memset (z, 0, sizeof z); fade = 0.0;
        }
        else
        {
            bool keep[kSlots] {};
            for (int i = 0; i < d.n; ++i) keep[d.slot[(size_t) i]] = true;
            for (int i = 0; i < kSlots; ++i) if (! keep[i]) std::memset (z[i], 0, sizeof z[i]);
        }
        now = d;
    }
    bool matches (int structure) const noexcept { return now.structure == structure; }
    void run (double* const* x, int channels, int n) noexcept
    {
        if (fade >= 1.0) { chain (now, z, x, channels, n); return; }
        double a[2][32], *pa[2] { a[0], a[1] };
        jassert (n <= 32);
        for (int c = 0; c < channels; ++c) std::copy_n (x[c], n, a[c]);
        chain (old, zo, pa, channels, n); chain (now, z, x, channels, n);
        for (int i = 0; i < n; ++i)
        {
            const double w = fade * fade * (3 - 2 * fade);
            for (int c = 0; c < channels; ++c) x[c][i] = a[c][i] + w * (x[c][i] - a[c][i]);
            fade = juce::jmin (1.0, fade + fadeStep);
        }
    }
private:
    static void chain (const Digital& d, double (*z)[2][2], double* const* x, int channels, int n) noexcept
    {
        for (int k = 0; k < d.n; ++k)
        {
            const auto c = d.c[(size_t) k]; auto& s = z[d.slot[(size_t) k]];
            for (int ch = 0; ch < channels; ++ch)
            {
                double a = s[ch][0], b = s[ch][1]; double* p = x[ch];
                for (int i = 0; i < n; ++i) { const double in = p[i], o = c.b0 * in + a; a = c.b1 * in - c.a1 * o + b; b = c.b2 * in - c.a2 * o; p[i] = o; }
                s[ch][0] = a; s[ch][1] = b;
            }
        }
    }
    Digital now, old; double z[kSlots][2][2], zo[kSlots][2][2], fade = 1.0, fadeStep = 0.001;
};

/** Le détecteur d'une bande dynamique (BROADBAND) : de 0 (au repos) à 1 (RANGE en entier). */
class BandDetector
{
public:
    void prepare (double rate)
    {
        fs = rate; reset();
        atk = (float) (1.0 - std::exp (-1.0 / (0.003 * fs))); rel = (float) (1.0 - std::exp (-1.0 / (0.090 * fs))); lag = (float) (1.0 - std::exp (-1.0 / (0.004 * fs)));
    }
    void reset() noexcept
    {
        for (auto& b : bp) b.reset();
        hold = env = 0; pos = out = memory = 0; ref = -60; quiet = 0; learn = 0; classicEnv = classicPos = classicTarget = 0; key = -1; meter = -90;
        for (auto& c : last) for (auto& v : c) v = 0;
    }
    /** La source a changé : le seuil automatique réapprend vite. */
    void relearn() noexcept { learn = (int) (fs / 8); }

    // ---- la loi d'origine : crête 3 / 90 ms, tout le RANGE à 9 dB au-dessus du seuil, lissé sur 4 ms
    void classicFilter (int type, float f, float q) noexcept
    {
        if ((Shape) type == Shape::lowShelf) bp[0].setCoeffs (BiquadCoeffs::lowpass (fs, f, 0.707));
        else if ((Shape) type == Shape::highShelf) bp[0].setCoeffs (BiquadCoeffs::highpass (fs, f, 0.707));
        else bp[0].setCoeffs (BiquadCoeffs::bandpass (fs, f, std::max (0.7f, q)));
    }
    void classicFeed (const float* const* x, int channels, int i) noexcept
    {
        float d = 0;
        for (int c = 0; c < channels; ++c) d = std::max (d, std::abs (bp[0].process (x[c][i], c)));
        classicEnv += (d > classicEnv ? atk : rel) * (d - classicEnv);
    }
    void classicAim (float thr) noexcept
    {
        const float over = gainToDb (classicEnv + 1.0e-9f) - thr, t = juce::jlimit (0.0f, 1.0f, over / 9.0f);
        classicTarget = t * t * (3.0f - 2.0f * t); meter = juce::jlimit (-90.0f, 6.0f, thr + over);
    }
    void classicRest() noexcept { classicTarget = 0; }
    float classicNow() const noexcept { return classicPos; }
    void classicStep() noexcept { classicPos += lag * (classicTarget - classicPos); }

    // ---- la nouvelle : la bande écoutée, son enveloppe en décibels, un seuil qui peut suivre la musique
    void setup (int type, float f, float q, bool freeRange, float lo, float hi, float attack, float release) noexcept
    {
        const float k = f + q * 7.13f + (float) type * 91100.0f + (freeRange ? lo * 1.7f + hi * 0.31f + 5.0e6f : 0.0f);
        if (k != key)
        {
            const auto t = (Shape) type; const double top = 0.45 * fs; key = k; quadrature = ! freeRange && t == Shape::bell;
            if (freeRange) { a = juce::jlimit (10.0, top, (double) lo); bp[0].setCoeffs (BiquadCoeffs::highpass (fs, a, 0.707)); bp[1].setCoeffs (BiquadCoeffs::lowpass (fs, juce::jlimit (a * 1.02, top, (double) hi), 0.707)); }
            else if (t == Shape::bell)
            {
                const double w = juce::jlimit (0.35, 12.0, (double) q / 1.55), at = juce::jlimit (10.0, top, (double) f);
                bp[0].setCoeffs (BiquadCoeffs::bandpass (fs, at, w)); bp[1].setCoeffs (BiquadCoeffs::bandpass (fs, at, w)); sine = 1.0 / (2.0 * std::sin (2.0 * shapes::kPi * at / fs)); a = at;
            }
            else if (t == Shape::lowShelf) { bp[0].setCoeffs (BiquadCoeffs::lowpass (fs, f, 0.707)); bp[1].setCoeffs (BiquadCoeffs::highpass (fs, 18.0, 0.707)); a = juce::jmax (25.0, f * 0.3); }
            else if (t == Shape::highShelf) { bp[0].setCoeffs (BiquadCoeffs::highpass (fs, f, 0.707)); bp[1].setCoeffs ({}); a = f; }
            else { bp[0].setCoeffs (BiquadCoeffs::highpass (fs, 40.0, 0.707)); bp[1].setCoeffs ({}); a = 60; }      // TILT : tout le signal
            fall = std::exp (-1.0 / (fs * juce::jlimit (0.0004, 0.030, (quadrature ? 0.2 : 1.2) / a)));
            smooth = 1.0 - std::exp (-1.0 / (fs * juce::jlimit (0.00005, 0.006, 0.12 / a)));
        }
        times (freeRange ? std::sqrt (lo * hi) : f, attack, release, attackMs, releaseMs);
    }
    /** Les temps réels de ATTACK et RELEASE à cette fréquence (ms) : le grave est plus lent, il ne suit pas chaque période. */
    static void times (float f, float attack, float release, float& attackMs, float& releaseMs) noexcept
    {
        const float k = juce::jlimit (0.35f, 4.0f, std::pow (1000.0f / juce::jmax (20.0f, f), 0.45f));
        attackMs = 0.5f * std::pow (200.0f, attack * 0.01f) * k; releaseMs = 50.0f * std::pow (20.0f, std::pow (release * 0.01f, 0.83f)) * k;
    }
    void feed (const double* x, int channels) noexcept
    {
        double e = 0;
        for (int c = 0; c < channels; ++c)
        {
            const double y = (double) bp[1].process (bp[0].process ((float) x[c], c), c); double v;
            if (quadrature) { const double d = (y - last[c][1]) * sine; v = std::sqrt (last[c][0] * last[c][0] + d * d); }      // cloche : l'amplitude exacte, sans ondulation
            else v = std::abs (y);
            last[c][1] = last[c][0]; last[c][0] = y; e = std::max (e, v);
        }
        hold = std::max (e, hold * fall); env += smooth * (hold - env);
    }
    /** Toutes les 8 échantillons : rend la part de RANGE à appliquer. */
    float step (float thr, bool automatic) noexcept
    {
        const float dt = (float) (8.0 / fs), level = (float) (20.0 * std::log10 (env + 1.0e-7)); float t, target;
        if (automatic)
        {
            // la crête récente de la bande reçoit tout le RANGE ; la glissière dit à partir de combien de dB dessous la bande bouge
            const bool learning = learn > 0; if (learning) --learn;
            if (level > ref) { ref += (level - ref) * (1.0f - std::exp (-dt / 0.030f)); quiet = 0; }
            else if ((quiet += dt) > (learning ? 0.0f : 1.2f) && level > -80.0f) ref -= (learning ? 40.0f : 3.0f) * dt;
            ref = juce::jmax (ref, -75.0f);
            const float width = 12.0f * std::pow (2.0f, (-45.0f - thr) / 45.0f); t = ref - width;
            const float x = juce::jlimit (0.0f, 1.0f, (level - t) / (width * 0.92f)); target = x * x * (3 - 2 * x);
        }
        else
        {
            t = thr; const float over = level - t, o = over < -3 ? 0.0f : over < 3 ? (over + 3) * (over + 3) / 12.0f : over; target = 1.0f - std::exp (-o / 5.0f);
        }
        meter = juce::jlimit (-90.0f, 6.0f, thr + level - t);
        memory += (pos - memory) * (1.0f - std::exp (-dt / 0.28f));                    // un passage soutenu relâche plus lentement qu'un coup bref
        const bool up = target > pos;
        const float slow = releaseMs * 0.001f / 3.0f, tau = up ? attackMs * 0.001f : slow * (0.2f + 0.8f * juce::jlimit (0.0f, 1.0f, memory * 1.4f)), lagTime = up ? 0.12f * attackMs * 0.001f : 0.15f * slow;
        pos += (target - pos) * (1.0f - std::exp (-dt / juce::jmax (0.0001f, tau)));
        out += (pos - out) * (1.0f - std::exp (-dt / juce::jmax (0.00015f, lagTime)));
        if (out < 1.0e-5f) out = 0;
        return out;
    }
    float meter = -90.0f;
private:
    double fs = 48000; Biquad bp[2]; double hold = 0, env = 0, fall = 0.99, smooth = 0.1, sine = 1, a = 100, last[2][2] {}; bool quadrature = false; float key = -1;
    float attackMs = 10, releaseMs = 200, pos = 0, out = 0, memory = 0, ref = -60, quiet = 0; int learn = 0;
    float atk = 0.01f, rel = 0.001f, lag = 0.01f, classicEnv = 0, classicPos = 0, classicTarget = 0;
};

/** Une bande en temps réel : filtre, dynamique, saturation. Le signal est celui de sa couche (tout, TRANSIENT ou BODY). */
class BandProcessor
{
public:
    void prepare (double rate)
    {
        fs = rate;
        f.reset (fs, 0.05); g.reset (fs, 0.05); q.reset (fs, 0.05); r.reset (fs, 0.05); sl.reset (fs, 0.05); mix.reset (fs, 0.03); satMix.reset (fs, 0.03); satMix.setCurrentAndTargetValue (0.0f);
        filter.prepare (fs); region.prepare (fs); det.prepare (fs); sat.prepare (fs);
        countdown = 0; dirty = true; running = false; regionKey = -1; last = {}; dynNow = 0; detF = detQ = -1;
    }
    /** `elsewhere` : la bande est faite entièrement ailleurs (phase linéaire) ; ici elle s'efface. */
    void set (const BandSettings& b, bool snap, bool elsewhere) noexcept
    {
        const float m = b.active() && ! elsewhere ? 1.0f : 0.0f, fr = juce::jlimit (10.0f, 30000.0f, b.freq), qq = juce::jlimit (0.025f, 40.0f, b.q), ss = shapes::slopeFor (b.type, b.slope);
        if (b.scExt != s.scExt || b.scFree != s.scFree || b.scChannel != s.scChannel) { if (b.classic) det.reset(); else det.relearn(); }
        if (b.type != s.type) dirty = true;
        if (b.classic != s.classic) { det.reset(); detF = -1; dirty = true; }
        s = b;
        const bool asleep = ! running && m > 0 && ! mix.isSmoothing() && mix.getCurrentValue() < 0.001f && ! b.classic;
        if (snap || asleep)
        {
            f.setCurrentAndTargetValue (fr); g.setCurrentAndTargetValue (b.gain); q.setCurrentAndTargetValue (qq); r.setCurrentAndTargetValue (b.range); sl.setCurrentAndTargetValue (ss);
            if (snap) { mix.setCurrentAndTargetValue (m); satMix.setCurrentAndTargetValue (b.saturates() ? 1.0f : 0.0f); } else mix.setTargetValue (m);
            dirty = true;
        }
        else
        {
            f.setTargetValue (fr); g.setTargetValue (b.gain); q.setTargetValue (qq); r.setTargetValue (b.range); mix.setTargetValue (m);
            if (ss > 97.0f || sl.getTargetValue() > 97.0f || (Shape) b.type == Shape::allPass) sl.setCurrentAndTargetValue (ss); else sl.setTargetValue (ss);
        }
        satMix.setTargetValue (b.saturates() ? 1.0f : 0.0f);
    }
    /** La fréquence suivie (PITCH TRACKING) glisse déjà : pas de second lissage. */
    void follow (float hz) noexcept { f.setCurrentAndTargetValue (juce::jlimit (10.0f, 30000.0f, hz)); }
    bool idle() const noexcept { return ! mix.isSmoothing() && mix.getTargetValue() < 0.5f; }

    /** x : L et R (ou un seul canal), modifiés sur place. ext : l'entrée sidechain (déjà alignée). hq : saturation suréchantillonnée. */
    void process (float* const* x, int channels, int n, const float* const* ext, int extChannels, bool hq) noexcept
    {
        const bool late = hq && s.used && s.saturates();                               // cette bande retarde le son : elle doit le faire même coupée
        if (idle() && ! late)
        {
            f.skip (n); g.skip (n); q.skip (n); r.skip (n); sl.skip (n); satMix.skip (n);
            if (running) { det.reset(); detF = -1; dynNow = 0; running = false; }
            shown.store (0.0f, std::memory_order_relaxed); meter.store (-90.0f, std::memory_order_relaxed);
            return;
        }
        running = true;
        const auto ch = (Channel) s.channel;
        const bool ms = channels > 1 && (ch == Channel::mid || ch == Channel::side), one = channels > 1 && ch != Channel::stereo;
        const int wide = one ? 1 : channels, period = s.broadband() || (s.track && ! s.classic) ? 8 : 16;
        const float* const* key = s.scExt ? ext : const_cast<const float* const*> (x); const int keyChannels = s.scExt ? extChannels : channels;
        const auto source = (Channel) (s.scChannel == 0 ? (s.scExt ? 0 : s.channel) : s.scChannel - 1);

        for (int at = 0; at < n;)
        {
            const bool first = countdown <= 0;
            if (first) countdown = period;
            const int len = juce::jmin (countdown, n - at);
            const float ff = f.getNextValue(), gg = g.getNextValue(), qq = q.getNextValue(), rr = r.getNextValue(), ss = sl.getNextValue();
            if (s.classic) for (int i = 1; i < len; ++i) { f.getNextValue(); g.getNextValue(); q.getNextValue(); r.getNextValue(); } else { f.skip (len - 1); g.skip (len - 1); q.skip (len - 1); r.skip (len - 1); }      // pas à pas : le même arrondi que l'EQ d'avant
            sl.skip (len - 1);

            // la bande sur son canal
            double buf[2][16], side[16], dry[2][16], *p[2] { buf[0], buf[1] };
            for (int i = 0; i < len; ++i)
            {
                const double a = x[0][at + i], b = channels > 1 ? (double) x[1][at + i] : a;
                if (ms) { const double m = 0.5 * (a + b), d = 0.5 * (a - b); buf[0][i] = ch == Channel::mid ? m : d; side[i] = ch == Channel::mid ? d : m; }
                else if (one) { buf[0][i] = ch == Channel::left ? a : b; side[i] = ch == Channel::left ? b : a; }
                else { buf[0][i] = a; buf[1][i] = b; }
            }
            for (int c = 0; c < wide; ++c) std::copy_n (buf[c], len, dry[c]);

            // la dynamique écoute
            float amount = 0;
            if (s.broadband() && s.classic)
            {
                if (detF < 0) { det.classicFilter (s.type, ff, qq); detF = ff; detQ = qq; }
                float e[2][16]; const float* pe[2] { e[0], e[1] }; const int w = s.scExt ? keyChannels : wide;
                for (int c = 0; c < w; ++c) for (int i = 0; i < len; ++i) e[c][i] = s.scExt ? key[c][at + i] : (float) buf[c][i];
                amount = det.classicNow();
                for (int i = 0; i < len; ++i) { det.classicFeed (pe, w, i); if (i == 0 && first) { if (ff != detF || qq != detQ) { det.classicFilter (s.type, ff, qq); detF = ff; detQ = qq; } det.classicAim (s.thr); } det.classicStep(); }
            }
            else if (s.broadband())
            {
                if (first) det.setup (s.type, ff, qq, s.scFree, s.scLow, s.scHigh, s.attack, s.release);
                for (int i = 0; i < len; ++i)
                {
                    double v[2] { 0, 0 }; int w = 1;
                    if (keyChannels > 0)
                    {
                        const double a = key[0][at + i], b = keyChannels > 1 ? (double) key[1][at + i] : a;
                        switch (source)
                        {
                            case Channel::left: v[0] = a; break;
                            case Channel::right: v[0] = b; break;
                            case Channel::mid: v[0] = 0.5 * (a + b); break;
                            case Channel::side: v[0] = 0.5 * (a - b); break;
                            case Channel::stereo: default: v[0] = a; v[1] = b; w = 2; break;
                        }
                    }
                    det.feed (v, w);
                }
                if (first) dynNow = det.step (s.thr, s.autoThr);
                amount = dynNow;
            }
            else if (s.classic) { det.classicRest(); amount = det.classicNow(); for (int i = 0; i < len; ++i) det.classicStep(); }
            else { if (first && dynNow > 0) dynNow = juce::jmax (0.0f, dynNow - 0.02f); amount = s.isSpectral() ? 0.0f : dynNow; }

            const float limit = s.classic ? 36.0f : 24.0f, eff = shapes::hasGain (s.type) ? juce::jlimit (-limit, limit, gg + rr * amount) : 0.0f;
            if (first && (dirty || ff != last.f || std::abs (eff - last.g) > (s.classic ? 0.01f : 0.002f) || qq != last.q || ss != last.s))
            {
                const auto d = shapes::digital (s.type, ff, eff, qq, ss, fs, s.classic); filter.set (d);
                if (filter.matches (d.structure)) { last = { ff, eff, qq, ss }; dirty = false; }
            }

            const bool heat = satMix.getTargetValue() > 0 || satMix.isSmoothing();
            if (heat && first) updateRegion (ff, qq, ss);
            if (heat && ! s.satPost) saturate (p, wide, len, hq);
            filter.run (p, wide, len);
            if (heat && s.satPost) saturate (p, wide, len, hq);
            if (late) { for (int c = 0; c < wide; ++c) sat.align (dry[c], len, c); if (one) for (int i = 0; i < len; ++i) side[i] = sat.other (side[i]); }

            for (int i = 0; i < len; ++i)
            {
                const double m = mix.getNextValue();
                if (m < 1.0) for (int c = 0; c < wide; ++c) buf[c][i] = dry[c][i] + m * (buf[c][i] - dry[c][i]);
            }
            for (int i = 0; i < len; ++i)
            {
                if (ms) { const double m = ch == Channel::mid ? buf[0][i] : side[i], d = ch == Channel::mid ? side[i] : buf[0][i]; x[0][at + i] = (float) (m + d); x[1][at + i] = (float) (m - d); }
                else if (one) { x[0][at + i] = (float) (ch == Channel::left ? buf[0][i] : side[i]); x[1][at + i] = (float) (ch == Channel::left ? side[i] : buf[0][i]); }
                else for (int c = 0; c < channels; ++c) x[c][at + i] = (float) buf[c][i];
            }
            countdown -= len; at += len;
        }
        shown.store (last.g, std::memory_order_relaxed); meter.store (s.broadband() ? det.meter : -90.0f, std::memory_order_relaxed);
    }
    /** Le détecteur seul, sans toucher au son (phase linéaire : le gain est appliqué plus loin). Rend le gain en cours. */
    float listen (const float* const* key, int keyChannels, int n, bool ext) noexcept
    {
        const auto source = (Channel) (s.scChannel == 0 ? (ext ? 0 : s.channel) : s.scChannel - 1);
        for (int i = 0; i < n; ++i)
        {
            if (++listenAt >= 8) { listenAt = 0; det.setup (s.type, s.freq, s.q, s.scFree, s.scLow, s.scHigh, s.attack, s.release); dynNow = det.step (s.thr, s.autoThr); }
            double v[2] { 0, 0 }; int w = 1;
            if (keyChannels > 0)
            {
                const double a = key[0][i], b = keyChannels > 1 ? (double) key[1][i] : a;
                if (source == Channel::stereo) { v[0] = a; v[1] = b; w = 2; }
                else v[0] = source == Channel::left ? a : source == Channel::right ? b : source == Channel::mid ? 0.5 * (a + b) : 0.5 * (a - b);
            }
            det.feed (v, w);
        }
        const float now = juce::jlimit (-24.0f, 24.0f, s.gain + s.range * dynNow);
        shown.store (now, std::memory_order_relaxed); meter.store (det.meter, std::memory_order_relaxed);
        return now;
    }
    float gainNow() const noexcept  { return shown.load (std::memory_order_relaxed); }
    float levelNow() const noexcept { return meter.load (std::memory_order_relaxed); }
    float freqNow() const noexcept  { return f.getCurrentValue(); }
    Saturator sat;

private:
    void updateRegion (float ff, float qq, float ss) noexcept
    {
        const float k = ff + qq * 3.7f + ss * 101.0f + (float) s.type * 70010.0f;
        if (std::abs (k - regionKey) < 1e-4f) return;
        regionKey = k; const auto t = (Shape) s.type;
        if (t == Shape::bell) region.set (shapes::digital ((int) Shape::bandPass, ff, 0, qq, 12.0f * std::round (juce::jlimit (12.0f, 48.0f, ss) / 12.0f), fs));
        else region.set (shapes::digital ((int) (t == Shape::lowShelf ? Shape::highCut : Shape::lowCut), ff, 0, 1.0, 12.0f * std::round (juce::jlimit (12.0f, 48.0f, ss) / 12.0f), fs));
    }
    void saturate (double* const* p, int wide, int len, bool hq) noexcept
    {
        double z[2][16], *pz[2] { z[0], z[1] };
        for (int c = 0; c < wide; ++c) std::copy_n (p[c], len, z[c]);
        region.run (pz, wide, len);
        sat.process (p, pz, wide, len, (Saturator::Style) s.style, s.drive * 0.01f * (s.drive2 ? 30.0f : 15.0f), s.compansion * 0.01f, hq, satMix);
    }

    struct Last { float f = -1, g = -1000, q = -1, s = -1; } last;
    double fs = 48000; BandSettings s;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> f { 1000.0f }, q { 1.0f };
    juce::SmoothedValue<float> g, r, sl { 12.0f }, mix, satMix;
    Cascade filter, region; BandDetector det;
    int countdown = 0, listenAt = 0; bool dirty = true, running = false; float dynNow = 0, detF = -1, detQ = -1, regionKey = -1;
    std::atomic<float> shown { 0.0f }, meter { -90.0f };
};
} // namespace onirique
