#include "View.h"
#include "../OniriqueWindowSize.h"

namespace onirique::view
{
static const std::pair<const char*, int> marks[] { { "10", 10 }, { "20", 20 }, { "50", 50 }, { "100", 100 }, { "200", 200 }, { "500", 500 }, { "1k", 1000 }, { "2k", 2000 }, { "5k", 5000 }, { "10k", 10000 }, { "20k", 20000 }, { "30k", 30000 } };
static const float spans[] { 3, 6, 9, 12, 18, 24, 30 };

//==============================================================================
static juce::PropertiesFile::Options prefsFile() { auto o = window::settingsFile ("ONIRIQUE EQ view"); return o; }
void Preferences::load()
{
    juce::PropertiesFile f (prefsFile()); pre = f.getBoolValue ("pre", pre); post = f.getBoolValue ("post", post); single = f.getBoolValue ("single", single); preview = f.getBoolValue ("preview", preview); dismiss = f.getBoolValue ("dismiss", dismiss); hints = f.getBoolValue ("hints", hints); side = f.getIntValue ("side", side);
    auto d = [&] (const char* k, float& v, float lo, float hi) { v = juce::jlimit (lo, hi, (float) f.getDoubleValue (k, v)); }; d ("speed", speed, 0, 1); d ("tilt", tilt, 0, 6); d ("floor", floor, 60, 120); d ("visibility", visibility, 0, 1); d ("glass", glass, 0, 1); d ("contrast", contrast, 0, 1); d ("scale", scale, 0.5f, 2); d ("shade", shade, 0, 1); lang = juce::jlimit (0, 2, f.getIntValue ("lang", lang)); lang::choose (lang);
    // le rouge pour tous ceux qui n'avaient pas choisi leur couleur d'interface ; une couleur choisie reste
    const auto was = (juce::uint32) f.getValue ("accent").getHexValue32(), tone = (juce::uint32) f.getValue ("spectrum").getHexValue32(); if (f.containsKey ("theme") || (f.containsKey ("accent") && (was != 0 || (tone != 0 && tone != firstRed)))) { accent = was; spectrum = tone; night = f.getBoolValue ("night", false); mono = f.getBoolValue ("mono", false); } else setOriginal (true); fresh = ! f.containsKey ("accent");
}
void Preferences::save() const
{
    if (! keep) return;
    juce::PropertiesFile f (prefsFile()); f.setValue ("pre", pre); f.setValue ("post", post); f.setValue ("single", single); f.setValue ("preview", preview); f.setValue ("dismiss", dismiss); f.setValue ("hints", hints); f.setValue ("side", side);
    f.setValue ("speed", speed); f.setValue ("tilt", tilt); f.setValue ("floor", floor); f.setValue ("visibility", visibility); f.setValue ("glass", glass); f.setValue ("contrast", contrast); f.setValue ("scale", scale); f.setValue ("accent", String::toHexString ((int) accent)); f.setValue ("spectrum", String::toHexString ((int) spectrum)); f.setValue ("night", night); f.setValue ("mono", mono); f.setValue ("shade", shade); f.setValue ("lang", lang); f.setValue ("theme", 2); f.saveIfNeeded();
}

//==============================================================================
/** Les curseurs du graphe : une croix, quatre flèches, deux triangles, dessinés une fois. */
static juce::MouseCursor drawn (const std::function<void (G&)>& f)
{
    juce::Image i (juce::Image::ARGB, 64, 64, true, juce::SoftwareImageType()); { G g (i); g.addTransform (juce::AffineTransform::scale (2.0f)); f (g); } return { juce::ScaledImage (i, 2.0), { 16, 16 } };
}
struct Cursors
{
    juce::MouseCursor cross = drawn ([] (G& g) { juce::Path p; p.addLineSegment ({ 16, 9, 16, 23 }, 0.01f); p.addLineSegment ({ 9, 16, 23, 16 }, 0.01f); g.setColour (hex (0x0a0c11)); g.strokePath (p, juce::PathStrokeType (4.0f)); g.setColour (Colours::white); g.strokePath (p, juce::PathStrokeType (1.6f)); });
    juce::MouseCursor move = drawn ([] (G& g) { for (int k = 0; k < 4; ++k) { juce::Path p; p.addTriangle (16, 7, 12.6f, 11.4f, 19.4f, 11.4f); p.addRectangle (15.2f, 11.0f, 1.6f, 5.5f); p.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi * (float) k, 16, 16)); g.setColour (hex (0x0a0c11)); g.strokePath (p, juce::PathStrokeType (1.6f)); g.setColour (Colours::white); g.fillPath (p); } });
    juce::MouseCursor tall = drawn ([] (G& g) { for (int k = 0; k < 2; ++k) { juce::Path p; p.addTriangle (16, 7.5f, 12.2f, 13.6f, 19.8f, 13.6f); p.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi * (float) k, 16, 16)); g.setColour (hex (0x0a0c11)); g.fillPath (p); g.setColour (Colours::white); g.strokePath (p, juce::PathStrokeType (1.4f)); } });
    juce::MouseCursor wide = drawn ([] (G& g) { for (int k = 0; k < 2; ++k) { juce::Path p; p.addTriangle (24.5f, 16, 18.4f, 12.2f, 18.4f, 19.8f); p.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi * (float) k, 16, 16)); g.setColour (hex (0x0a0c11)); g.fillPath (p); g.setColour (Colours::white); g.strokePath (p, juce::PathStrokeType (1.4f)); } });
};

//==============================================================================
View::View (OniriqueEQAudioProcessor& q) : p (q), assets (holdAssets()), arrows (std::make_shared<Cursors>()), sel ((size_t) kBands, false)
{
    prefs.load(); p.read (s); browse = "all";
    const auto& st = p.apvts.state; span = juce::jlimit (3.0f, 30.0f, (float) st.getProperty ("uiSpan", 12.0f)); piano = (bool) st.getProperty ("uiPiano", false);
    monitor = p.getMonitor();
}
View::~View() { letGo(); if (prefs.dismiss) p.setMonitor ({}); prefs.save(); }

void View::measure()
{
    at.w = (float) getWidth(); at.h = (float) getHeight(); const float k = ease ("piano", piano, 0.18f); at.floor = at.h - 27 - 13 * k; at.zero = 0.3955f * (at.h - 20 * k); at.step = (at.zero - 65.5f) / glide ("span", span, 0.20f);
}
void View::resized() { decor = keys = {}; layers.clear(); panes.clear(); plain = false; heavy = 0; for (auto& t : traces) for (auto& u : t) u.valid = false; measure(); }

void View::tick (double seconds)
{ 
    const double began = juce::Time::getMillisecondCounterHiRes(); const juce::ScopeGuard timed { [&] { tickMs = juce::Time::getMillisecondCounterHiRes() - began; } };
    dt = juce::jlimit (0.001f, 0.1f, (float) (seconds - clock)); clock = seconds; const auto before = s; p.read (s); auto& e = p.engine();
    if (cur >= 0 && ! s.bands[(size_t) cur].used) cur = -1; for (int b = 0; b < kBands; ++b) if (! s.bands[(size_t) b].used) sel[(size_t) b] = false;
    if (cur < 0) for (int b = 0; b < kBands; ++b) if (sel[(size_t) b]) cur = b;
    const double rate = p.getSampleRate(); pre.setRate (rate); post.setRate (rate); sideSpectrum.setRate (rate);
    const bool sideOn = prefs.side == 2 || (prefs.side == 1 && cur >= 0 && (s.bands[(size_t) cur].scExt || s.bands[(size_t) cur].trackExt));
    if (prefs.pre) pre.pull (e.pre[0], e.pre[1]); else { pre.drop (e.pre[0]); pre.drop (e.pre[1]); } if (prefs.post) post.pull (e.post[0], e.post[1]); else { post.drop (e.post[0]); post.drop (e.post[1]); } if (sideOn) sideSpectrum.pull (e.side, e.side); else sideSpectrum.drop (e.side);
    const int ch = activeChannel(); if (! frozen) { pre.update (focus ? focus : ch, prefs.speed, prefs.tilt, dt); post.update (focus ? focus : ch, prefs.speed, prefs.tilt, dt); sideSpectrum.update (0, prefs.speed, prefs.tilt, dt); }
    float peak = 0; for (int c = 0; c < 2; ++c) peak = juce::jmax (peak, e.peak[c].exchange (0.0f)); const float db = juce::Decibels::gainToDecibels (peak, -100.0f); level = db > level ? db : level + (db - level) * (1 - std::exp (-dt / 0.35f)); if (level < -99.5f) level = -100;
    if (accentSeen != accentStamp.load()) { accentSeen = accentStamp.load(); if (prefs.keep) { Preferences q; q.load(); prefs.accent = q.accent; prefs.spectrum = q.spectrum; prefs.night = q.night; prefs.mono = q.mono; prefs.lang = q.lang; } }
    if (++historyTick >= 8) { historyTick = 0; p.history.poll(); canUndoNow = p.history.canUndo(); canRedoNow = p.history.canRedo(); if (++licenceTick % 8 == 1) checkLicence(); }
    bool live = false; for (int b = 0; b < kBands && ! live; ++b) { const auto& v = s.bands[(size_t) b]; live = v.active() && (v.dynamic() || v.track || v.saturates()); }
    if (busy || holding() || drag != dNone || clock - movedAt < 1.2 || ! post.silent() || ! pre.silent() || (live && level > -99) || showing (pInstances) || std::memcmp (&before, &s, sizeof s) != 0) { busy = asleep = false; repaint(); }
    else
    {
        asleep = true; // au repos, la fenêtre ne coûte rien : elle ne se repeint que si quelque chose de visible a changé
        const int now = (canUndoNow ? 1 : 0) | (canRedoNow ? 2 : 0) | (p.sidechainLive.load() ? 4 : 0) | ((int) licence.state << 3); if (now != resting || clock - restedAt > 2.0) { resting = now; restedAt = clock; repaint(); }
    }
}

