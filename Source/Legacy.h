#pragma once

#include "Parameters.h"

namespace onirique
{
/*  D'AVANT LE REMASTER À MAINTENANT : les 8 bandes « v1 » deviennent les bandes 1 à 8, avec la même courbe, la même dynamique
    (CLASSIC : même détecteur, mêmes temps) et le même suivi de la voix, sans latence. Trois portes d'entrée : un projet
    enregistré, un preset ou un côté A/B, et une automation du DAW écrite sur un ancien réglage. */
namespace legacy
{
enum { lOn, lType, lFreq, lGain, lQ, lSlope, lDyn, lThr, lSc, lRange, lFollow, kLegacy };
inline const char* id (int b, int f) noexcept
{
    const char* const n[kLegacy] { ids::peqOn[b], ids::peqType[b], ids::peqFreq[b], ids::peqGain[b], ids::peqQ[b], ids::peqSlope[b], ids::peqDyn[b], ids::peqThr[b], ids::peqSc[b], ids::peqRange[b], ids::peqFollow[b] }; return n[f];
}
inline float fallback (int b, int f) noexcept
{
    static const float type[8] { 3, 1, 0, 0, 0, 2, 0, 4 }, freq[8] { 30, 100, 300, 1000, 3000, 10000, 6000, 18000 }, q[8] { 0.71f, 0.71f, 1, 1, 1, 0.71f, 1, 0.71f };
    switch (f) { case lType: return type[b]; case lFreq: return freq[b]; case lQ: return q[b]; case lSlope: return 1; case lThr: return -30; case lRange: return -6; default: return 0; }
}
/** Le Q à l'écran : 1.00 est maintenant plat pour les coupes et les shelfs (c'était 0.71). */
inline float q (int type, float v) noexcept { return type >= 1 && type <= 4 ? (float) (v / 0.70710678118) : v; }
inline float slope (int type, float v) noexcept { return type == 3 || type == 4 ? 12.0f * (std::round (v) + 1) : 12.0f; }

/** Ce qu'un ancien réglage donne : (champ, valeur) pour chacun des nouveaux qu'il touche. `get` lit les anciens. */
template <class Get, class Put> void translate (int f, Get&& get, Put&& set)
{
    const int type = juce::roundToInt (get (lType));
    switch (f)
    {
        case lOn: set (fOn, get (lOn)); if (get (lOn) > 0.5f) set (fUsed, 1.0f); break;
        case lType: set (fType, (float) type); set (fQ, q (type, get (lQ))); set (fSlope, slope (type, get (lSlope))); break;
        case lFreq: set (fFreq, get (lFreq)); break; case lGain: set (fGain, get (lGain)); break;
        case lQ: set (fQ, q (type, get (lQ))); break; case lSlope: set (fSlope, slope (type, get (lSlope))); break;
        case lDyn: set (fDyn, get (lDyn)); break; case lThr: set (fThr, get (lThr)); break; case lRange: set (fRange, get (lRange)); break;
        case lSc: set (fScExt, get (lSc)); set (fTrackExt, get (lSc)); break;
        case lFollow: { const int k = juce::roundToInt (get (lFollow)); set (fTrack, k > 0 ? 1.0f : 0.0f); set (fLive, 1.0f); set (fHarmonic, (float) juce::jmax (1, k - 1)); set (fCents, k == 1 ? -1200.0f : 0.0f); break; }
        default: break;
    }
}
/** Toute une bande. */
template <class Get, class Put> void band (int b, Get&& get, Put&& set)
{
    bool touched = get (lOn) > 0.5f; for (int f = 0; f < kLegacy && ! touched; ++f) touched = std::abs (get (f) - fallback (b, f)) > 1e-3f * juce::jmax (1.0f, 0.01f * std::abs (fallback (b, f)));
    for (int f = 0; f < kLegacy; ++f) translate (f, get, set);
    set (fUsed, touched ? 1.0f : 0.0f); set (fClassic, 1.0f); set (fAuto, 0.0f);
}

/** Un preset ou un côté A/B (une propriété par réglage). */
inline void upgradeSnapshot (juce::ValueTree& t)
{
    if (t.hasProperty (ids::band (0, fType)) || t.hasProperty (ids::band (0, fUsed))) return;
    bool any = false; for (int b = 0; b < 8; ++b) for (int f = 0; f < kLegacy; ++f) any = any || t.hasProperty (id (b, f)); if (! any) return;
    upgradeDynamicBands (t); const auto old = t.createCopy();
    for (int b = 0; b < 8; ++b) band (b, [&] (int f) { return (float) old.getProperty (id (b, f), fallback (b, f)); }, [&] (int f, float v) { t.setProperty (ids::band (b, f), v, nullptr); });
    for (int b = 0; b < 8; ++b) for (int f = 0; f < kLegacy; ++f) t.removeProperty (id (b, f), nullptr);
    if ((float) t.getProperty (ids::phaseMode, 0.0f) > 1.5f && ! t.hasProperty (ids::global (gQuality))) t.setProperty (ids::global (gQuality), 3.0f, nullptr);
}
/** L'état d'un projet (des enfants PARAM). Rend vrai s'il datait d'avant. */
inline bool upgradeState (juce::ValueTree& state)
{
    const juce::String mark = ids::band (0, fUsed); std::map<juce::String, float> old; for (auto c : state) if (c.hasType ("PARAM")) { const auto k = c["id"].toString(); if (k == mark) return false; old[k] = (float) c["value"]; }
    if (old.empty()) return false; upgradeDynamicBandsState (state); old.clear(); for (auto c : state) if (c.hasType ("PARAM")) old[c["id"].toString()] = (float) c["value"];
    auto put = [&] (const juce::String& k, float v) { juce::ValueTree c ("PARAM"); c.setProperty ("id", k, nullptr); c.setProperty ("value", v, nullptr); state.appendChild (c, nullptr); };
    for (int b = 0; b < 8; ++b) { std::map<int, float> now; band (b, [&] (int f) { const auto i = old.find (id (b, f)); return i == old.end() ? fallback (b, f) : i->second; }, [&] (int f, float v) { now[f] = v; }); for (const auto& [f, v] : now) put (ids::band (b, f), v); }
    // LINEAR PHASE d'avant : 32768 points, c'est la qualité Very High
    if (const auto m = old.find (ids::phaseMode); m != old.end() && m->second > 1.5f) put (ids::global (gQuality), 3.0f);
    return true;
}
}
} // namespace onirique
