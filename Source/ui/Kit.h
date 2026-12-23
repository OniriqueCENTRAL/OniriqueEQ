#pragma once

#include "Css.h"
#include "Lang.h"
#include <functional>
#include <unordered_map>

/*  LES OUTILS DE L'INTERFACE : couleurs, textes, icônes tracées, et des zones cliquables déclarées en même temps qu'elles sont
    dessinées. Une seule vue peint tout ; ce qui est dessiné en dernier reçoit la souris en premier. */
namespace onirique::view
{
using namespace css;
using G = juce::Graphics;
using Mouse = juce::MouseEvent;
using juce::String;
namespace Colours = juce::Colours;
using J = juce::Justification;

namespace ink
{
inline const juce::uint32 paper = 0x0a0c11, amber = 0xe39a4e, teal = 0x5fb6c6, mid = 0xe9edf5, left = 0x4fc9a4, right = 0xf08a7c;
inline Colour band (int i) { static const juce::uint32 c[8] { 0xe0524f, 0xe39a4e, 0xe0d050, 0x6fbf5a, 0x64bccd, 0x5f92ec, 0xa07ae6, 0xdb5fae }; return hex (c[((i % 8) + 8) % 8]); }
/** La couleur des textes. Les libellés discrets (0.4 et plus) sont relevés : ils se lisent même sur un verre tout transparent. En dessous, c'est ce qui est éteint. */
inline Colour text (float a = 0.92f) { return hex (0xe8ecf4, a < 0.4f || a > 0.92f ? a : 0.58f + (a - 0.4f) * 0.654f); }
inline Colour channel (int c, Colour accent) { switch (c) { case 1: return hex (left); case 2: return hex (right); case 3: return hex (mid); case 4: return hex (amber); default: return accent; } }
}

inline void say (G& g, const String& t, Rect r, float px, Colour c, J j = J::centred, Weight w = Weight::medium, float spacing = 0)
{
    const auto s = lang::tr (t); if (lang::french && s != t && t[0] != 0x2060) px *= lang::squeeze (juce::GlyphArrangement::getStringWidth (font (px, w, spacing), s), r.getWidth());
    g.setFont (font (px, w, spacing)); g.setColour (c); g.drawText (s, r, j, false);
}
inline float width (const String& s, float px, Weight w = Weight::medium) { return juce::GlyphArrangement::getStringWidth (font (px, w), lang::tr (s)); }
inline Rect box (float cx, float cy, float w, float h) { return { cx - w / 2, cy - h / 2, w, h }; }
inline Colour mix (Colour a, Colour b, float t) { return a.interpolatedWith (b, juce::jlimit (0.0f, 1.0f, t)); }
inline juce::PathStrokeType pen (float w) { return { w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded }; }

//==============================================================================
/** Les icônes : des traits dans un carré de 1, posés dans le rectangle voulu. */
namespace icon
{
using P = juce::Path;
inline void put (G& g, P p, Rect r, Colour c, float w = 1.3f, bool filled = false) { p.applyTransform (juce::AffineTransform::scale (r.getWidth(), r.getHeight()).translated (r.getX(), r.getY())); g.setColour (c); if (filled) g.fillPath (p); else g.strokePath (p, pen (w)); }
inline P line (std::initializer_list<Pt> l) { P p; bool first = true; for (auto q : l) { if (first) p.startNewSubPath (q); else p.lineTo (q); first = false; } return p; }
inline void cross (G& g, Rect r, Colour c, float w = 1.1f) { auto p = line ({ { 0, 0 }, { 1, 1 } }); p.addPath (line ({ { 1, 0 }, { 0, 1 } })); put (g, p, r, c, w); }
inline void power (G& g, Rect r, Colour c, float w = 1.4f) { P p; p.addCentredArc (0.5f, 0.55f, 0.44f, 0.44f, 0, 0.62f, juce::MathConstants<float>::twoPi - 0.62f, true); p.addPath (line ({ { 0.5f, 0.02f }, { 0.5f, 0.48f } })); put (g, p, r, c, w); }
inline void phones (G& g, Rect r, Colour c, float w = 1.2f)
{
    P p; p.startNewSubPath (0.08f, 0.72f); p.lineTo (0.08f, 0.5f); p.addCentredArc (0.5f, 0.5f, 0.42f, 0.44f, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi); p.lineTo (0.92f, 0.72f); put (g, p, r, c, w);
    P e; e.addRoundedRectangle (0.04f, 0.56f, 0.2f, 0.4f, 0.08f); e.addRoundedRectangle (0.76f, 0.56f, 0.2f, 0.4f, 0.08f); put (g, e, r, c, w, true);
}
inline void delta (G& g, Rect r, Colour c, float w = 1.3f) { auto p = line ({ { 0.5f, 0.04f }, { 0.97f, 0.96f }, { 0.03f, 0.96f } }); p.closeSubPath(); put (g, p, r, c, w); }
inline void window (G& g, Rect r, Colour c, float w = 1.5f) { P p; p.addRoundedRectangle (0.03f, 0.24f, 0.94f, 0.74f, 0.16f); p.addPath (line ({ { 0.08f, 0.02f }, { 0.92f, 0.02f } })); put (g, p, r, c, w); }
inline void gear (G& g, Rect r, Colour c, float w = 1.4f)
{
    P p; for (int i = 0; i <= 48; ++i) { const float a = juce::MathConstants<float>::twoPi * (float) i / 48, k = 0.43f + 0.06f * std::tanh (3 * std::cos (a * 6)); const Pt q (0.5f + k * std::sin (a), 0.5f - k * std::cos (a)); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); } p.closeSubPath(); p.addEllipse (0.34f, 0.34f, 0.32f, 0.32f); put (g, p, r, c, w);
}
inline void undo (G& g, Rect r, Colour c, bool flip, float w = 1.5f)
{
    P p; p.startNewSubPath (0.06f, 0.30f); p.lineTo (0.66f, 0.30f); p.addCentredArc (0.66f, 0.60f, 0.30f, 0.30f, 0, 0, juce::MathConstants<float>::pi); p.lineTo (0.26f, 0.90f); p.addPath (line ({ { 0.30f, 0.05f }, { 0.05f, 0.30f }, { 0.30f, 0.55f } }));
    if (flip) p.applyTransform (juce::AffineTransform::scale (-1, 1).translated (1, 0)); put (g, p, r, c, w);
}
inline void pulse (G& g, Rect r, Colour c, float w = 1.2f) { put (g, line ({ { 0, 0.5f }, { 0.2f, 0.5f }, { 0.28f, 0.32f }, { 0.36f, 0.68f }, { 0.44f, 0.02f }, { 0.54f, 0.98f }, { 0.62f, 0.36f }, { 0.70f, 0.60f }, { 0.78f, 0.5f }, { 1, 0.5f } }), r, c, w); }
inline void bars (G& g, Rect r, Colour c, float w = 1.5f) { P p; const float h[7] { 0.16f, 0.5f, 0.86f, 0.62f, 1.0f, 0.5f, 0.22f }; for (int i = 0; i < 7; ++i) p.addPath (line ({ { (float) i / 6, 0.5f - h[i] / 2 }, { (float) i / 6, 0.5f + h[i] / 2 } })); put (g, p, r, c, w); }
inline void dynamics (G& g, Rect r, Colour c, bool on, float w = 1.2f)
{
    auto p = line ({ { 0, 0.5f }, { 0.28f, 0.5f } }); p.addPath (line ({ { 0.72f, 0.5f }, { 1, 0.5f } })); put (g, p, r, c, w);
    P d; d.startNewSubPath (0.28f, 0.5f); d.cubicTo (0.38f, 0.5f, 0.42f, 0.04f, 0.5f, 0.04f); d.cubicTo (0.58f, 0.04f, 0.62f, 0.5f, 0.72f, 0.5f); P u (d); u.applyTransform (juce::AffineTransform::verticalFlip (1.0f)); d.addPath (u);
    if (! on) { put (g, d, r, c, w); return; } d.applyTransform (juce::AffineTransform::scale (r.getWidth(), r.getHeight()).translated (r.getX(), r.getY())); const float dash[2] { 1.8f, 1.6f }; P o; pen (w).createDashedStroke (o, d, dash, 2); g.setColour (c); g.fillPath (o);
}
inline void snow (G& g, Rect r, Colour c, float w = 1.1f)
{
    P p; for (int k = 0; k < 6; ++k) { P a = line ({ { 0.5f, 0.5f }, { 0.5f, 0.0f } }); a.addPath (line ({ { 0.36f, 0.08f }, { 0.5f, 0.22f }, { 0.64f, 0.08f } })); a.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi / 3 * (float) k, 0.5f, 0.5f)); p.addPath (a); } put (g, p, r, c, w);
}
inline void keys (G& g, Rect r, Colour c) { P p; for (int i = 0; i < 3; ++i) p.addRoundedRectangle ((float) i * 0.345f, 0, 0.30f, 1, 0.06f); put (g, p, r, c, 1, true); P k; k.addRectangle (0.22f, 0, 0.2f, 0.58f); k.addRectangle (0.57f, 0, 0.2f, 0.58f); put (g, k, r, hex (ink::paper), 1, true); }
inline void note (G& g, Rect r, Colour c, float w = 1.2f) { P h; h.addEllipse (0.02f, 0.68f, 0.44f, 0.3f); put (g, h, r, c, w, true); P p; p.startNewSubPath (0.44f, 0.82f); p.lineTo (0.44f, 0.03f); p.cubicTo (0.48f, 0.26f, 0.98f, 0.26f, 0.80f, 0.60f); put (g, p, r, c, w); }
inline void fork (G& g, Rect r, Colour c, float w = 1.2f) { P p; p.startNewSubPath (0.62f, 0.02f); p.lineTo (0.42f, 0.30f); p.quadraticTo (0.40f, 0.62f, 0.70f, 0.58f); p.lineTo (0.98f, 0.34f); p.addPath (line ({ { 0.47f, 0.53f }, { 0.04f, 0.97f } })); put (g, p, r, c, w); }
inline void chevron (G& g, Rect r, Colour c, int way, float w = 1.3f)      // 0 bas, 1 droite, 2 gauche
{
    auto p = way == 0 ? line ({ { 0, 0.25f }, { 0.5f, 0.75f }, { 1, 0.25f } }) : way == 1 ? line ({ { 0.25f, 0 }, { 0.75f, 0.5f }, { 0.25f, 1 } }) : line ({ { 0.75f, 0 }, { 0.25f, 0.5f }, { 0.75f, 1 } }); put (g, p, r, c, w);
}
inline void lock (G& g, Rect r, Colour c) { P p; p.addRoundedRectangle (0.1f, 0.42f, 0.8f, 0.56f, 0.1f); p.startNewSubPath (0.27f, 0.42f); p.lineTo (0.27f, 0.28f); p.addCentredArc (0.5f, 0.28f, 0.23f, 0.23f, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi); p.lineTo (0.73f, 0.42f); put (g, p, r, c, 1.1f); }
inline void clock (G& g, Rect r, Colour c) { P p; p.addEllipse (0.05f, 0.05f, 0.9f, 0.9f); p.addPath (line ({ { 0.5f, 0.24f }, { 0.5f, 0.52f }, { 0.70f, 0.62f } })); put (g, p, r, c, 1.1f); }
inline void star (G& g, Rect r, Colour c, bool on) { P p; p.addStar ({ 0.5f, 0.52f }, 5, 0.22f, 0.5f); put (g, p, r, c, 1.0f, on); }
/** Le dessin d'une forme de filtre. */
inline void shape (G& g, int type, Rect r, Colour c, float w = 1.5f)
{
    P p;
    switch (type)
    {
        case 0: p.startNewSubPath (0, 0.86f); p.cubicTo (0.34f, 0.86f, 0.34f, 0.14f, 0.5f, 0.14f); p.cubicTo (0.66f, 0.14f, 0.66f, 0.86f, 1, 0.86f); break;
        case 1: p.startNewSubPath (0, 0.12f); p.cubicTo (0.3f, 0.12f, 0.36f, 0.5f, 0.56f, 0.5f); p.lineTo (1, 0.5f); p.startNewSubPath (0, 0.88f); p.cubicTo (0.3f, 0.88f, 0.36f, 0.5f, 0.56f, 0.5f); break;
        case 2: p.startNewSubPath (1, 0.12f); p.cubicTo (0.7f, 0.12f, 0.64f, 0.5f, 0.44f, 0.5f); p.lineTo (0, 0.5f); p.startNewSubPath (1, 0.88f); p.cubicTo (0.7f, 0.88f, 0.64f, 0.5f, 0.44f, 0.5f); break;
        case 3: p.startNewSubPath (0.08f, 0.92f); p.cubicTo (0.18f, 0.4f, 0.26f, 0.24f, 0.48f, 0.24f); p.lineTo (1, 0.24f); break;
        case 4: p.startNewSubPath (0.92f, 0.92f); p.cubicTo (0.82f, 0.4f, 0.74f, 0.24f, 0.52f, 0.24f); p.lineTo (0, 0.24f); break;
        case 5: p.startNewSubPath (0, 0.18f); p.lineTo (0.28f, 0.18f); p.cubicTo (0.46f, 0.18f, 0.44f, 0.9f, 0.5f, 0.9f); p.cubicTo (0.56f, 0.9f, 0.54f, 0.18f, 0.72f, 0.18f); p.lineTo (1, 0.18f); break;
        case 6: p.startNewSubPath (0.06f, 0.92f); p.cubicTo (0.3f, 0.7f, 0.34f, 0.12f, 0.5f, 0.12f); p.cubicTo (0.66f, 0.12f, 0.7f, 0.7f, 0.94f, 0.92f); break;
        case 7: p.startNewSubPath (0, 0.84f); p.lineTo (0.18f, 0.84f); p.cubicTo (0.5f, 0.84f, 0.5f, 0.16f, 0.82f, 0.16f); p.lineTo (1, 0.16f); break;
        case 8: p.startNewSubPath (0, 0.84f); p.lineTo (1, 0.16f); break;
        default: p.startNewSubPath (0, 0.5f); p.lineTo (1, 0.5f); p.addEllipse (0.36f, 0.22f, 0.28f, 0.56f); break;
    }
    put (g, p, r, c, w);
}
}

