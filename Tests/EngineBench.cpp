// Banc d'essai du moteur : chaque mode est mesuré, jamais supposé.  EngineBench [formes|bandes|...]
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <chrono>
#include <cstdio>
#include <functional>
#include "../Source/Engine/Band.h"
#include "../Source/Engine/Layers.h"
#include "../Source/Engine/Pitch.h"
#include "../Source/Engine/Engine.h"

using namespace onirique;
static int failures = 0, checks = 0;
static void check (bool ok, const char* what, double v, const char* unit = "")
{
    ++checks; if (! ok) ++failures; std::printf ("%s %-74s %10.4g %s\n", ok ? "  ok   " : "  ECHEC", what, v, unit);
}
static double dB (double v) { return 20.0 * std::log10 (std::max (1e-15, v)); }
static const char* shapeName[] { "bell", "low shelf", "high shelf", "low cut", "high cut", "notch", "band pass", "tilt shelf", "flat tilt", "all pass" };

// ---------------------------------------------------------------- les formes
static void shapesTests()
{
    std::puts ("\n== FORMES ==");
    // les filtres d'origine, au bit près ou presque
    double worst = 0;
    for (int type = 0; type < 6; ++type) for (int sl = 0; sl < (type == 3 || type == 4 ? 4 : 1); ++sl) for (double f : { 30.0, 200.0, 1000.0, 6000.0, 15000.0 }) for (double q : { 0.3, 0.71, 1.0, 6.0 }) for (double g : { -12.0, 7.0 })
    {
        const auto d = shapes::digital (type, f, g, type == 0 || type == 5 ? q : q / shapes::kButter, 12.0 * (sl + 1), 48000.0, true);
        for (double hz = 15; hz < 23000; hz *= 1.13)
        {
            std::complex<double> h (1, 0); for (int k = 0; k < ParametricEQ::numStages (type, sl); ++k) h *= ParametricEQ::designStage (48000.0, type, f, g, q, sl, k).response (48000.0, hz);
            worst = std::max (worst, std::abs (h - d.response (48000.0, hz)) / std::max (1.0, std::abs (h)));
        }
    }
    check (dB (worst) < -130, "les 6 filtres d'origine sont identiques", dB (worst), "dB");

    // numérique contre analogique, jusqu'à 20 kHz
    for (int type = 0; type < 10; ++type)
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            double w = 0; char at[80] = "";
            for (double sl : { 6.0, 12.0, 18.0, 27.0, 36.0, 54.0, 96.0 })
            {
                if (sl < shapes::minSlope (type) || (sl > 50 && fs < 50000 && type == 6) || (sl > 90 && fs < 50000)) continue;      // 96 dB/oct à 15 kHz en 44,1 : mesuré à part
                for (double f : { 40.0, 300.0, 2500.0, 9000.0, 15000.0 }) for (double q : { 0.5, 1.0, 4.0 }) for (double g : { -9.0, 12.0 })
                {
                    const auto c = shapes::build (type, f, g, q, sl, fs); const auto d = shapes::digital (type, f, g, q, sl, fs);
                    for (double hz = 20; hz <= 20000; hz *= 1.07)
                    {
                        const double a = dB (std::abs (c.analog (hz))), b = dB (std::abs (d.response (fs, hz))); if (a < -48) continue; const double e = std::abs (a - b);
                        if (e > w && std::isfinite (e)) { w = e; std::snprintf (at, 80, "f%.0f q%.1f g%.0f p%.0f @%.0f", f, q, g, sl, hz); }
                    }
                }
            }
            char t[200]; std::snprintf (t, 200, "%-10s %6.0f Hz : écart à l'analogique [%s]", shapeName[type], fs, at); check (w < 1.0, t, w, "dB");
        }
    for (int type : { 0, 1, 3, 4 })
    {
        double w = 0; for (double f : { 40.0, 300.0, 2500.0, 9000.0 }) for (double q : { 0.5, 1.0, 4.0 }) { const auto c = shapes::build (type, f, 12, q, 96, 44100); const auto d = shapes::digital (type, f, 12, q, 96, 44100); for (double hz = 20; hz <= 18000; hz *= 1.05) { const double a = dB (std::abs (c.analog (hz))); if (a > -48) w = std::max (w, std::abs (a - dB (std::abs (d.response (44100, hz))))); } }
        char t[100]; std::snprintf (t, 100, "%s à 96 dB/oct, 44,1 kHz, jusqu'à 9 kHz : écart", shapeName[type]); check (w < 1.0, t, w, "dB");
    }
    // gain exact au sommet et continuité quand la pente glisse
    for (int type : { 0, 1, 2, 7, 8 })
    {
        double w = 0; for (double sl = 12; sl <= 96; sl += 1.7) for (double g : { -24.0, -5.0, 18.0 }) { const auto d = shapes::digital (type, 1000, g, 1.0, sl, 48000); const double hz = type == 0 ? 1000 : type == 1 ? 1.0 : 20000; const double want = type == 8 ? g * std::log2 (hz / 1000) / 5.0 : g; w = std::max (w, std::abs (dB (std::abs (d.response (48000, hz))) - want)); }
        char t[100]; std::snprintf (t, 100, "%s : gain exact à toutes les pentes", shapeName[type]); check (w < (type == 0 ? 0.001 : 0.25), t, w, "dB");
    }
    for (int type : { 0, 1, 3, 4, 6, 7 })
    {
        double w = 0, at = 0; for (double sl = shapes::minSlope (type); sl < 95.9; sl += 0.1) { const auto a = shapes::digital (type, 1000, 10, 2.0, sl, 48000), b = shapes::digital (type, 1000, 10, 2.0, sl + 0.1, 48000); for (double hz : { 300.0, 700.0, 1000.0, 1400.0, 3000.0 }) { const double x = dB (std::abs (a.response (48000, hz))), y = dB (std::abs (b.response (48000, hz))), o = std::abs (std::log2 (hz / 1000)); const double e = std::abs (x - y) - 0.1 * o / 1.0; if (x > -60 && e > w) { w = e; at = sl; } } }
        char t[100]; std::snprintf (t, 100, "%s : pas de saut par 0,1 dB/oct (pire vers %.1f)", shapeName[type], at); check (w < 0.25, t, w, "dB");
    }
    for (int type : { 3, 4, 6 })
    {
        double w = 0; for (double sl = 12; sl <= 96; sl += 1.5) { const auto d = shapes::digital (type, 1000, 0, type == 6 ? 1.0 : 1.0, sl, 192000); const double a = type == 4 || type == 6 ? 4000 : 250, b = type == 4 || type == 6 ? 8000 : 125, s = dB (std::abs (d.response (192000, a))) - dB (std::abs (d.response (192000, b))), want = type == 6 ? sl * std::log2 ((8 - 0.125) / (4 - 0.25)) : sl; w = std::max (w, std::abs (s - want)); }
        char t[100]; std::snprintf (t, 100, "%s : pente réelle entre 2 et 3 octaves", shapeName[type]); check (w < 1.0, t, w, "dB/oct");
    }
    for (double fs : { 44100.0, 96000.0 }) for (int type : { 3, 4 })
    {
        const auto d = shapes::digital (type, 1000, 0, 1, kBrickwall, fs); double rip = 0, rej = -300; const bool hi = type == 4;
        for (double hz = 20; hz < 20000; hz *= 1.003) { const double r = dB (std::abs (d.response (fs, hz))), x = hi ? hz / 1000 : 1000 / hz; if (x < 0.999) rip = std::max (rip, std::abs (r)); if (x > 1.35) rej = std::max (rej, r); }
        char t[100]; std::snprintf (t, 100, "brickwall %s %.0f : ondulation", shapeName[type], fs); check (rip < 0.15, t, rip, "dB"); std::snprintf (t, 100, "brickwall %s %.0f : réjection à x1,35", shapeName[type], fs); check (rej < -85, t, rej, "dB");
    }
    {
        double w = 0; for (double sl = 6; sl <= 96; sl += 6) for (double f : { 50.0, 1000.0, 12000.0 }) { const auto d = shapes::digital (9, f, 0, 1, sl, 48000); for (double hz = 20; hz < 23000; hz *= 1.1) w = std::max (w, std::abs (dB (std::abs (d.response (48000, hz))))); } check (w < 1e-4, "all pass : amplitude 1 partout", w, "dB");
        w = 0; for (double fs : { 44100.0, 96000.0 }) for (double g : { -12.0, 6.0, 20.0 }) for (double f : { 200.0, 1000.0, 5000.0 }) { const auto d = shapes::digital (8, f, g, 1, 12, fs); for (double hz = 30; hz < 18000; hz *= 1.05) w = std::max (w, std::abs (dB (std::abs (d.response (fs, hz))) - g * std::log2 (hz / f) / 5.0)); } check (w < 0.4, "flat tilt : une droite de 30 Hz à 18 kHz", w, "dB");
    }
    int most = 0; bool bad = false; for (int type = 0; type < 10; ++type) for (double f : { 10.0, 1000.0, 30000.0 }) for (double sl = 6; sl <= 102; sl += 0.5) for (double q : { 0.025, 1.0, 40.0 }) for (double g : { -24.0, 24.0 }) { const auto d = shapes::digital (type, f, g, q, sl, 44100); most = std::max (most, d.n); bool used[33] {}; for (int i = 0; i < d.n; ++i) { if (d.slot[(size_t) i] < 0 || d.slot[(size_t) i] > 32 || used[d.slot[(size_t) i]]) bad = true; else used[d.slot[(size_t) i]] = true; const auto& c = d.c[(size_t) i]; if (! std::isfinite (c.b0 + c.b1 + c.b2 + c.a1 + c.a2) || std::abs (c.a2) >= 1.0 || std::abs (c.a1) >= 1 + c.a2) bad = true; } }
    check (! bad, "toutes les combinaisons sont stables, une mémoire par section (sections max)", most);
}

