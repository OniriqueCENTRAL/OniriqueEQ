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

/*  Les presets par partie du son : TRANSIENT (l'attaque), BODY (le corps), MID (le centre), SIDE (les côtés).
    Chaque bande s'écrit comme on la dit : attack (bell (90, 2)) = une cloche à 90 Hz, +2 dB, sur l'attaque seulement. */
namespace part
{
enum Split { fullMix, drumKit, bassLine, voice, keys, guitars };
enum Style { warm, tape, soft, crush };
inline Fields with (Fields b, std::initializer_list<std::pair<Field, float>> more) { b.insert (b.end(), more.begin(), more.end()); return b; }
inline Fields bell (float hz, float db, float q = 1.0f)   { return { { fFreq, hz }, { fGain, db }, { fQ, q } }; }
inline Fields lowShelf (float hz, float db)               { return { { fType, 1 }, { fFreq, hz }, { fGain, db } }; }
inline Fields highShelf (float hz, float db)              { return { { fType, 2 }, { fFreq, hz }, { fGain, db } }; }
inline Fields lowCut (float hz, float slope = 12.0f)      { return { { fType, 3 }, { fFreq, hz }, { fSlope, slope } }; }
inline Fields highCut (float hz, float slope = 12.0f)     { return { { fType, 4 }, { fFreq, hz }, { fSlope, slope } }; }
inline Fields attack (Fields b)                           { return with (std::move (b), { { fLayer, 1 } }); }
inline Fields body (Fields b)                             { return with (std::move (b), { { fLayer, 2 } }); }
inline Fields mid (Fields b)                              { return with (std::move (b), { { fChannel, 3 } }); }
inline Fields side (Fields b)                             { return with (std::move (b), { { fChannel, 4 } }); }
/** La bande bouge avec le son : range s'ajoute quand sa zone joue fort (seuil automatique, il suit le niveau de la piste). */
inline Fields moving (Fields b, float range, float att = 50.0f, float rel = 50.0f) { return with (std::move (b), { { fDyn, 1 }, { fRange, range }, { fAttack, att }, { fRelease, rel } }); }
/** Seules les fréquences qui dépassent sont baissées, à l'intérieur de la bande. */
inline Fields spectral (Fields b, float range, float thr) { return with (std::move (b), { { fDyn, 1 }, { fSpectral, 1 }, { fRange, range }, { fSpecThr, thr } }); }
inline Fields drive (Fields b, Style style, float amount) { return with (std::move (b), { { fSat, 1 }, { fStyle, (float) style }, { fDrive, amount } }); }

/** phase : 0 Zero Latency, 1 Natural, 2 Linear. split : le matériau que la séparation attaque / corps attend. trim : la sortie,
    mesurée (Tests/PresetBench.cpp) pour que le preset ne soit pas plus fort que le son d'origine. */
inline PresetBank::Stock make (const char* name, int tags, int phase, Split split, float trim, std::initializer_list<Fields> bands)
{
    auto s = modern (name, tags, phase, bands);
    s.values.push_back ({ ids::global (gSplitPreset), (float) split }); s.values.push_back ({ ids::output, trim });
    return s;
}

inline std::vector<PresetBank::Stock> presets()
{
    return {
        // MASTER : des petits gestes, au demi-décibel près
        make ("Master Punch", mastering, 2, fullMix, 0.1f, { attack (bell (85, 1.4f, 0.7f)), attack (highShelf (3500, 1.4f)), body (bell (280, -1.0f, 0.7f)), side (lowCut (90)) }),
        make ("Master Warm Body", mastering, 2, fullMix, -0.2f, { body (bell (170, 1.2f, 0.6f)), attack (highShelf (6000, -1.2f)), body (highShelf (12000, 0.8f)), mid (bell (420, -0.6f, 0.8f)) }),
        make ("Master Club Low End", mastering, 2, fullMix, 0.1f, { side (lowCut (130, 24)), mid (bell (52, 1.0f, 0.8f)), attack (bell (100, 1.0f, 0.8f)), body (bell (210, -1.0f, 0.9f)) }),
        make ("Master Beat & Voice", mastering, 2, fullMix, -0.2f, { side (lowCut (110, 24)), mid (bell (2400, 0.9f, 0.7f)), side (bell (2600, -1.0f, 0.7f)), attack (bell (90, 1.2f, 0.8f)), side (highShelf (10000, 1.2f)) }),
        make ("Master Smooth Top", mastering, 2, fullMix, 0.3f, { attack (highShelf (5000, -1.2f)), spectral (bell (4500, 0, 0.4f), -2.5f, 11), body (highShelf (11000, 1.2f)) }),
        make ("Master Wide Body", mastering, 2, fullMix, -0.1f, { side (lowCut (120)), side (body (bell (700, 1.5f, 0.5f))), side (body (highShelf (6500, 1.5f))), mid (attack (bell (3000, 0.8f, 0.7f))) }),
        make ("Master Dynamic Balance", mastering, 2, fullMix, 0.6f, { moving (bell (95, 0, 0.8f), -1.2f, 60, 45), moving (bell (300, 0, 0.7f), -1.0f), moving (bell (3300, 0, 0.6f), -1.2f, 35, 40), highShelf (12000, 0.8f) }),
        make ("Master Tape Weight", mastering, 2, fullMix, -0.2f, { drive (mid (bell (120, 0.8f, 0.6f)), tape, 14), attack (highShelf (8000, -0.8f)), side (highShelf (9000, 0.8f)) }),

        // VOIX
        make ("Lead Vocal Modern", vocal, 1, voice, 0.9f, { lowCut (85), moving (bell (260, 0, 1.0f), -3), attack (highShelf (4500, 1.5f)), body (bell (2800, 1.5f, 0.7f)), spectral (bell (7200, 0, 0.7f), -6, 9), highShelf (12000, 2) }),
        make ("Rap Lead Punch", vocal, 1, voice, 0.6f, { lowCut (95, 24), body (bell (330, -2.5f, 1.0f)), attack (bell (3200, 3, 0.7f)), drive (bell (1600, 0.5f, 0.6f), soft, 18), spectral (bell (7000, 0, 0.7f), -6, 9) }),
        make ("Sung Vocal Silk", vocal, 1, voice, 0.0f, { lowCut (80), body (bell (220, 1.2f, 0.8f)), attack (highShelf (5500, -2)), body (highShelf (9000, 2.5f)), moving (bell (2900, 0, 1.0f), -2.5f, 35, 40) }),
        make ("Melodic Vocal Shine", vocal, 1, voice, 0.8f, { lowCut (110), spectral (bell (2600, 0, 0.45f), -4, 10), body (bell (4200, 1.5f, 0.7f)), body (highShelf (10000, 3)), attack (highShelf (7000, -1.5f)) }),
        make ("Soft Consonants", vocal | cleanup, 1, voice, 0.4f, { attack (highShelf (4000, -5)), attack (bell (110, -4, 0.7f)) }),
        make ("Vocal Room Down", vocal | cleanup, 1, voice, 0.8f, { lowCut (90), body (bell (450, -3, 0.6f)), body (highShelf (5000, -1.5f)), attack (bell (2800, 2, 0.6f)) }),
        make ("Backing Vocals Behind", vocal, 1, voice, 2.2f, { lowCut (170), attack (highShelf (3000, -4)), mid (bell (2200, -2.5f, 0.7f)), side (highShelf (8000, 3)), body (bell (350, -1.5f, 0.8f)) }),
        make ("Ad-Libs Wide", vocal | effects, 1, voice, 1.7f, { lowCut (260, 24), mid (bell (1500, -2, 0.6f)), side (highShelf (3500, 3.5f)), drive (bell (2200, 1.5f, 0.6f), tape, 35), highCut (12000) }),

        // BATTERIE
        make ("Drum Bus Punch", drums | mix, 0, drumKit, -1.7f, { attack (bell (75, 2.5f, 0.8f)), attack (highShelf (3500, 2.5f)), body (bell (380, -3, 0.7f)), side (lowCut (120)) }),
        make ("Kick Click & Weight", drums, 0, drumKit, -0.3f, { lowCut (28, 24), attack (bell (3500, 5, 0.8f)), body (bell (55, 2.5f, 0.9f)), body (bell (320, -4, 1.0f)) }),
        make ("Snare Short & Dry", drums, 0, drumKit, -0.1f, { lowCut (80), attack (bell (2200, 4, 0.7f)), attack (bell (200, 2, 1.0f)), body (highShelf (1500, -4)) }),
        make ("Hi-Hat Softener", drums | cleanup, 0, drumKit, 0.3f, { attack (highShelf (6500, -3.5f)), spectral (bell (8500, 0, 0.6f), -4, 10) }),
        make ("Drum Room Wide", drums, 0, drumKit, -1.0f, { side (lowCut (150)), side (body (bell (900, 2.5f, 0.4f))), body (highShelf (6000, 2)), mid (attack (bell (100, 1.5f, 0.8f))) }),

        // BASSE
        make ("808 Punch & Sustain", bass, 1, bassLine, -2.0f, { lowCut (25, 24), attack (bell (110, 4, 0.8f)), body (bell (48, 2, 0.8f)), drive (bell (220, 1, 0.7f), warm, 30), side (lowCut (140, 24)) }),
        make ("Bass Finger Attack", bass, 1, bassLine, -0.4f, { attack (bell (1200, 4, 0.7f)), body (bell (90, 1.5f, 0.8f)), body (bell (280, -2.5f, 1.0f)) }),
        make ("Bass Wide Top", bass | mix, 1, bassLine, -0.9f, { side (lowCut (180, 24)), side (highShelf (1800, 3)), mid (bell (70, 1.2f, 0.8f)) }),

        // BEAT, BUS ET INSTRUMENTS
        make ("Beat Voice Pocket", mix | instruments, 1, fullMix, 0.9f, { moving (mid (bell (2300, 0, 0.6f)), -3, 35, 45), mid (bell (300, -1.2f, 0.8f)), side (highShelf (4000, 1.2f)), attack (bell (90, 1.2f, 0.8f)) }),
        make ("Beat Duck (Sidechain)", mix, 1, fullMix, 0.0f, { with (moving (mid (bell (2300, 0, 0.5f)), -5, 25, 45), { { fScExt, 1 } }), with (moving (mid (bell (320, 0, 0.7f)), -2.5f, 35, 50), { { fScExt, 1 } }) }),
        make ("Mix Bus Depth", mix, 1, fullMix, 0.3f, { mid (attack (bell (3000, 1.2f, 0.6f))), side (body (highShelf (5000, 1.8f))), side (lowCut (100)), body (bell (320, -1, 0.7f)) }),
        make ("Mix Bus Tame & Glue", mix, 1, fullMix, -0.1f, { attack (highShelf (4500, -1.5f)), body (bell (140, 1, 0.6f)), moving (bell (3200, 0, 0.6f), -1.5f, 40, 45), drive (bell (900, 0, 0.4f), warm, 10) }),
        make ("Guitar Pick Attack", instruments, 0, guitars, 0.2f, { lowCut (80), attack (bell (3800, 3.5f, 0.7f)), body (bell (220, -2.5f, 0.9f)), body (highShelf (9000, 1)) }),
        make ("Soft Keys", instruments, 0, keys, -0.1f, { attack (highShelf (2500, -3.5f)), body (bell (250, 1, 0.7f)), body (highShelf (8000, 2)) }),
        make ("Synth Wide Shimmer", instruments, 0, keys, 0.4f, { side (lowCut (200, 24)), side (highShelf (5000, 3)), mid (bell (500, -1.5f, 0.8f)), attack (bell (2500, 1.5f, 0.7f)) }),
        make ("Reverb Return Clean", effects | cleanup, 0, fullMix, 2.9f, { lowCut (280, 24), attack (highShelf (2500, -5)), mid (bell (2200, -3, 0.6f)), side (highShelf (7000, 1.5f)) }),
    };
}
} // namespace part

inline std::vector<PresetBank::Stock> stockPresets()
{
    std::vector<PresetBank::Stock> all {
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
    auto parts = part::presets(); all.insert (all.end(), std::make_move_iterator (parts.begin()), std::make_move_iterator (parts.end()));
    return all;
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
