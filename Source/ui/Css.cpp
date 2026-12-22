#include "Css.h"
#include "LogoShape.h"
#include "BinaryData.h"
#include "French.h"

using namespace juce;

namespace css
{
static void addStops (ColourGradient& g, const Stops& s)
{
    float last = -1.0f;
    for (auto& p : s) { const float at = jlimit (0.0f, 1.0f, std::max (p.at, last + 1.0e-4f)); g.addColour (at, p.c); last = at; }
}

ColourGradient linear (Rect r, float degrees, const Stops& s)
{
    const float a = degreesToRadians (degrees), dx = std::sin (a), dy = -std::cos (a);
    const float half = 0.5f * (std::abs (r.getWidth() * dx) + std::abs (r.getHeight() * dy));
    ColourGradient g;
    g.point1 = r.getCentre().translated (-dx * half, -dy * half);
    g.point2 = r.getCentre().translated (dx * half, dy * half);
    g.isRadial = false;
    addStops (g, s);
    return g;
}

FillType ellipse (Pt c, float rx, float ry, const Stops& s)
{
    ColourGradient g;
    g.point1 = {}; g.point2 = { 100.0f, 0.0f }; g.isRadial = true;
    addStops (g, s);
    FillType f (g);
    f.transform = AffineTransform::scale (rx / 100.0f, ry / 100.0f).translated (c);
    return f;
}

Colour sample (const Stops& s, float at)
{
    if (at <= s.front().at) return s.front().c;
    for (size_t i = 1; i < s.size(); ++i)
        if (at <= s[i].at) return s[i - 1].c.interpolatedWith (s[i].c, (at - s[i - 1].at) / std::max (1.0e-6f, s[i].at - s[i - 1].at));
    return s.back().c;
}

Path rounded (Rect r, float radius) { Path p; p.addRoundedRectangle (r, std::min (radius, 0.5f * std::min (r.getWidth(), r.getHeight()))); return p; }
void fill (Graphics& g, Rect r, float radius, const FillType& f) { g.setFillType (f); if (radius <= 0.0f) g.fillRect (r); else g.fillPath (rounded (r, radius)); }

//==============================================================================
static void boxBlur (Image& img, float sigma)
{
    // trois moyennes glissantes successives valent un flou gaussien
    Image::BitmapData d (img, Image::BitmapData::readWrite);
    const int w = d.width, h = d.height, r = std::max (1, roundToInt (sigma * 0.94f)), n = 2 * r + 1;
    std::vector<int> line ((size_t) std::max (w, h));
    auto pass = [&] (uint8* p, int step, int len)
    {
        for (int k = 0; k < 3; ++k)
        {
            int sum = 0;
            for (int i = 0; i < len; ++i) line[(size_t) i] = p[i * step];
            for (int i = -r; i <= r; ++i) sum += isPositiveAndBelow (i, len) ? line[(size_t) i] : 0;
            for (int i = 0; i < len; ++i)
            {
                p[i * step] = (uint8) ((sum + n / 2) / n);
                if (i - r >= 0) sum -= line[(size_t) (i - r)];
                if (i + r + 1 < len) sum += line[(size_t) (i + r + 1)];
            }
        }
    };
    for (int y = 0; y < h; ++y) pass (d.getLinePointer (y), d.pixelStride, w);
    for (int x = 0; x < w; ++x) pass (d.getPixelPointer (x, 0), d.lineStride, h);
}

float scaleOf (Graphics& g) { return jlimit (0.5f, 5.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); }

/** Le masque devient une image de couleur : la dessiner coûte bien moins que découper à travers un masque. */
static Image tinted (const Image& mask, Colour c)
{
    Image out (Image::ARGB, mask.getWidth(), mask.getHeight(), false, SoftwareImageType()); const Image::BitmapData m (mask, Image::BitmapData::readOnly), o (out, Image::BitmapData::writeOnly);
    PixelARGB t[256]; for (int i = 0; i < 256; ++i) { t[i] = PixelARGB ((uint8) i, c.getRed(), c.getGreen(), c.getBlue()); t[i].premultiply(); }
    for (int y = 0; y < m.height; ++y) { const auto* a = m.getLinePointer (y); auto* d = reinterpret_cast<PixelARGB*> (o.getLinePointer (y)); for (int x = 0; x < m.width; ++x) d[x] = t[a[x * m.pixelStride]]; }
    return out;
}

void blurred (Graphics& g, const Path& p, float sigma, Colour c)
{
    if (c.isTransparent()) return;
    if (sigma < 0.2f) { g.setColour (c); g.fillPath (p); return; }
    const float s = std::min (scaleOf (g), 5.0f / sigma);             // un flou large n'a pas besoin de toute la définition
    const auto area = p.getBounds().expanded (3.0f * sigma + 1.0f).getSmallestIntegerContainer();
    const int w = (int) std::ceil (area.getWidth() * s), h = (int) std::ceil (area.getHeight() * s);
    if (w < 1 || h < 1 || w > 6000 || h > 6000) return;
    Image img (Image::SingleChannel, w, h, true, SoftwareImageType());
    {
        Graphics gi (img);
        gi.setColour (Colours::white);
        gi.fillPath (p, AffineTransform::translation ((float) -area.getX(), (float) -area.getY()).scaled (s));
    }
    boxBlur (img, sigma * s);
    g.setOpacity (c.getFloatAlpha());
    g.drawImageTransformed (tinted (img, c), AffineTransform::scale (1.0f / s).translated ((float) area.getX(), (float) area.getY()));
}

void shadow (Graphics& g, Rect r, float radius, float dx, float dy, float blur, float spread, Colour c)
{
    const Rect q = r.translated (dx, dy).expanded (spread); const float rad = radius > 0.0f ? radius + spread : 0.01f, sigma = blur * 0.5f;
    if (c.isTransparent()) return;
    if (sigma < 1.0f || q.getWidth() * q.getHeight() > 1.5e6f) { blurred (g, rounded (q, rad), sigma, c); return; }
    // les mêmes ombres reviennent à chaque image : on les garde
    const float s = std::min (scaleOf (g), 5.0f / sigma), m = 3.0f * sigma + 2.0f; const String key = "ombre" + String (q.getWidth(), 1) + "x" + String (q.getHeight(), 1) + "r" + String (rad, 1) + "f" + String (sigma, 2) + "c" + String::toHexString ((int) (c.getARGB() & 0xfcfcfc));
    Image im = recall (key, s);
    if (im.isNull()) im = keep (key, s, canvas (q.getWidth() + 2 * m, q.getHeight() + 2 * m, s, [&] (Graphics& gi) { blurred (gi, rounded ({ m, m, q.getWidth(), q.getHeight() }, rad), sigma, c.withAlpha (1.0f)); }));
    draw (g, im, { q.getX() - m, q.getY() - m }, s, c.getFloatAlpha());
}

void insetShadow (Graphics& g, Rect r, float radius, float dx, float dy, float blur, float spread, Colour c)
{
    Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (rounded (r, std::max (0.01f, radius)));
    Path p;
    p.setUsingNonZeroWinding (false);
    p.addRectangle (r.expanded (blur * 2.0f + std::abs (dx) + std::abs (dy) + 8.0f));
    p.addRoundedRectangle (r.translated (dx, dy).reduced (spread), std::max (0.01f, radius - spread));
    blurred (g, p, blur * 0.5f, c);
}

Path partOf (Rect rail, float radius, Rect part, float own)
{
    Path q; auto f = part.getIntersection (rail); if (f.getWidth() < 0.05f || f.getHeight() < 0.05f) return q; const float most = std::min (f.getWidth(), f.getHeight()) / 2, L = f.getX() - rail.getX(), R = rail.getRight() - f.getRight(), T = f.getY() - rail.getY(), B = rail.getBottom() - f.getBottom();
    auto corner = [&] (float x, float y) { return std::min (most, std::max (own, radius - std::max (x, y))); }; const float a = corner (L, T), b = corner (R, T), c = corner (R, B), d = corner (L, B), k = 0.4477f;
    q.startNewSubPath (f.getX() + a, f.getY()); q.lineTo (f.getRight() - b, f.getY()); q.cubicTo (f.getRight() - b * k, f.getY(), f.getRight(), f.getY() + b * k, f.getRight(), f.getY() + b); q.lineTo (f.getRight(), f.getBottom() - c); q.cubicTo (f.getRight(), f.getBottom() - c * k, f.getRight() - c * k, f.getBottom(), f.getRight() - c, f.getBottom());
    q.lineTo (f.getX() + d, f.getBottom()); q.cubicTo (f.getX() + d * k, f.getBottom(), f.getX(), f.getBottom() - d * k, f.getX(), f.getBottom() - d); q.lineTo (f.getX(), f.getY() + a); q.cubicTo (f.getX(), f.getY() + a * k, f.getX() + a * k, f.getY(), f.getX() + a, f.getY()); q.closeSubPath(); return q;
}
void ring (Graphics& g, Rect r, float radius, float width, Colour c) { g.setColour (c); g.drawRoundedRectangle (r.reduced (width * 0.5f), std::max (0.0f, radius - width * 0.5f), width); }

//==============================================================================
namespace
{
struct Noise2
{
    explicit Noise2 (int seed)
    {
        Random r (seed * 7919 + 17);
        for (int i = 0; i < 256; ++i) { perm[i] = (uint8) i; const float a = r.nextFloat() * MathConstants<float>::twoPi; gx[i] = std::cos (a); gy[i] = std::sin (a); }
        for (int i = 255; i > 0; --i) std::swap (perm[i], perm[r.nextInt (i + 1)]);
    }
    float at (float x, float y) const
    {
        const int ix = (int) std::floor (x), iy = (int) std::floor (y);
        const float fx = x - (float) ix, fy = y - (float) iy, sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
        auto grad = [&] (int a, int b) { const int h = perm[(perm[(ix + a) & 255] + iy + b) & 255]; return gx[h] * (fx - (float) a) + gy[h] * (fy - (float) b); };
        return jmap (sy, jmap (sx, grad (0, 0), grad (1, 0)), jmap (sx, grad (0, 1), grad (1, 1)));
    }
    uint8 perm[256]; float gx[256], gy[256];
};
}

void grain (Image& img, float scale, Rect area, const Grain& k)
{
    const Noise2 noise (k.seed);
    Image::BitmapData d (img, Image::BitmapData::readWrite);
    const int x0 = jmax (0, roundToInt (area.getX() * scale)), x1 = jmin (d.width, roundToInt (area.getRight() * scale));
    const int y0 = jmax (0, roundToInt (area.getY() * scale)), y1 = jmin (d.height, roundToInt (area.getBottom() * scale));
    const float s = k.grey;
    float table[256];                                   // le gris du grain est constant : le mélange ne dépend que du fond
    for (int i = 0; i < 256; ++i)
    {
        const float b = (float) i / 255.0f;
        float m = b * s;
        if (k.blend == Blend::overlay) m = b <= 0.5f ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
        if (k.blend == Blend::softLight)
            m = s <= 0.5f ? b - (1 - 2 * s) * b * (1 - b) : b + (2 * s - 1) * ((b <= 0.25f ? ((16 * b - 12) * b + 4) * b : std::sqrt (b)) - b);
        table[i] = (m - b) * 255.0f * k.opacity;
    }
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            const float u = (float) x / scale, v = (float) y / scale;
            float sum = 0, f = 1;
            for (int o = 0; o < k.octaves; ++o, f *= 2) sum += noise.at (u * k.fx * f + 13.7f * (float) o, v * k.fy * f + 5.3f * (float) o) / f;
            const float a = jlimit (0.0f, 1.0f, k.gain * (0.5f + 0.5f * sum * 1.5f) + k.offset);
            auto* p = (PixelARGB*) d.getPixelPointer (x, y);
            auto mix = [&] (uint8 c) { return (uint8) jlimit (0, 255, roundToInt ((float) c + table[c] * a)); };
            p->setARGB (p->getAlpha(), mix (p->getRed()), mix (p->getGreen()), mix (p->getBlue()));
        }
}