// ---------------------------------------------------------------- une bande en marche
struct Rng { uint32_t s = 22222; float next() { s = s * 1664525u + 1013904223u; return (float) (int32_t) s / 2147483648.0f; } };
static BandSettings bell (float f, float g, float q = 1) { BandSettings b; b.used = true; b.freq = f; b.gain = g; b.q = q; return b; }
using Buf = std::vector<float>;
static Buf sine (double fs, double f, double a, int n) { Buf x ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (a * std::sin (2 * shapes::kPi * f * i / fs)); return x; }
static double level (const Buf& x, double fs, double f, int from, int to) { std::complex<double> s; double e = 0; for (int i = from; i < to; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * shapes::kPi * (i - from) / (to - from)); s += w * x[(size_t) i] * std::polar (1.0, -2 * shapes::kPi * f * i / fs); e += w; } return 2 * std::abs (s) / e; }
static void run (BandProcessor& p, Buf& l, Buf* r, int block = 64, bool hq = false, const Buf* key = nullptr)
{
    for (int i = 0; i < (int) l.size(); i += block) { const int n = std::min (block, (int) l.size() - i); float* x[2] { l.data() + i, r ? r->data() + i : nullptr }; const float* k[2] { key ? key->data() + i : nullptr, key ? key->data() + i : nullptr }; p.process (x, r ? 2 : 1, n, key ? k : nullptr, key ? 2 : 0, hq); }
}
static std::vector<double> spectrum (const Buf& x, int from, int order) { const int N = 1 << order; juce::dsp::FFT f (order); std::vector<float> d ((size_t) N * 2, 0.0f); double s = 0; for (int i = 0; i < N; ++i) { const double t = 2 * shapes::kPi * i / N, w = 0.27105140069342 - 0.43329793923448 * std::cos (t) + 0.21812299954311 * std::cos (2 * t) - 0.06592544638803 * std::cos (3 * t) + 0.01081174209837 * std::cos (4 * t) - 0.00077658482522 * std::cos (5 * t) + 0.00001388721735 * std::cos (6 * t); d[(size_t) i] = (float) (w * x[(size_t) (from + i)]); s += w; } f.performFrequencyOnlyForwardTransform (d.data()); std::vector<double> o ((size_t) N / 2); for (int i = 0; i < N / 2; ++i) o[(size_t) i] = 2 * d[(size_t) i] / s; return o; }

static void bandTests()
{
    std::puts ("\n== BANDES ==");
    for (double fs : { 44100.0, 96000.0 }) for (int c = 0; c < 5; ++c)
    {
        // chaque canal ne touche que lui
        BandProcessor p; p.prepare (fs); auto b = bell (1000, 9); b.channel = c; p.set (b, true, false); const int n = (int) fs; Buf l = sine (fs, 1000, 0.1, n), r = sine (fs, 1000, 0.05, n); run (p, l, &r, 37);
        const double L = level (l, fs, 1000, n / 2, n), R = level (r, fs, 1000, n / 2, n), g = std::pow (10, 0.45); const double m = 0.075, s = 0.025; const double wl = c == 0 || c == 1 ? 0.1 * g : c == 2 ? 0.1 : c == 3 ? m * g + s : m + s * g, wr = c == 0 || c == 2 ? 0.05 * g : c == 1 ? 0.05 : c == 3 ? m * g - s : m - s * g;
        const char* nm[] { "stereo", "left", "right", "mid", "side" }; char t[100]; std::snprintf (t, 100, "canal %s, %.0f Hz : erreur", nm[c], fs); const double e = std::max (std::abs (dB (L / wl)), std::abs (dB (R / wr))); check (e < 0.01, t, e, "dB");
    }
    {   // automation : un balayage rapide de tous les réglages ne claque pas (énergie au-dessus de 12 kHz, sinus de 200 Hz)
        for (int what = 0; what < 7; ++what)
        {
            const double fs = 48000; BandProcessor p; p.prepare (fs); auto b = bell (200, 6); b.slope = 24; if (what == 3 || what == 5) b.type = 1; p.set (b, true, false); const int n = 96000; Buf l = sine (fs, 200, 0.25, n), r = l;
            for (int i = 0, k = 0; i < n; i += 64, ++k) { if (k % 20 == 0) { const bool o = (k / 20) & 1; switch (what) { case 0: b.freq = o ? 200.0f : 3000.0f; break; case 1: b.gain = o ? 6.0f : -12.0f; break; case 2: b.q = o ? 0.5f : 8.0f; break; case 3: b.slope = o ? 12.0f : 60.0f; break; case 4: b.on = o; break; case 5: b.type = o ? 1 : 3; break; default: b.type = o ? 3 : 4; b.slope = o ? kBrickwall : 18.0f; b.gain = 0; } p.set (b, false, false); } float* x[2] { l.data() + i, r.data() + i }; p.process (x, 2, 64, nullptr, 0, false); }
            const auto s = spectrum (l, 16000, 16); double e = 0; for (size_t i = (size_t) (12000 * 65536 / fs); i < s.size(); ++i) e += s[i] * s[i]; const char* nm[] { "frequence", "gain", "Q", "pente", "marche/arret", "type", "type + brickwall" }; char t[120]; std::snprintf (t, 120, "%s qui saute 37 fois/s : bruit au-dessus de 12 kHz", nm[what]); check (dB (std::sqrt (e)) < -80, t, dB (std::sqrt (e)), "dBFS");
        }
    }
    // la dynamique : bien réglée, elle atteint RANGE sur les crêtes et rien au repos, à toutes les fréquences
    for (double fs : { 44100.0, 96000.0 }) for (float f : { 60.0f, 400.0f, 3000.0f, 12000.0f })
    {
        BandProcessor p; p.prepare (fs); auto b = bell (f, 0, 2); b.dyn = true; b.range = -8; b.autoThr = false; b.thr = -40; p.set (b, true, false);
        const int n = (int) fs * 2; Buf l = sine (fs, f, 0.316, n), r = l; for (int i = 0; i < (int) fs; ++i) l[(size_t) i] *= 0.001f, r[(size_t) i] = l[(size_t) i];
        Buf in = l; run (p, l, &r, 128); const double rest = dB (level (l, fs, f, (int) (fs * .5), (int) (fs * .95)) / level (in, fs, f, (int) (fs * .5), (int) (fs * .95))), full = dB (level (l, fs, f, (int) (fs * 1.6), n) / 0.316);
        char t[120]; std::snprintf (t, 120, "dynamique %.0f Hz @%.0f : au repos", f, fs); check (std::abs (rest) < 0.05, t, rest, "dB"); std::snprintf (t, 120, "dynamique %.0f Hz @%.0f : seuil dépassé (RANGE -8)", f, fs); check (std::abs (full + 8) < 0.3, t, full, "dB");
        // l'ondulation du gain sur un son tenu = distorsion
        const auto s = spectrum (l, (int) (fs * 1.6) - 32768 > 0 ? n - 32768 : 0, 15); double h = 0; const double bin = fs / 32768; for (size_t i = 2; i < s.size(); ++i) if (std::abs (i * bin - f) > 25 * bin + 0) h = std::max (h, s[i]); std::snprintf (t, 120, "dynamique %.0f Hz @%.0f : distorsion du son tenu", f, fs); check (dB (h / 0.126) < -70, t, dB (h / 0.126), "dB");
    }
    {   // attaque et relâchement mesurés
        for (float a : { 0.0f, 50.0f, 100.0f }) for (float f : { 100.0f, 2000.0f })
        {
            const double fs = 48000; BandProcessor p; p.prepare (fs); auto b = bell (f, 0, 1); b.dyn = true; b.range = -10; b.autoThr = false; b.thr = -40; b.attack = b.release = a; p.set (b, true, false); const int n = (int) fs * 6; Buf l ((size_t) n), r; for (int i = 0; i < n; ++i) l[(size_t) i] = (float) ((i > 48000 && i < 96000 ? 0.5 : 0.0005) * std::sin (2 * shapes::kPi * f * i / fs)); r = l;
            int up = -1, down = -1; for (int i = 0; i < n; i += 8) { float* x[2] { l.data() + i, r.data() + i }; p.process (x, 2, 8, nullptr, 0, false); const float g = p.gainNow(); if (up < 0 && i > 48000 && g < -6.32f) up = i - 48000; if (down < 0 && i > 96000 && g > -3.68f) down = i - 96000; }
            float am, rm; BandDetector::times (f, a, a, am, rm); char t[140]; std::snprintf (t, 140, "attaque %.0f %% à %.0f Hz (prévu %.1f ms)", a, f, am); check (up > 0 && up / 48.0 < am * 2.2 + 8, t, up / 48.0, "ms"); std::snprintf (t, 140, "relâchement %.0f %% à %.0f Hz (prévu %.0f ms en tout)", a, f, rm); check (down > 0 && down / 48.0 < rm && down / 48.0 > rm * 0.1, t, down / 48.0, "ms");
        }
        // seuil automatique : même réglage à deux niveaux d'enregistrement
        double d[2]; for (int k = 0; k < 2; ++k) { const double fs = 48000; BandProcessor p; p.prepare (fs); auto b = bell (1000, 0, 1); b.dyn = true; b.range = -10; p.set (b, true, false); const int n = 48000 * 8; Buf l ((size_t) n), r; for (int i = 0; i < n; ++i) { const double e = std::exp (-(i % 24000) / 4000.0); l[(size_t) i] = (float) ((k ? 0.03 : 0.5) * e * std::sin (2 * shapes::kPi * 1000 * i / fs)); } r = l; double sum = 0; int c = 0; for (int i = 0; i < n; i += 64) { float* x[2] { l.data() + i, r.data() + i }; p.process (x, 2, 64, nullptr, 0, false); if (i > n / 2) { sum += p.gainNow(); ++c; } } d[k] = sum / c; }
        check (std::abs (d[0] - d[1]) < 0.4, "AUTO : même travail à -6 et -30 dBFS (écart)", std::abs (d[0] - d[1]), "dB"); check (d[0] < -1 && d[0] > -9, "AUTO : gain moyen sur des notes de guitare (RANGE -10)", d[0], "dB");
    }
}