//==============================================================================
float View::nodeHz (int b) const { const auto& v = s.bands[(size_t) b]; return v.track && v.on ? juce::jmax (10.0f, p.engine().bandFreq (b)) : v.freq; }
float View::nodeDb (int b) const { const auto& v = s.bands[(size_t) b]; if (! shapes::hasGain (v.type)) return 0; return shapes::isShelf (v.type) || v.type >= 7 ? v.gain * 0.5f : v.gain; }
Pt View::node (int b) const { return { juce::jlimit (6.0f, at.w - 6, xOf (nodeHz (b))), juce::jlimit (52.0f, at.floor - 6, yOf (nodeDb (b))) }; }
Pt View::handle (int b) const
{
    const auto& v = s.bands[(size_t) b]; const auto n = node (b); const bool up = v.dynamic() ? v.range >= 0 : v.gain >= 0; if (! v.dynamic()) return n.translated (0, up ? -19.0f : 19.0f);
    const float k = shapes::isShelf (v.type) || v.type >= 7 ? 0.5f : 1.0f; float y = juce::jlimit (54.0f, at.floor - 8, yOf (nodeDb (b) + v.range * k)); if (std::abs (y - n.y) < 19) y = n.y + (up ? -19 : 19); return { n.x, y };
}
/** L'écoute : du côté de la ligne 0. */
Pt View::earPlace (int b) const { const auto n = node (b); return { n.x, n.y + (nodeDb (b) >= 0 ? 29.0f : -29.0f) }; }
Colour View::colour (int b) const { const int c = s.bands[(size_t) b].used ? juce::roundToInt (val (b, fColour)) : 0; return c > 0 ? ink::band (c - 1) : prefs.mono ? accent() : ink::band (b); }      // une couleur choisie pour une bande reste la sienne
bool View::dimmed (int b) const { const auto& v = s.bands[(size_t) b]; return (focus != 0 && v.channel != focus) || (focusLayer != 0 && v.layerNow() != focusLayer); }

const std::vector<float>& View::trace (int b, int which, float hz, float gain)
{
    auto& t = traces[(size_t) b][(size_t) which]; const auto& v = s.bands[(size_t) b]; BandSettings k; k.type = v.type; k.q = v.q; k.slope = v.slope; k.freq = hz; k.gain = std::round (gain * 50) / 50;
    if (t.valid && t.key.type == k.type && t.key.q == k.q && t.key.slope == k.slope && t.key.freq == k.freq && t.key.gain == k.gain) return t.db;
    t.valid = true; t.key = k; const int n = juce::jmax (64, (int) (at.w / 2) + 1); t.db.resize ((size_t) n); const auto c = shapes::build (k.type, k.freq, k.gain, k.q, shapes::slopeFor (k.type, k.slope), juce::jmax (44100.0, p.getSampleRate()));
    const int mine = juce::roundToInt (xOf (hz) / at.w * (float) (n - 1));
    for (int i = 0; i < n; ++i) { const double f = i == mine ? (double) hz : 10.0 * std::pow (3000.0, (double) i / (n - 1)); t.db[(size_t) i] = (float) juce::jlimit (-160.0, 60.0, 10 * std::log10 (std::norm (c.analog (f)) + 1e-18)); }
    return t.db;
}
/** Le tracé d'une courbe. Les points alignés ne servent à rien : on ne garde que ceux qui s'écartent de la corde de plus d'un
    vingtième de pixel. Le dessin est le même, avec cinq à dix fois moins de points à remplir et à tracer. */
std::vector<Pt> View::thin (const std::vector<float>& heights, float slack) const
{
    const int n = (int) heights.size(); const float dx = at.w / (float) (n - 1); std::vector<Pt> q; q.reserve (160); int last = 0; float y0 = heights[0], lo = -1e9f, hi = 1e9f; q.push_back ({ 0, y0 });
    for (int i = 1; i < n; ++i)
    {
        // le faisceau des pentes qui passent encore assez près de tous les points sautés
        const float y = heights[(size_t) i], run = (float) (i - last), slope = (y - y0) / run;
        if (slope < lo || slope > hi) { last = i - 1; y0 = heights[(size_t) last]; q.push_back ({ (float) last * dx, y0 }); lo = y - y0 - slack; hi = y - y0 + slack; continue; }
        lo = juce::jmax (lo, slope - slack / run); hi = juce::jmin (hi, slope + slack / run);
    }
    q.push_back ({ at.w, heights.back() }); return q;
}
std::vector<Pt> View::pointsOf (const std::vector<float>& db) const { std::vector<float> h (db.size()); for (size_t i = 0; i < h.size(); ++i) h[i] = juce::jlimit (-60.0f, at.h + 60, yOf (db[i])); return thin (h, 0.05f); }
juce::Path View::pathOf (const std::vector<float>& db, bool closed) const
{
    const auto k = pointsOf (db); juce::Path q; q.preallocateSpace (3 * (int) k.size() + 12); if (closed) { q.startNewSubPath (0, at.zero); q.lineTo (k[0]); } else q.startNewSubPath (k[0]);
    for (size_t i = 1; i < k.size(); ++i) q.lineTo (k[i]); if (closed) { q.lineTo (at.w, at.zero); q.closeSubPath(); } return q;
}
/** La surface entre deux courbes : l'aller par l'une, le retour par l'autre. */
juce::Path View::between (juce::Path there, const std::vector<float>& back) const { const auto k = pointsOf (back); for (size_t i = k.size(); i-- > 0;) there.lineTo (k[i]); there.closeSubPath(); return there; }

/** Le trait d'une bande : il s'efface là où elle ne fait plus rien, au lieu de courir sur la ligne 0. */
void View::trait (G& g, int b, const std::vector<float>& db, Colour c, float w, bool dashed)
{
    const int n = (int) db.size(); int a = 0, z = n - 1; while (a < n - 1 && std::abs (db[(size_t) a]) < 0.12f) ++a; while (z > a && std::abs (db[(size_t) z]) < 0.12f) --z; const float dx = at.w / (float) (n - 1), x = xOf (nodeHz (b)), l = juce::jmin (x - 4, (float) a * dx), r = juce::jmax (x + 4, (float) z * dx), wide = 150;
    juce::ColourGradient k (c.withAlpha (a == 0 ? c.getFloatAlpha() : 0.0f), l - 20, 0, c.withAlpha (z == n - 1 ? c.getFloatAlpha() : 0.0f), r + 20, 0, false); const float t = r - l + 40; if (a > 0) k.addColour (juce::jlimit (0.001f, 0.49f, juce::jmin (wide, (x - l) * 0.7f) / t), c); if (z < n - 1) k.addColour (juce::jlimit (0.51f, 0.999f, 1 - juce::jmin (wide, (r - x) * 0.7f) / t), c);
    // seulement là où il se voit ; les pointillés sont de petits segments d'un même tracé, bien plus légers que des contours remplis
    const auto pts = pointsOf (db); juce::Path q; const float from = l - 20, to = r + 20, on = 6.0f, off = 4.5f; bool pen = false; float left = dashed ? on - std::fmod (juce::jmax (0.0f, from), on + off) : 1e9f; bool ink = true; if (dashed && left <= 0) { left += off; ink = false; }
    for (size_t i = 1; i < pts.size(); ++i)
    {
        Pt a1 = pts[i - 1]; const Pt b1 = pts[i]; if (b1.x < from || a1.x > to) continue; float len = a1.getDistanceFrom (b1); if (len < 1e-4f) continue; const Pt u = (b1 - a1) / len; if (dashed && a1.x < from && u.x > 0) { const float cut = (from - a1.x) / u.x; a1 += u * cut; len -= cut; }
        while (len > 0) { const float step = juce::jmin (len, left); if (ink) { if (! pen) { q.startNewSubPath (a1); pen = true; } q.lineTo (a1 + u * step); } a1 += u * step; len -= step; left -= step; if (left <= 1e-4f) { ink = ! ink; pen = false; left = ink ? on : off; } if (a1.x > to) break; }
    }
    if (! q.isEmpty()) { g.setGradientFill (k); g.strokePath (q, juce::PathStrokeType (w)); }
}
void View::glowLine (G& g, const juce::Path& q, Colour c, float w, float strength)
{
    if (strength > 0) for (auto& k : { std::pair<float, float> { 7.0f, 0.045f }, { 4.2f, 0.075f }, { 2.3f, 0.15f } }) { g.setColour (c.withMultipliedAlpha (k.second * strength)); g.strokePath (q, juce::PathStrokeType (w * k.first)); }
    g.setColour (c); g.strokePath (q, juce::PathStrokeType (w));
}

//==============================================================================
/** Le temps entre deux images. Il s'adapte au PC et à l'écran : l'interface prend au plus un tiers du temps de la fenêtre (la
    moitié pendant un geste), pour que le DAW reste vif. Un PC rapide suit un écran à 100, 144 ou 200 Hz ; un PC lent descend
    en douceur, sans jamais passer sous 12 images par seconde. */
double View::rhythm() const { if (asleep) return 1.0 / 30; return juce::jlimit (prefs.glass > 0.995f ? 1.0 / 150 : 1.0 / 74, 1.0 / 12, cost * (! css::inMemory ? 1.7 : drag != dNone ? 2.0 : 2.5)); }

void View::paint (G& g)
{ 
    const double began = juce::Time::getMillisecondCounterHiRes(); const juce::ScopeGuard timed { [&] { const double ms = juce::Time::getMillisecondCounterHiRes() - began + tickMs; cost += (juce::jmin (0.1, ms * 0.001) - cost) * 0.08; heavy = cost > kTooSlow ? heavy + cost * 3 : 0; if (heavy > 1.5) plain = true; } };
    // sans carte graphique, tout reste en mémoire ; avec elle, les images fixes y restent
    const bool memory = dynamic_cast<juce::LowLevelGraphicsSoftwareRenderer*> (&g.getInternalContext()) != nullptr; if (memory != inMemory) { inMemory = memory; decor = {}; keys = {}; panes.clear(); layers.clear(); } css::inMemory = memory; const juce::ScopeGuard back { [] { css::inMemory = false; } };
    ++frames;
    zones.clear(); measure(); tips = 0;
    paneTurn = 0; glassAge = 0; paintStages (g); paintTip (g);
    if (drag == dLasso && moved) { g.setColour (accent().withAlpha (0.10f)); g.fillRect (lasso); g.setColour (accent().withAlpha (0.7f)); g.drawRect (lasso, 1.0f); }
}

