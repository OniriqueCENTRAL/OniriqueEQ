// L'hôte d'essai : charge le vrai .vst3, comme un DAW, et compare deux versions du plugin.
//   EqHost golden <plugin.vst3> <dossier>    enregistre pour chaque scénario l'état du projet et le son rendu
//   EqHost verify <plugin.vst3> <dossier>    rouvre ces projets avec cette version et mesure la différence
//   EqHost load   <plugin.vst3>              charge, ouvre la fenêtre, ferme, retire, trois fois
//   EqHost vie    <plugin.vst3> <voix.wav>   sauvegarde et réouverture, changements de mode en lecture, formats, vraie voix
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstdio>
#include <functional>
#include <map>

namespace
{
using Values = std::vector<std::pair<juce::String, juce::String>>;
struct Scenario
{
    juce::String name; double fs; int block; Values values; bool sidechain = false;
    std::function<void (juce::AudioPluginInstance&, int)> automate {};      // à chaque bloc : ce que ferait une automation
};

bool oldNames = true;
juce::AudioProcessorParameter* find (juce::AudioPluginInstance& p, const juce::String& name)
{
    if (oldNames) for (auto* q : p.getParameters()) if (q->getName (64) == "v1 " + name) return q;      // les réglages d'avant le remaster, dans la nouvelle version
    for (auto* q : p.getParameters()) if (q->getName (64) == name) return q;
    return nullptr;
}
void set (juce::AudioPluginInstance& p, const juce::String& name, const juce::String& text)
{
    if (auto* q = find (p, name)) q->setValueNotifyingHost (q->getValueForText (text));
    else { std::printf ("PARAMETRE ABSENT : %s\n", name.toRawUTF8()); std::exit (3); }
}

/** Un signal riche et toujours le même : bruit rose, une voix qui glisse, des coups. */
juce::AudioBuffer<float> material (double fs, double seconds, int seed)
{
    const int n = (int) (fs * seconds); juce::AudioBuffer<float> b (2, n); juce::Random r (seed); double ph = 0; float lp[2][3] {};
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs, hz = 180.0 * std::pow (2.0, std::floor (t * 2.0) / 12.0) * (1 + 0.01 * std::sin (t * 35));
        ph += juce::MathConstants<double>::twoPi * hz / fs; double v = 0;
        for (int k = 1; k <= 14 && k * hz < fs * 0.45; ++k) v += std::sin (ph * k) / k;
        const double env = 0.5 + 0.5 * std::sin (t * 4.4), beat = std::fmod (t, 0.5), hit = std::exp (-beat * 60);
        for (int c = 0; c < 2; ++c)
        {
            const float w = r.nextFloat() * 2 - 1; auto* s = lp[c]; s[0] = 0.997f * s[0] + 0.03f * w; s[1] = 0.96f * s[1] + 0.06f * w; s[2] = 0.6f * s[2] + 0.1f * w;
            b.setSample (c, i, (float) (0.12 * env * v * (c ? 0.9 : 1.0)) + 0.25f * (s[0] + s[1] + s[2]) + (float) (0.5 * hit * w));
        }
    }
    return b;
}

std::unique_ptr<juce::AudioPluginInstance> open (const juce::String& path, double fs, int block)
{
    juce::VST3PluginFormat f; juce::OwnedArray<juce::PluginDescription> d; f.findAllTypesForFile (d, path);
    if (d.isEmpty()) { std::printf ("illisible : %s\n", path.toRawUTF8()); std::exit (2); }
    juce::String e; auto p = f.createInstanceFromDescription (*d[0], fs, block, e);
    if (p == nullptr) { std::printf ("%s\n", e.toRawUTF8()); std::exit (2); }
    return p;
}

