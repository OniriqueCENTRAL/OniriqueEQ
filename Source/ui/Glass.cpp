#include "View.h"
#include "../Engine/Fft.h"

/*  LE VERRE des petites fenêtres. Ce qu'il y a derrière est repeint en petit (un tiers de la taille suffit : on le floute), puis :
    au centre un flou profond, vers l'arête un flou léger et une loupe qui tire l'image du dehors, comme l'épaisseur d'un verre
    bombé. Par-dessus, une teinte sombre pour lire les textes, et la lumière sur l'arête.

    « Glass opacity » (réglages) va de ce verre, à 0 (le départ), à une vitre unie à 1 : même forme, même arête, plus rien ne passe au
    travers. À 1, l'arrière n'est plus ni repeint ni flouté : la vitre ne coûte presque rien.

    Ce travail se fait au rythme du regard, pas de l'écran : l'arrière est repeint 30 fois par seconde au plus, pour toutes les
    vitres ensemble, et une seule vitre est refaite par image. Une vitre qui bouge garde son reflet le temps d'une image ou deux. */
namespace onirique::view
{
static constexpr float kSmall = 1.0f / 3.0f;

/** Repeint ce qui se trouve derrière `need`. depth 0 : le graphe ; 1 : avec l'en-tête et la fiche ; 2 et plus : avec les menus ouverts avant. */
const juce::Image& View::behind (Rect need, int depth)
{
    if ((int) backs.size() <= depth) backs.resize ((size_t) depth + 1); auto& b = backs[(size_t) depth]; const int w = juce::jmax (1, (int) std::ceil (at.w * kSmall)), h = juce::jmax (1, (int) std::ceil (at.h * kSmall));
    if (b.image.getWidth() != w || b.image.getHeight() != h) { b.image = juce::Image (juce::Image::RGB, w, h, true, juce::SoftwareImageType()); b.done = b.last = {}; }
    need = need.getIntersection ({ 0, 0, at.w, at.h }); if (clock - b.made < (depth > 0 ? 0.045 : 0.030) * calm && clock >= b.made && b.done.contains (need)) return b.image;
    // on peint aussi ce que les autres vitres ont demandé la dernière fois : une seule fois pour toutes
    if (clock != b.made) { b.last = b.asked; b.asked = {}; } b.asked = b.asked.isEmpty() ? need : b.asked.getUnion (need); const Rect wide = b.last.isEmpty() ? b.asked : b.asked.getUnion (b.last);
    const auto area = (wide * kSmall).getSmallestIntegerContainer(); G g (b.image); g.reduceClipRegion (area); g.addTransform (juce::AffineTransform::scale (kSmall));
    const float was = dt; const auto count = zones.size(); const int pop = popAt; mirrored = true; const bool memory = css::inMemory; css::inMemory = true; dt = 0;
    paintGraph (g); if (depth > 0) { paintFocus (g); paintHeader (g); paintCard (g); } if (depth > 1) paintPops (g, depth - 1);
    mirrored = false; css::inMemory = memory; dt = was; zones.resize (count); popAt = pop; b.done = wide; b.made = clock; return b.image;
}

/** Une moyenne glissante dans chaque sens, quatre nombres (un pixel) à la fois ; trois passages valent un flou gaussien. */
static void soften (std::vector<float>& v, std::vector<float>& spare, int w, int h, int radius, int passes)
{
    if (radius < 1 || w < 2 || h < 2) return; std::vector<float> heads; spare.resize (v.size()); const auto k = Four::all (1.0f / (float) (2 * radius + 1)); const size_t row = (size_t) w * 4;
    for (int q = 0; q < passes; ++q)
    {
        for (int y = 0; y < h; ++y)
        {
            const float* a = v.data() + (size_t) y * row; float* o = spare.data() + (size_t) y * row; auto px = [&] (int i) { return Four::load (a + 4 * juce::jlimit (0, w - 1, i)); };
            auto sum = Four::all (0); for (int i = -radius; i <= radius; ++i) sum = sum + px (i); for (int i = 0; i < w; ++i) { (sum * k).store (o + 4 * i); sum = sum + (px (i + radius + 1) - px (i - radius)); }
        }
        auto& total = heads; total.assign (row, 0.0f); auto line = [&] (int y) { return spare.data() + (size_t) juce::jlimit (0, h - 1, y) * row; };
        for (int i = -radius; i <= radius; ++i) { const float* a = line (i); for (size_t x = 0; x < row; x += 4) (Four::load (&total[x]) + Four::load (a + x)).store (&total[x]); }
        for (int y = 0; y < h; ++y)
        {
            float* o = v.data() + (size_t) y * row; const float *in = line (y + radius + 1), *out = line (y - radius);
            for (size_t x = 0; x < row; x += 4) { const auto t = Four::load (&total[x]); (t * k).store (o + x); (t + (Four::load (in + x) - Four::load (out + x))).store (&total[x]); }
        }
    }
}

void View::glass (G& g, Rect r, float radius, Colour tint, float colour, int depth, float dark)
{
    const auto night = hex (0x090a0f); const float shade = juce::jlimit (0.0f, 1.0f, prefs.shade);
    if (mirrored) { fill (g, r, radius, linear (r, 180, { { 0, mix (night, tint, 0.30f * colour * (1 - 0.7f * shade)).withAlpha (0.88f) }, { 1, night.withAlpha (0.90f) } })); return; }
    // les vitres se reconnaissent à leur ordre et à leur taille : celle qu'on déplace reste la même
    const int order = paneTurn++; const double life = (depth > 0 ? 0.045 : 0.030) * calm; Pane* pane = nullptr; for (auto& q : panes) if (q.depth == depth && q.order == order && std::abs (q.r.getWidth() - r.getWidth()) < 0.5f && std::abs (q.r.getHeight() - r.getHeight()) < 0.5f) pane = &q;
    if (pane == nullptr) { panes.erase (std::remove_if (panes.begin(), panes.end(), [this] (const Pane& q) { return frames - q.seen > 8; }), panes.end()); panes.push_back ({}); pane = &panes.back(); pane->depth = depth; pane->order = order; }
    double oldest = 0; for (auto& q : panes) if (&q != pane && frames - q.seen < 2) oldest = juce::jmax (oldest, clock - q.made);
    const double age = clock - pane->made; const float solid = juce::jlimit (0.0f, 1.0f, prefs.glass); const bool full = solid > 0.995f, turn = ! full && (age < 0 || (age >= life && age >= oldest)) && lastPane != frames; pane->seen = frames; pane->r = r;
    if (pane->image.isNull() || turn || pane->tint != tint || std::abs (pane->colour - colour) > 0.01f || pane->dark != dark || pane->solid != solid || pane->shade != shade)
    {
        lastPane = frames; pane->made = clock; pane->tint = tint; pane->colour = colour; pane->dark = dark; pane->solid = solid; pane->shade = shade;
        const float margin = 30; auto image = full ? juce::Image() : behind (r.expanded (margin), depth); const int W = full ? 1 << 20 : image.getWidth(), H = full ? 1 << 20 : image.getHeight();
        // le morceau d'image utile, en deux flous : léger pour l'arête, profond pour le centre
        const auto area = (r.expanded (margin) * kSmall).getSmallestIntegerContainer().getIntersection ({ 0, 0, W, H }); const int w = area.getWidth(), h = area.getHeight(); if (w < 4 || h < 4) return;
        if (! full) { near.resize ((size_t) (w * h * 4)); { const juce::Image::BitmapData d (image, area.getX(), area.getY(), w, h, juce::Image::BitmapData::readOnly); for (int y = 0; y < h; ++y) { float* o = near.data() + y * w * 4; for (int x = 0; x < w; ++x, o += 4) { const auto& c = *reinterpret_cast<const juce::PixelRGB*> (d.getPixelPointer (x, y)); o[0] = (float) c.getRed(); o[1] = (float) c.getGreen(); o[2] = (float) c.getBlue(); o[3] = 0; } } }
        soften (near, blend, w, h, 1, 1); far = near; soften (far, blend, w, h, 3, 3); }
        const int ow = juce::jmax (1, (int) std::ceil (r.getWidth() * kSmall)), oh = juce::jmax (1, (int) std::ceil (r.getHeight() * kSmall)); juce::Image out (juce::Image::RGB, ow, oh, false, juce::SoftwareImageType());
        {
            const juce::Image::BitmapData d (out, 0, 0, ow, oh, juce::Image::BitmapData::writeOnly); const float hw = r.getWidth() / 2, hh = r.getHeight() / 2, thick = juce::jmin (22.0f, hh * 0.6f), kx = r.getWidth() / (float) ow, ky = r.getHeight() / (float) oh;
            const float tints[4] { tint.getFloatRed() * 255, tint.getFloatGreen() * 255, tint.getFloatBlue() * 255, 0 }, nights[4] { prefs.night ? 11.0f : 9.0f, prefs.night ? 8.0f : 10.0f, prefs.night ? 10.0f : 15.0f, 0 }, walls[4] { prefs.night ? 25.0f : 17.0f, prefs.night ? 17.0f : 19.0f, prefs.night ? 20.0f : 27.0f, 0 }; const float deeps[4] { 5, prefs.night ? 4.0f : 5.0f, prefs.night ? 5.0f : 8.0f, 0 }; const auto tone = Four::load (tints), base = Four::load (nights), wall = Four::load (walls), vivid = Four::all (1.45f), abyss = Four::load (deeps);
            for (int y = 0; y < oh; ++y)
            {
                const float v = ((float) y + 0.5f) / (float) oh, top = 0.75f * colour * (0.30f * std::pow (1 - v, 1.6f) + 0.05f), py = ((float) y + 0.5f) * ky - hh, qy = std::abs (py) - (hh - radius), my = juce::jmax (0.0f, qy);
                for (int x = 0; x < ow; ++x)
                {
                    const float px = ((float) x + 0.5f) * kx - hw, qx = std::abs (px) - (hw - radius), mx = juce::jmax (0.0f, qx), len = std::sqrt (mx * mx + my * my), inside = radius - len - juce::jmin (0.0f, juce::jmax (qx, qy));
                    float nx = 0, ny = 0; if (len > 0.001f) { nx = mx / len; ny = my / len; } else if (qx > qy) nx = 1; else ny = 1; if (px < 0) nx = -nx; if (py < 0) ny = -ny;
                    const float t = juce::jlimit (0.0f, 1.0f, 1 - inside / thick), bend = t * t * t * 32, sx = juce::jlimit (0.0f, (float) w - 1.01f, (r.getCentreX() + px + nx * bend) * kSmall - (float) area.getX() - 0.5f), sy = juce::jlimit (0.0f, (float) h - 1.01f, (r.getCentreY() + py + ny * bend) * kSmall - (float) area.getY() - 0.5f);
                    const int ix = (int) sx, iy = (int) sy; const auto fx = Four::all (sx - (float) ix), fy = Four::all (sy - (float) iy);
                    const auto take = [&] (const std::vector<float>& from) { const float *a = from.data() + (iy * w + ix) * 4, *b = a + w * 4; const auto u = Four::load (a), m = Four::load (b), up = u + fx * (Four::load (a + 4) - u), low = m + fx * (Four::load (b + 4) - m); return up + fy * (low - up); };
                    auto c = full ? wall : take (far); const float edge = juce::jmin (1.0f, t * 1.5f); if (edge > 0 && ! full) c = c + Four::all (edge) * (take (near) - c);
                    // plus vif, plus lumineux vers l'arête ; teinté par la bande vers le haut ; assombri au centre pour les textes
                    float q[4]; c.store (q); const float keep = (1 - dark) + dark * 0.55f * t * t; const auto grey = Four::all (0.30f * q[0] + 0.59f * q[1] + 0.11f * q[2]);
                    auto o = (grey + vivid * (c - grey)) * Four::all (1.35f + 0.75f * t); o = base + Four::all (keep) * (o - base); o = o + Four::all (solid) * (wall - o); o = o + Four::all (top) * (tone - o) + Four::all (5.0f * t * t); o = o + Four::all (0.85f * shade) * (abyss - o); o.store (q);
                    auto byte = [] (float f) { return (juce::uint8) juce::jlimit (0.0f, 255.0f, f); }; reinterpret_cast<juce::PixelRGB*> (d.getPixelPointer (x, y))->setARGB (255, byte (q[0]), byte (q[1]), byte (q[2]));
                }
            }
        }
        pane->image = css::inMemory ? out : juce::NativeImageType().convert (out);
    }
    const auto& out = pane->image; const int ow = out.getWidth(), oh = out.getHeight();
    const auto shape2 = rounded (r, radius); g.setFillType (juce::FillType (out, juce::AffineTransform::scale (r.getWidth() / (float) ow, r.getHeight() / (float) oh).translated (r.getX(), r.getY()))); g.setImageResamplingQuality (G::highResamplingQuality); g.fillPath (shape2);

    // la lumière : un voile en haut, une arête vive en haut à gauche et en bas à droite, un filet intérieur
    const Rect sheen (r.getX(), r.getY(), r.getWidth(), juce::jmin (r.getHeight(), 54.0f)); g.setGradientFill (linear (sheen, 180, { { 0, white (0.075f) }, { 0.35f, white (0.025f) }, { 1, white (0) } })); g.fillPath (shape2);
    g.setGradientFill (linear (r, 135, { { 0, white (0.16f) }, { 0.22f, white (0.03f) }, { 0.75f, white (0.015f) }, { 1, white (0.10f) } })); g.strokePath (rounded (r.reduced (1.5f), radius - 1.5f), juce::PathStrokeType (3.0f));
    const auto rim = tint.interpolatedWith (Colours::white, 0.35f); const float a = 0.35f + 0.65f * colour; g.setGradientFill (linear (r, 135, { { 0, Colours::white.withAlpha (0.62f) }, { 0.16f, rim.withAlpha (0.55f * a) }, { 0.45f, rim.withAlpha (0.20f * a) }, { 0.80f, rim.withAlpha (0.22f * a) }, { 1, Colours::white.withAlpha (0.42f) } })); g.strokePath (rounded (r.reduced (0.5f), radius - 0.5f), juce::PathStrokeType (1.0f));
}

//==============================================================================
//  L'ACTIVATION, dans le même verre
void View::checkLicence()
{
    const auto was = licence.state; licence = p.license.status(); const bool ok = licence.state == license::State::licensed; if (ok && was != licence.state && licenceSeen) for (size_t i = 0; i < pops.size(); ++i) if (pops[i].kind == pLicence) { close (i); break; }
    if (! licenceSeen && licence.state == license::State::unlicensed) { close(); open (pLicence, {}); } licenceSeen = true;
}
void View::paintLicencePill (G& g, float left, float right)
{
    const bool ok = licence.state == license::State::licensed, trial = licence.state == license::State::trial; const auto c = ok ? accent() : trial ? hex (ink::amber) : hex (0xff6b5e); const String t = ok ? String ("Activated") : trial ? juce::String::fromUTF8 ("Trial · ") + String (licence.daysLeft()) + (licence.daysLeft() == 1 ? " day" : " days") : licence.renewal ? String ("Renew license") : juce::String::fromUTF8 ("Demo · Activate");
    const float w = width (t, 9, Weight::semibold) + 34; Rect r (left, 10.5f, w, 23); if (r.getRight() > right) r.setPosition (focus != 0 || focusLayer != 0 ? 194.0f : 170.0f, 40); const float h = hoverOf ("licence"), loud = ok ? 0.0f : 1.0f; g.setColour (hex (0x0d1016, 0.85f)); g.fillRoundedRectangle (r, 11.5f); g.setColour (c.withAlpha (0.05f + 0.13f * loud + 0.07f * h)); g.fillRoundedRectangle (r, 11.5f); ring (g, r, 11.5f, 1, mix (white (0.11f + 0.10f * h), c.withAlpha (0.8f), loud));
    // l'étoile à quatre branches de la maison
    const Pt m (r.getX() + 14.5f, r.getCentreY()); const float s2 = 4.6f, k = s2 * 0.22f; juce::Path star; star.startNewSubPath (m.x, m.y - s2); star.quadraticTo (m.x + k, m.y - k, m.x + s2, m.y); star.quadraticTo (m.x + k, m.y + k, m.x, m.y + s2); star.quadraticTo (m.x - k, m.y + k, m.x - s2, m.y); star.quadraticTo (m.x - k, m.y - k, m.x, m.y - s2); star.closeSubPath(); g.setColour (c.withAlpha (0.16f)); g.fillEllipse (box (m.x, m.y, 14, 14)); g.setColour (c.brighter (0.25f)); g.fillPath (star);
    say (g, t, r.withTrimmedLeft (23).withTrimmedRight (11), 9, ink::text (0.66f + 0.3f * juce::jmax (h, loud)), J::centred, Weight::semibold); zone ("licence", r).onClick ([this] { if (showing (pLicence)) close(); else { close(); open (pLicence, {}); } });
}
void View::popLicence (G& g)
{
    veil ((size_t) popAt); g.setColour (hex (0x05060a, 0.55f)); g.fillRect (0.0f, 0.0f, at.w, at.h); const bool ok = licence.state == license::State::licensed, trial = licence.state == license::State::trial, late = ! ok && ! trial && licence.renewal; const auto c = ok ? accent() : trial ? hex (ink::amber) : hex (0xff6b5e); const float w = 500, h = 286; const Rect r = panel (g, "licencepanel", box (at.w / 2, at.h / 2, w, h), c, 22); const float x = r.getX() + 34, in = w - 68; auto Y = [&] (float d) { return r.getY() + d; };
    g.setColour (c.withAlpha (0.12f)); g.fillEllipse (box (r.getRight() - 62, Y (60), 64, 64)); css::logo (g, box (r.getRight() - 62, Y (60), 42, 38), Colours::white);
    say (g, ok ? "LICENSE" : trial ? "FREE TRIAL" : late ? "LICENSE TO RENEW" : "DEMO MODE", { x, Y (32), 250, 14 }, 9, c.brighter (0.2f), J::centredLeft, Weight::bold, 0.16f); const int days = licence.daysLeft(); say (g, ok ? String ("ONIRIQUE EQ is activated") : trial ? String (days) + (days == 1 ? " day left" : " days left") : late ? String ("Open ONIRIQUE CENTRAL") : String ("Activation required"), { x, Y (50), 340, 30 }, 21, Colours::white, J::centredLeft, Weight::bold);
    const String who = licence.email.isNotEmpty() ? lang::tr (" on the account ") + licence.email : String(); String body;
    if (ok) body = lang::tr ("Activated on this computer") + who + ".\n\n" + (licence.expiresAt > 0 ? lang::tr ("Subscription license: ONIRIQUE CENTRAL renews it at each launch while the subscription runs.") + "\n\n" : "") + lang::tr ("Your licenses and activated computers are managed in ONIRIQUE CENTRAL.");
    else if (trial) body = lang::tr ("The trial is running") + who + "." + "\n\n" + lang::tr ("Everything works in real time. Exports are replaced by white noise until the plugin is purchased.") + "\n\n" + lang::tr ("Buy it on onirique.store or in ONIRIQUE CENTRAL: it is recognised here within seconds.");
    else if (late) body = lang::tr ("ONIRIQUE EQ is yours") + who + lang::tr (", but its license has not been renewed for more than 90 days.") + "\n\n" + lang::tr ("Open ONIRIQUE CENTRAL with an internet connection: it renews your licenses within seconds. Offline, a license stays valid for 90 days after each renewal.");
    else body = lang::tr ("ONIRIQUE EQ is not activated on this computer.") + "\n\n" + lang::tr ("Without a license it works in real time, but every export is replaced by white noise.") + "\n\n" + lang::tr ("Open ONIRIQUE CENTRAL, sign in, then activate the plugin or start its free 7-day trial. It is recognised here within seconds.");
    { juce::AttributedString s2; s2.setJustification (J::topLeft); s2.setLineSpacing (3); s2.append (body, font (lang::french ? 10.4f : 11.2f, Weight::medium), ink::text (0.70f)); s2.draw (g, { x, Y (96), in, 124 }); }
    const float y = r.getBottom() - 56; pill (g, "licOpen", { x, y, 178, 30 }, "Open ONIRIQUE CENTRAL", c, true, [] { license::core::openCentral(); }, 10.2f); pill (g, "licCheck", { x + 188, y, 100, 30 }, "Check again", c, false, [this] { p.license.refresh(); checkLicence(); }, 10.2f); pill (g, "licClose", { x + 298, y, ok || trial ? 84.0f : 134.0f, 30 }, ok || trial ? "Close" : "Continue in demo", c, false, [this] { close(); }, 10.2f);
}
} // namespace onirique::view