/** Ce qui est posé sur le graphe. */
void View::paintCards (G& g) { paintFocus (g); paintHeader (g); paintCard (g); }
void View::paintGraph (G& g)
{
    paintDecor (g); paintSpectrum (g); paintHeat (g); paintBands (g); paintSums (g); paintSideRange (g); paintNodes (g);
    if (piano) paintPiano (g); else paintRuler (g); paintScale (g); paintCursor (g); paintTracking (g);
}

/** Le fond et la grille, peints une fois par taille d'écran. */
void View::paintDecor (G& g)
{
    const float k = scaleOf (g);
    const Colour tint = prefs.night ? accent() : Colour(); if (! decor.isValid() || std::abs (k - decorScale) > 0.001f || decorTint != tint)
    {
        decorScale = k; decorTint = tint; decor = canvas (at.w, at.h, k, [&] (G& q)
        {
            if (prefs.night)
            {
                q.fillAll (hex (0x09080a)); auto glow = [&] (float x, float y, float rx, float ry, float a) { const auto c = tint.withMultipliedBrightness (0.60f); fill (q, { 0, 0, at.w, at.h }, 0, ellipse ({ x, y }, rx, ry, { { 0, c.withAlpha (a) }, { 0.5f, c.withAlpha (a * 0.38f) }, { 1, c.withAlpha (0.0f) } })); };
                glow (at.w * 0.04f, -10, at.w * 0.46f, at.h * 0.62f, 0.50f); glow (at.w * 0.96f, at.h * 1.02f, at.w * 0.42f, at.h * 0.55f, 0.36f);
            }
            else { q.fillAll (hex (ink::paper)); fill (q, { 0, 0, at.w, at.h }, 0, ellipse ({ at.w * 0.5f, at.h * 0.34f }, at.w * 0.62f, at.h * 0.75f, { { 0, hex (0x11151e, 0.75f) }, { 1, hex (0x11151e, 0) } })); }
             fill (q, { 0, 0, at.w, at.h }, 0, linear ({ 0, 0, at.w, at.h }, 180, { { 0, black (0.34f) }, { 0.12f, black (0.10f) }, { 0.3f, black (0) }, { 0.85f, black (0) }, { 1, black (0.35f) } }));
            for (int decade = 10; decade <= 10000; decade *= 10) for (int m = 1; m < 10; ++m)
            {
                const float f = (float) (decade * m); if (f > 20000 || f < 20) continue; const float a = m == 1 ? 0.13f : m == 2 || m == 5 ? 0.062f : m == 3 ? 0.050f : 0; if (a <= 0) continue; const float x = xOf (f);
                fill (q, { x - 0.5f, 34, 1, at.h - 60 }, 0, linear ({ x - 0.5f, 34, 1, at.h - 60 }, 180, { { 0, white (0) }, { 0.12f, white (a * 0.55f) }, { 0.35f, white (a) }, { 1, white (a * 0.45f) } }));
            }
        });
        if (! css::inMemory) decor = juce::NativeImageType().convert (decor);      // une fois pour toutes dans la carte graphique
    }
    draw (g, decor, { 0, 0 }, k);
    const float every = span <= 3 ? 1.0f : span <= 12 ? 3.0f : 6.0f; for (float d = every; d <= span + 0.1f; d += every) for (float v : { d, -d }) { const float y = yOf (v); if (y > 30 && y < at.floor) { g.setColour (white (0.020f)); g.fillRect (0.0f, y - 0.5f, at.w, 1.0f); } }
    g.setColour (white (0.15f)); g.fillRect (0.0f, at.zero - 0.5f, at.w, 1.0f);
}

void View::paintSpectrum (G& g)
{
    const Colour base = water (focus == 0 && activeChannel() == 0 ? hex (0x2f6a70) : ink::channel (focus ? focus : activeChannel(), hex (0x2f6a70)).withMultipliedSaturation (0.75f).withMultipliedBrightness (0.55f)); const float strong = 0.35f + 1.3f * prefs.visibility, bite = 0.4f + 1.2f * prefs.contrast;
    // la courbe lissée (une B-spline sur les points mesurés), puis seulement les points qui comptent à l'œil
    auto lineOf = [&] (const Analyzer& a) { const auto& v = a.get(); const float base2 = at.h + 6, k = (at.h - 62) / prefs.floor; auto y = [&] (int i) { return juce::jmin (base2, 62 - (6.0f + v[(size_t) juce::jlimit (0, Analyzer::kPoints - 1, i)]) * k); };
        const int fine = juce::jlimit (1, 3, juce::roundToInt (at.w / 500)); std::vector<float> h; h.reserve ((size_t) (Analyzer::kPoints * fine + 1)); for (int i = 0; i < Analyzer::kPoints - 1; ++i) for (int j = 0; j < fine; ++j) { const float t = (float) j / (float) fine; const int m = t < 0.5f ? i : i + 1; const float u = t < 0.5f ? t : t - 1; const float a0 = y (m - 1), a1 = y (m), a2 = y (m + 1); h.push_back (0.5f * (a0 + a1) + (u + 0.5f) * (a1 - a0) + 0.5f * (u + 0.5f) * (u + 0.5f) * (a2 - 2 * a1 + a0)); } h.push_back (y (Analyzer::kPoints - 1)); return thin (h, 0.12f); };
    const Rect all (0, 40, at.w, at.h - 40); juce::Graphics::ScopedSaveState keep (g);
    auto paintOne = [&] (const Analyzer& a, Colour c, float fillA, float lineA) { if (a.silent()) return; const auto k = lineOf (a); juce::Path q, top; top.preallocateSpace (3 * (int) k.size() + 4); top.startNewSubPath (k[0]); for (size_t i = 1; i < k.size(); ++i) top.lineTo (k[i]); q = top; q.lineTo (at.w, at.h + 6); q.lineTo (0, at.h + 6); q.closeSubPath(); g.setGradientFill (linear (all, 180, { { 0, c.withAlpha (juce::jmin (0.95f, fillA * 1.15f)) }, { 0.45f, c.withAlpha (fillA) }, { 1, c.withAlpha (fillA * 0.42f) } })); g.fillPath (q); g.setColour (c.brighter (0.5f).withAlpha (juce::jmin (1.0f, lineA))); g.strokePath (top, juce::PathStrokeType (1.0f)); };
    const bool both = prefs.pre && prefs.post; if (prefs.pre) paintOne (pre, base, (both ? 0.09f : 0.17f) * strong, (both ? 0.08f : 0.17f) * strong * bite); if (prefs.post) paintOne (post, base, 0.15f * strong, 0.13f * strong * bite);
    const bool scOn = cur >= 0 && (s.bands[(size_t) cur].scExt || s.bands[(size_t) cur].trackExt); if (prefs.side == 2 || (prefs.side == 1 && scOn && p.sidechainLive.load())) paintOne (sideSpectrum, hex (0xb9793b), 0.12f * strong, 0.30f * strong * bite);
}
/** La chaleur d'une bande qui sature : elle monte du bas, là où la bande travaille. */
void View::paintHeat (G& g)
{
    for (int b = 0; b < kBands; ++b)
    {
        const auto& v = s.bands[(size_t) b]; if (! v.active() || ! v.saturates()) continue; const float h = glide ("heat" + String (b), 100 * juce::jlimit (0.0f, 1.0f, p.engine().bandHeat (b)), 0.12f) / 100; const float x = xOf (nodeHz (b)), side = shapes::isShelf (v.type) ? (v.type == 1 ? -1.0f : 1.0f) : 0, w = juce::jlimit (50.0f, 330.0f, 170.0f / std::pow (juce::jmax (0.1f, v.q), 0.6f)); const auto c = colour (b);
        const Pt m (x + side * w * 0.75f, at.h + 10); const float hgt = 40 + 270 * h, hot2 = std::round (h * 32) / 32; juce::ignoreUnused (hot2); fill (g, { m.x - w, at.h - hgt, 2 * w, hgt }, 0, ellipse (m, w, hgt, { { 0, c.withAlpha (0.10f + 0.52f * h) }, { 0.45f, c.withAlpha (0.05f + 0.24f * h) }, { 1, c.withAlpha (0.0f) } }));
        fill (g, { m.x - w, at.h - 1.5f, 2 * w, 1.5f }, 0, linear ({ m.x - w, at.h - 2, 2 * w, 2 }, 90, { { 0, c.withAlpha (0.0f) }, { 0.5f, c.withAlpha (0.35f + 0.5f * h) }, { 1, c.withAlpha (0.0f) } }));
    }
}

