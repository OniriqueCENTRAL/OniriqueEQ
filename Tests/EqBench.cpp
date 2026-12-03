// Banc d'essai de l'ONIRIQUE EQ (hors du plugin) : le suivi de la fondamentale (FOLLOW).
//   EqBench            tous les essais
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include "DSP/EqEngine.h"
#include "Parameters.h"
#include "EditHistory.h"
#include <cstdio>
#include <map>

using namespace onirique;
namespace
{
int failures = 0;
constexpr double pi = 3.14159265358979323846;

void check (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "  ok " : "ECHEC", what.toRawUTF8());
    if (! ok) ++failures;
}

/** Une voix de synthèse : 12 harmoniques qui décroissent, la hauteur donnée échantillon par échantillon. */
std::vector<float> voice (const std::function<double (int)>& hzAt, int n, double fs, float level = 0.25f)
{
    std::vector<float> y ((size_t) n);
    double ph = 0.0;
    for (int i = 0; i < n; ++i)
    {
        ph += 2.0 * pi * hzAt (i) / fs;
        double v = 0.0;
        for (int k = 1; k <= 12; ++k) v += std::sin (ph * k) / (double) k;
        y[(size_t) i] = (float) (level * 0.6 * v);
    }
    return y;
}

/** Ce que le détecteur donne, analyse après analyse (blocs de 256). */
std::vector<std::pair<float, bool>> track (const std::vector<float>& x, double fs)
{
    PitchTracker t;
    t.prepare (fs);
    std::vector<std::pair<float, bool>> out;
    for (size_t i = 0; i + 256 <= x.size(); i += 256)
    {
        const float* p[1] { x.data() + i };
        t.process (p, 1, 256);
        out.push_back ({ t.f0(), t.isVoiced() });
    }
    return out;
}

/** L'amplitude de la composante à f sur [start, start + len) (fenêtre de Hann). */
double component (const std::vector<float>& x, int start, int len, double f, double fs)
{
    double s = 0.0, c = 0.0, w = 0.0;
    for (int i = 0; i < len; ++i)
    {
        const double h = 0.5 - 0.5 * std::cos (2.0 * pi * i / len), a = 2.0 * pi * f * (start + i) / fs;
        s += x[(size_t) (start + i)] * std::sin (a) * h; c += x[(size_t) (start + i)] * std::cos (a) * h; w += h;
    }
    return 2.0 * std::sqrt (s * s + c * c) / w;
}

/** Passe x (mono) dans le moteur, avec ces bandes, ce mode de phase ; rend la sortie recalée de la latence. */
std::vector<float> render (const std::vector<float>& x, EqEngine::Params p, int mode, double fs, int* latencyOut = nullptr)
{
    EqEngine e;
    e.prepare (mode, fs, 256, 1, p);
    if (mode != 0) juce::Thread::sleep (300);              // le FIR se calcule sur son fil
    std::vector<float> y = x;
    const int lat = e.getLatency();
    y.resize (x.size() + (size_t) lat, 0.0f);
    for (size_t i = 0; i < y.size(); i += 256)
    {
        const int n = (int) juce::jmin ((size_t) 256, y.size() - i);
        float* ch[1] { y.data() + i };
        juce::AudioBuffer<float> b (ch, 1, n);
        e.process (b, p);
    }
    if (latencyOut != nullptr) *latencyOut = lat;
    return { y.begin() + lat, y.end() };
}