static void satTests()
{
    std::puts ("\n== SATURATION =="); const char* nm[] { "warm", "tape", "soft", "crush" };
    for (double fs : { 44100.0, 96000.0 }) for (int st = 0; st < 4; ++st) for (int hq = 0; hq < 2; ++hq)
    {
        BandProcessor p; p.prepare (fs); auto b = bell (5000, 0, 0.7f); b.sat = true; b.style = st; b.drive = 100; b.compansion = 0; p.set (b, true, false); const int n = 1 << 18; const double bin = fs / 65536, f = std::round (5000 / bin) * bin; Buf l = sine (fs, f, 0.25, n), r = l; run (p, l, &r, 64, hq != 0);
        const auto s = spectrum (l, n - 65536 - 100, 16); double al = 0, th = 0; const double own = s[(size_t) std::lround (f / bin)]; for (size_t i = 20; i < s.size(); ++i) { const double hz = i * bin, k = hz / f; const bool harm = std::abs (k - std::round (k)) * f < 10 * bin; if (harm && k > 1.5) th = std::max (th, s[i]); else if (! harm) al = std::max (al, s[i]); }
        char t[140]; std::snprintf (t, 140, "%s %s %.0f : repliement (harmoniques à %.0f dB, niveau %+.1f dB)", nm[st], hq ? "HQ" : "  ", fs, dB (th / own), dB (own / 0.25)); check (dB (al / own) < (hq ? -80 : fs > 50000 ? -55 : -38) && std::abs (dB (own / 0.25)) < 1.5, t, dB (al / own), "dB");
    }
    {   // transparente quand rien ne sature, et le reste du spectre ne bouge pas
        for (int hq = 0; hq < 2; ++hq) { BandProcessor p; p.prepare (48000); auto b = bell (3000, 0, 1); b.sat = true; b.drive = 50; p.set (b, true, false); const int n = 96000; Buf l = sine (48000, 80, 0.25, n), r = l; run (p, l, &r, 64, hq != 0); double e = std::abs (dB (level (l, 48000, 80, n / 2, n) / 0.25)); check (e < 0.05, hq ? "HQ : hors de la bande, le son ne bouge pas" : "hors de la bande, le son ne bouge pas", e, "dB"); }
        BandProcessor p; p.prepare (48000); auto b = bell (3000, 0, 1); b.sat = true; b.on = false; p.set (b, true, false); Rng g; Buf l (20000); for (auto& v : l) v = g.next() * 0.3f; Buf in = l, r = l; run (p, l, &r, 77, true); double e = 0; for (int i = 5000; i < 20000; ++i) e = std::max (e, (double) std::abs (l[(size_t) i] - in[(size_t) i - Saturator::kDelay])); check (e < 1e-6, "HQ, bande coupée : son intact, retardé de 64", dB (e), "dB");
        // en route, le retard du chemin saturé est le même : le sinus hors bande sort en phase
        BandProcessor q; q.prepare (48000); b.on = true; q.set (b, true, false); Buf s = sine (48000, 80, 0.25, 48000), s2 = s, o = s; run (q, s, &s2, 64, true); double d = 0; for (int i = 24000; i < 48000; ++i) d = std::max (d, (double) std::abs (s[(size_t) i] - o[(size_t) i - 64])); check (d < 0.004, "HQ en route : phase intacte hors de la bande", d / 0.25 * 100, "%");
    }
    // la voix : le niveau reste le même quand on pousse
    for (int st = 0; st < 4; ++st) { BandProcessor p; p.prepare (48000); auto b = bell (800, 0, 0.5f); b.sat = true; b.style = st; b.drive = 100; b.drive2 = true; p.set (b, true, false); Rng g; const int n = 48000 * 4; Buf l ((size_t) n), r; double y = 0; for (int i = 0; i < n; ++i) { y += 0.1 * (g.next() - y); l[(size_t) i] = (float) (y * (0.4 + 0.3 * std::sin (i / 5000.0))); } r = l; const Buf in = l; run (p, l, &r); double a = 0, c = 0; for (int i = n / 2; i < n; ++i) { a += in[(size_t) i] * in[(size_t) i]; c += l[(size_t) i] * l[(size_t) i]; } char t[100]; std::snprintf (t, 100, "%s, drive 100 %% x2 : niveau de sortie", nm[st]); check (std::abs (10 * std::log10 (c / a)) < 1.5, t, 10 * std::log10 (c / a), "dB"); }
}

// ---------------------------------------------------------------- le spectral et la séparation
static double rms (const Buf& x, int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) x[(size_t) i] * x[(size_t) i]; return std::sqrt (s / (b - a)); }
static Buf pink (int n, float a) { Rng g; double b0 = 0, b1 = 0, b2 = 0; Buf x ((size_t) n); for (auto& v : x) { const double w = g.next(); b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913; v = (float) (a * (b0 + b1 + b2 + w * 0.1848)); } return x; }
static double tone (const Buf& x, double fs, double f, int a, int b) { return dB (level (x, fs, f, a, b)); }