void View::paintBands (G& g)
{
    std::vector<int> order; for (int pass = 0; pass < 3; ++pass) for (int b = 0; b < kBands; ++b) if (s.bands[(size_t) b].used && (b == cur ? 2 : sel[(size_t) b] ? 1 : 0) == pass) order.push_back (b);
    for (int b : order)
    {
        const auto& v = s.bands[(size_t) b]; const auto key = String (b); const float pick = ease ("pick" + key, sel[(size_t) b] || b == cur), near = ease ("near" + key, b == lit), dim = 1 - 0.68f * ease ("dim" + key, dimmed (b)), alive = 0.30f + 0.70f * ease ("on" + key, v.on); const auto c = v.on ? colour (b) : colour (b).withMultipliedSaturation (0.35f);
        const float hz = nodeHz (b), force = dim * alive * (0.40f + 0.60f * pick + 0.25f * near * (1 - pick)); const auto& rest = trace (b, 0, hz, shapes::hasGain (v.type) ? v.gain : 0); const auto q = pathOf (rest, true);
        auto wash = [&] (const juce::Path& path, float gainTop, float a) { const bool up = gainTop >= 0; const float top = up ? juce::jmin (at.zero - 12, yOf (gainTop)) : at.zero, bottom = up ? at.zero : juce::jmax (at.zero + 12, yOf (gainTop)); // le dégradé ne change jamais, seule sa place bouge : Windows le garde dans la carte graphique au lieu de le refaire à chaque image
            const float strong = std::round (a * 64) / 64; juce::FillType paint (juce::ColourGradient (c.withAlpha (up ? strong : strong * 0.10f), 0, 0, c.withAlpha (up ? strong * 0.10f : strong), 0, 64, false)); paint.transform = juce::AffineTransform::scale (1, (bottom - top) / 64).translated (0, top); g.setFillType (paint); g.fillPath (path); };
        const bool passes = shapes::isCut (v.type) || (Shape) v.type == Shape::notch || (Shape) v.type == Shape::bandPass; if (passes) { g.setGradientFill (juce::ColourGradient (c.withAlpha (0.30f * force), 0, at.zero, c.withAlpha (0.12f * force), 0, at.h, false)); g.fillPath (q); }
        else if (v.dynamic())
        {
            // tout le RANGE en pointillé, ce que la bande fait en ce moment en plein
            const float a = juce::jlimit (-36.0f, 36.0f, v.gain + v.range); const auto& full = trace (b, 2, hz, a); const auto ring = between (pathOf (full, false), rest);
            wash (ring, a, 0.20f * force); wash (q, v.gain, 0.40f * force);
            if (v.isSpectral() && p.engine().hasSpectral())
            {
                const auto& view = p.engine().spectralView (b); const int n = (int) rest.size(); std::vector<float> now (rest); const int m = (int) view.db.size(); bool any = false; const float reach = std::abs (v.range) + 0.5f;
                for (int i = 0; i < n; ++i) { const float u = ((float) i / (float) (n - 1) * 8.0063676f - 0.6931472f) / 6.9077553f * (float) (m - 1); if (u < 0 || u > (float) (m - 1)) continue; const int j = juce::jmin (m - 2, (int) u); const float t = u - (float) j, d = juce::jlimit (-reach, reach, view.db[(size_t) j].load() + t * (view.db[(size_t) j + 1].load() - view.db[(size_t) j].load())); if (std::abs (d) > 0.02f) any = true; now[(size_t) i] += d; }
                if (any && v.on) { const auto edge = pathOf (now, false), ridge = between (edge, rest); g.setColour (c.withAlpha (0.42f * juce::jmin (1.0f, force * 1.4f))); g.fillPath (ridge); g.setColour (c.brighter (0.25f).withAlpha (0.65f * juce::jmin (1.0f, force * 1.4f))); g.strokePath (edge, juce::PathStrokeType (1.0f)); }
            }
            else if (v.on) { const float now = p.engine().bandGain (b); const auto& moving = trace (b, 1, hz, now); const auto line = pathOf (moving, false); g.setColour (c.withAlpha (0.55f * force)); g.strokePath (line, juce::PathStrokeType (1.0f)); wash (between (line, rest), now, 0.55f * force); }
            trait (g, b, full, c.withAlpha (juce::jmin (0.95f, 0.95f * force)), 1.1f, true);
        }
        else wash (q, v.gain, 0.52f * force);
        trait (g, b, rest, c.withAlpha (juce::jmin (0.95f, 0.72f * force + 0.10f * dim * alive)), 1.0f, false);
    }
}

/** La courbe de chaque canal : celle du canal où l'on travaille est vive, les autres se devinent. */
void View::paintSums (G& g)
{
    const int front = activeChannel(); std::vector<int> order; for (int c = 0; c < 5; ++c) if (c != front) order.push_back (c); order.push_back (front);
    for (int c : order)
    {
        std::vector<float> sum; for (int b = 0; b < kBands; ++b) { const auto& v = s.bands[(size_t) b]; if (! v.active() || v.channel != c || (Shape) v.type == Shape::allPass || (focusLayer != 0 && v.layerNow() != focusLayer)) continue; const auto& t = trace (b, 0, nodeHz (b), shapes::hasGain (v.type) ? v.gain : 0); if (sum.empty()) sum = t; else for (size_t i = 0; i < sum.size(); ++i) sum[i] += t[i]; }
        if (sum.empty()) { if (c != front || (focusLayer != 0 || focus != 0)) continue; sum.assign ((size_t) juce::jmax (64, (int) (at.w / 2) + 1), 0.0f); }
        const auto q = pathOf (sum, false); const auto col = ink::channel (c, accent()); const float gone = s.on && ! s.bypass ? 1.0f : 0.4f; if (c == front) glowLine (g, q, col.withMultipliedAlpha (gone), 2.0f, gone); else { g.setColour (col.withAlpha (0.28f * gone)); g.strokePath (q, juce::PathStrokeType (1.2f)); }
    }
}

//==============================================================================
static juce::Path nodeShape (Pt c, float r, int layer)
{
    juce::Path q; if (layer == 0) { q.addEllipse (box (c.x, c.y, 2 * r, 2 * r)); return q; }
    juce::Path t; const float k = layer == 1 ? -1.0f : 1.0f; t.startNewSubPath (c.x, c.y + k * r * 1.15f); t.lineTo (c.x + r * 1.05f, c.y - k * r * 0.72f); t.lineTo (c.x - r * 1.05f, c.y - k * r * 0.72f); t.closeSubPath(); return t.createPathWithRoundedCorners (r * 0.42f);
}
void View::paintNodes (G& g)
{
    for (int pass = 0; pass < 2; ++pass) for (int b = 0; b < kBands; ++b)
    {
        const auto& v = s.bands[(size_t) b]; const bool mine = sel[(size_t) b] || b == cur; if (! v.used || mine != (pass == 1)) continue; const auto key = String (b); const float pick = ease ("pick" + key, mine), near = ease ("near" + key, b == lit), dim = 1 - 0.70f * ease ("dim" + key, dimmed (b)); const auto c = (v.on ? colour (b) : hex (0x8a90a0)).withMultipliedAlpha (dim * (v.on ? 1.0f : 0.55f)); const auto n = node (b); const bool up = v.dynamic() ? v.range >= 0 : nodeDb (b) >= 0;
        if (v.track) icon::note (g, box (n.x, n.y + (nodeDb (b) >= 0 ? 20.0f : -20.0f), 8, 11), c.withMultipliedAlpha (0.8f), 1.0f);
        if (mine || b == lit)
        {
            const float show = juce::jmax (pick, near); const auto grey = white (0.62f * show * dim);
            // la poignée de RANGE et l'écoute, de part et d'autre du point
            if (shapes::hasGain (v.type) && mine)
            {
                const auto h = handle (b); const bool hot2 = handleLit == b || (drag == dRange && b == grabbed); juce::Path a; const float bow = v.dynamic() ? (v.range >= 0 ? -1.0f : 1.0f) : (up ? -1.0f : 1.0f); a.startNewSubPath (h.x - 8.5f, h.y - bow * 1.6f); a.quadraticTo (h.x, h.y + bow * 2.6f, h.x + 8.5f, h.y - bow * 1.6f);
                if (v.dynamic() && std::abs (h.y - n.y) > 14) { g.setColour (white (0.20f * show)); g.drawLine (n.x, n.y + (h.y > n.y ? 11 : -11), h.x, h.y, 0.8f); } g.setColour (hot2 ? Colours::white : v.dynamic() ? white (0.92f * show) : grey); g.strokePath (a, pen (v.dynamic() ? 1.9f : 1.4f));
                if (v.dynamic()) { juce::Path m; const float y = n.y + bow * 14.5f; m.startNewSubPath (n.x - 6, y - bow * 1.4f); m.quadraticTo (n.x, y + bow * 2, n.x + 6, y - bow * 1.4f); g.setColour (c.withMultipliedAlpha (0.8f)); g.strokePath (m, pen (1.2f)); }
            }
            if (shapes::canSolo (v.type) && mine && ! v.track) { const bool on = monitor.kind == Monitor::solo && monitor.band == b; icon::phones (g, box (earPlace (b).x, earPlace (b).y, 11, 11), on ? accent() : grey, 1.1f); }
        }
        const float r = 6.0f + 2.6f * pick + 0.9f * near * (1 - pick);
        if (pick > 0.02f || near > 0.02f) for (int i = 0; i < 4; ++i) { g.setColour (c.withMultipliedAlpha ((0.10f * pick + 0.07f * near) * (1 - 0.18f * (float) i))); g.fillEllipse (box (n.x, n.y, 2 * (r + 2.6f * (float) (i + 1)), 2 * (r + 2.6f * (float) (i + 1)))); }
        const auto q = nodeShape (n, r, v.layerNow()); g.setColour (hex (ink::paper, 0.92f)); g.fillPath (q); g.setColour (c); g.strokePath (q, juce::PathStrokeType (1.5f + 0.4f * pick)); if (prefs.mono) say (g, String (b + 1), box (n.x, n.y, 2 * r, 2 * r), 7.6f, c.interpolatedWith (Colours::white, 0.65f), J::centred, Weight::bold); else { g.setColour (c.withMultipliedAlpha (0.65f)); g.fillEllipse (box (n.x, n.y, r * 0.78f, r * 0.78f)); }
        if (v.channel != 0) { static const char* l[5] { "", "L", "R", "M", "S" }; const auto k = ink::channel (v.channel, accent()).withMultipliedAlpha (dim * (v.on ? 1.0f : 0.5f)); const Rect t (n.x + r + 2.4f, n.y - 5.0f, 9.5f, 10); g.setColour (hex (ink::paper, 0.85f)); g.fillRoundedRectangle (t, 3); g.setColour (k.withMultipliedAlpha (0.85f)); g.drawRoundedRectangle (t.reduced (0.4f), 3, 0.8f); say (g, l[v.channel], t, 7.0f, k, J::centred, Weight::bold); }
    }
    // la fiche au vol d'une bande qu'on survole sans l'avoir choisie
    if (lit >= 0 && lit != cur && ! sel[(size_t) lit] && drag == dNone && pops.empty())
    {
        const auto& v = s.bands[(size_t) lit]; const auto n = node (lit); const auto c = colour (lit); const float a = ease ("card" + String (lit), true, 0.15f); Rect r (n.x - 80, n.y > 150 ? n.y - 92 : n.y + 20, 160, 72); r = r.withX (juce::jlimit (8.0f, at.w - 168, r.getX())); g.setOpacity (1); fill (g, r, 7, linear (r, 180, { { 0, mix (hex (ink::paper), c, 0.26f).withAlpha (0.95f * a) }, { 1, hex (ink::paper, 0.95f * a) } })); ring (g, r, 7, 1, c.withAlpha (0.55f * a));
        icon::shape (g, v.type, { r.getX() + 9, r.getY() + 11, 14, 12 }, c.withAlpha (a), 1.3f); say (g, text::hz (nodeHz (lit)), { r.getX() + 29, r.getY() + 7, 80, 20 }, 11, ink::text (a), J::centredLeft, Weight::semibold);
        icon::dynamics (g, { r.getRight() - 58, r.getY() + 11, 14, 11 }, v.dynamic() ? c.withAlpha (a) : white (0.35f * a), v.dynamic(), 1.0f); icon::bars (g, { r.getRight() - 40, r.getY() + 12, 11, 10 }, v.saturates() ? c.withAlpha (a) : white (0.35f * a), 1.0f); const Rect t (r.getRight() - 23, r.getY() + 9.5f, 15, 15); g.setColour (c.withAlpha (a)); g.fillRoundedRectangle (t, 4); say (g, String (lit + 1), t, 9, hex (ink::paper, a), J::centred, Weight::bold);
        const String names2[3] { "GAIN", "Q", "SLOPE" }, vals[3] { shapes::hasGain (v.type) ? text::signedDb (v.gain) + " dB" : "-", shapes::hasQ (v.type, v.slope) ? String (v.q, 2) : "-", shapes::hasSlope (v.type) ? (v.slope > 97 ? String ("Brick") : String (v.slope, 1) + " dB/oct") : "-" }; for (int i = 0; i < 3; ++i) { const Rect k (r.getX() + 8 + 48 * (float) i, r.getY() + 34, 48, 12); say (g, names2[i], k, 7, ink::text (0.55f * a), J::centred, Weight::semibold); say (g, vals[i], k.translated (0, 15), 8.6f, ink::text (a), J::centred, Weight::semibold); }
    }
}