//==============================================================================
namespace
{
/** Polices et logo. Ils vivent tant qu'une fenêtre est ouverte : en variable statique, ils seraient détruits au
    déchargement de la DLL, trop tard pour le moteur de texte de Windows. */
struct Assets
{
    Typeface::Ptr t[4] {
        Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf, BinaryData::InterBold_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::InterExtraBold_ttf, BinaryData::InterExtraBold_ttfSize) };
    struct Kept { Image image; uint32 used = 0; };
    std::map<String, Kept> kept; uint32 clock = 0; size_t pixels = 0;

    Image recall (const String& key) { const auto i = kept.find (key); if (i == kept.end()) return {}; i->second.used = ++clock; return i->second.image; }
    Image keep (const String& key, const Image& in)
    {
        const auto size = [] (const Image& i) { return (size_t) i.getWidth() * (size_t) i.getHeight(); };
        Image im = inMemory ? in : NativeImageType().convert (in); pixels += size (im); if (auto& k = kept[key]; k.image.isValid()) pixels -= size (k.image); kept[key] = { im, ++clock };
        while (pixels > 40000000 && kept.size() > 1)                     // au-delà, la plus anciennement servie s'en va
        {
            auto old = kept.begin(); for (auto i = kept.begin(); i != kept.end(); ++i) if (i->second.used < old->second.used) old = i;
            pixels -= size (old->second.image); kept.erase (old);
        }
        return im;
    }
};
}
std::shared_ptr<void> holdAssets() { return std::make_shared<SharedResourcePointer<Assets>>(); }
bool inMemory = false;
static String keyed (const String& key, float scale) { return key + (inMemory ? "#" : "@") + String (scale, 2); }
Image recall (const String& key, float scale) { SharedResourcePointer<Assets> a; return a->recall (keyed (key, scale)); }
Image keep (const String& key, float scale, const Image& i) { SharedResourcePointer<Assets> a; return a->keep (keyed (key, scale), i); }
float density (const Component& c) { const auto* p = c.getPeer(); return Component::getApproximateScaleFactorForComponent (&c) * (p != nullptr ? (float) p->getPlatformScaleFactor() : 1.0f); }
static Typeface::Ptr load (Weight w) { SharedResourcePointer<Assets> a; return a->t[(int) w]; }