static void spectralTests()
{
    std::puts ("\n== SPECTRAL ==");
    for (double fs : { 44100.0, 96000.0, 192000.0 })
    {
        SpectralStage st; st.prepare (fs, 4); BandSettings b[2]; b[0] = bell (2000, 0, 0.4f); b[0].dyn = b[0].spectral = true; b[0].range = 0; const int n = (int) fs * 2, lat = st.latency(); Buf l = pink (n, 0.1f), r = l; const Buf in = l;
        for (int i = 0; i < n; i += 100) { const int m = std::min (100, n - i); float* x[2] { l.data() + i, r.data() + i }; st.process (x, 2, m, nullptr, 0, b, 1, false); }
        double e = 0; for (int i = lat * 3; i < n; ++i) e = std::max (e, (double) std::abs (l[(size_t) i] - in[(size_t) (i - lat)])); char t[120]; std::snprintf (t, 120, "%.0f : RANGE 0, le son ressort intact, %d plus tard", fs, lat); check (dB (e) < -110, t, dB (e), "dB");
    }
    for (int mode = 0; mode < 3; ++mode) for (double fs : { 48000.0, 96000.0 })
    {
        // du bruit rose et trois résonances ; la bande couvre tout le médium
        SpectralStage st; st.prepare (fs, 4); BandSettings b[1]; b[0] = bell (1500, 0, 0.3f); b[0].dyn = b[0].spectral = true; b[0].range = mode == 2 ? 9.0f : -12.0f; b[0].autoThr = false; b[0].specThr = 6; const int n = (int) fs * 6; Buf l = pink (n, 0.03f), r; const double tones[3] { 700, 1530, 2900 };
        for (double f : tones) for (int i = 0; i < n; ++i) l[(size_t) i] += (float) (0.03 * std::sin (2 * shapes::kPi * f * i / fs)); r = l; const Buf in = l; for (int i = 0; i < n; i += 256) { const int m = std::min (256, n - i); float* x[2] { l.data() + i, r.data() + i }; st.process (x, 2, m, nullptr, 0, b, 1, mode == 1); }
        double cut = 0; for (double f : tones) cut += (tone (l, fs, f, n / 2, n) - tone (in, fs, f, n / 2, n)) / 3; double all = dB (rms (l, n / 2, n) / rms (in, n / 2, n)); const char* nm[] { "phase minimale, RANGE -12", "phase linéaire, RANGE -12", "RANGE +9" };
        char t[140]; std::snprintf (t, 140, "%s, %.0f : les trois résonances", nm[mode], fs); check (mode == 2 ? cut > 3 : cut < -6, t, cut, "dB");
        // entre les résonances, le bruit ne bouge pas
        const auto a = spectrum (in, n / 2, 16), c = spectrum (l, n / 2, 16); double pa = 0, pc = 0; for (size_t i = (size_t) (1900 * 65536 / fs); i < (size_t) (2400 * 65536 / fs); ++i) { pa += a[i] * a[i]; pc += c[i] * c[i]; } const double between = 10 * std::log10 (pc / pa); std::snprintf (t, 140, "%s, %.0f : le bruit entre elles", nm[mode], fs); check (std::abs (between) < 1.2, t, between, "dB"); juce::ignoreUnused (all);
    }
    {   // réglage automatique : bruit rose seul contre voix résonante, à deux niveaux
        double got[2]; for (int k = 0; k < 2; ++k) { SpectralStage st; st.prepare (48000, 1); BandSettings b[1]; b[0] = bell (1500, 0, 0.3f); b[0].dyn = b[0].spectral = true; b[0].range = -10; const int n = 48000 * 5; Buf l = pink (n, k ? 0.03f : 0.003f), r; for (int i = 0; i < n; ++i) l[(size_t) i] += (float) ((k ? 0.05 : 0.005) * std::sin (2 * shapes::kPi * 1530 * i / 48000.0)); r = l; const Buf in = l; float* x[2] { l.data(), r.data() }; st.process (x, 2, n, nullptr, 0, b, 1, false); got[k] = tone (l, 48000, 1530, n / 2, n) - tone (in, 48000, 1530, n / 2, n); }
        check (std::abs (got[0] - got[1]) < 0.5 && got[0] < -5, "AUTO : même creux à deux niveaux d'enregistrement", got[0], "dB");
    }
    {   // seul le SIDE bouge
        SpectralStage st; st.prepare (48000, 1); BandSettings b[1]; b[0] = bell (1500, 0, 0.3f); b[0].dyn = b[0].spectral = true; b[0].range = -12; b[0].channel = 4; const int n = 48000 * 4; Buf m = pink (n, 0.03f), l = m, r = m; for (int i = 0; i < n; ++i) { const float s = (float) (0.05 * std::sin (2 * shapes::kPi * 1530 * i / 48000.0)); l[(size_t) i] += s; r[(size_t) i] -= s; } float* x[2] { l.data(), r.data() }; st.process (x, 2, n, nullptr, 0, b, 1, false); double e = 0; for (int i = 48000; i < n; ++i) e = std::max (e, std::abs (0.5 * (l[(size_t) i] + r[(size_t) i]) - m[(size_t) i - 2048])); check (dB (e) < -100, "SIDE : le MID ressort intact", dB (e), "dB");
    }
}

static void splitTests()
{
    std::puts ("\n== TRANSIENT / BODY ==");
    for (double fs : { 44100.0, 96000.0, 192000.0 })
    {
        SplitStage st; st.prepare (fs); const int n = (int) fs * 2, lat = st.latency(); Buf l = pink (n, 0.1f), r = pink (n, 0.05f); const Buf a = l, b = r; Buf tl ((size_t) n), tr ((size_t) n); SplitSettings s;
        for (int i = 0; i < n; i += 177) { const int m = std::min (177, n - i); float *x[2] { l.data() + i, r.data() + i }, *t[2] { tl.data() + i, tr.data() + i }; st.process (x, t, 2, m, s); }
        double e = 0; for (int i = lat; i < n; ++i) e = std::max ({ e, (double) std::abs (l[(size_t) i] + tl[(size_t) i] - a[(size_t) (i - lat)]), (double) std::abs (r[(size_t) i] + tr[(size_t) i] - b[(size_t) (i - lat)]) }); char t[120]; std::snprintf (t, 120, "%.0f : TRANSIENT + BODY = le son d'origine", fs); check (dB (e) < -130, t, dB (e), "dB");
    }
    // une nappe tenue (à garder dans BODY) et des coups (à mettre dans TRANSIENT)
    const char* nm[] { "Full Mix", "Drums", "Bass", "Vocal", "Keys", "Guitars" };
    for (int preset = 0; preset < 6; ++preset) for (int det = 0; det < 3; ++det)
    {
        if (det > 0 && preset > 0) continue; const double fs = 48000; const int n = 48000 * 6; Buf pad ((size_t) n), hit ((size_t) n); Rng g; for (int i = 0; i < n; ++i) { for (double f : { 110.0, 220.0, 331.0, 552.0, 1105.0, 2210.0 }) pad[(size_t) i] += (float) (0.03 * std::sin (2 * shapes::kPi * f * i / fs)); const int p = i % 24000; const double t = p / fs; hit[(size_t) i] = (float) (0.5 * std::exp (-t / 0.004) * g.next() * (p < 4800) + 0.4 * std::exp (-t / 0.012) * std::sin (2 * shapes::kPi * 1800 * t)); }
        auto part = [&] (const Buf& a, const Buf& b) { SplitStage st; st.prepare (fs); Buf x = a; if (! b.empty()) for (int i = 0; i < n; ++i) x[(size_t) i] += b[(size_t) i]; Buf t ((size_t) n), r = x, u = t; float *px[2] { x.data(), r.data() }, *pt[2] { t.data(), u.data() }; SplitSettings s; s.preset = preset; s.detector = det; st.process (px, pt, 2, n, s); return t; };
        const Buf t = part (pad, hit); const int lat = 2048, a = 96000; double hh = 0, th = 0, res = 0; for (int i = a; i < n; ++i) { const double h = hit[(size_t) i - lat], v = t[(size_t) i]; hh += h * h; th += v * h; res += v * v; }
        const double share = th / hh, quiet = [&] { double e = 0, p = 0; for (int i = a; i < n; ++i) if ((i - lat) % 24000 > 14000) { e += t[(size_t) i] * t[(size_t) i]; p += pad[(size_t) i - lat] * pad[(size_t) i - lat]; } return 10 * std::log10 (e / p + 1e-12); }();
        const char* dn[] { "Precise", "Precise+", "Classic" }; char s[160]; std::snprintf (s, 160, "%s / %s : part des coups dans TRANSIENT (nappe entre deux coups : %.0f dB)", nm[preset], dn[det], quiet); check (share > 0.6 && quiet < -20, s, share * 100, "%");
    }
}