//==============================================================================
void View::paintRuler (G& g)
{
    const float y = at.h - 15.5f; const bool inGraph = inside && hot == "graph" && mouse.y > 60; const float x = drag == dNode && grabbed >= 0 ? node (grabbed).x : mouse.x; const bool show = (inGraph || drag == dNode || drag == dHear) && mouse.x >= 0; const String f = show ? text::hz (drag == dNode && grabbed >= 0 ? nodeHz (grabbed) : hzOf (x)) : String(); const float w = show ? width (f, 9.4f, Weight::semibold) + 6 : 0, cx = juce::jlimit (w / 2 + 3, at.w - w / 2 - 3, x);
    for (auto& m : marks) { const float mx = juce::jlimit (18.0f, at.w - 18, xOf ((float) m.second)); const float a = show ? juce::jlimit (0.0f, 1.0f, (std::abs (mx - cx) - w / 2 + 4) / 14) : 1.0f; if (a > 0) say (g, m.first, box (mx, y, 40, 14), 9.4f, ink::text (0.46f * a)); }
    if (show) say (g, f, box (cx, y, w + 10, 14), 9.4f, ink::text (0.95f), J::centred, Weight::semibold);
}
/** Les touches au repos sont peintes une fois par taille d'écran, puis gardées en image ; chaque image ne redessine que les touches
    éclairées (la note chantée, celle sous la souris) et les repères de la gamme. */
void View::paintPiano (G& g)
{
    const float top = at.h - 40, blackH = 21;
    auto xAt = [&] (double midi) { return xOf ((float) (440 * std::pow (2.0, (midi - 69) / 12))); }; const int hoverKey = inside && mouse.y > top - 60 && hot == "graph" ? (int) std::lround (69 + 12 * std::log2 (hzOf (mouse.x) / 440.0)) : -1; const int voice = p.engine().noteOn (cur >= 0 && s.bands[(size_t) cur].trackExt) ? (int) std::lround (69 + 12 * std::log2 (juce::jmax (1.0f, p.engine().note (cur >= 0 && s.bands[(size_t) cur].trackExt)) / 440.0)) : -1;
    const bool snap = cur >= 0 && s.bands[(size_t) cur].track && s.bands[(size_t) cur].snap; const int allowed = scales::notes (s.root, s.scale, s.custom);
    auto dark = [] (int m) { const int pc = m % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; };
    auto key = [&] (G& q, int m, float y, float high, float low)
    {
        const float a = xAt (m - 0.5), b = xAt (m + 0.5); if (b < 0 || a > at.w) return; const Rect r (a + 0.5f, y, b - a - 1, dark (m) ? blackH : 38);
        fill (q, r, 1.4f, linear (r, 180, { { 0, white (high) }, { 1, white (low) } }));
    };
    const float k = scaleOf (g);
    if (! keys.isValid() || std::abs (k - keysScale) > 0.001f)
    {
        keysScale = k; keys = canvas (at.w, 54, k, [&] (G& q)
        {
            q.setGradientFill (juce::ColourGradient (hex (ink::paper, 0), 0, 0, hex (ink::paper, 0.75f), 0, 54, false)); q.fillRect (0.0f, 0.0f, at.w, 54.0f);
            for (int m = 4; m < 136; ++m) { key (q, m, 14, dark (m) ? 0.05f : 0.0f, dark (m) ? 0.30f : 0.05f); if (! dark (m)) { q.setColour (white (0.22f)); q.fillRect (xAt (m + 0.5) - 0.5f, 40.0f, 0.8f, 12.0f); } }
        });
        if (! css::inMemory) keys = juce::NativeImageType().convert (keys);
    }
    draw (g, keys, { 0, top - 14 }, k);
    if (hoverKey >= 4 && hoverKey < 136 && hoverKey != voice) key (g, hoverKey, top, dark (hoverKey) ? 0.6f : 0.5f, dark (hoverKey) ? 0.45f : 0.35f);
    if (voice >= 4 && voice < 136) key (g, voice, top, 0.95f, dark (voice) ? 0.75f : 0.7f);
    if (snap) { g.setColour (colour (cur).withAlpha (0.9f)); for (int m = 4; m < 136; ++m) if (allowed >> (m % 12) & 1) { const float a = xAt (m - 0.5), b = xAt (m + 0.5); if (b >= 0 && a <= at.w) g.fillRect (a + 1, top - 4.5f, juce::jmax (1.5f, b - a - 2), 2.2f); } }
    for (int b = 0; b < kBands; ++b) if (s.bands[(size_t) b].used && (b == cur || sel[(size_t) b])) { const float x = xOf (nodeHz (b)); g.setColour (colour (b)); g.fillEllipse (box (x, top + 15, 6, 6)); }
    if (hoverKey > 0) { const auto t = text::note (hzOf (mouse.x)); const float w = width (t, 9) + 14; const auto r = box (juce::jlimit (w / 2 + 4, at.w - w / 2 - 4, mouse.x), at.h - 8, w, 15); g.setColour (hex (ink::paper, 0.92f)); g.fillRoundedRectangle (r, 5); say (g, t, r, 9, ink::text(), J::centred, Weight::semibold); }
}
void View::paintScale (G& g)
{
    const float every = span <= 3 ? 1.0f : span <= 12 ? 3.0f : 6.0f; for (float d = -30; d <= 30; d += every) { if (std::abs (d) > span + 0.1f || (d > 0 && std::abs (d - span) < 0.1f)) continue; const float y = yOf (d); if (y < 84 || y > at.floor - 8) continue; say (g, d > 0 ? "+" + String ((int) d) : String ((int) d), { at.w - 44, y - 7, 33, 14 }, 9.4f, ink::text (std::abs (d) < 0.1f ? 0.62f : 0.46f), J::centredRight); }
    const Rect r (at.w - 47.5f, 55.5f, 41, 23); const float h = hoverOf ("span"); g.setColour (white (0.045f + 0.05f * h)); g.fillRoundedRectangle (r, 4.5f); g.setColour (white (0.07f + 0.05f * h)); g.drawRoundedRectangle (r.reduced (0.5f), 4.5f, 1); say (g, String ((int) span) + " dB", r, 10, ink::text (0.85f));
    auto& z = zone ("span", r).hint ("Gain range of the display").onClick ([this, r] { open (pSpan, r); }); z.wheel = [this] (float d, const Mouse&) { int i = 0; while (i < 6 && spans[i] < span) ++i; span = spans[juce::jlimit (0, 6, i + (d > 0 ? -1 : 1))]; p.apvts.state.setProperty ("uiSpan", span, nullptr); };
    iconZone (g, "freeze", box (18.3f, at.floor - 43.5f + 0.0f, 12.5f, 13), [] (G& q, Rect k, Colour c) { icon::snow (q, k, c); }, accent(), frozen, [this] { frozen = ! frozen; }, "Freeze the analyzer");
    iconZone (g, "piano", box (18.3f, at.floor - 16.8f, 11.5f, 12), [] (G& q, Rect k, Colour c) { icon::keys (q, k, c); }, Colours::white, piano, [this] { piano = ! piano; p.apvts.state.setProperty ("uiPiano", piano, nullptr); }, "Piano roll");
}

