#include "Credits.h"
#include <juce_audio_processors/juce_audio_processors.h>

using namespace juce;
using namespace css;

namespace ui
{

static constexpr float markW = 340, markH = 308, centreY = 330;
static float ease (float x) { x = jlimit (0.0f, 1.0f, x); return x * x * (3 - 2 * x); }

//  Le générique : chaque ligne a son image, son ordonnée et son moment.
struct Line { float y, h, at; };
static const Line lines[5] { { 506, 70, 1.30f }, { 578, 30, 1.48f }, { 640, 96, 1.66f }, { 768, 66, 1.90f }, { 876, 30, 2.15f } };

/** L'opacité d'une image, adoucie : trois moyennes glissantes valent un flou gaussien, cent fois plus vite. */
static Image softer (const Image& in, int radius)
{
    const int w = in.getWidth(), h = in.getHeight(); std::vector<float> v ((size_t) (w * h)), line ((size_t) std::max (w, h)); { const Image::BitmapData d (in, Image::BitmapData::readOnly); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) v[(size_t) (y * w + x)] = (float) d.getPixelPointer (x, y)[PixelARGB::indexA]; }
    auto run = [&] (float* p, int n, int stride)
    {
        for (int i = 0; i < n; ++i) line[(size_t) i] = p[i * stride]; const auto at = [&] (int i) { return i >= 0 && i < n ? line[(size_t) i] : 0.0f; };
        float sum = 0; for (int i = -radius; i <= radius; ++i) sum += at (i); for (int i = 0; i < n; ++i) { p[i * stride] = sum / (float) (2 * radius + 1); sum += at (i + radius + 1) - at (i - radius); }
    };
    for (int pass = 0; pass < 3; ++pass) { for (int y = 0; y < h; ++y) run (v.data() + y * w, w, 1); for (int x = 0; x < w; ++x) run (v.data() + x, h, w); }
    Image out (Image::SingleChannel, w, h, true, SoftwareImageType()); const Image::BitmapData d (out, Image::BitmapData::writeOnly); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) *d.getPixelPointer (x, y) = (uint8) jlimit (0.0f, 255.0f, v[(size_t) (y * w + x)] + 0.5f); return out;
}