// ---------------------------------------------------------------- le suivi de hauteur
static double vibrato (double base, double t) { return base * std::pow (2.0, 0.35 / 12 * std::sin (2 * shapes::kPi * 5.5 * t)); }
static void pitchTests()
{
    std::puts ("\n== HAUTEUR ==");
    for (double fs : { 44100.0, 96000.0 }) for (double base : { 33.0, 55.0, 98.0, 146.0, 220.0, 440.0, 880.0, 1760.0, 4200.0 })
    {
        PreciseTracker t; t.prepare (fs); const int n = (int) fs * 3; double ph = 0; std::vector<double> truth ((size_t) n); double worst = 0, sum = 0; int count = 0, bad = 0; Rng g;
        for (int i = 0; i < n; ++i)
        {
            const double f = vibrato (base, i / fs); truth[(size_t) i] = f; ph += f / fs; double v = 0; for (int h = 1; h < 24 && h * f < 0.45 * fs; ++h) { const double fr = h * f, form = 1 / (1 + std::pow ((fr - 600) / 350, 2)) + 0.6 / (1 + std::pow ((fr - 1400) / 300, 2)) + 0.06; v += form * std::sin (2 * shapes::kPi * h * ph) / std::sqrt ((double) h); }
            if (t.push ((float) (0.15 * v + 0.002 * g.next()), 50) && i > fs) { const double c = 1200 * std::log2 (t.hz() / truth[(size_t) (i - t.getLatency())]); ++count; if (std::abs (c) > 100) ++bad; else { worst = std::max (worst, std::abs (c)); sum += c * c; } }
        }
        char s[160]; std::snprintf (s, 160, "voix à %.0f Hz avec vibrato, %.0f : erreur (sauts : %.1f %%)", base, fs, 100.0 * bad / count); check (bad == 0 && std::sqrt (sum / count) < (base < 75 ? 40 : 12), s, std::sqrt (sum / count), "cents");
    }
    {   // mélodie rapide, silences et accords
        const double fs = 48000; PreciseTracker t; t.prepare (fs); const double notes[] { 220, 261.6, 329.6, 440, 392, 246.9, 220, 164.8 }; const int len = 9600; double ph = 0; int ok = 0, all = 0; for (int i = 0; i < len * 40; ++i) { const double f = notes[(i / len) % 8]; ph += f / fs; const double e = std::min (1.0, (i % len) / 300.0) * std::min (1.0, (len - i % len) / 900.0); double v = 0; for (int h = 1; h < 12; ++h) v += std::sin (2 * shapes::kPi * h * ph) / h; if (t.push ((float) (0.2 * e * v), 50) && i > 24000) { const int at = i - 2048, k = at % len; if (k > 1800 && k < len - 1200) { ++all; if (std::abs (1200 * std::log2 (t.hz() / notes[(at / len) % 8])) < 40) ++ok; } } }
        check (ok > 0.97 * all, "mélodie, une note toutes les 200 ms : temps passé sur la bonne note", 100.0 * ok / all, "%");
        for (int i = 0; i < 48000; ++i) t.push (0.0f, 50); check (t.hz() > 0 && ! t.voiced(), "silence : la dernière note est gardée", t.hz(), "Hz");
        const float held = t.hz(); Rng g; for (int i = 0; i < 96000; ++i) t.push (0.1f * g.next(), 50); check (std::abs (t.hz() - held) < 1, "bruit (souffle, consonnes) : la note ne bouge pas", t.hz(), "Hz");
        int moved = 0, c = 0; for (int i = 0; i < 96000; ++i) { double v = 0; for (double f : { 233.1, 277.2, 349.2, 415.3 }) v += std::sin (2 * shapes::kPi * f * i / fs) + 0.5 * std::sin (4 * shapes::kPi * f * i / fs); if (t.push ((float) (0.05 * v), 50)) { ++c; if (t.voiced()) ++moved; } } check (moved < 0.15 * c, "accord de quatre notes : prises pour une note", 100.0 * moved / c, "%");
    }
    { int bad = 0; for (int r = 0; r < 12; ++r) for (int s = 0; s < 13; ++s) for (double m = 30; m < 100; m += 0.3) { const int n = scales::nearest (m, scales::notes (r, s, 0), -1); if (n < 0 || ! ((scales::mask (s) >> ((n - r + 120) % 12)) & 1) || std::abs (n - m) > 2.01) ++bad; } check (bad == 0, "gammes : la note choisie est toujours dans la gamme", bad); }
}

// ---------------------------------------------------------------- le moteur entier
struct Rig
{
    std::unique_ptr<Engine> own = std::make_unique<Engine>(); Engine& e = *own; EngineSettings s; double fs;
    explicit Rig (double rate) : fs (rate) {}
    void start (int block = 512, int channels = 2) { e.prepare (Plan::from (s), fs, block, channels, s); }
    void play (juce::AudioBuffer<float>& b, int block, const juce::AudioBuffer<float>* key = nullptr) { const int n = b.getNumSamples(); for (int i = 0; i < n; i += block) { const int m = std::min (block, n - i); juce::AudioBuffer<float> v (b.getArrayOfWritePointers(), b.getNumChannels(), i, m); const float* k[2] { key ? key->getReadPointer (0, i) : nullptr, key ? key->getReadPointer (1, i) : nullptr }; e.process (v, s, key ? k : nullptr, key ? 2 : 0); } }
};
static juce::AudioBuffer<float> noise (int n, float a, bool wide = true) { const Buf l = pink (n, a), r = pink (n + 1000, a); juce::AudioBuffer<float> b (2, n); for (int i = 0; i < n; ++i) { b.setSample (0, i, l[(size_t) i]); b.setSample (1, i, wide ? r[(size_t) i + 1000] : l[(size_t) i]); } return b; }
static double apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int late, int from) { double e = 0; for (int c = 0; c < 2; ++c) for (int i = from; i < a.getNumSamples(); ++i) e = std::max (e, (double) std::abs (a.getSample (c, i) - b.getSample (c, i - late))); return dB (e); }