Font font (float px, Weight w, float spacing, bool italic)
{
    Font f (FontOptions (load (w)).withPointHeight (px));
    if (italic) f.setItalic (true);
    if (spacing != 0.0f) f.setExtraKerningFactor (spacing * px / f.getHeight());    // JUCE compte l'espacement en hauteur de ligne
    return f;
}
Font display (float px, float spacing) { auto f = font (px, Weight::semibold, spacing); f.setHorizontalScale (1.12f); return f; }

void text (Graphics& g, const String& t, Rect r, const Font& f, Colour c, Justification j) { const auto s = onirique::lang::tr (t); g.setFont (s != t ? f.withHeight (f.getHeight() * onirique::lang::squeeze (GlyphArrangement::getStringWidth (f, s), r.getWidth())) : f); g.setColour (c); g.drawText (s, r, j, false); }

void glowText (Graphics& g, const String& t, Rect r, const Font& f, Colour c, Colour glow, float blur, Justification j)
{
    GlyphArrangement ga;
    ga.addLineOfText (f, t, 0, 0);
    auto b = ga.getBoundingBox (0, -1, true);
    const float x = j.testFlags (Justification::left) ? r.getX() : j.testFlags (Justification::right) ? r.getRight() - b.getWidth() : r.getCentreX() - b.getWidth() * 0.5f;
    Path p;
    ga.createPath (p);
    p.applyTransform (AffineTransform::translation (x - b.getX(), r.getCentreY() - b.getCentreY()));
    blurred (g, p, blur * 0.5f, glow);
    g.setColour (c);
    g.fillPath (p);
}

