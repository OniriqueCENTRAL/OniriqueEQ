// Photographie la vraie fenêtre du plugin, hors écran, pendant que de la musique joue.
//   EqShots <liste.txt> <musique.wav> <dossier>
//   une ligne par image : nom | largeur | hauteur | densité | réglages (b1_freq=100 ...) | vue (band1,pop1:x:y,mouse300:200 ...)
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginEditor.h"
#include <cstdio>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
static void pump (int ms) { const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; while (juce::Time::getMillisecondCounter() < end) { MSG m; while (PeekMessage (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessage (&m); } Sleep (1); } }

#include <thread>
#include <numeric>
#include <array>
#include <atomic>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; const juce::StringArray a (argv, argc); if (a.size() < 4) return 1;
    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (a[2]))); if (r == nullptr) { std::printf ("musique illisible\n"); return 1; }
    const double fs = r->sampleRate; juce::AudioBuffer<float> music (2, (int) (fs * 7)); music.clear(); r->read (&music, 0, music.getNumSamples(), (juce::int64) (r->lengthInSamples * 0.40), true, true); if (r->numChannels == 1) music.copyFrom (1, 0, music, 0, 0, music.getNumSamples()); juce::StringArray lines; juce::File (a[1]).readLines (lines);
    for (auto& line : lines)
    {
        if (line.trim().isEmpty() || line.startsWith ("#")) continue; auto f = juce::StringArray::fromTokens (line, "|", {}); f.trim(); while (f.size() < 6) f.add ({});
        std::unique_ptr<OniriqueEQAudioProcessor> p (dynamic_cast<OniriqueEQAudioProcessor*> (createPluginFilter())); p->setPlayConfigDetails (2, 2, fs, 512);
        for (auto& kv : juce::StringArray::fromTokens (f[4], " ", {})) { const auto id = kv.upToFirstOccurrenceOf ("=", false, false), v = kv.fromFirstOccurrenceOf ("=", false, false); if (id.isEmpty()) continue; if (id == "preset") { p->presets.load (v.replaceCharacter ('_', ' ')); continue; } auto* q = p->apvts.getParameter (id); if (q == nullptr) { std::printf ("absent : %s\n", id.toRawUTF8()); return 2; } q->setValueNotifyingHost (q->convertTo0to1 (v.getFloatValue())); }
        p->prepareToPlay (fs, 512); std::unique_ptr<OniriqueEQAudioProcessorEditor> e (dynamic_cast<OniriqueEQAudioProcessorEditor*> (p->createEditor())); e->getView().prefs = {}; e->getView().prefs.keep = false; onirique::lang::choose (f[5].contains ("fran") ? 2 : 1); static std::set<std::string> missed; if (f[5].contains ("fran")) onirique::lang::missed = &missed; for (auto& w : juce::StringArray::fromTokens (f[5], ",", {})) if (w == "original") e->getView().prefs.setOriginal (true); else if (w == "bleu") e->getView().prefs.setOriginal (false); else if (w.startsWith ("shade")) e->getView().prefs.shade = w.substring (5).getFloatValue(); else if (w == "night") e->getView().prefs.night = true; else if (w == "mono") e->getView().prefs.mono = true; else if (w.startsWith ("glass")) e->getView().prefs.glass = w.substring (5).getFloatValue(); else if (w.startsWith ("accent")) e->getView().prefs.accent = (juce::uint32) (0xff000000 | (juce::uint32) w.substring (6).getHexValue32()); else if (w.startsWith ("spectre")) e->getView().prefs.spectrum = (juce::uint32) (0xff000000 | (juce::uint32) w.substring (7).getHexValue32()); e->setSize (f[1].getIntValue(), f[2].getIntValue()); auto& v = e->getView();
        double t = 0; int at = 0; juce::MidiBuffer midi; juce::AudioBuffer<float> io (juce::jmax (2, p->getTotalNumInputChannels()), 512); float wait = 2.4f; for (auto& w : juce::StringArray::fromTokens (f[5], ",", {})) if (w.startsWith ("wait")) wait = w.substring (4).getFloatValue();
        pump (60); auto play = [&] (float seconds) { const double end = t + seconds; while (t < end) { io.clear(); for (int c = 0; c < 2; ++c) io.copyFrom (c, 0, music, c, at % (music.getNumSamples() - 512), 512); at += 512; p->processBlock (io, midi); t += 512 / fs; v.tick (t); } };
        for (auto& w : p->presets.checkStock()) std::printf ("PRESET : %s\n", w.toRawUTF8());
        if (f[5].contains ("fuzz")) // des gestes au hasard partout, pendant que la musique joue
        {
            juce::Random rnd (f[5].fromFirstOccurrenceOf ("fuzz", false, false).getIntValue()); auto src = juce::Desktop::getInstance().getMainMouseSource(); juce::Image page (juce::Image::ARGB, v.getWidth(), v.getHeight(), true); juce::HashMap<juce::String, int> seen; int events = 0; float worst = 0;
            auto draw = [&] { juce::Graphics g (page); v.paint (g); }; const char* never[] { "licOpen", "pFolder", "pSave", "pUpdate", "pRename", "pDelete", "pPaste", "pCopy", "Copy", "Cut", "Paste", "logo", "gAbout", "*" };
            auto forbidden = [&] (juce::Point<float> q) { const auto id = v.zoneUnder (q); for (auto* n : never) if (id.contains (n)) return true; return false; }; const auto stop = juce::Time::getMillisecondCounter() + 45000u; draw();
            while (juce::Time::getMillisecondCounter() < stop)
            {
                juce::Point<float> a2 (rnd.nextFloat() * (float) v.getWidth(), rnd.nextFloat() * (float) v.getHeight()); if (rnd.nextInt (10) < 7) a2 = v.someZone (rnd); if (forbidden (a2)) continue; seen.set (v.zoneUnder (a2), 1); int m = rnd.nextInt (8) == 0 ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier; if (rnd.nextInt (5) == 0) m |= juce::ModifierKeys::shiftModifier; if (rnd.nextInt (6) == 0) m |= juce::ModifierKeys::ctrlModifier; if (rnd.nextInt (6) == 0) m |= juce::ModifierKeys::altModifier; const auto now = juce::Time::getCurrentTime();
                auto ev = [&] (juce::Point<float> q, bool dragged, int clicks) { return juce::MouseEvent (src, q, juce::ModifierKeys (m), 0, 0, 0, 0, 0, &v, &v, now, a2, now, clicks, dragged); };
                v.mouseMove (ev (a2, false, 0)); const int kind = rnd.nextInt (10);
                if (kind < 2) { juce::MouseWheelDetails w {}; w.deltaY = rnd.nextFloat() - 0.5f; v.mouseWheelMove (ev (a2, false, 0), w); }
                else if (kind == 2) { const int keys[] { juce::KeyPress::escapeKey, juce::KeyPress::upKey, juce::KeyPress::leftKey, juce::KeyPress::deleteKey, 'B', 'Z', 'Y', 'A' }; const int c = keys[rnd.nextInt (8)]; v.keyPressed (juce::KeyPress (c, juce::ModifierKeys (c == 'Z' || c == 'Y' || c == 'A' ? juce::ModifierKeys::ctrlModifier : 0), 0)); }
                else { v.mouseDown (ev (a2, false, 1)); auto q = a2; if (kind < 7) for (int i = 0; i < 4; ++i) { q += { rnd.nextFloat() * 60 - 30, rnd.nextFloat() * 60 - 30 }; v.mouseDrag (ev (q, true, 1)); if (i & 1) draw(); } v.mouseUp (ev (q, kind < 7, 1)); if (kind == 9) v.mouseDoubleClick (ev (q, false, 2)); }
                if (rnd.nextInt (150) == 0) { const int sizes[][2] { { 900, 550 }, { 1200, 700 }, { 1800, 1200 }, { 1100, 640 } }; const auto* z = sizes[rnd.nextInt (4)]; e->setSize (z[0], z[1]); page = juce::Image (juce::Image::ARGB, v.getWidth(), v.getHeight(), true); }
                if (rnd.nextInt (300) == 0) { juce::MemoryBlock state; p->getStateInformation (state); p->setStateInformation (state.getData(), (int) state.getSize()); }
                play (0.0107f); for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float s2 = io.getSample (c, i); if (! std::isfinite (s2)) { std::printf ("%s SON INVALIDE apres %d gestes\n", f[0].toRawUTF8(), events); return 3; } worst = juce::jmax (worst, std::abs (s2)); }
                draw(); if (++events % 20 == 0) pump (1);
            }
            std::printf ("%s %d gestes, %d endroits differents, crete %.1f dB\n", f[0].toRawUTF8(), events, seen.size(), juce::Decibels::gainToDecibels (worst)); std::fflush (stdout); e.reset(); continue;
        }
        if (f[5].contains ("logo"))      // le clic sur le logo : combien de temps avant de voir la page, préparée ou non
        {
            e->setTopLeftPosition (60, 60); e->addToDesktop (juce::ComponentPeer::windowIsTemporary); e->setVisible (true); pump (60); auto one = [&] (const char* what) { const double a0 = juce::Time::getMillisecondCounterHiRes(); e->openCredits(); std::printf ("%s : page prete %.0f ms apres le clic\n", what, juce::Time::getMillisecondCounterHiRes() - a0); e->creditsPage()->close(); pump (900); };
            const double a1 = juce::Time::getMillisecondCounterHiRes(); auto page = std::make_unique<ui::Credits> (1611, 940); int k = 0; double b = a1; while (true) { const bool more = page->prepareStep (0.745f); const double c = juce::Time::getMillisecondCounterHiRes(); std::printf ("  morceau %d : %.0f ms\n", k++, c - b); b = c; if (! more) break; }
            one ("clic tout de suite"); pump (2500); one ("clic ensuite"); e.reset(); continue;
        }
        if (f[5].contains ("fps"))      // une vraie fenêtre à l'écran : combien d'images par seconde, et combien coûte la plus lente
        {
            v.showForTest (f[5]); e->setTopLeftPosition (60, 60); e->addToDesktop (juce::ComponentPeer::windowIsTemporary); e->setVisible (true);
            // « soft » : sans carte graphique ; « slow3 » : un PC trois fois plus lent (d'autres calculs se partagent le même coeur)
            if (f[5].contains ("soft")) { auto* w = e->getPeer(); w->setCurrentRenderingEngine (0); std::printf ("[%s] ", w->getAvailableRenderingEngines()[w->getCurrentRenderingEngine()].toRawUTF8()); }
            std::atomic<bool> busy { true }; std::vector<std::thread> others; const auto all = SetThreadAffinityMask (GetCurrentThread(), f[5].contains ("slow") ? 4 : ~(DWORD_PTR) 0); if (f[5].contains ("slow")) for (int k = f[5].fromFirstOccurrenceOf ("slow", false, false).getIntValue(); --k > 0;) others.emplace_back ([&busy] { SetThreadAffinityMask (GetCurrentThread(), 4); volatile double z = 0; while (busy) z = z + 1; });
            const juce::ScopeGuard rested { [&] { busy = false; for (auto& t2 : others) t2.join(); if (all != 0) SetThreadAffinityMask (GetCurrentThread(), all); } }; pump (400); int before = v.frames, last = before; double t0 = juce::Time::getMillisecondCounterHiRes(), prev = t0, slowest = 0, audio = t0; std::vector<double> gaps, lates;
            const bool rest = f[5].contains ("rest"); ULONG64 used = 0; auto cycles = [] { ULONG64 c = 0; QueryThreadCycleTime (GetCurrentThread(), &c); return c; }; const auto tsc0 = __rdtsc(); while (juce::Time::getMillisecondCounterHiRes() - t0 < 4000) { while (! rest && audio < juce::Time::getMillisecondCounterHiRes()) { io.clear(); for (int c = 0; c < 2; ++c) io.copyFrom (c, 0, music, c, at % (music.getNumSamples() - 512), 512); at += 512; p->processBlock (io, midi); audio += 512000 / fs; } MSG m; if (PeekMessage (&m, nullptr, 0, 0, PM_REMOVE)) { const auto c0 = cycles(); TranslateMessage (&m); DispatchMessage (&m); used += cycles() - c0; } else Sleep (1); if (v.frames != last) { const double now = juce::Time::getMillisecondCounterHiRes(); gaps.push_back (now - prev); prev = now; last = v.frames; lates.push_back (v.glassAge * 1000); } }
            const double part = (double) used / (double) (__rdtsc() - tsc0); std::sort (gaps.begin(), gaps.end()); for (double q : gaps) slowest = juce::jmax (slowest, q); std::printf ("%s %.1f images/s, 95 %% des images en moins de %.1f ms, la plus lente %.1f ms ; %.1f %% d'un coeur, %.2f ms par image ; verre en retard de %.0f ms en moyenne, %.0f au pire%s\n", f[0].toRawUTF8(), (v.frames - before) / 4.0, gaps.empty() ? 0 : gaps[gaps.size() * 95 / 100], slowest, 100 * part, v.frames == before ? 0 : 4000 * part / (v.frames - before), lates.empty() ? 0.0 : std::accumulate (lates.begin(), lates.end(), 0.0) / (double) lates.size(), lates.empty() ? 0.0 : *std::max_element (lates.begin(), lates.end()), v.simple() ? " (verre simple)" : ""); std::fflush (stdout); e.reset(); continue;
        }
        v.showForTest (f[5]); play (wait); if (f[5].contains ("credits")) { e->openCredits(); if (auto* c = e->creditsPage()) for (int i = 0; i < 200; ++i) c->tick (0.02f); }
        if (f[5].contains ("film"))      // des images à la suite, 60 par seconde de musique, sans perte : pour voir et mesurer si le verre suit
        {
            const int count = f[5].fromFirstOccurrenceOf ("film", false, false).getIntValue(); const float k = f[3].getFloatValue(); const double start = t; double heard = t; juce::File out (juce::File (a[3]).getChildFile (f[0] + ".rgb")); out.deleteFile(); juce::FileOutputStream os (out); std::vector<char> row; double lateSum = 0, latest = 0; int w = 0, h = 0;
            for (int n = 0; n < count; ++n)
            {
                t = start + n / 60.0; while (heard < t) { io.clear(); for (int c = 0; c < 2; ++c) io.copyFrom (c, 0, music, c, at % (music.getNumSamples() - 512), 512); at += 512; p->processBlock (io, midi); heard += 512 / fs; } v.tick (t);
                const auto im = juce::SoftwareImageType().convert (e->createComponentSnapshot (e->getLocalBounds(), true, k)).convertedToFormat (juce::Image::RGB); w = im.getWidth(); h = im.getHeight(); const juce::Image::BitmapData d (im, juce::Image::BitmapData::readOnly); row.resize ((size_t) w * 3); for (int y = 0; y < h; ++y) os.write (d.getLinePointer (y), (size_t) w * 3); lateSum += v.glassAge; latest = juce::jmax (latest, v.glassAge);
            }
            std::printf ("%s film %dx%d, %d images ; verre en retard de %.0f ms en moyenne, %.0f au pire\n", f[0].toRawUTF8(), w, h, count, 1000 * lateSum / juce::jmax (1, count), 1000 * latest); std::fflush (stdout); e.reset(); continue;
        }
        v.showForTest (f[5].contains ("mouse") ? f[5].fromFirstOccurrenceOf ("mouse", true, false).upToFirstOccurrenceOf (",", false, false) : juce::String());
        const auto k = f[3].getFloatValue(); e->createComponentSnapshot (e->getLocalBounds(), true, k); play (0.35f); for (int again = 0; again < 8; ++again) { e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f); play (0.012f); }    /* une vitre refaite par image : sans ces passages, la photo garderait un vieux reflet */ double ms = juce::Time::getMillisecondCounterHiRes(); auto im = e->createComponentSnapshot (e->getLocalBounds(), true, k); ms = juce::Time::getMillisecondCounterHiRes() - ms;
        if (f[5].contains ("contraste"))      // derrière les textes de chaque vitre : le point le plus clair (à 1 pour mille près), et le contraste d'un libellé discret et d'un texte normal posés dessus
        {
            const auto lin = [] (double q) { return q <= 0.04045 ? q / 12.92 : std::pow ((q + 0.055) / 1.055, 2.4); };
            for (const auto& p : v.glassPanes())
            {
                if (p.image.isNull()) continue; const auto im2 = juce::SoftwareImageType().convert (p.image); const juce::Image::BitmapData d (im2, juce::Image::BitmapData::readOnly); std::vector<std::array<double, 4>> all; const int m = (int) (19 * im2.getWidth() / p.r.getWidth());
                for (int y = m; y < d.height - m; ++y) for (int x = m; x < d.width - m; ++x) { const auto q = d.getPixelColour (x, y); const double R = q.getFloatRed(), Gr = q.getFloatGreen(), B = q.getFloatBlue(); all.push_back ({ 0.2126 * lin (R) + 0.7152 * lin (Gr) + 0.0722 * lin (B), R, Gr, B }); }
                if (all.empty()) continue; const auto at = all.begin() + (std::ptrdiff_t) ((double) all.size() * 0.999); std::nth_element (all.begin(), at, all.end()); const auto b = *at; const auto on = [&] (double alpha) { const auto mixed = [&] (double t1, double u) { return lin (t1 * alpha + u * (1 - alpha)); }; return (0.2126 * mixed (0.910, b[1]) + 0.7152 * mixed (0.925, b[2]) + 0.0722 * mixed (0.957, b[3]) + 0.05) / (b[0] + 0.05); };
                std::printf ("  vitre %d %.0fx%.0f : fond le plus clair %02x%02x%02x, contraste libelle %.1f avant %.1f, texte %.1f\n", p.depth, p.r.getWidth(), p.r.getHeight(), (int) (b[1] * 255), (int) (b[2] * 255), (int) (b[3] * 255), on (0.594), on (0.42), on (0.92));
            }
        }
        juce::File out (juce::File (a[3]).getChildFile (f[0] + ".png")); out.deleteFile(); juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (im, os); std::printf ("%s %dx%d %.1f ms\n", f[0].toRawUTF8(), im.getWidth(), im.getHeight(), ms); std::fflush (stdout); e.reset();
    }
    if (onirique::lang::missed != nullptr) { juce::StringArray l; for (auto& w : *onirique::lang::missed) l.add (juce::String::fromUTF8 (w.c_str())); juce::File (a[3]).getChildFile ("sans-traduction.txt").replaceWithText (l.joinIntoString ("\n")); onirique::lang::missed = nullptr; }
    return 0;
}