EqEngine::Params followBand (int follow, float gainDb, float q, int type = ParametricEQ::bell)
{
    EqEngine::Params p;
    auto& b = p.bands[0];
    b.on = true; b.type = type; b.freq = 1000.0f; b.gainDb = gainDb; b.q = q; b.follow = follow;
    return p;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double fs = 48000.0;
    std::printf ("== EqBench : FOLLOW (la fondamentale de la voix)\n\n");

    // ---- 1) la justesse : des notes tenues, de la basse au soprano
    {
        std::printf ("-- notes tenues : fondamentale détectée (médiane), écart\n");
        bool ok = true;
        for (double hz : { 82.4, 110.0, 196.0, 261.6, 440.0, 659.3, 880.0 })
        {
            const auto t = track (voice ([hz] (int) { return hz; }, (int) fs, fs), fs);
            std::vector<float> v;
            int voicedCount = 0;
            for (size_t i = t.size() / 4; i < t.size(); ++i) { v.push_back (t[i].first); voicedCount += t[i].second ? 1 : 0; }
            std::sort (v.begin(), v.end());
            const double med = v[v.size() / 2], err = 100.0 * (med / hz - 1.0);
            const double vr = 100.0 * voicedCount / (double) v.size();
            std::printf ("   %7.1f Hz -> %7.2f Hz  (%+.2f %%, voisé %3.0f %%)\n", hz, med, err, vr);
            ok &= std::abs (err) < 0.5 && vr > 98.0;
        }
        check (ok, juce::String::fromUTF8 ("de 82 à 880 Hz : la note à moins de 0,5 % (moins d'un dixième de demi-ton), voisée"));
    }
    // ---- 2) une mélodie et un vibrato : le suivi colle à la note
    {
        auto melody = [fs] (int i) { const double t = i / fs; const double base = t < 0.5 ? 220.0 : t < 1.0 ? 329.6 : 246.9;
                                     return base * std::pow (2.0, 0.5 / 12.0 * std::sin (2.0 * pi * 5.5 * t)); };   // vibrato ±50 cents
        const auto t = track (voice (melody, (int) (1.5 * fs), fs), fs);
        double worst = 0.0;
        for (size_t k = 0; k < t.size(); ++k)
        {
            const int i = (int) ((k + 1) * 256);
            const double tt = i / fs;
            // 40 ms après chaque changement de note : le temps de l'analyse
            if (tt < 0.04 || std::abs (tt - 0.5) < 0.04 || std::abs (tt - 1.0) < 0.04) continue;
            // la note de référence, au milieu de la fenêtre d'analyse (~10 ms avant)
            const double ref = melody (juce::jmax (0, i - (int) (0.010 * fs)));
            worst = juce::jmax (worst, std::abs (1200.0 * std::log2 (t[k].first / ref)));
        }
        std::printf ("   mélodie 220 / 330 / 247 Hz avec vibrato de ±50 cents : pire écart %.0f cents\n", worst);
        check (worst < 35.0, juce::String::fromUTF8 ("mélodie et vibrato : la bande suit la note (pire écart ") + juce::String (worst, 0) + " cents)");
    }
    // ---- 3) pas de note : souffle (bruit), silence
    {
        juce::Random r (7);
        std::vector<float> noise ((size_t) fs);
        for (auto& v : noise) v = 0.2f * (r.nextFloat() * 2.0f - 1.0f);
        int voicedNoise = 0;
        const auto tn = track (noise, fs);
        for (auto& [f, v] : tn) voicedNoise += v ? 1 : 0;
        const auto ts = track (std::vector<float> ((size_t) fs, 0.0f), fs);
        int voicedSilence = 0;
        for (auto& [f, v] : ts) voicedSilence += v ? 1 : 0;
        std::printf ("   souffle : voisé %.0f %% ; silence : voisé %d analyses\n", 100.0 * voicedNoise / tn.size(), voicedSilence);
        check (voicedNoise < (int) tn.size() / 20 && voicedSilence == 0, juce::String::fromUTF8 ("souffle et silence : pas de note (la bande s'efface)"));
    }

    // ---- 4) une bande FOLLOW F0 à −12 dB : la fondamentale baisse sur chaque note, H2 presque pas
    {
        const double notes[3] = { 220.0, 329.6, 246.9 };
        auto steps = [&] (int i) { return notes[juce::jlimit (0, 2, (int) (i / (0.5 * fs)))]; };
        const auto x = voice (steps, (int) (1.5 * fs), fs);
        for (int mode = 0; mode < 3; ++mode)
        {
            const auto y = render (x, followBand (2, -12.0f, 4.0f), mode, fs);
            const auto stat = render (x, [] { auto p = followBand (0, -12.0f, 4.0f); p.bands[0].freq = 220.0f; return p; }(), mode, fs);
            double worstF0 = -100.0, worstH2 = -100.0, staticOther = -100.0;
            for (int k = 0; k < 3; ++k)
            {
                const int start = (int) ((k * 0.5 + 0.15) * fs), len = (int) (0.30 * fs);
                const double f0 = 20.0 * std::log10 (component (y, start, len, notes[k], fs) / component (x, start, len, notes[k], fs));
                const double h2 = 20.0 * std::log10 (component (y, start, len, 2.0 * notes[k], fs) / component (x, start, len, 2.0 * notes[k], fs));
                std::printf ("      note %d (%.1f Hz) : fondamentale %+.1f dB, H2 %+.1f dB\n", k, notes[k], f0, h2);
                worstF0 = juce::jmax (worstF0, f0);
                worstH2 = juce::jmax (worstH2, std::abs (h2));
                if (k > 0) staticOther = juce::jmax (staticOther, 20.0 * std::log10 (component (stat, start, len, notes[k], fs) / component (x, start, len, notes[k], fs)));
            }
            const char* names[3] { "ZERO LATENCY", "NATURAL PHASE", "LINEAR PHASE" };
            std::printf ("   %-14s fondamentale : %.1f dB au pire (une bande fixe à 220 Hz : %.1f dB sur les autres notes) ; H2 : %.1f dB\n",
                         names[mode], worstF0, staticOther, worstH2);
            check (worstF0 < -9.0 && worstH2 < 1.5, juce::String (names[mode]) + juce::String::fromUTF8 (" : la fondamentale de chaque note baisse (") + juce::String (worstF0, 1)
                                                        + juce::String::fromUTF8 (" dB), l'octave au-dessus reste (") + juce::String (worstH2, 1) + " dB)");
        }
    }
    // ---- 5) H3 : la bande suit la 3e harmonique
    {
        auto x = voice ([] (int) { return 196.0; }, (int) fs, fs);
        const auto y = render (x, followBand (4, -12.0f, 6.0f), 0, fs);
        const int start = (int) (0.4 * fs), len = (int) (0.5 * fs);
        const double h3 = 20.0 * std::log10 (component (y, start, len, 3.0 * 196.0, fs) / component (x, start, len, 3.0 * 196.0, fs));
        const double h1 = 20.0 * std::log10 (component (y, start, len, 196.0, fs) / component (x, start, len, 196.0, fs));
        check (h3 < -9.0 && std::abs (h1) < 1.0, juce::String::fromUTF8 ("FOLLOW H3 : la 3e harmonique baisse (") + juce::String (h3, 1) + " dB), la fondamentale non ("
                                                  + juce::String (h1, 1) + " dB)");
    }
    // ---- 6) sans DYN : le gain toujours appliqué (la voix se tait : la bande reste sur la dernière note)
    {
        auto x = voice ([] (int) { return 220.0; }, (int) (0.6 * fs), fs);
        juce::Random r (3);
        for (int i = 0; i < (int) (0.6 * fs); ++i) x.push_back (0.05f * (r.nextFloat() * 2.0f - 1.0f));   // puis un souffle
        const auto y = render (x, followBand (2, -12.0f, 4.0f), 0, fs);
        const int start = (int) (0.75 * fs), len = (int) (0.4 * fs);
        const double d = 20.0 * std::log10 (component (y, start, len, 220.0, fs) / component (x, start, len, 220.0, fs));
        check (d < -9.0, juce::String::fromUTF8 ("sans DYN : la bande agit tout le temps, sur la dernière note après la voix (") + juce::String (d, 1) + " dB)");
    }
    // ---- 6 bis) avec DYN : la note n'est creusée que quand elle dépasse le seuil
    {
        auto p = followBand (2, 0.0f, 4.0f);
        p.bands[0].dyn = true; p.bands[0].thrDb = -30.0f; p.bands[0].rangeDb = -12.0f;
        auto loud = voice ([] (int) { return 220.0; }, (int) fs, fs, 0.25f), quiet = voice ([] (int) { return 220.0; }, (int) fs, fs, 0.004f);
        const int start = (int) (0.4 * fs), len = (int) (0.5 * fs);
        const auto yl = render (loud, p, 0, fs), yq = render (quiet, p, 0, fs);
        const double dl = 20.0 * std::log10 (component (yl, start, len, 220.0, fs) / component (loud, start, len, 220.0, fs));
        const double dq = 20.0 * std::log10 (component (yq, start, len, 220.0, fs) / component (quiet, start, len, 220.0, fs));
        std::printf ("   DYN + FOLLOW x1 (seuil -30 dB, RANGE -12 dB) : voix forte %.1f dB, voix douce %.1f dB\n", dl, dq);
        check (dl < -6.0 && std::abs (dq) < 1.0, juce::String::fromUTF8 ("avec DYN : la note suivie n'est creusée que quand elle dépasse le seuil"));
    }
    // ---- 7) le coût : une bande FOLLOW, stéréo, blocs de 256 à 48 kHz
    {
        EqEngine e;
        auto p = followBand (2, -6.0f, 4.0f);
        e.prepare (0, fs, 256, 2, p);
        auto x = voice ([] (int) { return 220.0; }, 256, fs);
        std::vector<float> l = x, r = x;
        auto run = [&] (int blocks)
        {
            for (int k = 0; k < blocks; ++k) { float* ch[2] { l.data(), r.data() }; juce::AudioBuffer<float> b (ch, 2, 256); e.process (b, p); l = x; r = x; }
        };
        run (200);
        const auto t0 = juce::Time::getHighResolutionTicks();
        run (4000);
        const double us = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1.0e6 / 4000.0;
        const double pct = 100.0 * us / (1.0e6 * 256.0 / fs);
        std::printf ("   coût avec une bande FOLLOW : %.2f %% d'un cœur\n", pct);
        check (pct < 3.0, juce::String::fromUTF8 ("FOLLOW reste léger (") + juce::String (pct, 2) + juce::String::fromUTF8 (" % d'un cœur)"));
    }
    // ---- 8) la prise de voix réelle
    {
        const juce::File wav ("C:/Users/Nov/Downloads/OniriqueVocalBox/Prise de voix.wav");
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> rd { wav.existsAsFile() ? fm.createReaderFor (wav) : nullptr })
        {
            juce::AudioBuffer<float> b (1, (int) juce::jmin<juce::int64> (rd->lengthInSamples, (juce::int64) (rd->sampleRate * 12)));
            rd->read (&b, 0, b.getNumSamples(), 0, true, false);
            std::vector<float> x (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
            const auto t = track (x, rd->sampleRate);
            int voicedCount = 0;
            std::vector<float> notes;
            for (auto& [f, v] : t) if (v) { ++voicedCount; notes.push_back (f); }
            std::sort (notes.begin(), notes.end());
            const float lo = notes.empty() ? 0.0f : notes[notes.size() / 20], hi = notes.empty() ? 0.0f : notes[notes.size() * 19 / 20];
            std::printf ("   prise de voix : voisée %.0f %% du temps, notes de %.0f à %.0f Hz (90 % des analyses)\n", 100.0 * voicedCount / t.size(), lo, hi);
            check (voicedCount > (int) t.size() / 5 && lo > 60.0f && hi < 1100.0f, juce::String::fromUTF8 ("prise de voix : des notes trouvées, dans la tessiture d'une voix"));
        }
        else std::printf ("   (prise de voix absente)\n");
    }

    // ---- 9) annuler / rétablir
    {
        struct Dummy : juce::AudioProcessor
        {
            Dummy() : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}
            const juce::String getName() const override { return "x"; }
            void prepareToPlay (double, int) override {} void releaseResources() override {}
            void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
            double getTailLengthSeconds() const override { return 0; } bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
            juce::AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; }
            int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {}
            const juce::String getProgramName (int) override { return {}; } void changeProgramName (int, const juce::String&) override {}
            void getStateInformation (juce::MemoryBlock&) override {} void setStateInformation (const void*, int) override {}
        } proc;
        juce::AudioProcessorValueTreeState apvts (proc, nullptr, "STATE", createLayout());
        EditHistory h (apvts);
        auto* gain = apvts.getParameter (ids::peqGain[2]);
        auto* dyn = apvts.getParameter (ids::peqDyn[2]);
        auto settle = [&] { for (int i = 0; i < 4; ++i) h.poll(); };
        gain->setValueNotifyingHost (gain->convertTo0to1 (-6.0f)); settle();
        dyn->setValueNotifyingHost (1.0f); gain->setValueNotifyingHost (gain->convertTo0to1 (-9.0f)); settle();   // un pas, deux réglages
        h.undoStep();
        const bool back1 = std::abs (gain->convertFrom0to1 (gain->getValue()) + 6.0f) < 0.05f && dyn->getValue() < 0.5f;
        h.undoStep();
        const bool back0 = std::abs (gain->convertFrom0to1 (gain->getValue())) < 0.05f;
        h.redoStep(); h.redoStep();
        const bool again = std::abs (gain->convertFrom0to1 (gain->getValue()) + 9.0f) < 0.05f && dyn->getValue() > 0.5f;
        check (back1 && back0 && again, juce::String::fromUTF8 ("annuler / rétablir : chaque réglage revient, pas à pas, et revient encore"));
    }

    std::printf (failures == 0 ? "\nTOUT EST BON\n" : "\n%d ECHEC(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