//==============================================================================
Image canvas (float w, float h, float scale, const std::function<void (Graphics&)>& paint)
{
    Image img (Image::ARGB, jmax (1, (int) std::ceil (w * scale)), jmax (1, (int) std::ceil (h * scale)), true, SoftwareImageType());
    Graphics g (img);
    g.addTransform (AffineTransform::scale (scale));
    paint (g);
    return img;
}
void draw (Graphics& g, const Image& img, Pt at, float scale, float alpha)
{
    if (img.isNull() || alpha <= 0.0f) return;
    g.setOpacity (alpha);
    g.drawImageTransformed (img, AffineTransform::scale (1.0f / scale).translated (at));
}

void logo (Graphics& g, Rect r, Colour c)
{
    const float k = std::min (r.getWidth() / 926.0f, r.getHeight() / 838.0f); const bool small = 926.0f * k * scaleOf (g) < 150.0f;
    Path p; p.setUsingNonZeroWinding (false);
    for (const short* d = small ? logoSmall : logoFine; *d > 0;)
    {
        const int n = *d++; for (int i = 0; i < n; ++i, d += 2) { const Pt q ((float) d[0] * 0.05f, (float) d[1] * 0.05f); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); }
        p.closeSubPath();
    }
    g.setColour (c); g.fillPath (p, AffineTransform::scale (k).translated (r.getCentreX() - 463.0f * k, r.getCentreY() - 419.0f * k));
}