static void engineTests()
{
    std::puts ("\n== MOTEUR ==");
    struct Case { const char* name; std::function<void (EngineSettings&)> set; double limit; };
    auto sat = [] (BandSettings& b) { b.sat = true; b.on = false; };
    const Case cases[] {
        { "rien", [] (EngineSettings&) {}, -140 },
        { "pitch", [] (EngineSettings& s) { s.bands[0] = bell (500, 0); s.bands[0].track = true; }, -110 },
        { "spectral", [] (EngineSettings& s) { s.bands[0] = bell (500, 0); s.bands[0].dyn = s.bands[0].spectral = true; s.bands[0].range = 0; }, -110 },
        { "split", [] (EngineSettings& s) { s.bands[0] = bell (500, 0); s.bands[0].layer = 1; }, -110 },
        { "split + HQ d'un seul côté", [=] (EngineSettings& s) { s.bands[0] = bell (500, 0); s.bands[0].layer = 1; sat (s.bands[0]); s.hq = true; }, -110 },
        { "HQ x2 + pitch + spectral + split", [=] (EngineSettings& s) { for (int i = 0; i < 5; ++i) s.bands[(size_t) i] = bell (500, 0); sat (s.bands[0]); sat (s.bands[1]); s.hq = true; s.bands[2].track = true; s.bands[3].layer = 2; s.bands[4].dyn = s.bands[4].spectral = true; s.bands[4].range = 0; }, -105 },
        { "linéaire Low", [] (EngineSettings& s) { s.phase = 2; s.quality = 0; s.bands[0] = bell (500, 0); }, -100 }, { "linéaire Medium", [] (EngineSettings& s) { s.phase = 2; s.quality = 1; s.bands[0] = bell (500, 0); }, -100 }, { "linéaire High", [] (EngineSettings& s) { s.phase = 2; s.quality = 2; s.bands[0] = bell (500, 0); }, -100 },
        { "linéaire Very High", [] (EngineSettings& s) { s.phase = 2; s.quality = 3; s.bands[0] = bell (500, 0); }, -100 }, { "linéaire Maximum", [] (EngineSettings& s) { s.phase = 2; s.quality = 4; s.bands[0] = bell (500, 0); }, -95 }, { "naturelle", [] (EngineSettings& s) { s.phase = 1; s.bands[0] = bell (500, 0); }, -95 } };
    for (const auto& c : cases) for (double fs : { 44100.0, 96000.0 }) for (int block : { 64, 333 })
    {
        if (fs > 50000 && block == 64) continue; Rig r (fs); c.set (r.s); r.start (block); const int lat = r.e.getLatency(), n = lat + (int) fs; auto in = noise (n, 0.1f), out = in; r.play (out, block);
        char t[140]; std::snprintf (t, 140, "%s, %.0f, blocs de %d : son intact, latence %d (%.1f ms)", c.name, fs, block, lat, lat * 1000.0 / fs); const double e = apart (out, in, lat, lat + (int) (fs * 0.3)); check (e < c.limit, t, e, "dB");
    }
    // la même courbe dans tous les modes, y compris M et S
    for (int mode = 0; mode < 7; ++mode) for (double fs : { 48000.0, 96000.0 })
    {
        Rig r (fs); r.s.phase = mode == 0 ? 0 : mode == 1 ? 1 : 2; r.s.quality = juce::jmax (0, mode - 2); r.s.bands[0] = bell (300, 6, 2); r.s.bands[1] = bell (4000, -8, 1); r.s.bands[1].channel = 3; r.s.bands[2] = bell (9000, 5, 0.7f); r.s.bands[2].type = 2; r.s.bands[3] = bell (60, 0); r.s.bands[3].type = 3; r.s.bands[3].slope = 24; r.s.bands[4] = bell (1500, 4, 3); r.s.bands[4].channel = 1; r.start (512);
        const int n = 1 << 18; juce::AudioBuffer<float> x (2, n); x.clear(); const int at = (int) (fs * 0.05); x.setSample (0, at, 1.0f); r.play (x, 512); double worst = 0; for (double hz : { 100.0, 150.0, 300.0, 700.0, 1500.0, 2500.0, 4000.0, 7000.0, 12000.0, 18000.0 })
        {
            std::complex<double> L, R; for (int i = 0; i < n; ++i) { const auto w = std::polar (1.0, -2 * shapes::kPi * hz * i / fs); L += w * (double) x.getSample (0, i); R += w * (double) x.getSample (1, i); }
            auto g = [&] (int b) { const auto& v = r.s.bands[(size_t) b]; return std::abs (shapes::build (v.type, v.freq, v.gain, v.q, v.slope, fs).analog (hz)); }; const double all = g (0) * g (2) * g (3), m = g (1); juce::ignoreUnused (m);
            if (mode >= 2) { const double a = all * g (4), ll = a * 0.5 * (m + 1), lr = a * 0.5 * (m - 1); worst = std::max ({ worst, std::abs (dB (std::abs (L) / ll)), std::abs (std::abs (R) - std::abs (lr)) * 8 }); }
            else { const double sum = std::abs (L + R), dif = std::abs (L - R); const double a = all * g (4); worst = std::max ({ worst, std::abs (dB (sum / (a * m))), std::abs (dB (dif / a)) }); }
        }
        const char* nm[] { "Zero Latency", "Natural", "Low", "Medium", "High", "Very High", "Maximum" }; char t[120]; std::snprintf (t, 120, "%s %.0f : 5 bandes St, L, M contre la courbe analogique (100 Hz - 18 kHz)", nm[mode], fs); check (worst < (mode == 2 ? 0.5 : 0.12), t, worst, "dB");
    }
    {   // linéaire : la phase est plate, y compris pour une bande dynamique, qui suit bien
        Rig r (48000); r.s.phase = 2; r.s.quality = 1; r.s.bands[0] = bell (1000, 0, 1); r.s.bands[0].dyn = true; r.s.bands[0].range = -10; r.s.bands[0].autoThr = false; r.s.bands[0].thr = -40; r.start (128); const int n = 48000 * 3; juce::AudioBuffer<float> x (2, n); for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) x.setSample (c, i, (float) ((i > 48000 ? 0.4 : 0.0004) * std::sin (2 * shapes::kPi * 1000 * i / 48000.0))); auto in = x; r.play (x, 128); Buf a (x.getReadPointer (0), x.getReadPointer (0) + n); const double full = dB (level (a, 48000, 1000, 120000, n) / 0.4); check (std::abs (full + 10) < 0.4, "linéaire Medium, bande dynamique : RANGE atteint", full, "dB");
        const auto s = spectrum (a, n - 32768, 15); double h = 0; for (size_t i = 20; i < s.size(); ++i) if (std::abs (i * 48000.0 / 32768 - 1000) > 60) h = std::max (h, s[i]); check (dB (h / 0.126) < -80, "linéaire Medium, bande dynamique : distorsion d'un son tenu", dB (h / 0.126), "dB");
    }
    // le suivi de hauteur : la bande est sur la bonne harmonique au bon moment
    for (int mode : { 0, 2 })
    {
        Rig r (48000); r.s.phase = mode; r.s.quality = 1; r.s.bands[0] = bell (1000, -18, 8); r.s.bands[0].track = true; r.s.bands[0].harmonic = 2; r.s.bands[0].speed = 85; r.start (256); const int n = 48000 * 4; juce::AudioBuffer<float> x (2, n); double p = 0; for (int i = 0; i < n; ++i) { const double f = 220 * std::pow (2.0, 0.5 * std::sin (2 * shapes::kPi * 0.8 * i / 48000.0)); p += f / 48000; double v = 0.1 * std::sin (2 * shapes::kPi * p) + 0.1 * std::sin (4 * shapes::kPi * p) + 0.1 * std::sin (6 * shapes::kPi * p); x.setSample (0, i, (float) v); x.setSample (1, i, (float) v); }
        r.play (x, 256); const int lat = r.e.getLatency(); double c[3] {}; p = 0; std::complex<double> z[3]; int k = 0; for (int i = 0; i < n - lat; ++i) { p += 220 * std::pow (2.0, 0.5 * std::sin (2 * shapes::kPi * 0.8 * i / 48000.0)) / 48000; if (i < 48000) continue; for (int h = 0; h < 3; ++h) z[h] += (double) x.getSample (0, i + lat) * std::polar (1.0, -2 * shapes::kPi * (h + 1) * p); ++k; } for (int h = 0; h < 3; ++h) c[h] = dB (2 * std::abs (z[h]) / k / 0.1);
        char t[140]; std::snprintf (t, 140, "suivi H2 sur un glissando d'une octave, %s (H1 %.1f, H3 %.1f dB)", mode ? "linéaire" : "zéro", c[0], c[2]); check (c[1] < -14 && c[0] > -2 && c[2] > -3, t, c[1], "dB");
    }
    {   // AUTO GAIN et écoutes
        Rig r (48000); r.s.autoGain = true; r.s.bands[0] = bell (300, 9, 0.5f); r.s.bands[1] = bell (4000, 6, 0.4f); r.start (512); auto in = noise (48000 * 8, 0.05f), out = in; r.play (out, 512); auto lu = [] (const juce::AudioBuffer<float>& b) { Biquad a, h; a.setCoeffs (BiquadCoeffs::highShelf (48000, 1681, 4, 0.707)); h.setCoeffs (BiquadCoeffs::highpass (48000, 38, 0.5)); double e = 0; for (int i = 0; i < b.getNumSamples(); ++i) { const float v = h.process (a.process (b.getSample (0, i), 0), 0); if (i > 200000) e += (double) v * v; } return 10 * std::log10 (e); }; const double d = lu (out) - lu (in); check (std::abs (d) < 0.4, "AUTO GAIN : même volume perçu après +9 et +6 dB", d, "dB");
        Rig q (48000); q.s.bands[0] = bell (1000, 12, 1); q.s.monitor.kind = Monitor::bandDelta; q.start (512); auto a = noise (96000, 0.05f), b = a; q.play (b, 512); q.s.monitor.kind = Monitor::none; q.start (512); auto w = a; q.play (w, 512); double e = 0; for (int i = 48000; i < 96000; ++i) e = std::max (e, (double) std::abs (b.getSample (0, i) - (w.getSample (0, i) - a.getSample (0, i)))); check (dB (e) < -100, "BAND DELTA : exactement ce que la bande ajoute", dB (e), "dB");
        q.s.monitor.kind = Monitor::globalDelta; q.start (512); auto g = a; q.play (g, 512); e = 0; for (int i = 48000; i < 96000; ++i) e = std::max (e, (double) std::abs (g.getSample (0, i) - b.getSample (0, i))); check (dB (e) < -100, "GLOBAL DELTA : la même chose avec une seule bande", dB (e), "dB");
        q.s.monitor = {}; q.s.monitor.kind = Monitor::solo; for (int t = 0; t < 7; ++t) { q.s.bands[0].type = t; q.start (512); auto o = a; q.play (o, 512); const float p = o.getMagnitude (48000, 48000); char s[80]; std::snprintf (s, 80, "SOLO %s : niveau", shapeName[t]); check (p > 0.001f && p < 1.0f, s, dB (p), "dBFS"); }
    }
    {   // changer de mode en marche : pas de claquement ; réglages au hasard : jamais de NaN
        Rng g; auto u = [&] { return 0.5f + 0.5f * g.next(); }; double top = 0; bool bad = false; Rig r (48000); for (int round = 0; round < 60; ++round)
        {
            for (auto& b : r.s.bands) { b = {}; if (u() > 0.4f) continue; b.used = true; b.on = u() > 0.2f; b.type = (int) (u() * 9.99f); b.freq = 10 * std::pow (3000.0f, u()); b.gain = 48 * u() - 24; b.q = 0.025f * std::pow (1600.0f, u()); b.slope = 6 + u() * 97; b.channel = (int) (u() * 4.99f); b.layer = (int) std::max (0.0f, u() * 5 - 2.01f); b.dyn = u() > 0.5f; b.spectral = u() > 0.7f; b.range = 48 * u() - 24; b.autoThr = u() > 0.5f; b.attack = 100 * u(); b.release = 100 * u(); b.scExt = u() > 0.7f; b.scFree = u() > 0.7f; b.scChannel = (int) (u() * 5.99f); b.sat = u() > 0.7f; b.style = (int) (u() * 3.99f); b.drive = 100 * u(); b.satPost = u() > 0.5f; b.track = u() > 0.8f; b.live = u() > 0.5f; b.harmonic = 1 + (int) (u() * 15); b.snap = u() > 0.5f; b.speed = 100 * u(); }
            r.s.phase = (int) (u() * 2.99f); r.s.quality = (int) (u() * 3.5f); r.s.hq = u() > 0.6f; r.s.autoGain = u() > 0.5f; r.s.split.preset = (int) (u() * 6.99f); r.s.split.detector = (int) (u() * 2.99f); r.s.monitor.kind = u() > 0.6f ? (int) (u() * 6.99f) : 0; r.s.monitor.band = (int) (u() * 23); r.s.monitor.what = 1 + (int) (u() * 1.99f); const int block = 1 + (int) (u() * 1000); r.start (block); auto x = noise (24000, 0.05f), k = noise (24000, 0.1f); r.play (x, block, &k); for (int c = 0; c < 2; ++c) for (int i = 0; i < 24000; ++i) { const float v = x.getSample (c, i); if (! std::isfinite (v)) bad = true; top = std::max (top, (double) std::abs (v)); }
        }
        check (! bad, "60 réglages au hasard (tout mélangé) : aucun nombre invalide, crête", dB (top), "dBFS");
    }
}
static int cpuBlock = 128;
static void cpuTests()
{
    std::printf ("\n== CHARGE (un coeur, 48 kHz, blocs de %d) ==\n", cpuBlock);
    const int N = cpuBlock; auto time = [N] (const char* name, std::function<void (EngineSettings&)> set, double limit)
    {
        Rig r (48000); set (r.s); r.start (N); auto x = noise (48000 * 3, 0.1f); r.play (x, N); const int n = x.getNumSamples(); double worst = 0; const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i + N <= n; i += N) { const auto a = std::chrono::steady_clock::now(); juce::AudioBuffer<float> v (x.getArrayOfWritePointers(), 2, i, N); r.e.process (v, r.s); worst = std::max (worst, std::chrono::duration<double> (std::chrono::steady_clock::now() - a).count()); } const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(); char t[120]; std::snprintf (t, 120, "%s (pire bloc : %.0f %%)", name, worst / (N / 48000.0) * 100); check (s / 3 * 100 < limit, t, s / 3 * 100, "%");
    };
    time ("vide", [] (EngineSettings&) {}, 1); time ("8 cloches", [] (EngineSettings& s) { for (int i = 0; i < 8; ++i) s.bands[(size_t) i] = bell (100.0f * (i + 1), 3); }, 2); time ("24 bandes à 48 dB/oct", [] (EngineSettings& s) { for (int i = 0; i < 24; ++i) { s.bands[(size_t) i] = bell (100.0f * (i + 1), 3); s.bands[(size_t) i].slope = 48; } }, 10); time ("24 dynamiques", [] (EngineSettings& s) { for (int i = 0; i < 24; ++i) { s.bands[(size_t) i] = bell (100.0f * (i + 1), 3); s.bands[(size_t) i].dyn = true; } }, 20);
    time ("spectral, 1 bande", [] (EngineSettings& s) { s.bands[0] = bell (1000, 0, 0.5f); s.bands[0].dyn = s.bands[0].spectral = true; }, 10); time ("spectral, 8 bandes", [] (EngineSettings& s) { for (int i = 0; i < 8; ++i) { s.bands[(size_t) i] = bell (200.0f * (i + 1), 0, 0.5f); s.bands[(size_t) i].dyn = s.bands[(size_t) i].spectral = true; } }, 25); time ("split", [] (EngineSettings& s) { s.bands[0] = bell (1000, 4); s.bands[0].layer = 1; }, 12); time ("suivi de hauteur", [] (EngineSettings& s) { s.bands[0] = bell (1000, 4); s.bands[0].track = true; }, 10); time ("saturation x3", [] (EngineSettings& s) { for (int i = 0; i < 3; ++i) { s.bands[(size_t) i] = bell (1000, 4); s.bands[(size_t) i].sat = true; } }, 15); time ("saturation HQ x3", [] (EngineSettings& s) { s.hq = true; for (int i = 0; i < 3; ++i) { s.bands[(size_t) i] = bell (1000, 4); s.bands[(size_t) i].sat = true; } }, 40);
    const char* q[] { "Low", "Medium", "High", "Very High", "Maximum" }; for (int k = 0; k < 5; ++k) time (q[k], [=] (EngineSettings& s) { s.phase = 2; s.quality = k; for (int i = 0; i < 6; ++i) s.bands[(size_t) i] = bell (200.0f * (i + 1), 3); }, 25); time ("Natural", [] (EngineSettings& s) { s.phase = 1; for (int i = 0; i < 6; ++i) s.bands[(size_t) i] = bell (200.0f * (i + 1), 3); }, 25); time ("Medium, 4 dynamiques", [] (EngineSettings& s) { s.phase = 2; for (int i = 0; i < 4; ++i) { s.bands[(size_t) i] = bell (200.0f * (i + 1), 3); s.bands[(size_t) i].dyn = true; } }, 25); time ("High, 4 dynamiques + M/S", [] (EngineSettings& s) { s.phase = 2; s.quality = 2; for (int i = 0; i < 4; ++i) { s.bands[(size_t) i] = bell (200.0f * (i + 1), 3); s.bands[(size_t) i].dyn = true; s.bands[(size_t) i].channel = i; } }, 40);
}

