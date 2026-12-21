#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine/Engine.h"

namespace onirique
{
/*  LES RÉGLAGES DU REMASTER : 24 bandes, toutes les mêmes, et les réglages communs.

    Un réglage est nommé par sa bande et son champ (« b3_freq »). Ce qui change le retard du plugin (couche, spectral,
    suivi de hauteur, saturation, HQ, phase) n'est pas automatisable : une automation ne peut jamais décaler la piste. */
enum Field
{
    fUsed, fOn, fType, fFreq, fGain, fQ, fSlope, fChannel, fLayer,
    fDyn, fSpectral, fAuto, fThr, fSpecThr, fRange, fAttack, fRelease, fSpecAttack, fSpecRelease, fSmooth, fSelect, fFocus,
    fScExt, fScChannel, fScFree, fScLow, fScHigh,
    fSat, fSatPost, fStyle, fDrive, fDrive2, fComp,
    fTrack, fHarmonic, fCents, fLive, fTrackExt, fTrackRange, fTrackLow, fTrackHigh, fSnap, fSnapBand, fSpeed,
    fZero, fColour, fClassic, kFields
};
enum Global { gQuality, gHq, gHqRender, gAutoGain, gSpecLinear, gSensitivity, gRoot, gScale, gNotes, gSplitPreset, gSplitDetector, gSplitDepth, gSplitSelLow, gSplitSelHigh, gSplitDecayLow, gSplitDecayHigh, gSplitSmooth, kGlobals };

namespace ids
{
inline juce::String band (int b, int field)
{
    static const char* n[kFields] { "used", "on", "type", "freq", "gain", "q", "slope", "channel", "layer", "dyn", "spectral", "auto", "thr", "specthr", "range", "attack", "release", "specattack", "specrelease", "smooth", "select", "focus",
                                    "scext", "scchannel", "scfree", "sclow", "schigh", "sat", "satpost", "style", "drive", "drive2", "comp", "track", "harmonic", "cents", "live", "trackext", "trackrange", "tracklow", "trackhigh", "snap", "snapband", "speed", "zero", "colour", "classic" };
    return "b" + juce::String (b + 1) + "_" + n[field];
}
inline const char* global (int g) { static const char* n[kGlobals] { "lpQuality", "hq", "hqRender", "autoGain", "specLinear", "trackSens", "scaleRoot", "scaleType", "scaleNotes", "splitPreset", "splitDetector", "splitDepth", "splitSelLow", "splitSelHigh", "splitDecayLow", "splitDecayHigh", "splitSmooth" }; return n[g]; }
}

namespace names
{
inline const juce::StringArray& shapes() { static const juce::StringArray n { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt Shelf", "Flat Tilt", "All Pass" }; return n; }
inline const juce::StringArray& channels() { static const juce::StringArray n { "Stereo", "Left", "Right", "Mid", "Side" }; return n; }
inline const juce::StringArray& layers() { static const juce::StringArray n { "Normal", "Transient", "Body" }; return n; }
inline const juce::StringArray& styles() { static const juce::StringArray n { "Warm", "Tape", "Soft", "Crush" }; return n; }
inline const juce::StringArray& qualities() { static const juce::StringArray n { "Low", "Medium", "High", "Very High", "Maximum" }; return n; }
inline const juce::StringArray& splits() { static const juce::StringArray n { "Full Mix", "Drums", "Bass", "Vocal", "Keys", "Guitars", "Custom" }; return n; }
inline const juce::StringArray& detectors() { static const juce::StringArray n { "Precise", "Precise+", "Classic" }; return n; }
inline const juce::StringArray& roots() { static const juce::StringArray n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "Custom" }; return n; }
inline juce::StringArray scaleNames() { juce::StringArray n; for (int i = 0; i < scales::count; ++i) n.add (scales::name (i)); return n; }
}

/** Écrire et lire une fréquence, une note, une pente, comme on les dit : « 2k », « A4 », « C#6 +23 », « brick ». */
namespace text
{
inline juce::String trim (float v, int digits) { auto t = juce::String (v, digits); if (t.containsChar ('.')) t = t.trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); return t == "-0" ? "0" : t; }
inline juce::String hz (float v) { return v < 10000 ? juce::String (v, 1) + " Hz" : juce::String (v, 0) + " Hz"; }
inline juce::String signedDb (float v, int digits = 1) { v = std::abs (v) < 0.5f * std::pow (10.0f, (float) -digits) ? 0.0f : v; return (v > 0 ? "+" : "") + juce::String (v, digits); }
inline juce::String slope (float v) { return v > 97 ? "Brickwall" : trim (v, 1) + " dB/oct"; }
inline juce::String note (float hz, bool cents = true)
{
    static const char* n[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; if (hz <= 0) return "-"; const double m = 69 + 12 * std::log2 (hz / 440.0); const int k = (int) std::lround (m), c = (int) std::lround ((m - k) * 100);
    auto t = juce::String (n[((k % 12) + 12) % 12]) + juce::String (k / 12 - 1); if (cents && c != 0) t << (c > 0 ? " +" : " ") << c; return t;
}
inline float parseHz (const juce::String& in)
{
    auto t = in.trim().toLowerCase().replaceCharacter (',', '.'); if (t.isEmpty()) return -1; const auto c = t[0];
    if (c >= 'a' && c <= 'g' && t.length() > 1)
    {
        static const int step[7] { 9, 11, 0, 2, 4, 5, 7 }; int k = step[c - 'a'], i = 1; if (t[i] == '#') { ++k; ++i; } else if (t[i] == 'b') { --k; ++i; }
        auto rest = t.substring (i); const int cut = rest.substring (1).indexOfAnyOf ("+- "); const auto oct = cut < 0 ? rest : rest.substring (0, cut + 1); if (! oct.containsAnyOf ("0123456789")) return -1; const float cents = cut < 0 ? 0.0f : rest.substring (cut + 1).removeCharacters (" ").getFloatValue();
        return (float) (440.0 * std::pow (2.0, (12 * (oct.getIntValue() + 1) + k - 69 + cents / 100.0) / 12.0));
    }
    if (! t.containsAnyOf ("0123456789")) return -1; const float v = t.getFloatValue(); return t.contains ("k") ? v * 1000 : v;
}
inline float parseSlope (const juce::String& in) { return in.trim().toLowerCase().startsWith ("br") ? kBrickwall : juce::jlimit (6.0f, 96.0f, in.getFloatValue()); }
}

using Layout = std::vector<std::unique_ptr<juce::RangedAudioParameter>>;
inline void addBands (Layout& p)
{
    using namespace juce; using FA = AudioParameterFloatAttributes; using BA = AudioParameterBoolAttributes; using CA = AudioParameterChoiceAttributes; using IA = AudioParameterIntAttributes;
    auto log = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi, [] (float a, float b, float v) { return a * std::pow (b / a, v); }, [] (float a, float b, float v) { return std::log (jlimit (a, b, v) / a) / std::log (b / a); }, [] (float a, float b, float v) { return jlimit (a, b, v); }); };
    auto line = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi); };
    auto add = [&] (const String& id, const String& name, NormalisableRange<float> r, float def, std::function<String (float, int)> show, bool automatic = true, std::function<float (const String&)> read = {}) { auto a = FA().withStringFromValueFunction (show).withAutomatable (automatic); if (read) a = a.withValueFromStringFunction (read); p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 2 }, name, r, def, a)); };
    auto flag = [&] (const String& id, const String& name, bool def, bool automatic) { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 2 }, name, def, BA().withAutomatable (automatic))); };
    auto pick = [&] (const String& id, const String& name, const StringArray& c, int def, bool automatic) { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 2 }, name, c, def, CA().withAutomatable (automatic))); };
    auto db = [] (float v, int) { return text::signedDb (v, 2) + " dB"; }; auto hz = [] (float v, int) { return text::hz (v); }; auto pc = [] (float v, int) { return String (roundToInt (v)) + " %"; }; auto readHz = [] (const String& t) { return text::parseHz (t); };
    for (int b = 0; b < kBands; ++b)
    {
        const auto n = "Band " + String (b + 1) + " "; auto id = [b] (Field f) { return ids::band (b, f); };
        flag (id (fUsed), n + "Used", false, false); flag (id (fOn), n + "Enabled", true, true); pick (id (fType), n + "Type", names::shapes(), 0, true);
        add (id (fFreq), n + "Frequency", log (10, 30000), 1000, hz, true, readHz); add (id (fGain), n + "Gain", line (-24, 24), 0, db); add (id (fQ), n + "Q", log (0.025f, 40), 1, [] (float v, int) { return String (v, 3); });
        add (id (fSlope), n + "Slope", line (6, kBrickwall), 12, [] (float v, int) { return text::slope (v); }, true, [] (const String& t) { return text::parseSlope (t); }); pick (id (fChannel), n + "Channel Mode", names::channels(), 0, true); pick (id (fLayer), n + "Signal Target", names::layers(), 0, false);
        flag (id (fDyn), n + "Dynamics", false, true); flag (id (fSpectral), n + "Spectral", false, false); flag (id (fAuto), n + "Auto Threshold", true, true); add (id (fThr), n + "Threshold", line (-90, 0), -45, db); add (id (fSpecThr), n + "Spectral Threshold", line (0, 24), 12, db); add (id (fRange), n + "Dynamic Range", line (-24, 24), -6, db);
        add (id (fAttack), n + "Attack", line (0, 100), 50, pc); add (id (fRelease), n + "Release", line (0, 100), 50, pc); add (id (fSpecAttack), n + "Spectral Attack", line (0, 100), 30, pc); add (id (fSpecRelease), n + "Spectral Release", line (0, 100), 30, pc);
        add (id (fSmooth), n + "Spectral Smoothness", line (0, 100), 50, pc); add (id (fSelect), n + "Spectral Selectivity", line (0, 100), 50, pc); flag (id (fFocus), n + "Transient Focus", false, true);
        pick (id (fScExt), n + "Sidechain Source", { "Internal", "External" }, 0, true); pick (id (fScChannel), n + "Sidechain Channel", { "Band", "Stereo", "Left", "Right", "Mid", "Side" }, 0, true); pick (id (fScFree), n + "Sidechain Range", { "Band", "Free" }, 0, true); add (id (fScLow), n + "Sidechain Low", log (10, 20000), 200, hz, true, readHz); add (id (fScHigh), n + "Sidechain High", log (10, 20000), 5000, hz, true, readHz);
        flag (id (fSat), n + "Saturation", false, false); pick (id (fSatPost), n + "Saturation Position", { "Pre", "Post" }, 0, false); pick (id (fStyle), n + "Saturation Style", names::styles(), 0, false); add (id (fDrive), n + "Drive", line (0, 100), 20, pc); flag (id (fDrive2), n + "Drive 2x", false, false); add (id (fComp), n + "Compansion", line (0, 100), 25, pc);
        flag (id (fTrack), n + "Pitch Tracking", false, false); p.push_back (std::make_unique<AudioParameterInt> (ParameterID { id (fHarmonic), 2 }, n + "Harmonic", 1, 16, 1, IA().withAutomatable (false))); add (id (fCents), n + "Harmonic Offset", line (-2400, 2400), 0, [] (float v, int) { return text::signedDb (v, 0) + " ct"; }, false);
        pick (id (fLive), n + "Tracking Mode", { "Precise", "Live" }, 0, false); pick (id (fTrackExt), n + "Tracking Source", { "Internal", "External" }, 0, false); pick (id (fTrackRange), n + "Tracking Range", { "Free", "Range" }, 0, false); add (id (fTrackLow), n + "Tracking Low", log (10, 30000), 100, hz, false, readHz); add (id (fTrackHigh), n + "Tracking High", log (10, 30000), 2000, hz, false, readHz);
        flag (id (fSnap), n + "Snap To Scale", false, false); pick (id (fSnapBand), n + "Snap Target", { "Fundamental", "Band Frequency" }, 0, false); add (id (fSpeed), n + "Tracking Speed", line (0, 100), 50, pc, false);
        flag (id (fZero), n + "Zero Latency", false, false); p.push_back (std::make_unique<AudioParameterInt> (ParameterID { id (fColour), 2 }, n + "Colour", 0, 8, 0, IA().withAutomatable (false))); flag (id (fClassic), n + "Classic Dynamics", false, false);
    }
    pick (ids::global (gQuality), "Linear Phase Quality", names::qualities(), 1, false); flag (ids::global (gHq), "HQ Saturation", false, false); flag (ids::global (gHqRender), "HQ On Render", false, false); flag (ids::global (gAutoGain), "Auto Gain", false, true); flag (ids::global (gSpecLinear), "Linear Phase Spectral", false, false);
    add (ids::global (gSensitivity), "Tracking Sensitivity", line (0, 100), 50, pc, false); pick (ids::global (gRoot), "Scale Root", names::roots(), 0, false); pick (ids::global (gScale), "Scale", names::scaleNames(), 0, false); p.push_back (std::make_unique<AudioParameterInt> (ParameterID { ids::global (gNotes), 2 }, "Scale Notes", 0, 4095, 2741, IA().withAutomatable (false)));
    pick (ids::global (gSplitPreset), "Split Preset", names::splits(), 0, true); pick (ids::global (gSplitDetector), "Split Detector", names::detectors(), 0, true); add (ids::global (gSplitDepth), "Split Depth", line (0, 100), 50, pc); add (ids::global (gSplitSelLow), "Split Transient Selectivity Low", line (0, 100), 50, pc); add (ids::global (gSplitSelHigh), "Split Transient Selectivity High", line (0, 100), 50, pc);
    add (ids::global (gSplitDecayLow), "Split Decay Low", line (0, 100), 30, pc); add (ids::global (gSplitDecayHigh), "Split Decay High", line (0, 100), 30, pc); add (ids::global (gSplitSmooth), "Split Smoothness", line (0, 100), 50, pc);
}

