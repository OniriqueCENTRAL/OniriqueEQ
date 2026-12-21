#pragma once

#include "Legacy.h"
#include "ui/OniriquePresets.h"

namespace onirique
{
/*  Presets d'usine d'ONIRIQUE EQ, rangés par usage pour le navigateur de la barre (les tags). Valeurs en unités réelles ;
    une bande non citée reste coupée.
    type : 0 Bell, 1 Low Shelf, 2 High Shelf, 3 Low Cut, 4 High Cut, 5 Notch ; pente : 0..3 = 12..48 dB/oct ;
    dyn : la bande n'agit qu'au-dessus de son seuil (thr, en dB). */
namespace eqpresets
{
enum Tags { vocal = 1, drums = 2, bass = 4, instruments = 8, mix = 16, mastering = 32, effects = 64, cleanup = 128 };

inline juce::StringArray tagNames() { return { "Vocal", "Drums", "Bass", "Instruments", "Mix", "Mastering", "Effects", "Clean-up" }; }

/** Les réglages de session (latence, écoute) : un preset les laisse. */
inline juce::StringArray notStored()
{
    juce::StringArray l { ids::bypass, ids::phaseMode, ids::peqListen, ids::peqListenBand, ids::global (gQuality), ids::global (gHqRender) };
    for (int b = 0; b < 8; ++b) for (int f = 0; f < legacy::kLegacy; ++f) l.add (legacy::id (b, f));      // les réglages d'avant le remaster : un vieux preset est traduit
    return l;
}

struct B { int type; float freq, gain, q; int slope = 1; bool dyn = false; float thr = -30.0f; };

/** Le mode de traitement qui va avec l'usage d'un preset d'usine : le master en Linear Phase (aucune rotation de phase),
    les voix, le mix et la basse en Natural Phase (doux, sans pré-écho), le reste (batterie, instruments, effets, nettoyage)
    en Zero Latency, jouable en direct. Seuls les presets d'usine le choisissent : un preset perso ou l'A/B le laissent. */
inline int phaseModeFor (int tags)
{
    if (tags & mastering) return 2;
    if (tags & effects) return 0;
    if (tags & (vocal | mix | bass)) return 1;
    return 0;
}

inline PresetBank::Stock preset (const char* name, int tags, std::initializer_list<B> bands)
{
    PresetBank::Stock s { name, tags, {} };
    s.values.push_back ({ ids::phaseMode, (float) phaseModeFor (tags) });
    int i = 0;
    for (const auto& b : bands)
    {
        if (i >= 8) break;
        s.values.push_back ({ ids::peqOn[i], 1.0f });
        s.values.push_back ({ ids::peqType[i], (float) b.type });
        s.values.push_back ({ ids::peqFreq[i], b.freq });
        s.values.push_back ({ ids::peqGain[i], b.dyn ? 0.0f : b.gain });   // dynamique : le gain est la part dynamique (RANGE)
        s.values.push_back ({ ids::peqQ[i], b.q });
        s.values.push_back ({ ids::peqSlope[i], (float) b.slope });
        s.values.push_back ({ ids::peqDyn[i], b.dyn ? 1.0f : 0.0f });
        s.values.push_back ({ ids::peqThr[i], b.thr });
        s.values.push_back ({ ids::peqRange[i], b.dyn ? b.gain : -6.0f });
        ++i;
    }
    return s;
}

/** Un preset des nouveaux modes : chaque bande donne ses champs, le reste garde sa valeur de départ. phase : 0 Zero Latency, 2 Linear. */
using Fields = std::vector<std::pair<Field, float>>;
inline PresetBank::Stock modern (const char* name, int tags, int phase, std::initializer_list<Fields> bands)
{
    PresetBank::Stock s { name, tags, {} }; s.values.push_back ({ ids::phaseMode, (float) phase }); int i = 0;
    for (const auto& b : bands) { s.values.push_back ({ ids::band (i, fUsed), 1.0f }); for (const auto& [f, v] : b) s.values.push_back ({ ids::band (i, f), v }); ++i; }
    return s;
}

inline std::vector<PresetBank::Stock> stockPresets()
{
    return {
        { "Init", 0, {} },
        preset ("Vocal Clarity", vocal, { { 3, 80.0f, 0.0f, 0.71f, 1 }, { 0, 250.0f, -2.5f, 1.2f }, { 0, 3200.0f, 2.0f, 0.8f },
                                          { 2, 11000.0f, 3.0f, 0.71f } }),
        preset ("Vocal Air", vocal, { { 3, 90.0f, 0.0f, 0.71f, 1 }, { 0, 300.0f, -1.5f, 1.0f }, { 2, 12000.0f, 3.5f, 0.6f } }),
        preset ("Vocal Warmth", vocal, { { 3, 70.0f, 0.0f, 0.71f, 1 }, { 1, 200.0f, 2.0f, 0.71f }, { 0, 3000.0f, -1.0f, 1.0f },
                                         { 4, 16000.0f, 0.0f, 0.71f, 0 } }),
        preset ("Rap Vocal Presence", vocal, { { 3, 100.0f, 0.0f, 0.71f, 2 }, { 0, 180.0f, 1.5f, 1.0f }, { 0, 400.0f, -3.0f, 1.4f },
                                               { 0, 2500.0f, 2.5f, 1.0f }, { 2, 9000.0f, 2.5f, 0.71f } }),
        preset ("Vocal De-Harsh", vocal | cleanup, { { 3, 90.0f, 0.0f, 0.71f, 1 }, { 0, 3500.0f, -5.0f, 2.0f, 1, true, -32.0f },
                                                     { 0, 6500.0f, -4.0f, 3.0f, 1, true, -36.0f }, { 2, 12000.0f, 1.5f, 0.71f } }),
        preset ("Podcast Voice", vocal | cleanup, { { 3, 80.0f, 0.0f, 0.71f, 2 }, { 0, 200.0f, -2.0f, 1.0f }, { 0, 3500.0f, 2.5f, 0.9f },
                                                    { 0, 6500.0f, -3.0f, 3.0f, 1, true, -36.0f }, { 2, 12000.0f, 1.0f, 0.71f } }),
        preset ("Kick Punch", drums, { { 3, 28.0f, 0.0f, 0.71f, 2 }, { 0, 60.0f, 3.0f, 1.2f }, { 0, 350.0f, -4.0f, 1.5f },
                                       { 0, 4000.0f, 3.0f, 2.0f } }),
        preset ("Snare Crack", drums, { { 3, 70.0f, 0.0f, 0.71f, 1 }, { 0, 200.0f, 2.0f, 1.2f }, { 0, 900.0f, -3.0f, 2.0f },
                                        { 0, 5000.0f, 3.0f, 1.0f } }),
        preset ("Overheads Air", drums, { { 3, 150.0f, 0.0f, 0.71f, 1 }, { 0, 400.0f, -2.0f, 1.0f }, { 2, 10000.0f, 3.0f, 0.71f } }),
        preset ("Bass Tight", bass, { { 3, 35.0f, 0.0f, 0.71f, 2 }, { 0, 80.0f, 2.0f, 1.0f }, { 0, 250.0f, -3.0f, 1.2f },
                                      { 0, 900.0f, 1.5f, 1.5f }, { 4, 9000.0f, 0.0f, 0.71f, 0 } }),
        preset ("Bass Growl", bass, { { 3, 30.0f, 0.0f, 0.71f, 2 }, { 0, 100.0f, 2.5f, 1.0f }, { 0, 250.0f, -2.5f, 1.5f },
                                      { 0, 700.0f, 2.0f, 1.2f } }),
        preset ("808 Sub", bass, { { 3, 25.0f, 0.0f, 0.71f, 2 }, { 0, 50.0f, 3.0f, 1.0f }, { 0, 300.0f, -3.0f, 1.2f },
                                   { 4, 6000.0f, 0.0f, 0.71f, 1 } }),
        preset ("Acoustic Guitar", instruments, { { 3, 80.0f, 0.0f, 0.71f, 1 }, { 0, 200.0f, -3.0f, 1.0f }, { 0, 5000.0f, 2.0f, 0.9f },
                                                  { 2, 12000.0f, 2.5f, 0.71f } }),
        preset ("Electric Guitar Bite", instruments, { { 3, 90.0f, 0.0f, 0.71f, 1 }, { 0, 400.0f, -2.5f, 1.2f }, { 0, 2800.0f, 2.5f, 1.0f },
                                                       { 4, 11000.0f, 0.0f, 0.71f, 1 } }),
        preset ("Piano Shine", instruments, { { 3, 40.0f, 0.0f, 0.71f, 0 }, { 0, 300.0f, -2.0f, 0.9f }, { 0, 2500.0f, 1.0f, 0.8f },
                                              { 2, 9000.0f, 2.0f, 0.71f } }),
        preset ("Synth Pad Clean", instruments | mix, { { 3, 120.0f, 0.0f, 0.71f, 1 }, { 0, 500.0f, -2.0f, 0.8f }, { 2, 8000.0f, 1.5f, 0.71f } }),
        preset ("Mix Bus Polish", mix, { { 3, 25.0f, 0.0f, 0.71f, 0 }, { 1, 90.0f, 1.0f, 0.71f }, { 0, 350.0f, -1.0f, 0.7f },
                                         { 2, 12000.0f, 1.5f, 0.71f } }),
        preset ("Mix Carve Mud", mix, { { 0, 250.0f, -2.0f, 0.8f }, { 0, 500.0f, -1.0f, 0.9f } }),
        preset ("Master Air", mastering, { { 3, 20.0f, 0.0f, 0.71f, 0 }, { 2, 16000.0f, 2.0f, 0.6f }, { 0, 3000.0f, -0.8f, 0.6f } }),
        preset ("Master Low End Focus", mastering, { { 3, 25.0f, 0.0f, 0.71f, 1 }, { 1, 70.0f, 1.0f, 0.71f }, { 0, 180.0f, -0.8f, 0.8f } }),
        preset ("Radio Voice", vocal | effects, { { 3, 400.0f, 0.0f, 0.71f, 3 }, { 0, 1500.0f, 4.0f, 1.0f }, { 4, 3500.0f, 0.0f, 0.71f, 3 } }),
        preset ("Telephone", effects, { { 3, 500.0f, 0.0f, 0.71f, 3 }, { 0, 1800.0f, 5.0f, 1.2f }, { 4, 3000.0f, 0.0f, 0.71f, 3 } }),
        preset ("Hum Remover 50 Hz", cleanup, { { 5, 50.0f, 0.0f, 8.0f }, { 5, 100.0f, 0.0f, 8.0f }, { 5, 150.0f, 0.0f, 8.0f },
                                                { 5, 200.0f, 0.0f, 8.0f } }),
        preset ("Hum Remover 60 Hz", cleanup, { { 5, 60.0f, 0.0f, 8.0f }, { 5, 120.0f, 0.0f, 8.0f }, { 5, 180.0f, 0.0f, 8.0f },
                                                { 5, 240.0f, 0.0f, 8.0f } }),

        // les modes du remaster : spectral, suivi de note, split, saturation, sidechain
        modern ("Spectral De-Ess", vocal | cleanup, 0, { { { fType, 3 }, { fFreq, 90 } },
                                                         { { fFreq, 7200 }, { fQ, 0.6f }, { fDyn, 1 }, { fSpectral, 1 }, { fRange, -9 }, { fSpecThr, 8 } } }),
        modern ("Vocal Resonance Tamer", vocal | cleanup, 0, { { { fFreq, 380 }, { fQ, 0.7f }, { fDyn, 1 }, { fSpectral, 1 }, { fRange, -5 }, { fSpecThr, 9 } },
                                                               { { fFreq, 2800 }, { fQ, 0.4f }, { fDyn, 1 }, { fSpectral, 1 }, { fRange, -7 }, { fSpecThr, 8 } } }),
        modern ("Vocal Follow The Note", vocal, 0, { { { fType, 3 }, { fFreq, 110 }, { fSlope, 24 }, { fTrack, 1 }, { fCents, -900 } },
                                                     { { fFreq, 220 }, { fGain, 2 }, { fQ, 2 }, { fTrack, 1 } },
                                                     { { fType, 2 }, { fFreq, 10000 }, { fGain, 2 } } }),
        modern ("Drum Transient Snap", drums, 0, { { { fType, 2 }, { fFreq, 3000 }, { fGain, 4 }, { fLayer, 1 } },
                                                   { { fFreq, 420 }, { fGain, -3 }, { fQ, 0.8f }, { fLayer, 2 } } }),
        modern ("Drum Room Down", drums | cleanup, 0, { { { fType, 2 }, { fFreq, 2500 }, { fGain, -5 }, { fLayer, 2 } },
                                                        { { fType, 1 }, { fFreq, 120 }, { fGain, 1.5f }, { fLayer, 1 } } }),
        modern ("808 Warm Harmonics", bass, 0, { { { fFreq, 90 }, { fGain, 1.5f }, { fQ, 0.7f }, { fSat, 1 }, { fStyle, 0 }, { fDrive, 45 } },
                                                 { { fFreq, 300 }, { fGain, -2 }, { fQ, 1 } } }),
        modern ("Bass Tape Grit", bass | effects, 0, { { { fFreq, 750 }, { fGain, 1.5f }, { fQ, 0.6f }, { fSat, 1 }, { fStyle, 1 }, { fDrive, 60 } } }),
        modern ("Low End Duck (Sidechain)", bass | mix, 0, { { { fFreq, 65 }, { fQ, 0.8f }, { fDyn, 1 }, { fRange, -6 }, { fScExt, 1 }, { fAttack, 20 }, { fRelease, 40 } } }),
        modern ("Mix Harshness Tamer", mix | cleanup, 0, { { { fFreq, 3600 }, { fQ, 0.4f }, { fDyn, 1 }, { fSpectral, 1 }, { fRange, -4 }, { fSpecThr, 10 } } }),
        modern ("Master Wide Air", mastering, 2, { { { fType, 3 }, { fFreq, 95 }, { fChannel, 4 } },
                                                   { { fType, 2 }, { fFreq, 11000 }, { fGain, 1.5f }, { fChannel, 4 } },
                                                   { { fFreq, 3200 }, { fGain, -0.6f }, { fQ, 0.6f }, { fChannel, 3 } } }),
    };
}

/** Les presets enregistrés avec l'ancienne barre (fichiers .oeqpreset du même dossier) passent dans le navigateur,
    une fois : chacun est recopié au format de la nouvelle barre, l'original reste en place. */
inline void importOldUserPresets (const PresetBank& bank)
{
    for (const auto& file : bank.getFolder().findChildFiles (juce::File::findFiles, false, "*.oeqpreset"))
    {
        const auto target = file.withFileExtension (bank.getExtension());
        if (target.existsAsFile())
            continue;

        if (const auto xml = juce::XmlDocument::parse (file))
        {
            juce::ValueTree snapshot ("Snapshot");
            for (auto* p : xml->getChildWithTagNameIterator ("PARAM"))
                if (const auto id = p->getStringAttribute ("id"); id != ids::bypass && id != ids::phaseMode && id != ids::peqListen && id != ids::peqListenBand)
                    snapshot.setProperty (id, (float) p->getDoubleAttribute ("value"), nullptr);

            if (const auto out = snapshot.createXml())
                out->writeTo (target);
        }
    }
}
} // namespace eqpresets
} // namespace onirique
