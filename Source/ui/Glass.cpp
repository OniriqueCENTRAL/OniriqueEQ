#include "View.h"
#include "../Engine/Fft.h"

/*  LE VERRE des petites fenêtres, comme celui d'un iPhone : on voit net au travers, juste assombri pour lire les textes. Près du
    bord, l'épaisseur du verre agit comme une loupe : ce qui est derrière y revient à l'envers, resserré et plus lumineux, avec un
    léger décalage des couleurs. Aucun trait autour : c'est cette image retournée qui dessine le bord.

    « Glass opacity » (réglages) va de ce verre, à 0 (le départ), à une vitre unie à 1 : même forme, même arête, plus rien ne passe au
    travers. À 1, l'arrière n'est plus ni repeint ni flouté : la vitre ne coûte presque rien.

    Ce travail se fait au rythme du regard, pas de l'écran : l'arrière est repeint 30 fois par seconde au plus, pour toutes les
    vitres ensemble, et une seule vitre est refaite par image. Une vitre qui bouge garde son reflet le temps d'une image ou deux. */
namespace onirique::view
{
static constexpr float kSmall = 1.0f;     // l'arrière à la taille de l'écran : le verre ne floute presque pas, un arrière en petit se verrait

/** Le rythme du reflet. Un menu ouvert : c'est lui qu'on regarde, et il couvre une grande surface ; les reflets vont moins vite. */
static double pace (int depth, bool quiet) { return depth > 0 ? 0.080 : quiet ? 0.030 : 0.100; }

/** Repeint ce qui se trouve derrière `need`. depth 0 : le graphe ; 1 : avec l'en-tête et la fiche ; 2 et plus : avec les menus ouverts avant. */
const juce::Image& View::behind (Rect need, int depth)
{
    if ((int) backs.size() <= depth) backs.resize ((size_t) depth + 1); auto& b = backs[(size_t) depth]; const int w = juce::jmax (1, (int) std::ceil (at.w * kSmall)), h = juce::jmax (1, (int) std::ceil (at.h * kSmall));
    if (b.image.getWidth() != w || b.image.getHeight() != h) { b.image = juce::Image (juce::Image::RGB, w, h, true, juce::SoftwareImageType()); b.done = b.last = {}; }
    need = need.getIntersection ({ 0, 0, at.w, at.h }); if (clock - b.made < pace (depth, pops.empty()) * calm && clock >= b.made && b.done.contains (need)) return b.image;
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
    const int order = paneTurn++; const double life = pace (depth, pops.empty()) * calm; Pane* pane = nullptr; for (auto& q : panes) if (q.depth == depth && q.order == order && std::abs (q.r.getWidth() - r.getWidth()) < 0.5f && std::abs (q.r.getHeight() - r.getHeight()) < 0.5f) pane = &q;
    if (pane == nullptr) { panes.erase (std::remove_if (panes.begin(), panes.end(), [this] (const Pane& q) { return frames - q.seen > 8; }), panes.end()); panes.push_back ({}); pane = &panes.back(); pane->depth = depth; pane->order = order; }
    double oldest = 0; for (auto& q : panes) if (&q != pane && frames - q.seen < 2) oldest = juce::jmax (oldest, clock - q.made);
    const double age = clock - pane->made; const float solid = juce::jlimit (0.0f, 1.0f, prefs.glass); const bool full = solid > 0.995f, turn = ! full && (age < 0 || (age >= life && age >= oldest)) && lastPane != frames; pane->seen = frames; pane->r = r;
    if (pane->image.isNull() || turn || pane->tint != tint || std::abs (pane->colour - colour) > 0.01f || pane->dark != dark || pane->solid != solid || pane->shade != shade)
    {
        lastPane = frames; pane->made = clock; pane->tint = tint; pane->colour = colour; pane->dark = dark; pane->solid = solid; pane->shade = shade;
        const float margin = 6; auto image = full ? juce::Image() : behind (r.expanded (margin), depth); const int W = full ? 1 << 20 : image.getWidth(), H = full ? 1 << 20 : image.getHeight();
        const auto area = (r.expanded (margin) * kSmall).getSmallestIntegerContainer().getIntersection ({ 0, 0, W, H }); const int w = area.getWidth(), h = area.getHeight(); if (w < 4 || h < 4) return;
        if (! full)
        {
            near.resize ((size_t) (w * h * 4)); const juce::Image::BitmapData d (image, area.getX(), area.getY(), w, h, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < h; ++y) { float* o = near.data() + y * w * 4; for (int x = 0; x < w; ++x, o += 4) { const auto& c = *reinterpret_cast<const juce::PixelRGB*> (d.getPixelPointer (x, y)); o[0] = (float) c.getRed(); o[1] = (float) c.getGreen(); o[2] = (float) c.getBlue(); o[3] = 0; } }
            far = near; soften (far, blend, w, h, 1, 1);      // au centre, à peine adouci : les textes posés dessus restent lisibles
        }
        const float fine = depth > 0 ? 0.5f : 1.0f;      // un menu est grand et plus sombre : calculé à moitié, la différence ne se voit pas
        const int ow = juce::jmax (1, (int) std::ceil (r.getWidth() * fine)), oh = juce::jmax (1, (int) std::ceil (r.getHeight() * fine)); juce::Image out (juce::Image::RGB, ow, oh, false, juce::SoftwareImageType());
        {
            const juce::Image::BitmapData d (out, 0, 0, ow, oh, juce::Image::BitmapData::writeOnly); const float hw = r.getWidth() / 2, hh = r.getHeight() / 2, kx = r.getWidth() / (float) ow, ky = r.getHeight() / (float) oh;
            // l'épaisseur du bord, et de combien il va chercher l'image vers l'intérieur : plus loin que l'épaisseur, donc à l'envers
            const float thick = juce::jmin (19.0f, hh * 0.42f), pull = juce::jmin (52.0f, hh * 1.05f), round = juce::jmin (juce::jmin (hw, hh), juce::jmax (radius, thick + 5));
            const float tints[4] { tint.getFloatRed() * 255, tint.getFloatGreen() * 255, tint.getFloatBlue() * 255, 0 }, walls[4] { prefs.night ? 25.0f : 17.0f, prefs.night ? 17.0f : 19.0f, prefs.night ? 20.0f : 27.0f, 0 };
            const auto tone = Four::load (tints), wall = Four::load (walls); const float through = juce::jmap (shade, 0.60f, 0.30f) * (1 - 0.45f * juce::jmax (0.0f, dark - 0.5f) * 2), gleam = juce::jmap (shade, 0.75f, 0.62f);
            const auto take = [&] (const std::vector<float>& from, float X, float Y)
            {
                const float sx = juce::jlimit (0.0f, (float) w - 1.01f, X * kSmall - (float) area.getX() - 0.5f), sy = juce::jlimit (0.0f, (float) h - 1.01f, Y * kSmall - (float) area.getY() - 0.5f); const int ix = (int) sx, iy = (int) sy; const auto fx = Four::all (sx - (float) ix), fy = Four::all (sy - (float) iy);
                const float *p = from.data() + (iy * w + ix) * 4, *q = p + w * 4; const auto u = Four::load (p), m = Four::load (q), up = u + fx * (Four::load (p + 4) - u), low = m + fx * (Four::load (q + 4) - m); return up + fy * (low - up);
            };
            for (int y = 0; y < oh; ++y)
            {
                const float v = ((float) y + 0.5f) / (float) oh, py = ((float) y + 0.5f) * ky - hh, qy = std::abs (py) - (hh - round), my = juce::jmax (0.0f, qy);
                const float wash = 0.10f * colour * (1 - 0.6f * shade) * (1 - v), fall = 0.80f + 0.20f * v;       // un soupçon de la couleur de la bande ; le haut plus sombre, comme un verre éclairé par en dessous
                for (int x = 0; x < ow; ++x)
                {
                    const float px = ((float) x + 0.5f) * kx - hw, qx = std::abs (px) - (hw - round), mx = juce::jmax (0.0f, qx), len = std::sqrt (mx * mx + my * my), inside = round - len - juce::jmin (0.0f, juce::jmax (qx, qy));
                    const float X = r.getCentreX() + px, Y = r.getCentreY() + py, t = juce::jlimit (0.0f, 1.0f, 1 - inside / thick); auto c = wall; float light = through * fall;
                    if (! full)
                    {
                        if (t <= 0) c = Four::load (far.data() + (size_t) (juce::jlimit (0, h - 1, (int) (Y * kSmall) - area.getY()) * w + juce::jlimit (0, w - 1, (int) (X * kSmall) - area.getX())) * 4);
                        else
                        {
                            float nx = 0, ny = 0; if (len > 0.001f) { nx = mx / len; ny = my / len; } else if (qx > qy) nx = 1; else ny = 1; if (px < 0) nx = -nx; if (py < 0) ny = -ny;
                            const float s = t * t, bend = pull * s;
                            // l'image y est resserrée jusqu'à cinq fois : cinq lectures le long de la pente, sinon une ligne fine revient en pointillés ; le rouge un peu avant, le bleu un peu après
                            const float step = juce::jmax (0.35f, 0.34f * std::abs (1 - 2 * pull * t / thick) * juce::jmax (kx, ky)); float k5[5][4]; for (int k = 0; k < 5; ++k) { const float e = bend + (float) (k - 2) * step; take (near, X - nx * e, Y - ny * e).store (k5[k]); }
                            const float mean[4] { (k5[0][0] + 2 * k5[1][0] + 2 * k5[2][0] + k5[3][0]) / 6, (k5[0][1] + 2 * k5[1][1] + 3 * k5[2][1] + 2 * k5[3][1] + k5[4][1]) / 9, (k5[1][2] + 2 * k5[2][2] + 2 * k5[3][2] + k5[4][2]) / 6, 0 }; c = Four::load (mean);
                            const float mixing = juce::jmin (1.0f, t * 4); if (mixing < 1) { const auto soft = take (far, X - nx * bend, Y - ny * bend); c = soft + Four::all (mixing) * (c - soft); }
                            float m[4]; c.store (m); const float bright = juce::jlimit (0.0f, 1.0f, (juce::jmax (m[0], m[1], m[2]) - 70) / 110); light += gleam * bright * juce::jmin (1.0f, t * 2);
                        }
                    }
                    auto o = c * Four::all (light); if (! full && solid > 0) o = o + Four::all (solid) * (wall * Four::all (1 - 0.6f * shade) - o); if (full) o = wall * Four::all (1 - 0.6f * shade);
                    o = o + Four::all (wash) * (tone - o); float q[4]; o.store (q);
                    auto byte = [] (float f) { return (juce::uint8) juce::jlimit (0.0f, 255.0f, f + 0.5f); }; reinterpret_cast<juce::PixelRGB*> (d.getPixelPointer (x, y))->setARGB (255, byte (q[0]), byte (q[1]), byte (q[2]));
                }
            }
        }
        pane->image = css::inMemory ? out : juce::NativeImageType().convert (out);
    }
    const auto& out = pane->image; const int ow = out.getWidth(), oh = out.getHeight();
    const auto shape2 = rounded (r, radius); g.setFillType (juce::FillType (out, juce::AffineTransform::scale (r.getWidth() / (float) ow, r.getHeight() / (float) oh).translated (r.getX(), r.getY()))); g.setImageResamplingQuality (G::highResamplingQuality); g.fillPath (shape2);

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