/** Un champ d'une bande, en valeur réelle, dans les réglages du moteur (et retour). */
inline void put (BandSettings& b, int f, float v) noexcept
{
    const bool on = v > 0.5f; const int i = juce::roundToInt (v);
    switch (f)
    {
        case fUsed: b.used = on; break; case fOn: b.on = on; break; case fType: b.type = i; break; case fFreq: b.freq = v; break; case fGain: b.gain = v; break; case fQ: b.q = v; break; case fSlope: b.slope = v; break; case fChannel: b.channel = i; break; case fLayer: b.layer = i; break;
        case fDyn: b.dyn = on; break; case fSpectral: b.spectral = on; break; case fAuto: b.autoThr = on; break; case fThr: b.thr = v; break; case fSpecThr: b.specThr = v; break; case fRange: b.range = v; break; case fAttack: b.attack = v; break; case fRelease: b.release = v; break; case fSpecAttack: b.specAttack = v; break; case fSpecRelease: b.specRelease = v; break; case fSmooth: b.smoothness = v; break; case fSelect: b.selectivity = v; break; case fFocus: b.transientFocus = on; break;
        case fScExt: b.scExt = on; break; case fScChannel: b.scChannel = i; break; case fScFree: b.scFree = on; break; case fScLow: b.scLow = v; break; case fScHigh: b.scHigh = v; break;
        case fSat: b.sat = on; break; case fSatPost: b.satPost = on; break; case fStyle: b.style = i; break; case fDrive: b.drive = v; break; case fDrive2: b.drive2 = on; break; case fComp: b.compansion = v; break;
        case fTrack: b.track = on; break; case fHarmonic: b.harmonic = i; break; case fCents: b.cents = v; break; case fLive: b.live = on; break; case fTrackExt: b.trackExt = on; break; case fTrackRange: b.trackRange = on; break; case fTrackLow: b.trackLow = v; break; case fTrackHigh: b.trackHigh = v; break; case fSnap: b.snap = on; break; case fSnapBand: b.snapBand = on; break; case fSpeed: b.speed = v; break;
        case fZero: b.zeroLatency = on; break; case fClassic: b.classic = on; break; default: break;
    }
}
} // namespace onirique
