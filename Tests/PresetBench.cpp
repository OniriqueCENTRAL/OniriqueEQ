// Les presets d'usine, passés un par un dans le vrai plugin : ils se chargent, rien d'anormal ne sort, le volume reste celui du
// son d'origine, et ce qu'ils annoncent (attaque, corps, centre, côtés, dynamique) agit vraiment.
//   PresetBench                                    sur des sons de synthèse
//   PresetBench voix=a.wav mix=b.wav inst=c.wav    sur de vrais sons
//   PresetBench … tol=1.5                         sur d'autres sons que ceux du réglage : l'écart de volume permis (0,3 dB sinon)
//   PresetBench … out=dossier only=Nom             écrit l'avant et l'après en .wav
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"
#include <cstdio>
#include <map>
#include <set>
#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
/** Laisse passer les messages : le plugin prépare le nouveau preset hors du son, comme dans un DAW. */
static void pump (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
       #if JUCE_WINDOWS
        MSG m; while (PeekMessage (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessage (&m); }
       #endif
        juce::Thread::sleep (1);
    }
}
using namespace onirique;
using Audio = juce::AudioBuffer<float>;

namespace
{
int failures = 0;
constexpr double fs = 48000.0;
constexpr int kLength = 10 * 48000, kBlock = 512;

void check (bool ok, const juce::String& what) { if (! ok) { ++failures; std::printf ("ECHEC  %s\n", what.toRawUTF8()); } }

/** Un kit de synthèse à 120 : grosse caisse, caisse claire, charleston, et une pièce en stéréo. Une attaque toutes les 250 ms. */
Audio drumKit()
{
    Audio a (2, kLength); a.clear(); juce::Random r (7); const int step = (int) (0.25 * fs); std::vector<float> room (2, 0.0f);
    for (int hit = 0; hit * step < kLength; ++hit)
    {
        const int kind = hit % 4 == 0 ? 0 : hit % 4 == 2 ? 1 : 2; double ph = 0;
        for (int i = 0; i < step && hit * step + i < kLength; ++i)
        {
            const double t = i / fs; float x = 0;
            if (kind == 0) { ph += juce::MathConstants<double>::twoPi * (52 + 120 * std::exp (-t * 45)) / fs; x = (float) (0.55 * std::sin (ph) * std::exp (-t * 12) + 0.18 * (r.nextFloat() * 2 - 1) * std::exp (-t * 400)); }
            if (kind == 1) { ph += juce::MathConstants<double>::twoPi * 195 / fs; x = (float) ((0.22 * std::sin (ph) * std::exp (-t * 22)) + 0.28 * (r.nextFloat() * 2 - 1) * std::exp (-t * 20)); }
            const float hat = (float) (0.10 * (r.nextFloat() * 2 - 1) * std::exp (-t * 70)); x += hat;
            for (int c = 0; c < 2; ++c) { auto& z = room[(size_t) c]; z += 0.35f * ((r.nextFloat() * 2 - 1) - z); a.addSample (c, hit * step + i, x + (float) (0.05 * z * std::exp (-t * 7))); }
        }
    }
    return a;
}
/** Une 808 : une note par seconde, une attaque, une longue tenue, des harmoniques un peu larges. */
Audio bassNotes()
{
    Audio a (2, kLength); a.clear(); double ph = 0; juce::Random r (3); static const double notes[4] { 43.65, 49.0, 38.9, 55.0 };
    for (int i = 0; i < kLength; ++i)
    {
        const double t = std::fmod (i / fs, 1.0), hz = notes[(int) (i / fs) % 4]; ph += juce::MathConstants<double>::twoPi * hz * (1 + 1.5 * std::exp (-t * 60)) / fs; const double env = std::exp (-t * 1.6) * juce::jmin (1.0, (1.0 - t) * 100);
        const double body = 0.42 * std::sin (ph) + 0.09 * std::sin (2 * ph) + 0.05 * std::sin (3 * ph), top = 0.035 * std::sin (7 * ph) + 0.02 * std::sin (13 * ph), tick = 0.12 * (r.nextFloat() * 2 - 1) * std::exp (-t * 300);
        a.setSample (0, i, (float) (env * (body + top) + tick)); a.setSample (1, i, (float) (env * (body - 0.4 * top) + tick));
    }
    return a;
}
/** Une voix de synthèse, si on n'en donne pas de vraie : des syllabes, des consonnes. */
Audio talk()
{
    Audio a (2, kLength); a.clear(); juce::Random r (5); double ph = 0; float z = 0;
    for (int i = 0; i < kLength; ++i)
    {
        const double t = std::fmod (i / fs, 0.4), env = t < 0.06 ? 0.0 : std::exp (-(t - 0.06) * 6) * juce::jmin (1.0, (t - 0.06) * 80); ph += juce::MathConstants<double>::twoPi * (170 + 25 * std::sin (i / fs * 2)) / fs; double v = 0; for (int h = 1; h < 24; ++h) v += std::sin (h * ph) / (h * (1 + 0.08 * h));
        const float n = r.nextFloat() * 2 - 1, s = n - z; z = n; const float y = (float) (0.22 * env * v + (t < 0.06 ? 0.05 * s : 0.0)); a.setSample (0, i, y); a.setSample (1, i, y);
    }
    return a;
}
/** Les voix doublées ont des côtés : la même, un peu en retard, à gauche et à droite. */
void widen (Audio& a) { Audio b; b.makeCopyOf (a); for (int c = 0; c < 2; ++c) { const int late = c == 0 ? 530 : 820; a.addFrom (c, late, b, c, 0, a.getNumSamples() - late, 0.3f); } }

Audio read (const juce::File& f)
{
    juce::AudioFormatManager m; m.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (m.createReaderFor (f)); if (r == nullptr) { std::printf ("illisible : %s\n", f.getFullPathName().toRawUTF8()); std::exit (2); }
    Audio in (2, (int) r->lengthInSamples); r->read (&in, 0, in.getNumSamples(), 0, true, true); if (r->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
    const double ratio = r->sampleRate / fs; const int n = (int) (in.getNumSamples() / ratio) - 8; Audio at (2, juce::jmax (1, n)); for (int c = 0; c < 2; ++c) { juce::LagrangeInterpolator l; l.process (ratio, in.getReadPointer (c), at.getWritePointer (c), at.getNumSamples()); }
    Audio out (2, kLength); const int from = n > 2 * kLength ? n * 2 / 5 : 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < kLength; ++i) out.setSample (c, i, at.getSample (c, (from + i) % at.getNumSamples())); return out;
}

/** Le volume perçu (pondération K, les passages forts), comme une mesure en LUFS. */
double loudness (const Audio& a, int from)
{
    const int hop = 4800; std::vector<double> e; BiquadCoeffs s = BiquadCoeffs::highShelf (fs, 1681.0, 4.0, 0.707), h = BiquadCoeffs::highpass (fs, 38.0, 0.5); std::vector<double> sum ((size_t) ((a.getNumSamples() - from) / hop), 0.0);
    for (int c = 0; c < 2; ++c) { Biquad x, y; x.setCoeffs (s); y.setCoeffs (h); x.reset(); y.reset(); for (int i = 0; i < a.getNumSamples(); ++i) { const double v = (double) y.process (x.process (a.getSample (c, i), 0), 0); const int k = (i - from) / hop; if (i >= from && k < (int) sum.size()) sum[(size_t) k] += v * v / hop; } }
    for (size_t k = 0; k + 4 <= sum.size(); ++k) e.push_back ((sum[k] + sum[k + 1] + sum[k + 2] + sum[k + 3]) / 4); double all = 0; int n = 0; for (double v : e) if (v > 1e-7) { all += v; ++n; } const double gate = n > 0 ? all / n * 0.1 : 0; all = 0; n = 0; for (double v : e) if (v > gate && v > 1e-7) { all += v; ++n; } return 10 * std::log10 (n > 0 ? all / n : 1e-12);
}
float peakOf (const Audio& a, int from) { return a.getMagnitude (from, a.getNumSamples() - from); }
bool sane (const Audio& a) { for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) if (! std::isfinite (a.getSample (c, i)) || std::abs (a.getSample (c, i)) > 4.0f) return false; return true; }