// ---- l'ancien moteur et le nouveau, côte à côte
#include "DSP/EqEngine.h"
namespace
{
void oldEngine()
{
    std::printf ("== AVANT / APRES ==\n");
    for (int kind = 0; kind < 7; ++kind)
    {
        juce::Random rnd (4); const double fs = 48000; const int block = 256, n = (int) fs * 3; EqEngine::Params p; EngineSettings s; auto& o = p.bands[0]; auto& b = s.bands[0];
        o.on = true; o.type = kind == 2 ? 3 : 0; o.freq = 300; o.gainDb = kind == 1 ? 4.0f : -8.0f; o.q = 5; o.slope = 1; o.follow = kind == 3 ? 0 : 2; o.dyn = kind == 1; o.thrDb = -40; o.rangeDb = -6;
        b.used = b.on = true; b.type = o.type; b.freq = 300; b.gain = o.gainDb; b.q = kind == 2 ? 5 / 0.70710678f : 5; b.slope = kind == 2 ? 24.0f : 12.0f; b.track = b.live = o.follow > 0; b.classic = true; b.dyn = o.dyn; b.thr = -40; b.range = -6;
        if (kind >= 4) { o.type = b.type = 0; o.follow = 2; b.track = b.live = true; o.gainDb = b.gain = -8; auto& o2 = p.bands[1]; auto& b2 = s.bands[1]; o2 = o; b2 = b; o2.freq = b2.freq = 600; o2.gainDb = b2.gain = 4; o2.q = b2.q = 4; o2.follow = 3; b2.harmonic = 2; o2.dyn = b2.dyn = true; }
        if (kind == 5) { auto& o3 = p.bands[2]; auto& b3 = s.bands[2]; o3 = p.bands[0]; b3 = s.bands[0]; o3.type = b3.type = 3; o3.gainDb = b3.gain = 0; o3.freq = b3.freq = 90; o3.q = 0.71f; b3.q = 0.71f / 0.70710678f; b3.slope = 24; o3.follow = 1; b3.cents = -1200; }
        if (kind == 6) { s.bands[1].q *= 1.0000003f; const double t0 = 0; juce::ignoreUnused (t0); }      // un cheveu d'arrondi
        EqEngine a; auto e = std::make_unique<Engine>(); a.prepare (0, fs, block, 2, p); e->prepare (Plan::from (s), fs, block, 2, s); double ph = 0, worst = 0, sum = 0, ref = 0, fdiff = 0; int where = -1;
        for (int at = 0; at + block <= n; at += block)
        {
            juce::AudioBuffer<float> x (2, block), y (2, block); for (int i = 0; i < block; ++i) { const double t = (at + i) / fs, hz = 180 * std::pow (2.0, std::floor (t * 2) / 12) * (1 + 0.01 * std::sin (t * 35)); ph += 6.283185307 * hz / fs; double v = 0; for (int k = 1; k < 12; ++k) v += std::sin (ph * k) / k; for (int c = 0; c < 2; ++c) { const float w = (float) (0.1 * (v * (c ? 0.9 : 1) * (kind == 6 ? 0.5 + 0.5 * std::sin (t * 4.4) : 1.0) + (kind >= 4 ? rnd.nextFloat() * 2 - 1 : 0))); x.setSample (c, i, w); y.setSample (c, i, w); } }
            a.process (x, p); e->process (y, s); fdiff = juce::jmax (fdiff, (double) std::abs (a.getBandFreq (0) - e->bandFreq (0)));
            for (int i = 0; i < block; ++i) { const double d = x.getSample (0, i) - y.getSample (0, i); sum += d * d; ref += x.getSample (0, i) * x.getSample (0, i); if (std::abs (d) > 1e-4 && where < 0) where = at + i; worst = juce::jmax (worst, std::abs (d)); }
        }
        std::printf ("  %d : %.1f dB, pic %.2e, premier ecart a %d, frequence %.4f Hz\n", kind, 10 * std::log10 (sum / ref + 1e-30), worst, where, fdiff);
    }
}
}