//==============================================================================
/** Une zone vivante de l'écran, déclarée pendant le dessin. */
struct Zone
{
    String id; Rect r; juce::MouseCursor cursor = juce::MouseCursor::PointingHandCursor; String tip; bool round = false, block = false;
    std::function<void (const Mouse&)> down, click, twice, menu; std::function<void (const Mouse&, Pt)> drag; std::function<void (float, const Mouse&)> wheel;
    Zone& hint (const String& t) { tip = t; return *this; }
    Zone& shape (juce::MouseCursor c) { cursor = c; return *this; }
    Zone& onClick (std::function<void()> f) { click = [f = std::move (f)] (const Mouse&) { f(); }; return *this; }
};

class Screen : public juce::Component
{
public:
    Screen() { setOpaque (true); setWantsKeyboardFocus (true); setMouseClickGrabsKeyboardFocus (true); }
protected:
    /** Le nom d'une zone reste le même d'une image à l'autre : c'est lui qu'on suit pendant un geste. */
    Zone& zone (const String& id, Rect r) { zones.push_back ({}); auto& z = zones.back(); z.id = id; z.r = r; return z; }
    bool over (const String& id) const { return (held.isNotEmpty() ? held : hot) == id; }
    bool holding() const { return held.isNotEmpty(); }
    /** De 0 à 1, en douceur, selon que `on` est vrai. */
    float ease (const String& id, bool on, float seconds = 0.12f)
    {
        auto it = moves.find (id); if (it == moves.end()) it = moves.emplace (id, on ? 1.0f : 0.0f).first; float& v = it->second; const float to = on ? 1.0f : 0.0f;
        if (v != to) { v += (to - v) * (1 - std::exp (-dt / (seconds * 0.45f))); if (std::abs (v - to) < 0.004f) v = to; else busy = true; } return v;
    }
    float glide (const String& id, float to, float seconds) { auto it = moves.find (id); if (it == moves.end()) it = moves.emplace (id, to).first; float& v = it->second; if (v != to) { v += (to - v) * (1 - std::exp (-dt / (seconds * 0.45f))); if (std::abs (v - to) < 0.05f) v = to; else busy = true; } return v; }
    float hoverOf (const String& id) { return ease ("h" + id, over (id), 0.10f); }
    const Zone* find (Pt p) const { for (auto it = zones.rbegin(); it != zones.rend(); ++it) if (it->r.contains (p) && (! it->round || it->r.getCentre().getDistanceFrom (p) < it->r.getWidth() / 2)) return &*it; return nullptr; }
    const Zone* named (const String& id) const { for (auto it = zones.rbegin(); it != zones.rend(); ++it) if (it->id == id) return &*it; return nullptr; }

    std::vector<Zone> zones; String hot, held; Pt last, mouse { -1, -1 }; float dt = 1.0f / 60; bool busy = false, inside = false; double hotSince = 0;
    std::unordered_map<String, float> moves;
};
} // namespace onirique::view