std::unique_ptr<OniriqueEQAudioProcessor> plugin() { auto* made = createPluginFilter(); std::unique_ptr<OniriqueEQAudioProcessor> p (dynamic_cast<OniriqueEQAudioProcessor*> (made)); p->setPlayConfigDetails (2, 2, fs, kBlock); return p; }
void turn (OniriqueEQAudioProcessor& p, const juce::String& id, float v) { if (auto* q = p.apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); }

/** Passe le son dans le plugin et rend la sortie remise en face de l'entrée. */
Audio run (OniriqueEQAudioProcessor& p, const Audio& in)
{
    p.prepareToPlay (fs, kBlock); const int late = p.getLatencySamples(), total = in.getNumSamples(); Audio out (2, total), io (juce::jmax (2, p.getTotalNumInputChannels()), kBlock); juce::MidiBuffer midi;
    for (int at = 0; at < total + late; at += kBlock)
    {
        io.clear(); for (int c = 0; c < 2; ++c) for (int i = 0; i < kBlock; ++i) if (at + i < total) io.setSample (c, i, in.getSample (c, at + i)); p.processBlock (io, midi);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kBlock; ++i) { const int k = at + i - late; if (k >= 0 && k < total) out.setSample (c, k, io.getSample (c, i)); }
    }
    return out;
}
double energy (const Audio& a, int from, bool side) { double e = 0; for (int i = from; i < a.getNumSamples(); ++i) { const double l = a.getSample (0, i), r = a.getSample (1, i), v = side ? 0.5 * (l - r) : 0.5 * (l + r); e += v * v; } return e / (a.getNumSamples() - from); }
double db (double e) { return 10 * std::log10 (e + 1e-14); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; std::map<juce::String, juce::String> args; for (int i = 1; i < argc; ++i) { const juce::String a { juce::CharPointer_UTF8 (argv[i]) }; args[a.upToFirstOccurrenceOf ("=", false, false)] = a.fromFirstOccurrenceOf ("=", false, false); }
    auto file = [&] (const char* k) { return juce::File::getCurrentWorkingDirectory().getChildFile (args[k]); };
    Audio kit = drumKit(), low = bassNotes(), vox = args.count ("voix") ? read (file ("voix")) : talk(), beat = args.count ("mix") ? read (file ("mix")) : Audio(); widen (vox);
    if (beat.getNumSamples() == 0) { beat.makeCopyOf (kit); for (int c = 0; c < 2; ++c) { beat.addFrom (c, 0, low, c, 0, kLength, 0.7f); beat.addFrom (c, 0, vox, c, 0, kLength, 0.6f); } beat.applyGain (0.6f); } Audio inst; if (args.count ("inst")) inst = read (file ("inst")); else inst.makeCopyOf (beat);
    const int from = (int) fs, step = (int) (0.25 * fs); const auto all = eqpresets::stockPresets(); const int shard = args.count ("part") ? args["part"].upToFirstOccurrenceOf ("/", false, false).getIntValue() : 0, shards = args.count ("part") ? args["part"].fromFirstOccurrenceOf ("/", false, false).getIntValue() : 1; const bool trimming = args.count ("trim") > 0;
    const bool real = args.count ("voix") && args.count ("mix") && args.count ("inst"); if (! real && ! args.count ("tol")) args["tol"] = "9";   // des sons de synthèse, trop réguliers : seuils plus larges
    const float quiet = real ? -50.0f : -62.0f, highest = real ? 3.5f : 9.0f;
    { auto p = plugin(); for (auto& w : p->presets.checkStock()) check (false, w); std::set<juce::String> seen; for (auto& s : all) { check (seen.insert (s.name).second, s.name + " : nom en double"); check (s.tags != 0 || s.name == "Init", s.name + " : sans famille"); } }

    int index = 0, done = 0; for (const auto& s : all)
    {
        if (index++ % shards != shard || (args.count ("only") && s.name != args["only"])) continue; ++done; using namespace eqpresets;
        const Audio& in = (s.tags & mastering) ? beat : (s.tags & vocal) ? vox : (s.tags & drums) ? kit : (s.tags & bass) ? low : (s.tags & (instruments | effects)) ? inst : beat;
        auto p = plugin(); turn (*p, ids::output, -7.0f); p->presets.load (s.name); auto value = [&] (const juce::String& id) { for (auto& [k, v] : s.values) if (k == id) return v; return p->apvts.getParameter (id)->convertFrom0to1 (p->apvts.getParameter (id)->getDefaultValue()); };
        for (auto& [k, v] : s.values) { if (k.startsWith ("peq")) continue; /* réglages d'avant : traduits */ const float got = p->apvts.getRawParameterValue (k)->load(); check (std::abs (got - v) <= 0.002f * juce::jmax (1.0f, std::abs (v)), s.name + " : " + k + " vaut " + juce::String (got) + " au lieu de " + juce::String (v)); }
        check (std::abs (p->apvts.getRawParameterValue (ids::output)->load() - value (ids::output)) < 0.06f, s.name + " : la sortie du preset d'avant est restée");
        const auto out = run (*p, in); const double change = loudness (out, from) - loudness (in, from); const float pk = peakOf (out, from), jump = 20 * std::log10 (pk / peakOf (in, from)); check (sane (out), s.name + " : valeur anormale");
        // les nouveaux presets seulement : leur sortie est réglée
        bool parts = false; for (auto& [k, v] : s.values) if (k == ids::output) parts = true; juce::String notes;
        if (parts)
        {
            if (trimming) std::printf ("TRIM|%s|%.1f\n", s.name.toRawUTF8(), value (ids::output) - change); else check (std::abs (change) <= (args.count ("tol") ? args["tol"].getDoubleValue() : 0.3), s.name + " : volume " + juce::String (change, 2) + " dB"); check (jump < highest, s.name + " : crête +" + juce::String (jump, 1) + " dB");
            // chaque bande, coupée puis remise : ce qu'elle change, et où
            for (int b = 0; b < 8; ++b)
            {
                if (value (ids::band (b, fUsed)) < 0.5f) continue; const int layer = (int) value (ids::band (b, fLayer)), channel = (int) value (ids::band (b, fChannel)); const bool key = value (ids::band (b, fScExt)) > 0.5f; if (key) continue;
                const auto tag = s.name + ", bande " + juce::String (b + 1); const float hz = value (ids::band (b, fFreq));
                // le son avec et sans la bande ; la saturation mélange le centre et les côtés : coupée pour juger MID et SIDE
                auto changed = [&] (const Audio& src, bool clean) { auto q = plugin(); q->presets.load (s.name); if (clean) for (int k = 0; k < 8; ++k) turn (*q, ids::band (k, fSat), 0); Audio d = run (*q, src); turn (*q, ids::band (b, fOn), 0); const auto without = run (*q, src); for (int c = 0; c < 2; ++c) d.addFrom (c, 0, without, c, 0, kLength, -1.0f); return d; };
                const auto d = changed (in, channel >= 3); const double m = energy (d, from, false), sd = energy (d, from, true), heard = db (m + sd) - db (energy (in, from, false) + energy (in, from, true));
                if (! (channel == 4 && (int) value (ids::band (b, fType)) == 3)) check (heard > quiet, tag + " : ne fait presque rien (" + juce::String (heard, 1) + " dB)");
                if (channel == 3) check (db (m) - db (sd) > 40, tag + " : MID touche les côtés"); if (channel == 4) check (db (sd) - db (m) > 40, tag + " : SIDE touche le centre"); notes << " " << (channel == 3 ? "M" : channel == 4 ? "S" : "") << (layer == 1 ? "attaque" : layer == 2 ? "corps" : "");
                // l'attaque et le corps se situent sur la batterie : on sait où sont les coups (une attaque grave dure plus longtemps)
                if (layer != 0)
                {
                    const auto k2 = changed (kit, channel >= 3); double hit = 0, rest = 0; const double window = hz < 250 ? 0.085 : 0.045; for (int i = from; i < kLength; ++i) { const int k = i % step; const double e = std::pow (k2.getSample (0, i), 2) + std::pow (k2.getSample (1, i), 2); if (k < window * fs || k > step - 0.006 * fs) hit += e; else rest += e; }
                    const double share = 100 * hit / (hit + rest + 1e-15); notes << "(" << juce::roundToInt (share) << "%)"; if (layer == 1) check (share > 75, tag + " : l'attaque déborde (" + juce::String (juce::roundToInt (share)) + " %)"); else check (share < 65, tag + " : le corps suit les coups (" + juce::String (juce::roundToInt (share)) + " %)");
                }
                notes << juce::roundToInt (heard) << "dB";
            }
        }
        std::printf ("%-34s volume %+5.2f dB  crête %+5.1f dB  retard %5d |%s\n", s.name.toRawUTF8(), change, jump, p->getLatencySamples(), notes.toRawUTF8());
        if (args.count ("out")) for (int k = 0; k < 2; ++k) { auto f = file ("out").getChildFile (s.name.replaceCharacter (' ', '-') + (k ? "-apres.wav" : "-avant.wav")); f.deleteFile(); juce::WavAudioFormat w; std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); if (auto wr = w.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (fs).withNumChannels (2).withBitsPerSample (24))) wr->writeFromAudioSampleBuffer (k ? out : in, 0, kLength); }
    }
    // SIDECHAIN : une voix dans l'entrée de côté doit creuser le beat, un silence le laisse tel quel
    if (shard == 0 && ! args.count ("only")) for (const auto& s : all)
    {
        if (! s.name.contains ("(Sidechain)")) continue; double e[2] {};
        for (int k = 0; k < 2; ++k)
        {
            auto p = plugin(); auto layout = p->getBusesLayout(); if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo(); check (p->setBusesLayout (layout) && p->getTotalNumInputChannels() == 4, "entrée sidechain"); p->presets.load (s.name); p->setRateAndBufferSizeDetails (fs, kBlock); p->prepareToPlay (fs, kBlock);
            const Audio& key = s.tags & eqpresets::bass ? kit : vox; juce::MidiBuffer midi; Audio io (4, kBlock); int n = 0; for (int at = 0; at + kBlock <= kLength; at += kBlock) { io.clear(); for (int c = 0; c < 2; ++c) { io.copyFrom (c, 0, beat, c, at, kBlock); if (k) io.copyFrom (c + 2, 0, key, c, at, kBlock); } p->processBlock (io, midi); if (at >= from) { for (int c = 0; c < 2; ++c) for (int i = 0; i < kBlock; ++i) e[k] += std::pow (io.getSample (c, i), 2); ++n; } check (n >= 0 && std::isfinite (io.getMagnitude (0, kBlock)), s.name + " : valeur anormale"); }
        }
        const double less = db (e[1]) - db (e[0]); std::printf ("%s : %+.2f dB quand l'entrée de côté joue\n", s.name.toRawUTF8(), less); check (less < -0.1, s.name + " : ne creuse rien");
    }
    // changer de preset pendant que la musique joue : rien ne claque
    if (shard == 0 && ! args.count ("only"))
    {
        auto p = plugin(); p->prepareToPlay (fs, kBlock); juce::MidiBuffer midi; Audio io (juce::jmax (2, p->getTotalNumInputChannels()), kBlock); float top = 0; bool ok = true; int at = 0; for (const auto& s : all) { p->presets.load (s.name); pump (40); for (int k = 0; k < 40; ++k) { io.clear(); for (int c = 0; c < 2; ++c) io.copyFrom (c, 0, beat, c, at, kBlock); at = (at + kBlock) % (kLength - kBlock); p->processBlock (io, midi); for (int c = 0; c < 2; ++c) for (int i = 0; i < kBlock; ++i) ok = ok && std::isfinite (io.getSample (c, i)); top = juce::jmax (top, io.getMagnitude (0, kBlock)); } }
        const float ref = peakOf (beat, 0); std::printf ("tous les presets à la suite, en lecture : crête %.2f pour %.2f à l'entrée\n", top, ref); check (ok && top < ref * 2.2f, "changer de preset en lecture");
    }
    std::printf ("%d presets, %d echec(s)\n", done, failures); return failures > 0;
}