/** La FFT vectorielle : même résultat que celle de JUCE, et combien de fois plus vite. */
static void fftTests()
{
    using C = std::complex<float>; juce::Random rnd (7);
    { std::vector<float> x (100003), l (x), e (x); double dl = 0, de = 0; for (auto& v : x) v = std::pow (10.0f, rnd.nextFloat() * 14 - 9); onirique::decibels (x.data(), l.data(), (int) x.size()); for (size_t i = 0; i < x.size(); ++i) dl = juce::jmax (dl, std::abs (l[i] - 20 * std::log10 ((double) x[i]))); for (auto& v : x) v = rnd.nextFloat() * 100 - 80; onirique::exponential (x.data(), e.data(), (int) x.size()); for (size_t i = 0; i < x.size(); ++i) de = juce::jmax (de, std::abs (e[i] / std::exp ((double) x[i]) - 1)); check (dl < 1e-4, "logarithme rapide, ecart le plus grand", dl, "dB"); check (de < 1e-6, "exponentielle rapide, ecart relatif le plus grand", de); }
    for (int order = 5; order <= 16; ++order)
    {
        const int n = 1 << order; juce::dsp::FFT old (order); onirique::Fft now (order); std::vector<C> x ((size_t) n), a (x), b (x), back (x); for (auto& v : x) v = { rnd.nextFloat() * 2 - 1, rnd.nextFloat() * 2 - 1 };
        auto far = [] (const float* p, const float* q, int m) { double e = 0, s = 0; for (int i = 0; i < m; ++i) { e += juce::square ((double) p[i] - q[i]); s += juce::square ((double) q[i]); } return 10 * std::log10 (e / s + 1e-30); };
        old.perform (x.data(), a.data(), false); now.perform (x.data(), b.data(), false); const double e1 = far ((float*) b.data(), (float*) a.data(), 2 * n); now.perform (b.data(), back.data(), true); const double e2 = far ((float*) back.data(), (float*) x.data(), 2 * n);
        std::vector<float> r ((size_t) n * 2 + 2, 0.0f), q (r), o (r); for (int i = 0; i < n; ++i) r[(size_t) i] = q[(size_t) i] = o[(size_t) i] = rnd.nextFloat() * 2 - 1;
        old.performRealOnlyForwardTransform (r.data(), true); now.performRealOnlyForwardTransform (q.data(), true); const double e3 = far (q.data(), r.data(), n + 2); now.performRealOnlyInverseTransform (q.data()); const double e4 = far (q.data(), o.data(), n);
        const int turns = juce::jmax (4, (1 << 21) / n); auto time = [&] (auto& f) { double best = 1e9; for (int k = 0; k < 5; ++k) { const double t = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < turns; ++i) { std::copy (o.begin(), o.end(), q.begin()); f.performRealOnlyForwardTransform (q.data(), true); f.performRealOnlyInverseTransform (q.data()); } best = juce::jmin (best, juce::Time::getMillisecondCounterHiRes() - t); } return best * 1000 / turns; };
        const double t0 = time (old), t1 = time (now); check (e1 < -115 && e2 < -115 && e3 < -115 && e4 < -115, ("FFT " + juce::String (n) + " : aller-retour " + juce::String (t0, 1) + " us avant, " + juce::String (t1, 1) + " us maintenant (x" + juce::String (t0 / t1, 1) + "), ecart").toRawUTF8(), juce::jmax (e1, e2, e3, e4), "dB");
    }
}

/** La convolution : comparée au calcul direct, avec des blocs de toutes les tailles, en stéréo croisée, puis pendant un changement de filtre. */
static void convolverTests()
{
    juce::Random rnd (3); for (int taps : { 1024, 3000, 16384 }) for (int part : { 1024, 2048 })
    {
        const int n = 24000; juce::AudioBuffer<float> d (2, taps), k (2, taps), x (2, n), y (2, n); for (int c = 0; c < 2; ++c) { for (int i = 0; i < taps; ++i) { const float e = std::exp (-5.0f * (float) i / (float) taps) * 0.05f; d.setSample (c, i, e * (rnd.nextFloat() * 2 - 1)); k.setSample (c, i, e * (rnd.nextFloat() * 2 - 1)); } for (int i = 0; i < n; ++i) x.setSample (c, i, rnd.nextFloat() * 2 - 1); }
        y.makeCopyOf (x); onirique::Convolver e; e.prepare (taps, part, 2); e.start (e.make (d, &k)); const int sizes[] { 1, 7, 32, 64, 100, 128, 511, 1024, 1500 };
        for (int i = 0, q = 0; i < n; ++q) { const int m = juce::jmin (n - i, sizes[rnd.nextInt (9)]); if (q == 12) e.send (e.make (d, &k)); float* p[2] { y.getWritePointer (0, i), y.getWritePointer (1, i) }; e.process (p, m); i += m; }
        double err = 0, ref = 0; for (int i = 0; i < n; i += 37) for (int c = 0; c < 2; ++c) { double v = 0; for (int j = 0; j < taps && j <= i; ++j) v += (double) d.getSample (c, j) * x.getSample (c, i - j) + (double) k.getSample (c, j) * x.getSample (1 - c, i - j); err += juce::square (v - y.getSample (c, i)); ref += v * v; }
        check (err < ref * 1e-11, ("convolution, " + juce::String (taps) + " points, blocs de " + juce::String (part) + " : ecart avec le calcul direct").toRawUTF8(), 10 * std::log10 (err / ref + 1e-30), "dB");
    }
}

int main (int argc, char** argv)
{
    const juce::String w = argc > 1 ? argv[1] : "tout"; auto want = [&] (const char* n) { return w == "tout" || w == n; };
    if (want ("formes")) shapesTests();
    if (want ("bandes")) bandTests();
    if (want ("saturation")) satTests();
    if (want ("spectral")) spectralTests();
    if (want ("split")) splitTests();
    if (want ("hauteur")) pitchTests();
    if (want ("moteur")) engineTests(); if (want ("avant")) oldEngine();
    if (argc > 2) cpuBlock = juce::String (argv[2]).getIntValue(); if (want ("fft")) fftTests(); if (want ("conv")) convolverTests(); if (want ("charge")) cpuTests();
    std::printf ("\n%d mesures, %d échec(s)\n", checks, failures); return failures > 0;
}