void View::paintCursor (G& g)
{
    if (! inside || (hot != "graph" && drag != dNode)) return; const float x = drag == dNode && grabbed >= 0 ? node (grabbed).x : mouse.x;
    // les graduations proches de la souris s'éclairent
    for (int decade = 10; decade <= 10000; decade *= 10) for (int m = 1; m < 10; ++m) { const float gx = xOf ((float) (decade * m)), d = std::abs (gx - x); if (d > 70 || decade * m > 30000) continue; const float a = 0.10f * (1 - d / 70) * (1 - d / 70); g.setGradientFill (juce::ColourGradient (white (0), 0, 40, white (a), 0, at.h * 0.5f, false)); g.fillRect (gx - 0.5f, 40.0f, 1.0f, at.floor - 40); }
    if (drag != dNone || lit >= 0 || handleLit >= 0 || ! pops.empty() || ! prefs.preview || mouse.y < 66 || mouse.y > at.floor - 4) return;
    const float hz = hzOf (mouse.x); const int type = newShape (hz); const float db = juce::jlimit (-24.0f, 24.0f, dbOf (mouse.y) * (shapes::isShelf (type) ? 2.0f : 1.0f)); const auto c = shapes::build (type, hz, shapes::hasGain (type) ? db : 0, type == 0 ? 1.0 : 1.0, 12, juce::jmax (44100.0, p.getSampleRate())); juce::Path q;
    for (int i = 0; i <= 120; ++i) { const float px = mouse.x - 210 + 3.5f * (float) i; if (px < 0 || px > at.w) continue; const float y = yOf ((float) (10 * std::log10 (std::norm (c.analog (hzOf (px))) + 1e-12))); if (q.isEmpty()) q.startNewSubPath (px, y); else q.lineTo (px, y); }
    juce::Path d; const float dash[2] { 5, 5 }; juce::PathStrokeType (1.0f).createDashedStroke (d, q, dash, 2); g.setGradientFill (linear ({ mouse.x - 210, 0, 420, 10 }, 90, { { 0, white (0) }, { 0.5f, white (0.26f) }, { 1, white (0) } })); g.fillPath (d);
}
/** Les bornes du suivi (RANGE), sur la ligne de la bande. */
void View::paintTracking (G& g)
{
    if (cur < 0) return; const auto& v = s.bands[(size_t) cur]; if (! v.track || ! v.trackRange) return; const float y = node (cur).y, a = xOf (v.trackLow), b = xOf (v.trackHigh); const auto c = colour (cur); g.setColour (c.withAlpha (0.45f)); for (float x = a + 5; x < b - 3; x += 4.5f) if (std::abs (x - node (cur).x) > 16) g.fillRect (x, y - 0.6f, 1.6f, 1.2f);
    const bool la = over ("tlow") || drag == dLow, lb = over ("thigh") || drag == dHigh; g.setColour (c.brighter (la ? 0.5f : 0)); g.fillRoundedRectangle (box (a, y, 3, 17), 1); g.setColour (c.brighter (lb ? 0.5f : 0)); g.fillRoundedRectangle (box (b, y, 3, 17), 1);
    auto side = [&] (const char* id, float x, Drag d) { auto& z = zone (id, box (x, y, 14, 26)).shape (arrows->wide); const int band2 = cur; z.down = [this, d, band2] (const Mouse&) { drag = d; grabbed = band2; }; z.drag = [this] (const Mouse& e, Pt) { graphDrag (e); }; }; side ("tlow", a, dLow); side ("thigh", b, dHigh);
    if (la || lb) { const float hz = la ? v.trackLow : v.trackHigh; const auto t = text::note (hz) + juce::String::fromUTF8 (" · ") + text::hz (hz); const float w = width (t, 9.5f, Weight::semibold) + 18; const auto r = box (juce::jlimit (w / 2 + 6, at.w - w / 2 - 6, la ? a : b), y - 32, w, 21); g.setColour (hex (ink::paper, 0.94f)); g.fillRoundedRectangle (r, 6); ring (g, r, 6, 1, c.withAlpha (0.7f)); say (g, t, r, 9.5f, ink::text(), J::centred, Weight::semibold); }
}
/** SIDECHAIN en FREE : la zone écoutée, une barre et deux poignées. */
void View::paintSideRange (G& g)
{
    if (cur < 0) return; const auto& v = s.bands[(size_t) cur]; if (! v.dynamic() || ! v.scFree) return; const auto c = colour (cur); const float a = xOf (v.scLow), b = xOf (v.scHigh), y = juce::jmin (at.floor - 192, at.zero + 176); fill (g, { a, at.zero, b - a, y - at.zero }, 0, linear ({ a, at.zero, b - a, y - at.zero }, 180, { { 0, c.withAlpha (0.0f) }, { 1, c.withAlpha (0.10f) } }));
    const bool h = over ("scbar") || over ("sclow") || over ("schigh"); g.setColour (c.brighter (h ? 0.4f : 0.15f)); g.fillRect (a + 5, y - 0.8f, juce::jmax (0.0f, b - a - 10), 1.6f); for (float x : { a, b }) { g.setColour (hex (ink::paper)); g.fillEllipse (box (x, y, 10, 10)); g.setColour (c); g.drawEllipse (box (x, y, 9, 9), 1.6f); g.fillEllipse (box (x, y, 3, 3)); }
    auto hold = [&] (const char* id, Rect r, Drag d) { auto& z = zone (id, r).shape (arrows->wide); const int band2 = cur; z.down = [this, d, band2] (const Mouse& e) { drag = d; grabbed = band2; from = e.position; start.assign (s.bands.begin(), s.bands.end()); }; z.drag = [this] (const Mouse& e, Pt) { graphDrag (e); }; }; hold ("scbar", { a + 7, y - 8, juce::jmax (1.0f, b - a - 14), 16 }, dScBoth); hold ("sclow", box (a, y, 15, 18), dScLow); hold ("schigh", box (b, y, 15, 18), dScHigh);
    if (h) { auto n = [] (float f) { return text::hz (f).upToFirstOccurrenceOf (" ", false, false); }; const auto t = n (v.scLow) + " - " + text::hz (v.scHigh); const float w = width (t, 9.5f, Weight::semibold) + 20; const auto r = box (juce::jlimit (w / 2 + 6, at.w - w / 2 - 6, (a + b) / 2), y - 26, w, 21); g.setColour (hex (ink::paper, 0.94f)); g.fillRoundedRectangle (r, 6); ring (g, r, 6, 1, c.withAlpha (0.7f)); say (g, t, r, 9.5f, ink::text(), J::centred, Weight::semibold); }
}
/** L'aide d'un bouton qu'on survole assez longtemps. */
void View::paintTip (G& g)
{
    const float a = ease ("tip", prefs.hints && ! holding() && clock - hotSince > 0.7 && [&] { auto* z = named (hot); return z != nullptr && z->tip.isNotEmpty(); }(), 0.12f); if (a < 0.01f) return; const auto* z = named (hot); if (z == nullptr || z->tip.isEmpty()) return;
    const auto t = z->tip; const float w = width (t, 9.5f) + 18; Rect r (z->r.getCentreX() - w / 2, z->r.getBottom() + 7, w, 20); if (r.getBottom() > at.h - 6) r.setY (z->r.getY() - 27); r.setX (juce::jlimit (6.0f, juce::jmax (6.0f, at.w - w - 6), r.getX())); g.setColour (hex (0x05060a, 0.95f * a)); g.fillRoundedRectangle (r, 6); ring (g, r, 6, 1, white (0.12f * a)); say (g, t, r, 9.5f, ink::text (0.9f * a));
}

//==============================================================================
//  LES RÉGLAGES
void View::put (juce::RangedAudioParameter* q, float v)
{
    const float n = q->convertTo0to1 (v); const bool gesture = held.isNotEmpty() || drag != dNone; const bool mine = std::find (touched.begin(), touched.end(), q) != touched.end(); if (std::abs (n - q->getValue()) < 1.0e-7f) return;
    if (gesture) { if (! mine) { q->beginChangeGesture(); touched.push_back (q); } q->setValueNotifyingHost (n); } else { q->beginChangeGesture(); q->setValueNotifyingHost (n); q->endChangeGesture(); } p.read (s);
}
void View::letGo() { for (auto* q : touched) q->endChangeGesture(); touched.clear(); }
View::Set View::chosen() const { Set r; for (int b = 0; b < kBands; ++b) if (s.bands[(size_t) b].used && (sel[(size_t) b] || b == cur)) r.push_back (b); return r; }
void View::select (int b, bool keep) { if (! keep) std::fill (sel.begin(), sel.end(), false); if (b != cur) { close(); letGo(); } cur = b; if (b >= 0) sel[(size_t) b] = true; }
void View::nudge (int f, float by, float lo, float hi, bool ratio) { for (int b : chosen()) { const float v = val (b, f); put (b, f, juce::jlimit (lo, hi, ratio ? v * std::pow (2.0f, by) : v + by)); } }
void View::reset (int f) { for (int b : chosen()) { auto* q = p.param (b, f); put (q, q->convertFrom0to1 (q->getDefaultValue())); } }