Credits::Credits (int w, int h, Colour tint) : glow (hex (0x8fe3ff)), violet (hex (0x7a5cff)), air (hex (0x24305c)), airFar (hex (0x141a36)), leaving { 1, 1 }, chosen (tint)
{
    if (! tint.isTransparent()) { glow = tint.interpolatedWith (juce::Colours::white, 0.42f); violet = tint; air = tint.withMultipliedSaturation (0.75f).withBrightness (0.33f); airFar = tint.withMultipliedSaturation (0.75f).withBrightness (0.18f); }   // la couleur choisie dans les réglages
    setSize (w, h); setVisible (false); setOpaque (true); setWantsKeyboardFocus (true); setMouseCursor (MouseCursor::PointingHandCursor); Random r (11);
    for (int i = 0; i < 150; ++i) stars.push_back ({ r.nextFloat() * MathConstants<float>::twoPi, 0.10f + 0.9f * std::sqrt (r.nextFloat()), r.nextFloat(), 0.6f + 1.3f * r.nextFloat() });
}
void Credits::open (const Image& behind, float density)
{
    // la fenêtre est opaque : le rack dessous ne se repeint plus, on fond simplement de sa photo vers le décor
    prepare (density); front = behind; time = 0; travel = 0; leaving.snap (0);
    const Image soft = front.rescaled (64, 40, Graphics::mediumResamplingQuality).rescaled (front.getWidth() / 4, front.getHeight() / 4, Graphics::highResamplingQuality);      // très flou : on devine le rack sans gêner le texte
    scene = Image (Image::RGB, front.getWidth(), front.getHeight(), false); { Graphics g (scene); g.fillAll (hex (0x050609)); g.setOpacity (0.20f); g.drawImage (soft, scene.getBounds().toFloat()); g.setOpacity (1); g.drawImage (veil, scene.getBounds().toFloat()); }
    setVisible (true); toFront (false); grabKeyboardFocus();
}
bool Credits::prepareStep (float density)
{
    if (std::abs (density - grain) > 0.001f) { grain = density; prepared = 0; } if (prepared >= 9) return false; const int now = prepared++;
    const float W = (float) getWidth(), H = (float) getHeight(), big = std::max (1.0f, grain) * 1.5f;      // le logo passe plus grand que sa taille finale : on garde de la définition
    if (now == 0) veil = canvas (W, H, grain, [&] (Graphics& g)
    {
        const Rect all (0, 0, W, H); fill (g, all, 0, ellipse ({ W / 2, centreY }, 760, 560, { { 0, air.withAlpha (0.80f) }, { 0.45f, airFar.withAlpha (0.55f) }, { 1, hex (0x050609, 0.0f) } }));
        fill (g, all, 0, ellipse ({ W * 0.24f, H * 0.95f }, 620, 420, { { 0, violet.withAlpha (0.15f) }, { 1, violet.withAlpha (0.0f) } })); fill (g, all, 0, ellipse ({ W * 0.80f, H * 0.90f }, 560, 380, { { 0, glow.withAlpha (0.09f) }, { 1, glow.withAlpha (0.0f) } }));
        fill (g, all, 0, ellipse ({ W / 2, H / 2 }, W * 0.75f, H * 0.80f, { { 0, black (0) }, { 0.6f, black (0) }, { 1, black (0.62f) } }));
    });
    if (now == 1) mark = (canvas (markW, markH, big, [this] (Graphics& g)
    {
        // de l'acier clair : une ombre, un liseré bleu dessous, la face en dégradé
        const Rect r (10, 8, markW - 20, markH - 16); logo (g, r.translated (0, 3), black (0.55f)); logo (g, r.translated (0, 1.2f), glow.withAlpha (0.75f)); logo (g, r, hex (0xf7fbff));
    }));
    if (now == 2) halo = (canvas (markW + 320, markH + 320, grain, [this] (Graphics& g)
    {
        const Rect r (170, 168, markW - 20, markH - 16); const float s = 0.5f; Image m = canvas (markW + 320, markH + 320, s, [&] (Graphics& q) { logo (q, r, Colours::white); });
        for (auto& k : { std::pair<float, float> { 30.0f, 0.60f }, { 11.0f, 0.75f } })
        {
            Image b = softer (m, k.first > 20 ? 7 : 2); g.setOpacity (k.second); g.setImageResamplingQuality (Graphics::highResamplingQuality);
            Image tinted (Image::ARGB, b.getWidth(), b.getHeight(), true); { Graphics q (tinted); q.setColour (k.first > 20 ? violet.interpolatedWith (glow, 0.45f) : glow); q.drawImageAt (b, 0, 0, true); } g.drawImageTransformed (tinted, AffineTransform::scale (1 / s));
        }
    }));
    if (now == 3) ring = (canvas (600, 600, 1.0f, [this] (Graphics& g) { for (int i = 0; i < 26; ++i) { const float q = (float) i / 25; g.setColour (glow.withAlpha (0.11f * std::pow (1 - std::abs (2 * q - 1), 2.0f))); g.drawEllipse (Rect (560, 560).withCentre ({ 300, 300 }).expanded (-40 + 46 * q), 3.0f); } }));

    const auto say = [&] (int i, const std::function<void (Graphics&, Rect)>& f) { if (now == 4 + i) words[i] = (canvas (W, lines[i].h, grain, [&] (Graphics& g) { f (g, { 0, 0, W, lines[i].h }); })); };
    say (0, [] (Graphics& g, Rect r) { css::text (g, "ONIRIQUE EQ", r, font (50, Weight::extrabold, 0.16f), Colours::white); });
    say (1, [this] (Graphics& g, Rect r) { css::text (g, "THE LIVING EQUALIZER", r, font (15, Weight::semibold, 0.42f), glow); });
    say (2, [] (Graphics& g, Rect r)
    {
        const auto f = font (17, Weight::medium, 0.005f); int i = 0;
        for (auto* t : { "Cut with intent, lift with feeling.", "Static, dynamic, spectral, split and pitch-tracked bands share one graph: shape the sound, let it react,", "and follow the note when it moves. Trust your ears, close your eyes, let the music lead." })
        { css::text (g, t, { r.getX(), r.getY() + 30.0f * (float) i, r.getWidth(), 28 }, i == 0 ? font (19, Weight::semibold, 0.005f) : f, i == 0 ? hex (0xf2f6ff) : hex (0xaeb6cc)); ++i; }
    });
    say (3, [] (Graphics& g, Rect r) { css::text (g, "DESIGN, DSP & DEVELOPMENT", r.withHeight (18), font (11, Weight::semibold, 0.26f), hex (0x7f88a3)); css::text (g, "NOVI", r.withTrimmedTop (20), font (36, Weight::extrabold, 0.20f), Colours::white); });
    say (4, [] (Graphics& g, Rect r) { css::text (g, String ("Version ") + JucePlugin_VersionString + String::fromUTF8 ("   \xc2\xb7   VST3   \xc2\xb7   ") + String (Time::getCompilationDate().getYear()), r, font (12.5f, Weight::medium, 0.06f), hex (0x8d96b0)); });
    return prepared < 9;
}
/** La taille apparente du logo : très loin, puis il fonce vers nous, dépasse un peu et se pose. */
float Credits::zoomAt (float now) const
{
    const float x = jlimit (0.0f, 1.0f, now / arrival), z = 1 + 26 * std::pow (1 - x, 2.6f), after = std::max (0.0f, now - arrival * 0.80f);
    return (1 / z) * (1 + 0.42f * std::exp (-5.2f * after) * std::sin (std::min (MathConstants<float>::pi, after * 5.2f)));
}
void Credits::tick (float dt)
{
    if (! isVisible()) return;
    dt = std::min (dt, 0.034f); time += dt * (time < 2.8f ? 1.6f : 1.0f);      // l'arrivée va vite : on ne fait pas attendre
    const float rush = std::exp (-std::pow (time / 0.75f, 2.0f)); travel += dt * (0.018f + 1.25f * rush); leaving.step (dt, 0.07f);
    if (leaving.target >= 1 && leaving.v >= 0.996f) { setVisible (false); scene = {}; front = {}; if (auto* p = getParentComponent()) p->repaint(); return; }
    repaint();
}
void Credits::paint (Graphics& g)
{
    const float W = (float) getWidth(), in = ease (time / 0.28f) * (1 - leaving.v), cx = W / 2; const Pt c (cx, centreY);
    g.setOpacity (1); if (in < 0.999f) draw (g, front, {}, grain, 1); else g.setColour (Colours::black); if (in > 0.001f) draw (g, scene, {}, grain, in);

    // les étoiles filent autour de nous, puis dérivent
    const float rush = std::exp (-std::pow (time / 0.75f, 2.0f));
    for (auto& s : stars)
    {
        const float d = std::fmod (s.depth + travel * (0.5f + 0.5f * s.reach), 1.0f), z = 1.05f - d, q = s.reach * 130 / z, tail = (6 + 420 * rush) * d * d, a = ease (d * 3) * ease ((1 - d) * 5) * in * (0.30f + 0.6f * rush); const float sn = std::sin (s.angle), cs = std::cos (s.angle);
        if (a < 0.01f || q > 1300) continue; g.setColour (glow.interpolatedWith (Colours::white, s.depth).withAlpha (a)); g.drawLine (cx + sn * q, centreY + cs * q, cx + sn * (q + tail + 1), centreY + cs * (q + tail + 1), s.size * (0.6f + d));
    }
    g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
    auto put = [&] (const Image& im, float density, float w, float h, float k, float a) { if (a < 0.004f || im.isNull()) return; g.setOpacity (jlimit (0.0f, 1.0f, a)); g.drawImageTransformed (im, AffineTransform::scale (k / density).translated (c.x - w * k / 2, c.y - h * k / 2)); };

    const float hit = time - arrival * 0.80f, z = zoomAt (time) * (1 + 0.5f * ease (leaving.v)), breath = 0.5f + 0.5f * std::sin (time * 1.3f);
    if (hit > 0) put (ring, 1.0f, 600, 600, 0.35f + 3.4f * (1 - std::exp (-2.2f * hit)), std::exp (-2.6f * hit) * 1.6f * in);
    const float flash = hit > 0 ? std::exp (-3.2f * hit) : ease (time / (arrival * 0.8f)); put (halo, grain, markW + 320, markH + 320, z * (1 + 0.10f * flash), (0.46f + 0.16f * breath + 0.5f * flash) * in);
    const float big = std::max (1.0f, grain) * 1.5f; if (time < arrival) for (int i = 4; i >= 1; --i) put (mark, big, markW, markH, zoomAt (std::max (0.0f, time - 0.018f * (float) i)), 0.13f * in);      // le filé
    put (mark, big, markW, markH, z, ease (time / 0.35f) * in);

    for (int i = 0; i < 5; ++i) { const float a = ease ((time - lines[i].at) / 0.55f); if (a > 0) draw (g, words[i], { 0, lines[i].y + 16 * (1 - a) }, grain, a * in); }
    const float bar = ease ((time - 1.75f) / 0.8f) * 180; g.setColour (glow.withAlpha (0.35f * in)); g.fillRect (cx - bar, 750.0f, bar * 2, 1.0f);
}
} // namespace ui