void screw (Graphics& g, Pt p, float d, float deg, int style)
{
    const Rect r (p.x, p.y, d, d);
    const float rad = d * 0.5f;
    if (style == 1)                                     // chromée, sur rondelle (OS-P1)
    {
        shadow (g, r, rad, 0, 3, 4, 3, black (0.35f));
        g.setColour (black (0.4f)); g.fillEllipse (r.expanded (3.5f));
        g.setColour (hex (0x8f999f)); g.fillEllipse (r.expanded (2.5f));
        fill (g, r, rad, ellipse (r.getRelativePoint (0.35f, 0.3f), d * 0.95f, d * 0.95f, { { 0, hex (0xffffff) }, { 0.6f, hex (0xaeb2b5) }, { 1, hex (0x6b6e71) } }));
    }
    else if (style == 0)                                // noire (1176, 2A)
    {
        g.setColour (white (0.4f)); g.fillEllipse (r.expanded (2).translated (0, 1));
        g.setColour (black (0.35f)); g.fillEllipse (r.expanded (2));
        fill (g, r, rad, ellipse (r.getRelativePoint (0.35f, 0.3f), d * 0.95f, d * 0.95f, { { 0, hex (0x626265) }, { 0.6f, hex (0x1d1d1f) }, { 1, hex (0x070708) } }));
        insetShadow (g, r, rad, 0, 1, 1, 0, white (0.3f));
    }
    else                                                // petite, anodisée (AIR)
    {
        g.setColour (white (0.08f)); g.fillEllipse (r.translated (0, 1));
        fill (g, r, rad, ellipse (r.getRelativePoint (0.4f, 0.35f), d * 0.9f, d * 0.9f, { { 0, hex (0x555865) }, { 1, hex (0x1a1b20) } }));
        ring (g, r, rad, 1, black (0.6f));
        return;
    }
    Path slot;
    slot.addRectangle (-rad, -d * 0.09f, d, d * 0.18f);
    slot.addRectangle (-d * 0.09f, -rad, d * 0.18f, d);
    Graphics::ScopedSaveState ss (g);
    Path clip; clip.addEllipse (r); g.reduceClipRegion (clip);
    g.setColour (style == 1 ? hex (0x1e1e1e, 0.9f) : black (0.95f));
    g.fillPath (slot, AffineTransform::rotation (degreesToRadians (deg)).translated (r.getCentre()));
}
} // namespace css