int View::newShape (float hz) const { return hz < 22 ? 3 : hz < 45 ? 1 : hz > 18500 ? 4 : hz > 10500 ? 2 : 0; }
int View::addBand (float hz, float db, int shape)
{
    int b = 0; while (b < kBands && s.bands[(size_t) b].used) ++b; if (b == kBands) return -1;
    // la couleur la moins utilisée
    int count[8] {}; for (int i = 0; i < kBands; ++i) if (s.bands[(size_t) i].used) { const int c = juce::roundToInt (val (i, fColour)); ++count[(c > 0 ? c - 1 : i) & 7]; } int c = 0; for (int i = 1; i < 8; ++i) if (count[i] < count[c]) c = i;
    for (int f = 0; f < kFields; ++f) if (f != fUsed) { auto* q = p.param (b, f); put (q, q->convertFrom0to1 (q->getDefaultValue())); }
    const int type = shape >= 0 ? shape : newShape (hz); put (b, fColour, (float) (c + 1)); put (b, fType, (float) type); put (b, fFreq, hz); if (shapes::hasGain (type)) put (b, fGain, juce::jlimit (-24.0f, 24.0f, db * (shapes::isShelf (type) || type >= 7 ? 2.0f : 1.0f))); if (type == 3 || type == 4) put (b, fSlope, 24);
    put (b, fChannel, (float) focus); put (b, fLayer, (float) focusLayer); put (b, fUsed, 1); return b;
}
void View::remove (Set l) { for (int b : l) { if (monitor.band == b && (monitor.kind == Monitor::solo || monitor.kind == Monitor::bandDelta || monitor.kind == Monitor::sidechainListen)) hear ({}); put (b, fUsed, 0); sel[(size_t) b] = false; if (cur == b) cur = -1; } close(); lit = -1; }
void View::toggle (const Set& l) { if (l.empty()) return; const bool on = ! s.bands[(size_t) l.front()].on; for (int b : l) put (b, fOn, on ? 1.0f : 0.0f); }
void View::invert (const Set& l) { for (int b : l) { put (b, fGain, -val (b, fGain)); put (b, fRange, -val (b, fRange)); } }
void View::copyBands (const Set& l)
{
    juce::XmlElement x ("ONIRIQUE_EQ_BANDS"); for (int b : l) { auto* e = x.createNewChildElement ("BAND"); for (int f = 0; f < kFields; ++f) e->setAttribute (ids::band (0, f).fromFirstOccurrenceOf ("_", false, false), val (b, f)); } juce::SystemClipboard::copyTextToClipboard (x.toString());
}
void View::pasteBands()
{
    const auto x = juce::parseXML (juce::SystemClipboard::getTextFromClipboard()); if (x == nullptr || ! x->hasTagName ("ONIRIQUE_EQ_BANDS")) return; Set made; int free = 0;
    for (auto* e : x->getChildIterator()) { while (free < kBands && s.bands[(size_t) free].used) ++free; if (free == kBands) break; for (int k = 1; k <= kFields; ++k) { const int f = k % kFields; auto* q = p.param (free, f); const auto n = ids::band (0, f).fromFirstOccurrenceOf ("_", false, false); put (q, (float) e->getDoubleAttribute (n, q->convertFrom0to1 (q->getDefaultValue()))); } made.push_back (free); }
    if (made.empty()) return; select (made.front()); for (int b : made) sel[(size_t) b] = true;
}
View::Set View::duplicate (const Set& l, int channel, int layer)
{
    Set made; for (int b : l) { int to = 0; while (to < kBands && s.bands[(size_t) to].used) ++to; if (to == kBands) break; for (int k = 1; k <= kFields; ++k) { const int f = k % kFields; put (to, f, val (b, f)); } if (channel >= 0) put (to, fChannel, (float) channel); if (layer >= 0) put (to, fLayer, (float) layer); if (channel < 0 && layer < 0) put (to, fFreq, juce::jlimit (10.0f, 30000.0f, val (b, fFreq) * 1.12f)); made.push_back (to); }
    if (! made.empty()) { select (made.front()); for (int b : made) sel[(size_t) b] = true; } return made;
}
/** Le reflet d'une bande : la même, au gain inversé ; sur l'autre canal ou l'autre couche si on le demande. */
void View::mirror (const Set& l, bool channelToo)
{
    for (int b : l) { const int c = s.bands[(size_t) b].channel, y = s.bands[(size_t) b].layer; const int to = c == 1 ? 2 : c == 2 ? 1 : c == 3 ? 4 : c == 4 ? 3 : 0; const auto made = duplicate ({ b }, channelToo ? to : c, channelToo && to == 0 && y > 0 ? 3 - y : y); invert (made); }
}
void View::setDynamics (int b, bool on)
{
    if (b < 0) return; if (on && s.bands[(size_t) b].classic) put (b, fClassic, 0); if (on && val (b, fRange) == 0) put (b, fRange, -6); put (b, fDyn, on ? 1.0f : 0.0f); if (! on && showing (pSidechain)) close();
}
bool View::anySat() const { for (auto& b : s.bands) if (b.used && b.saturates()) return true; return false; }
bool View::anySplit() const { for (auto& b : s.bands) if (b.used && b.layerNow() > 0) return true; return false; }
int View::satCount() const { int n = 0; for (auto& b : s.bands) n += b.used && b.sat; return n; }
void View::setSaturation (int b, bool on) { if (b < 0 || (on && satCount() >= 3 && ! s.bands[(size_t) b].sat)) return; put (b, fSat, on ? 1.0f : 0.0f); }
void View::setTracking (int b, bool on)
{
    if (b < 0) return; if (on) { put (b, fLive, 0); put (b, fSpectral, 0); const float note = p.engine().note (false); if (note > 20) { const float r = s.bands[(size_t) b].freq / note; const int h = juce::jlimit (1, 16, juce::roundToInt (r)); put (b, fHarmonic, (float) h); put (b, fCents, juce::jlimit (-2400.0f, 2400.0f, 1200 * std::log2 (r / (float) h))); } if (! piano) piano = true; }
    else put (b, fFreq, nodeHz (b)); put (b, fTrack, on ? 1.0f : 0.0f); if (! on && showing (pPitch)) close();
}
void View::hear (Monitor m) { monitor = m; p.setMonitor (m); }
void View::type (Rect r, const String& now, std::function<void (const String&)> done, float px, J j)
{
    editor.reset(); editorDone = std::move (done); editor = std::make_unique<juce::TextEditor>(); auto& t = *editor; t.setJustification (j); t.setFont (font (px, Weight::semibold)); t.setIndents (3, 0); t.setBorder ({}); for (auto id : { juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId }) t.setColour (id, Colours::transparentBlack);
    const auto c = cur >= 0 ? colour (cur) : accent(); t.setColour (juce::TextEditor::backgroundColourId, hex (0x05060a)); t.setColour (juce::TextEditor::textColourId, Colours::white); t.setColour (juce::TextEditor::highlightColourId, c.withAlpha (0.45f)); t.setColour (juce::TextEditor::highlightedTextColourId, Colours::white); t.setColour (juce::CaretComponent::caretColourId, c);
    addAndMakeVisible (t); t.setBounds (r.getSmallestIntegerContainer()); t.setText (now, false); t.selectAll(); t.grabKeyboardFocus();
    auto end = [this] (bool keep) { if (editor == nullptr) return; const auto v = editor->getText(); auto f = std::move (editorDone); juce::Component::SafePointer<View> self (this); juce::MessageManager::callAsync ([self] { if (self != nullptr) self->editor.reset(); }); editor->setVisible (false); if (keep && f && v.trim().isNotEmpty()) f (v); if (isShowing()) grabKeyboardFocus(); };
    t.onReturnKey = [end] { end (true); }; t.onEscapeKey = [end] { end (false); }; t.onFocusLost = [end] { end (true); };
}

//==============================================================================
//  LES GESTES
int View::nodeAt (Pt q) const { int best = -1; float d = 13; for (int b = 0; b < kBands; ++b) { if (! s.bands[(size_t) b].used) continue; const float k = node (b).getDistanceFrom (q) - (b == cur ? 2.0f : 0.0f) + (dimmed (b) ? 3.0f : 0.0f); if (k < d) { d = k; best = b; } } return best; }

void View::graphDown (const Mouse& e)
{
    close(); from = e.position; moved = locked = false; start.assign (s.bands.begin(), s.bands.end()); const auto m = e.mods;
    if (cur >= 0 && ! m.isPopupMenu())
    {
        const auto& v = s.bands[(size_t) cur]; const auto n = node (cur), h = handle (cur);
        if (shapes::hasGain (v.type) && std::abs (h.x - from.x) < 13 && std::abs (h.y - from.y) < 8 && n.getDistanceFrom (from) > 9) { drag = dRange; grabbed = cur; return; }
        const Pt ph = earPlace (cur); if (shapes::canSolo (v.type) && ! v.track && ph.getDistanceFrom (from) < 10) { drag = dHear; grabbed = cur; hearQ = v.q; Monitor q; q.kind = Monitor::solo; q.band = cur; hear (q); return; }
    }
    const int b = nodeAt (from);
    if (b >= 0)
    {
        if (m.isPopupMenu()) { if (! sel[(size_t) b]) select (b); else cur = b; open (pBand, Rect (from.x, from.y, 1, 1)); return; }
        if (m.isCommandDown() && b != cur) { sel[(size_t) b] = ! sel[(size_t) b]; if (sel[(size_t) b]) cur = b; } else if (! sel[(size_t) b]) select (b); else cur = b; drag = dNode; grabbed = b; return;
    }
    if (m.isPopupMenu()) { open (pGraph, Rect (from.x, from.y, 1, 1)); return; }
    drag = dLasso; lasso = {};
}
void View::graphDrag (const Mouse& e)
{
    const auto q = e.position; const auto m = e.mods; if (! moved && q.getDistanceFrom (from) < 3 && drag != dLow && drag != dHigh) return; moved = true;
    switch (drag)
    {
        case dLasso:
        {
            if (lasso.isEmpty() && from.y > 60 && prefs.single && std::abs (q.x - from.x) < 3 && std::abs (q.y - from.y) >= 3 && ! m.isAnyModifierKeyDown()) {}
            lasso = Rect (from, q); for (int b = 0; b < kBands; ++b) { sel[(size_t) b] = s.bands[(size_t) b].used && lasso.contains (node (b)); } if (cur >= 0 && ! sel[(size_t) cur]) cur = -1; for (int b = 0; b < kBands && cur < 0; ++b) if (sel[(size_t) b]) cur = b; break;
        }
        case dNode: case dCreate:
        {
            const auto& g0 = start[(size_t) grabbed]; float dx = q.x - from.x, dy = q.y - from.y; const float fine = m.isCommandDown() || m.isAltDown() ? 1.0f : 1.0f; juce::ignoreUnused (fine);
            if (m.isCommandDown() && ! m.isShiftDown()) { for (int b : chosen()) put (b, fQ, juce::jlimit (0.025f, 40.0f, start[(size_t) b].q * std::pow (2.0f, -dy / 36))); break; }
            if (m.isAltDown()) { for (int b : chosen()) if (shapes::hasSlope (start[(size_t) b].type)) { const float v = start[(size_t) b].slope - dy * 0.35f; put (b, fSlope, start[(size_t) b].type == 3 || start[(size_t) b].type == 4 ? (v > 99 ? kBrickwall : juce::jlimit (6.0f, 96.0f, v)) : juce::jlimit (6.0f, 96.0f, v)); } break; }
            if (m.isShiftDown()) { if (! locked) { locked = true; axisX = std::abs (dx) > std::abs (dy); } if (axisX) dy = 0; else dx = 0; } else locked = false;
            const float ratio = std::pow (3000.0f, dx / at.w), db = -dy / at.step; juce::ignoreUnused (g0);
            for (int b : chosen())
            {
                const auto& v = start[(size_t) b]; if (shapes::hasGain (v.type) && dy != 0) put (b, fGain, juce::jlimit (-24.0f, 24.0f, v.gain + db * (shapes::isShelf (v.type) || v.type >= 7 ? 2.0f : 1.0f)));
                if (dx == 0) continue; if (! v.track) { put (b, fFreq, juce::jlimit (10.0f, 30000.0f, v.freq * ratio)); continue; }
                const float k = (float) v.harmonic * std::pow (2.0f, v.cents / 1200) * ratio; const int h = juce::jlimit (1, 16, juce::roundToInt (k)); put (b, fHarmonic, (float) h); put (b, fCents, juce::jlimit (-2400.0f, 2400.0f, 1200 * std::log2 (k / (float) h)));
            }
            while (std::abs (nodeDb (grabbed)) > span && span < 30) { int i = 0; while (i < 6 && spans[i] <= span) ++i; span = spans[i]; } break;
        }
        case dRange:
        {
            const auto& v = start[(size_t) grabbed]; const float k = shapes::isShelf (v.type) || v.type >= 7 ? 2.0f : 1.0f, rest = v.gain / k; float r = (dbOf (q.y) - rest) * k; if (std::abs (r) < 0.15f) r = 0; if (! s.bands[(size_t) grabbed].dyn) { setDynamics (grabbed, true); if (m.isAltDown()) put (grabbed, fSpectral, 1); }
            r = juce::jlimit (-24.0f, 24.0f, r); const float by = r - s.bands[(size_t) grabbed].range; for (int b : chosen()) if (b == grabbed) put (b, fRange, r); else if (s.bands[(size_t) b].dyn) put (b, fRange, juce::jlimit (-24.0f, 24.0f, s.bands[(size_t) b].range + by)); break;
        }
        case dHear: { auto k = monitor; k.hz = hzOf (q.x); k.q = juce::jlimit (0.5f, 12.0f, hearQ * std::pow (2.0f, (from.y - q.y) / 40)); hear (k); break; }
        case dLow: put (grabbed, fTrackLow, juce::jmin (hzOf (q.x), val (grabbed, fTrackHigh) * 0.9f)); break;
        case dHigh: put (grabbed, fTrackHigh, juce::jmax (hzOf (q.x), val (grabbed, fTrackLow) * 1.12f)); break;
        case dScLow: put (grabbed, fScLow, juce::jmin (hzOf (q.x), val (grabbed, fScHigh) * 0.9f)); break;
        case dScHigh: put (grabbed, fScHigh, juce::jmax (hzOf (q.x), val (grabbed, fScLow) * 1.12f)); break;
        case dScBoth: { const auto& v = start[(size_t) grabbed]; const float r = juce::jlimit (10.0f / v.scLow, 20000.0f / v.scHigh, std::pow (3000.0f, (q.x - from.x) / at.w)); put (grabbed, fScLow, v.scLow * r); put (grabbed, fScHigh, v.scHigh * r); break; }
        case dBoth: case dNone: default: break;
    }
}
void View::graphUp (const Mouse& e)
{
    const auto was = drag; drag = dNone; if (was == dHear) { hear ({}); letGo(); return; }
    if (was == dNode && ! moved && grabbed >= 0) { if (e.mods.isAltDown()) for (int b : chosen()) put (b, fLayer, (float) ((s.bands[(size_t) b].layer + 1) % 3)); else if (e.mods.isShiftDown()) for (int b : chosen()) put (b, fChannel, (float) ((s.bands[(size_t) b].channel + 1) % 5)); }
    if (was == dLasso && ! moved)
    {
        const bool many = chosen().size() > 1; if (prefs.single && ! many && from.y > 62 && from.y < at.floor && e.mods.isLeftButtonDown() && ! e.mods.isAnyModifierKeyDown()) { const int b = addBand (hzOf (from.x), dbOf (from.y)); if (b >= 0) select (b); } else select (-1);
    }
    letGo();
}

