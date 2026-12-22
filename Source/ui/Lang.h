#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>

/*  LA LANGUE DE L'INTERFACE : français si le PC est en français, anglais sinon, ou le choix fait dans les réglages.
    Le code garde ses textes en anglais ; la traduction se fait au moment de peindre (kit::say, kit::width, css::text).
    Les mots français sont dans French.h, un fichier par plugin. Un texte absent du dictionnaire reste en anglais.
    Les noms des réglages vus par le DAW et les projets ne changent jamais : ils ne passent pas par ici.
    Lang.h se copie tel quel dans les autres plugins. */
namespace onirique::lang
{
struct Word { const char *en, *fr; };
struct Dictionary { const Word* words; size_t count; const Word* starts; size_t numStarts; const Word* ends; size_t numEnds; };
Dictionary dictionary();                                        // donné par French.h, dans un seul .cpp

inline std::atomic<bool> french { false };
inline std::set<std::string>* missed = nullptr;                 // les essais y récoltent les textes sans traduction
inline bool pcIsFrench() { static const bool fr = juce::SystemStats::getDisplayLanguage().startsWithIgnoreCase ("fr"); return fr; }
/** 0 : comme le PC, 1 : anglais, 2 : français. */
inline void choose (int choice) { french = choice == 2 || (choice == 0 && pcIsFrench()); }

/** Un nom donné par l'utilisateur (preset, piste, recherche) : jamais traduit. */
inline juce::String plain (const juce::String& s) { return juce::String::charToString (0x2060) + s; }

inline const char* find (const juce::String& s)
{
    // que du C++ standard : rien de JUCE ne reste en mémoire quand le DAW retire le plugin
    static const auto table = [] { std::unordered_map<std::string_view, const char*> t; const auto d = dictionary(); t.reserve (d.count); for (size_t i = 0; i < d.count; ++i) t.emplace (d.words[i].en, d.words[i].fr); return t; }();
    const auto it = table.find (std::string_view (s.toRawUTF8(), s.getNumBytesAsUTF8())); return it != table.end() ? it->second : nullptr;
}

inline juce::String tr (const juce::String& s, bool part = false)
{
    if (s.isEmpty()) return s; if (s[0] == 0x2060) return s.substring (1); if (! french) return s;
    if (const auto* f = find (s)) return juce::String::fromUTF8 (f);
    const auto t = s.trim(); if (t.length() < s.length()) { if (t.isEmpty()) return s; const int from = s.indexOf (t); return s.substring (0, from) + tr (t, part) + s.substring (from + t.length()); }
    // « Side chain · Internal », « Threshold: -20 dB », « 3 bands », « Vocals, Drums »
    const auto dot = juce::String::charToString (0xb7); if (const int i = s.indexOf (dot); i > 0) return tr (s.substring (0, i), true) + dot + tr (s.substring (i + 1), true);
    if (const int i = s.indexOf (": "); i > 0) if (const auto* f = find (s.substring (0, i))) return juce::String::fromUTF8 (f) + " : " + tr (s.substring (i + 2), true);
    const auto d = dictionary();
    for (size_t i = 0; i < d.numStarts; ++i) if (s.startsWith (d.starts[i].en)) return juce::String::fromUTF8 (d.starts[i].fr) + tr (s.substring ((int) std::string_view (d.starts[i].en).size()), true);
    for (size_t i = 0; i < d.numEnds; ++i) if (s.endsWith (d.ends[i].en)) return tr (s.dropLastCharacters ((int) std::string_view (d.ends[i].en).size()), true) + juce::String::fromUTF8 (d.ends[i].fr);
    if (const int i = s.indexOf (", "); i > 0) if (find (s.substring (0, i)) != nullptr) return tr (s.substring (0, i), true) + ", " + tr (s.substring (i + 2), true);
    if (missed != nullptr) missed->insert (s.toStdString()); return s;
}

/** La place manque parfois en français : le texte traduit rétrécit un peu, jusqu'à 74 %, au lieu d'être coupé. */
inline float squeeze (float width, float room) { return width > room && room > 4 ? juce::jmax (0.74f, room / width) : 1.0f; }
} // namespace onirique::lang