juce::AudioBuffer<float> render (juce::AudioPluginInstance& p, const Scenario& s, int& latency)
{
    auto layout = p.getBusesLayout(); if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = s.sidechain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    p.setBusesLayout (layout); p.setNonRealtime (true); p.prepareToPlay (s.fs, s.block); latency = p.getLatencySamples();
    const auto in = material (s.fs, 4.0, 7), sc = material (s.fs, 4.0, 21); const int n = in.getNumSamples(); juce::AudioBuffer<float> out (2, n);
    const int ch = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()); juce::MidiBuffer m;
    for (int at = 0, k = 0; at + s.block <= n; at += s.block, ++k)
    {
        if (s.automate) s.automate (p, k);
        juce::AudioBuffer<float> b (ch, s.block); b.clear();
        for (int c = 0; c < 2; ++c) { b.copyFrom (c, 0, in, c, at, s.block); if (s.sidechain && ch >= 4) b.copyFrom (2 + c, 0, sc, c, at, s.block); }
        p.processBlock (b, m); for (int c = 0; c < 2; ++c) out.copyFrom (c, at, b, c, 0, s.block);
    }
    p.releaseResources(); return out;
}

Values band (int i, int type, double hz, double db, double q, int slope = 1, Values extra = {})
{
    static const char* t[] { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch" }; static const char* s[] { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
    const juce::String b = "Band " + juce::String (i) + " ";
    Values v { { b + "On", "On" }, { b + "Type", t[type] }, { b + "Freq", juce::String (hz) }, { b + "Gain", juce::String (db) }, { b + "Q", juce::String (q) }, { b + "Slope", s[slope] } };
    for (auto& e : extra) v.push_back ({ b + e.first, e.second });
    return v;
}
Values operator+ (Values a, const Values& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

std::vector<Scenario> scenarios()
{
    const Values cloches = band (1, 0, 250, -4, 1.3) + band (2, 0, 3200, 5, 0.8) + band (3, 0, 12000, 6, 2.5) + band (4, 1, 110, 3, 0.71) + band (5, 2, 9000, 4, 0.6),
                 coupes = band (1, 3, 80, 0, 0.71, 0) + band (2, 3, 45, 0, 1.4, 3) + band (3, 4, 14000, 0, 0.71, 2) + band (4, 4, 9000, 0, 0.71, 0) + band (5, 5, 1000, 0, 6) + band (6, 3, 30, 0, 0.71, 1),
                 dyn = band (1, 0, 3500, 0, 2, 1, { { "Dynamic", "On" }, { "Threshold", "-36" }, { "Dynamic Range", "-9" } }) + band (2, 1, 150, 2, 0.71, 1, { { "Dynamic", "On" }, { "Threshold", "-30" }, { "Dynamic Range", "-6" } })
                     + band (3, 2, 8000, 0, 0.71, 1, { { "Dynamic", "On" }, { "Threshold", "-44" }, { "Dynamic Range", "5" } }),
                 suit = band (1, 0, 300, -8, 5, 1, { { "Follow", "x1" } }) + band (2, 0, 600, 4, 4, 1, { { "Follow", "x2" }, { "Dynamic", "On" }, { "Threshold", "-40" }, { "Dynamic Range", "-6" } }) + band (3, 3, 90, 0, 0.71, 1, { { "Follow", "x0.5" } });
    std::vector<Scenario> l;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const juce::String r = " " + juce::String ((int) fs);
        l.push_back ({ "cloches et shelfs" + r, fs, 512, cloches }); l.push_back ({ "coupes et notch" + r, fs, 256, coupes }); l.push_back ({ "dynamique" + r, fs, 128, dyn }); l.push_back ({ "suivi de la voix" + r, fs, 256, suit });
    }
    Values ext; for (auto& v : dyn) ext.push_back (v); ext.push_back ({ "Band 1 Sidechain", "On" }); ext.push_back ({ "Band 3 Sidechain", "On" });
    for (int k = 0; k < 4; ++k) { const char* n[] { "suivi x1", "suivi x2 dynamique", "suivi x2", "suivi x0.5 coupe-bas" }; l.push_back ({ n[k], 48000, 256, k == 0 ? band (1, 0, 300, -8, 5, 1, { { "Follow", "x1" } }) : k == 3 ? band (3, 3, 90, 0, 0.71, 1, { { "Follow", "x0.5" } }) : band (2, 0, 600, 4, 4, 1, k == 2 ? Values { { "Follow", "x2" } } : Values { { "Follow", "x2" }, { "Dynamic", "On" }, { "Threshold", "-40" }, { "Dynamic Range", "-6" } }) }); }
    l.push_back ({ "sidechain externe", 48000, 256, ext, true });
    l.push_back ({ "natural phase", 48000, 512, cloches + band (6, 3, 40, 0, 0.71, 1) + Values { { "Phase Mode", "Natural Phase" } } });
    l.push_back ({ "linear phase", 48000, 512, cloches + band (6, 3, 40, 0, 0.71, 1) + Values { { "Phase Mode", "Linear Phase" } } });
    l.push_back ({ "linear phase et dynamique", 48000, 512, dyn + band (5, 0, 700, -3, 1) + Values { { "Phase Mode", "Linear Phase" } } });
    l.push_back ({ "natural phase et suivi", 44100, 512, suit + band (5, 0, 700, -3, 1) + Values { { "Phase Mode", "Natural Phase" } } });
    l.push_back ({ "sortie -3 dB", 48000, 512, cloches + Values { { "Output", "-3" } } });
    l.push_back ({ "EQ coupe", 48000, 512, cloches + Values { { "EQ On", "Off" }, { "Output", "2" } } });
    l.push_back ({ "bypass", 48000, 512, cloches + Values { { "Bypass", "On" } } });
    l.push_back ({ "automation des anciens reglages", 48000, 256, cloches, false, [] (juce::AudioPluginInstance& p, int k)
    {
        auto go = [&] (const char* n, float v) { if (auto* q = find (p, n)) q->setValue (v); };
        go ("Band 1 Freq", 0.3f + 0.2f * std::sin ((float) k * 0.02f)); go ("Band 2 Gain", 0.5f + 0.4f * std::sin ((float) k * 0.05f)); if (k % 200 == 100) go ("Band 3 On", 0); if (k % 200 == 0) go ("Band 3 On", 1);
        go ("Output", 0.5f + 0.05f * std::sin ((float) k * 0.03f));
    } });
    return l;
}
juce::File named (const juce::File& dir, const Scenario& s, const char* ext) { return dir.getChildFile (s.name.replaceCharacter (' ', '_') + ext); }


void raw (juce::AudioPluginInstance& p, const juce::String& name, float v) { if (auto* q = find (p, name)) q->setValueNotifyingHost (v); else { std::printf ("PARAMETRE ABSENT : %s\n", name.toRawUTF8()); std::exit (3); } }
void breathe (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
bool pass (const juce::AudioBuffer<float>& in, int from, int n, juce::AudioPluginInstance& p, juce::AudioBuffer<float>& io, float* outL = nullptr)
{
    juce::MidiBuffer m; juce::AudioBuffer<float> b (io.getArrayOfWritePointers(), io.getNumChannels(), n); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, juce::jmin (c, in.getNumChannels() - 1), from % juce::jmax (1, in.getNumSamples() - n), n);
    p.processBlock (b, m); if (outL != nullptr) std::copy (b.getReadPointer (0), b.getReadPointer (0) + n, outL); for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) if (! std::isfinite (b.getSample (c, i)) || std::abs (b.getSample (c, i)) > 1000) return false; return true;
}
int life (const juce::String& path, const juce::String& voice, int only)
{
    oldNames = false; int bad = 0; auto say = [&bad] (bool ok, const juce::String& t) { if (! ok) ++bad; std::printf ("%s  %s\n", ok ? "ok   " : "ECHEC", t.toRawUTF8()); std::fflush (stdout); };
    // 1. des réglages au hasard partout, enregistrés puis rouverts dans un autre exemplaire
    if (only == 0 || only == 1) for (int seed = 1; seed <= 6; ++seed)
    {
        juce::Random r (seed); auto p = open (path, 48000, 256); p->prepareToPlay (48000, 256); for (auto* q : p->getParameters()) { const auto n = q->getName (64); if (n.startsWith ("v1 ") || n == "Bypass") continue; const float v = r.nextFloat(); q->setValueNotifyingHost (n.contains ("Gain") || n == "Output" ? 0.4f + 0.2f * v : v); } breathe (120);
        juce::MemoryBlock m; p->getStateInformation (m); auto q2 = open (path, 48000, 256); q2->setStateInformation (m.getData(), (int) m.getSize()); q2->prepareToPlay (48000, 256); breathe (60); int off = 0; juce::String first; for (int i = 0; i < p->getParameters().size(); ++i) { auto *x = p->getParameters()[i], *y = q2->getParameters()[i]; const auto tx = x->getCurrentValueAsText(), ty = y->getCurrentValueAsText(); if (tx != ty && ! (tx.getFloatValue() != 0 && std::abs (tx.getFloatValue() - ty.getFloatValue()) < 1e-4f * std::abs (tx.getFloatValue()))) { if (++off == 1) first = x->getName (64) + " " + x->getCurrentValueAsText() + " / " + y->getCurrentValueAsText(); } }
        auto r2 = open (path, 48000, 256); r2->setStateInformation (m.getData(), (int) m.getSize()); r2->prepareToPlay (48000, 256); breathe (60); const auto in = material (48000, 1.0, seed); juce::AudioBuffer<float> io (juce::jmax (2, p->getTotalNumInputChannels()), 256); std::vector<float> x (256), y (256); double d = 0, e = 1e-12; bool fine = true;
        for (int k = 0; k + 256 < in.getNumSamples() - 256; k += 256) { fine &= pass (in, k, 256, *q2, io, x.data()); fine &= pass (in, k, 256, *r2, io, y.data()); for (int i = 0; i < 256; ++i) { d += juce::square (x[(size_t) i] - y[(size_t) i]); e += juce::square (x[(size_t) i]); } }
        say (off == 0 && fine && 10 * std::log10 (d / e + 1e-20) < -100, "projet au hasard " + juce::String (seed) + " : " + juce::String (off) + " reglage different " + first + ", ecart du son a la reouverture " + juce::String (10 * std::log10 (d / e + 1e-20), 1) + " dB" + (fine ? "" : " SON INVALIDE"));
    }
    // 2. changer de mode pendant la lecture : une note pure, et on cherche le claquement (quatrième différence)
    if (only == 0 || only == 2) {
        auto p = open (path, 48000, 512); juce::AudioBuffer<float> sine (2, 960000); for (int i = 0; i < sine.getNumSamples(); ++i) for (int c = 0; c < 2; ++c) sine.setSample (c, i, 0.25f * std::sin ((float) std::fmod (i * 2 * juce::MathConstants<double>::pi * 300 / 48000, 2 * juce::MathConstants<double>::pi)));
        set (*p, "Band 1 Used", "On"); set (*p, "Band 1 Frequency", "300"); set (*p, "Band 1 Gain", "3"); p->prepareToPlay (48000, 512); breathe (60); juce::AudioBuffer<float> io (juce::jmax (2, p->getTotalNumInputChannels()), 512); std::vector<float> x (512); float h[4] {}; int at = 0;
        auto play = [&] (int blocks) { double worst = 0; for (int k = 0; k < blocks; ++k) { if (! pass (sine, at, 512, *p, io, x.data())) worst = 1e9; at += 512; for (float v : x) { worst = juce::jmax (worst, (double) std::abs (v - 4 * h[0] + 6 * h[1] - 4 * h[2] + h[3])); h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = v; } breathe (8); } return 20 * std::log10 (worst / 0.25 + 1e-12); };
        play (60); const double calm = play (30); std::printf ("       note tenue, sans rien toucher : %.1f dB\n", calm); struct Step { const char *what, *name; float v; };
        for (const auto& s : { Step { "Natural Phase", "Phase Mode", 0.5f }, Step { "Linear Phase", "Phase Mode", 1 }, Step { "qualite lineaire maximale", "Linear Phase Quality", 1 }, Step { "retour Zero Latency", "Phase Mode", 0 }, Step { "dynamique", "Band 1 Dynamics", 1 }, Step { "spectral", "Band 1 Spectral", 1 }, Step { "spectral coupe", "Band 1 Spectral", 0 }, Step { "split transient", "Band 1 Signal Target", 0.5f }, Step { "split normal", "Band 1 Signal Target", 0 }, Step { "saturation", "Band 1 Saturation", 1 }, Step { "HQ", "HQ Saturation", 1 }, Step { "HQ coupe", "HQ Saturation", 0 }, Step { "saturation coupee", "Band 1 Saturation", 0 }, Step { "suivi de note", "Band 1 Pitch Tracking", 1 }, Step { "suivi coupe", "Band 1 Pitch Tracking", 0 }, Step { "bande coupee", "Band 1 Enabled", 0 }, Step { "bande rallumee", "Band 1 Enabled", 1 }, Step { "bypass", "Bypass", 1 }, Step { "bypass coupe", "Bypass", 0 } })
        { if (find (*p, s.name) == nullptr) { std::printf ("       (absent : %s)\n", s.name); ++bad; continue; } raw (*p, s.name, s.v); const double c = play (45); say (c < -50, juce::String ("en lecture, ") + s.what + " : " + juce::String (c, 1) + " dB, latence " + juce::String (p->getLatencySamples())); }
    }
    // 3. tous les formats, tailles de bloc irrégulières, réglages lourds
    auto heavy = [] (juce::AudioPluginInstance& p) { for (int b = 1; b <= 8; ++b) { const juce::String n = "Band " + juce::String (b) + " "; raw (p, n + "Used", 1); set (p, n + "Frequency", juce::String (60 * std::pow (2.0, b))); set (p, n + "Gain", b % 2 ? "3" : "-4"); raw (p, n + "Dynamics", (float) (b % 2)); } raw (p, "Band 3 Spectral", 1); raw (p, "Band 5 Saturation", 1); raw (p, "Band 4 Pitch Tracking", 1); raw (p, "Band 2 Signal Target", 0.5f); };
    if (only == 0 || only == 3) for (const double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 }) { juce::String line; bool ok = true; for (const int block : { 16, 128, 1024, 4096 }) { auto p = open (path, fs, block); heavy (*p); p->prepareToPlay (fs, block); breathe (20); const auto in = material (fs, 0.5, block); juce::AudioBuffer<float> io (juce::jmax (2, p->getTotalNumInputChannels()), block); juce::Random r (block); const double t0 = juce::Time::getMillisecondCounterHiRes(); int at = 0; while (at + block < in.getNumSamples()) { const int n = r.nextInt (4) == 0 ? 1 + r.nextInt (block) : block; ok &= pass (in, at, n, *p, io); at += n; } line << "  " << block << ":" << juce::String (100 * (juce::Time::getMillisecondCounterHiRes() - t0) / (1000.0 * at / fs), 1) << "%"; } say (ok, juce::String (fs, 0) + " Hz, 8 bandes lourdes, part d'un coeur par taille de bloc" + line); }
    // 4. une vraie voix
    if (only == 0 || only == 4) { juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (voice))); if (r == nullptr) { say (false, "voix illisible"); return bad; } juce::AudioBuffer<float> in (2, (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 20))); r->read (&in, 0, in.getNumSamples(), 0, true, true); if (r->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
      auto p = open (path, r->sampleRate, 512); heavy (*p); p->prepareToPlay (r->sampleRate, 512); breathe (30); juce::AudioBuffer<float> io (juce::jmax (2, p->getTotalNumInputChannels()), 512); bool ok = true; double worst = 0; const double t0 = juce::Time::getMillisecondCounterHiRes(); float peak = 0; std::vector<float> x (512); for (int k = 0; k + 1024 < in.getNumSamples(); k += 512) { const double t1 = juce::Time::getMillisecondCounterHiRes(); ok &= pass (in, k, 512, *p, io, x.data()); worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - t1); for (float v : x) peak = juce::jmax (peak, std::abs (v)); }
      say (ok && peak < 4, "vraie voix, " + juce::String (in.getNumSamples() / r->sampleRate, 1) + " s : " + juce::String (100 * (juce::Time::getMillisecondCounterHiRes() - t0) / (1000 * in.getNumSamples() / r->sampleRate), 1) + "% d'un coeur, pire bloc " + juce::String (worst, 2) + " ms sur " + juce::String (512000 / r->sampleRate, 1) + ", crete entree " + juce::String (juce::Decibels::gainToDecibels (in.getMagnitude (0, in.getNumSamples())), 1) + " dB, sortie " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB"); }
    std::printf ("%d echec(s)\n", bad); return bad;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; const juce::StringArray a (argv, argc); if (a.size() < 3) return 1;
    if (a[1] == "print")      // les réglages d'un état, tels que cette version les lit
    {
        auto p = open (a[2], 48000, 512); juce::MemoryBlock m; juce::File (a[3]).loadFileAsData (m); p->setStateInformation (m.getData(), (int) m.getSize());
        for (auto* q : p->getParameters()) if (std::abs (q->getValue() - q->getDefaultValue()) > 1e-6f) std::printf ("%s = %s (%.8f)\n", q->getName (64).toRawUTF8(), q->getCurrentValueAsText().toRawUTF8(), q->getValue());
        return 0;
    }
    if (a[1] == "load")
    {
        for (int i = 0; i < 3; ++i)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes(); auto p = open (a[2], 48000, 512); p->prepareToPlay (48000, 512); const double t1 = juce::Time::getMillisecondCounterHiRes();
            std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditorAndMakeActive()); e->addToDesktop (0); e->setVisible (true); const double t2 = juce::Time::getMillisecondCounterHiRes();
            juce::AudioBuffer<float> b (juce::jmax (2, p->getTotalNumInputChannels()), 512); juce::MidiBuffer m; for (int k = 0; k < 40; ++k) { b.clear(); p->processBlock (b, m); juce::MessageManager::getInstance()->runDispatchLoopUntil (15); }
            e.reset(); p->releaseResources(); p.reset(); juce::MessageManager::getInstance()->runDispatchLoopUntil (100); std::printf ("tour %d : charge %.0f ms, fenetre %.0f ms, retire proprement\n", i + 1, t1 - t0, t2 - t1); std::fflush (stdout);
        }
        return 0;
    }
    if (a[1] == "vie") return life (a[2], a[3], a.size() > 4 ? a[4].getIntValue() : 0);
    const juce::File dir (a[3]); dir.createDirectory(); int bad = 0; const bool golden = a[1] == "golden";
    for (const auto& s : scenarios())
    {
        auto p = open (a[2], s.fs, s.block); const auto state = named (dir, s, ".etat"), sound = named (dir, s, ".f32"); int latency = 0;
        if (golden)
        {
            for (auto& v : s.values) set (*p, v.first, v.second);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50); juce::MemoryBlock m; p->getStateInformation (m); state.replaceWithData (m.getData(), m.getSize());
            p.reset(); p = open (a[2], s.fs, s.block);      // rouvert, comme un projet
        }
        juce::MemoryBlock m; state.loadFileAsData (m); p->setStateInformation (m.getData(), (int) m.getSize()); juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const auto out = render (*p, s, latency); const int n = out.getNumSamples();
        if (golden)
        {
            juce::MemoryBlock o; const int l = latency; o.append (&l, 4); for (int c = 0; c < 2; ++c) o.append (out.getReadPointer (c), (size_t) n * 4); sound.replaceWithData (o.getData(), o.getSize());
            std::printf ("  %-40s latence %d, rms %.1f dB\n", s.name.toRawUTF8(), latency, juce::Decibels::gainToDecibels (out.getRMSLevel (0, 0, n)));
        }
        else
        {
            juce::MemoryBlock o; sound.loadFileAsData (o); if (o.getSize() != 4 + (size_t) n * 8) { std::printf ("pas de temoin : %s\n", s.name.toRawUTF8()); ++bad; continue; }
            const int l = *static_cast<const int*> (o.getData()); const float* r = reinterpret_cast<const float*> (static_cast<const char*> (o.getData()) + 4); double e = 0, ref = 0, peak = 0; int first = -1;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const double d = (double) out.getSample (c, i) - r[c * n + i]; e += d * d; ref += (double) r[c * n + i] * r[c * n + i]; if (std::abs (d) > peak) peak = std::abs (d); if (d != 0 && first < 0) first = i; }
            const double db = 10 * std::log10 (std::max (1e-30, e / std::max (1e-30, ref))); const bool ok = l == latency && db < -90; bad += ! ok;
            std::printf ("%s %-40s latence %d / %d, difference %.1f dB (pic %.2e)%s\n", ok ? "  ok " : "ECHEC", s.name.toRawUTF8(), l, latency, db, peak, first < 0 ? ", identique au bit pres" : "");
        }
        std::fflush (stdout);
    }
    std::printf (bad ? "\n%d ECHEC(S)\n" : "\nTout est bon.\n", bad); return bad;
}