void View::mouseDown (const Mouse& e)
{
    movedAt = clock; if (editor != nullptr) { editor->giveAwayKeyboardFocus(); } if (isShowing()) grabKeyboardFocus(); mouse = last = e.position; const auto* z = find (e.position);
    if (z == nullptr)
    {
        if (! pops.empty()) { const bool eat = showing (pBand) || showing (pGraph) || showing (pInstances) || showing (pBrowser) || showing (pSettings) || showing (pProcessing) || showing (pSplit); close(); if (eat) { held = "nothing"; return; } }
        held = "graph"; graphDown (e); return;
    }
    const auto q = *z; held = q.id; if (e.mods.isPopupMenu()) { if (q.menu) q.menu (e); return; } if (q.down) q.down (e); moved = false;
}
void View::mouseDrag (const Mouse& e)
{
    movedAt = clock; const auto by = e.position - last; mouse = e.position; if (held == "graph") { graphDrag (e); last = e.position; return; } if (const auto* z = named (held)) if (z->drag && ! e.mods.isPopupMenu()) { const auto f = z->drag; f (e, by); } if (e.getDistanceFromDragStart() > 3) moved = true; last = e.position;
}
void View::mouseUp (const Mouse& e)
{
    movedAt = clock; mouse = e.position; const auto was = held; if (was == "graph") { held = {}; graphUp (e); held = {}; mouseMove (e); return; } const auto* z = named (was); std::function<void (const Mouse&)> f; if (z != nullptr && z->click && ! e.mods.isPopupMenu() && z->r.expanded (4).contains (e.position) && ! (moved && z->drag)) f = z->click; held = {}; drag = dNone; letGo(); if (f) f (e); mouseMove (e);
}
void View::mouseMove (const Mouse& e)
{
    inside = true; mouse = e.position; movedAt = clock; const auto* z = find (mouse); const auto was = hot; hot = z != nullptr ? z->id : String ("graph"); if (hot != was) hotSince = clock; lit = handleLit = -1; juce::MouseCursor c = z != nullptr ? z->cursor : arrows->cross;
    if (z == nullptr)
    {
        lit = nodeAt (mouse); if (lit >= 0) c = arrows->move;
        if (cur >= 0) { const auto& v = s.bands[(size_t) cur]; const auto h = handle (cur), n = node (cur); if (shapes::hasGain (v.type) && std::abs (h.x - mouse.x) < 13 && std::abs (h.y - mouse.y) < 8 && n.getDistanceFrom (mouse) > 9) { handleLit = cur; lit = -1; c = arrows->tall; } if (shapes::canSolo (v.type) && ! v.track && earPlace (cur).getDistanceFrom (mouse) < 10) c = arrows->wide; }
        if (! pops.empty()) c = juce::MouseCursor::NormalCursor;
    }
    setMouseCursor (c);
}
void View::mouseExit (const Mouse&) { inside = false; hot = {}; lit = handleLit = -1; movedAt = clock; }
void View::mouseDoubleClick (const Mouse& e)
{
    if (const auto* z = find (e.position)) { if (z->twice) { const auto f = z->twice; held = {}; letGo(); f (e); } return; } if (! pops.empty()) return;
    if (cur >= 0 && handleLit == cur) { drag = dNone; setDynamics (cur, ! s.bands[(size_t) cur].dyn); return; }
    const int b = nodeAt (e.position); if (b >= 0) { drag = dNone; if (e.mods.isPopupMenu()) remove ({ b }); else toggle ({ b }); return; } if (! prefs.single && e.position.y > 62) { const int n = addBand (hzOf (e.position.x), dbOf (e.position.y)); if (n >= 0) select (n); }
}
void View::mouseWheelMove (const Mouse& e, const juce::MouseWheelDetails& w)
{
    movedAt = clock; const float d = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f); if (d == 0) return; if (const auto* z = find (e.position)) { if (z->wheel) { const auto f = z->wheel; f (d, e); } return; } if (! pops.empty()) return;
    const int b = nodeAt (e.position); if (b >= 0 && ! sel[(size_t) b]) select (b); if (chosen().empty()) return; const float k = d * (e.mods.isShiftDown() ? 0.25f : 1.0f);
    for (int i : chosen()) { const auto& v = s.bands[(size_t) i]; if (v.type == 3 || v.type == 4 || e.mods.isAltDown()) { const float n = v.slope + (k > 0 ? 6.0f : -6.0f); put (i, fSlope, n > 97 && v.type >= 3 ? (float) kBrickwall : juce::jlimit (6.0f, 96.0f, n > 90 && v.slope > 97 ? 96.0f : n)); } else put (i, fQ, juce::jlimit (0.025f, 40.0f, v.q * std::pow (2.0f, k * 1.2f))); }
}
bool View::keyPressed (const juce::KeyPress& k)
{
    movedAt = clock; const auto m = k.getModifiers(); const int c = k.getKeyCode();
    if (k == juce::KeyPress::escapeKey) { if (! pops.empty()) close (pops.size() - 1); else if (monitor.kind != Monitor::none) hear ({}); else select (-1); return true; }
    if (m.isCommandDown())
    {
        if (c == 'Z') { if (m.isShiftDown()) p.history.redoStep(); else p.history.undoStep(); return true; } if (c == 'Y') { p.history.redoStep(); return true; }
        if (c == 'A') { for (int b = 0; b < kBands; ++b) sel[(size_t) b] = s.bands[(size_t) b].used; return true; } if (c == 'C') { copyBands (chosen()); return ! chosen().empty(); } if (c == 'X') { copyBands (chosen()); remove (chosen()); return true; } if (c == 'V') { pasteBands(); return true; } if (c == 'D') { duplicate (chosen()); return true; }
        return false;
    }
    if (chosen().empty()) return false; if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { remove (chosen()); return true; }
    const float f = m.isShiftDown() ? 0.2f : 1.0f; if (c == juce::KeyPress::upKey) { nudge (fGain, 0.5f * f, -24, 24, false); return true; } if (c == juce::KeyPress::downKey) { nudge (fGain, -0.5f * f, -24, 24, false); return true; } if (c == juce::KeyPress::leftKey) { nudge (fFreq, -f / 12, 10, 30000, true); return true; } if (c == juce::KeyPress::rightKey) { nudge (fFreq, f / 12, 10, 30000, true); return true; }
    if (c == 'B') { toggle (chosen()); return true; } return false;
}
void View::showForTest (const String& what)
{
    p.read (s); for (auto& t : juce::StringArray::fromTokens (what, ",", {}))
    {
        if (t.startsWith ("band")) { select (t.substring (4).getIntValue() - 1); } if (t == "none") select (-1); if (t == "piano") piano = true; if (t.startsWith ("span")) span = t.substring (4).getFloatValue(); if (t.startsWith ("focus")) focus = t.substring (5).getIntValue(); if (t.startsWith ("layer")) focusLayer = t.substring (5).getIntValue();
        if (t.startsWith ("pop")) { auto q = juce::StringArray::fromTokens (t.substring (3), ":", {}); close(); open ((Pop) q[0].getIntValue(), q.size() > 2 ? Rect (q[1].getFloatValue(), q[2].getFloatValue(), 60, 20) : Rect()); } if (t.startsWith ("add")) { auto q = juce::StringArray::fromTokens (t.substring (3), ":", {}); open ((Pop) q[0].getIntValue(), Rect (q[1].getFloatValue(), q[2].getFloatValue(), 60, 20)); }
        if (t.startsWith ("family")) { browse = t.substring (6) == "all" ? String ("all") : "t" + t.substring (6); } if (t.startsWith ("roll")) browseScroll = t.substring (4).getFloatValue();
        if (t.startsWith ("mouse")) { auto q = juce::StringArray::fromTokens (t.substring (5), ":", {}); mouse = { q[0].getFloatValue(), q[1].getFloatValue() }; inside = true; hot = "graph"; lit = nodeAt (mouse); }
    }
    for (int i = 0; i < 3; ++i) tick (clock + 0.1); movedAt = clock;
}
} // namespace onirique::view
