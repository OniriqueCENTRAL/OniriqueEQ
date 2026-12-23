#include "View.h"

/*  LE VERRE des petites fenêtres, comme celui d'un iPhone : on voit bouger ce qui est derrière, adouci au centre pour que les textes
    se lisent. Près du bord, l'épaisseur du verre agit comme une loupe : l'image y revient à l'envers, resserrée et plus lumineuse.
    Aucun trait autour : c'est cette image retournée qui dessine le bord.

    LE VERRE N'EST JAMAIS EN RETARD. La fenêtre se peint par étages, chacun une seule fois par image : le graphe, puis les fiches, puis
    chaque menu ouvert. Une vitre lit l'étage du dessous, celui de l'image en cours : ce qu'on voit au travers et ce qu'on voit
    autour sont le même dessin. Rien n'est gardé d'une image à l'autre, sauf le voile (l'ombre et la teinte), qui ne bouge pas.
    Avec une carte graphique tout s'y passe ; sans elle, en mémoire. Un PC trop lent reçoit une vitre plus simple, jamais une vitre en retard.

    « Glass opacity » (réglages) va de ce verre, à 0 (le départ), à une vitre unie à 1 : même forme, plus rien ne passe au travers. */
namespace onirique::view
{
/** Vrai quand les images vivent en mémoire : un PC sans carte graphique, et le Mac, où dessiner cent petits morceaux coûte plus que remplir les pixels. La vitre se calcule alors point par point, sans dépasser la taille normale : tout y est doux. */
static bool byPixel() { return css::inMemory || (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Windows) == 0; }
/** Une image de travail, repeinte à chaque image. JUCE recopie d'ordinaire chaque image de la carte graphique en mémoire dès qu'on a dessiné dedans, et attend la carte : inutile ici, et c'est ce qui coûterait le plus. */
static juce::Image blank (int w, int h)
{
    if (css::inMemory) return { juce::Image::RGB, w, h, true, juce::SoftwareImageType() }; juce::Image im (juce::Image::RGB, w, h, true, juce::NativeImageType());
    if (auto data = im.getPixelData()) if (auto* backup = data->getBackupExtensions()) backup->setBackupEnabled (false); return im;
}
static void fitTo (juce::Image& im, float w, float h) { const int a = juce::jmax (1, (int) std::ceil (w - 0.01f)), b = juce::jmax (1, (int) std::ceil (h - 0.01f)); if (im.getWidth() != a || im.getHeight() != b) im = blank (a, b); }

static constexpr float kThick = 22, kPull = 1.7f;
/** La part de loupe à cet endroit (1 au bord, 0 au centre), sans cassure. */
static float lensAt (float t) { const float a = juce::jmin (1.0f, t * 1.5f); return a * a * (3 - 2 * a); }

/** Toute la fenêtre, étage par étage : 0 le graphe, 1 les fiches, puis un étage par menu ouvert. */
void View::paintStages (G& g)
{
    const auto stage = [this] (G& q, int s) { if (s == 0) paintGraph (q); else if (s == 1) paintCards (q); else paintPops (q, s - 2, s - 1); };
    const int top = 1 + (int) pops.size(); if (prefs.glass > 0.995f || plain) { for (int s = 0; s <= top; ++s) stage (g, s); return; }
    const float k = layerScale = scaleOf (g); if ((int) layers.size() < top) layers.resize ((size_t) top); else if ((int) layers.size() > top + 1) layers.resize ((size_t) top + 1);
    const auto under = [&] (G& q, int s) { q.setOpacity (1); q.setImageResamplingQuality (G::lowResamplingQuality); q.drawImageTransformed (layers[(size_t) s], juce::AffineTransform::scale (1 / k)); };
    layerMade = clock;
    for (int s = 0; s < top; ++s) { auto& im = layers[(size_t) s]; fitTo (im, at.w * k, at.h * k); G q (im); q.addTransform (juce::AffineTransform::scale (k)); if (s > 0) under (q, s - 1); stage (q, s); }
    under (g, top - 1); stage (g, top);
}

/** Le voile d'une vitre : combien de lumière passe en chaque point, et la teinte ajoutée. Tout y est doux : la carte graphique l'agrandit deux fois ; il ne change qu'avec les réglages. */
static juce::Image veilOf (Rect r, float round, float thick, Colour tint, float colour, float through, float gleam, float solid, float shade, bool night, int w, int h)
{
    juce::Image out (juce::Image::ARGB, w, h, true, juce::SoftwareImageType()); const float hw = r.getWidth() / 2, hh = r.getHeight() / 2;
    const float tone[3] { tint.getFloatRed(), tint.getFloatGreen(), tint.getFloatBlue() }, wall[3] { (night ? 25.0f : 17.0f) / 255, (night ? 17.0f : 19.0f) / 255, (night ? 20.0f : 27.0f) / 255 };
    {
        const juce::Image::BitmapData d (out, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            const float v = ((float) y + 0.5f) / (float) h, py = v * r.getHeight() - hh, qy = std::abs (py) - (hh - round), my = juce::jmax (0.0f, qy), wash = 0.10f * colour * (1 - 0.6f * shade) * (1 - v), fall = 0.80f + 0.20f * v;      // le haut plus sombre, comme un verre éclairé par en dessous
            for (int x = 0; x < w; ++x)
            {
                const float px = ((float) x + 0.5f) / (float) w * r.getWidth() - hw, qx = std::abs (px) - (hw - round), mx = juce::jmax (0.0f, qx), inside = round - std::sqrt (mx * mx + my * my) - juce::jmin (0.0f, juce::jmax (qx, qy)), t = juce::jlimit (0.0f, 1.0f, 1 - inside / thick);
                const float pass = juce::jmin (1.0f, through * fall + gleam * lensAt (t)) * (1 - solid) * (1 - wash); const auto byte = [] (float f) { return (juce::uint8) juce::jlimit (0.0f, 255.0f, 255 * f + 0.5f); }; float c[3]; for (int q = 0; q < 3; ++q) c[q] = juce::jmin (1 - pass, wall[q] * (1 - 0.6f * shade) * solid * (1 - wash) + tone[q] * wash);
                reinterpret_cast<juce::PixelARGB*> (d.getPixelPointer (x, y))->setARGB (byte (1 - pass), byte (c[0]), byte (c[1]), byte (c[2]));
            }
        }
    }
    return out;
}

/** Sans carte graphique : le même flou (deux passages de moyenne), directement dans les pixels. */
static void blurInMemory (juce::Image& im, int reach)
{
    if (reach < 1) return; const juce::Image::BitmapData d (im, juce::Image::BitmapData::readWrite); const int span = 2 * reach + 1, many = (1 << 16) / span; std::vector<juce::uint8> line ((size_t) (3 * juce::jmax (d.width, d.height)));
    const auto pass = [&] (juce::uint8* p, int n, int step)
    {
        for (int i = 0; i < n; ++i) for (int q = 0; q < 3; ++q) line[(size_t) (3 * i + q)] = p[i * step + q];
        for (int q = 0; q < 3; ++q) { const auto at = [&] (int i) { return (int) line[(size_t) (3 * juce::jlimit (0, n - 1, i) + q)]; }; int sum = 0; for (int i = -reach; i <= reach; ++i) sum += at (i); for (int i = 0; i < n; ++i) { p[i * step + q] = (juce::uint8) ((sum * many + 32768) >> 16); sum += at (i + reach + 1) - at (i - reach); } }
    };
    for (int turn = 0; turn < 2; ++turn) { for (int y = 0; y < d.height; ++y) pass (d.getLinePointer (y), d.width, d.pixelStride); for (int x = 0; x < d.width; ++x) pass (d.getPixelPointer (x, 0), d.height, d.lineStride); }
}

/** Sans carte graphique : la même vitre, point par point. `clear` et `soft` dépassent de 30 autour, à la moitié et au quart de la taille. */
static void composeInMemory (juce::Image& image, const juce::Image& clear, const juce::Image& soft, const juce::Image& veil, Rect r, float k, float kc, float ks, float thick, float pull, float round)
{
    const juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly), c (clear, juce::Image::BitmapData::readOnly), s (soft, juce::Image::BitmapData::readOnly), v (veil, juce::Image::BitmapData::readOnly); const float hw = r.getWidth() / 2, hh = r.getHeight() / 2; const int far = 30;
    const auto read = [] (const juce::Image::BitmapData& b, float x, float y, int* to) { const int fx = juce::jlimit (0, (b.width - 1) * 256 - 1, (int) (x * 256 - 128)), fy = juce::jlimit (0, (b.height - 1) * 256 - 1, (int) (y * 256 - 128)), ax = fx & 255, ay = fy & 255; const auto *p = b.getPixelPointer (fx >> 8, fy >> 8), *n = p + b.lineStride; const int ps = b.pixelStride; for (int q = 0; q < 3; ++q) to[q] = ((p[q] * (256 - ax) + p[q + ps] * ax) * (256 - ay) + (n[q] * (256 - ax) + n[q + ps] * ax) * ay) >> 16; };
    std::vector<int> row ((size_t) (3 * s.width)); const float step = ks / k * 256; const int startX = (int) (((float) far * k + 0.5f) * step) - 128;
    for (int y = 0; y < image.getHeight(); ++y)
    {
        const float py = ((float) y + 0.5f) / k - hh, qy = std::abs (py) - (hh - round), my = juce::jmax (0.0f, qy); auto* o = out.getLinePointer (y); const auto* w = v.getLinePointer (juce::jmin (y, v.height - 1));
        { const int fy = juce::jlimit (0, (s.height - 1) * 256 - 1, (int) (((float) y + 0.5f + (float) far * k) * step) - 128), ay = fy & 255; const auto *p = s.getLinePointer (fy >> 8), *n = p + s.lineStride; for (int x = 0; x < s.width; ++x) for (int q = 0; q < 3; ++q) row[(size_t) (3 * x + q)] = p[x * s.pixelStride + q] * (256 - ay) + n[x * s.pixelStride + q] * ay; }
        for (int x = 0; x < image.getWidth(); ++x, o += out.pixelStride)
        {
            int got[3]; { const int fx = juce::jlimit (0, (s.width - 1) * 256 - 1, startX + (int) ((float) x * step)), ax = fx & 255; const int* p = row.data() + 3 * (fx >> 8); for (int q = 0; q < 3; ++q) got[q] = (p[q] * (256 - ax) + p[q + 3] * ax) >> 16; }
            const float px = ((float) x + 0.5f) / k - hw, qx = std::abs (px) - (hw - round);
            if (qx > round - thick || qy > round - thick || (qx > 0 && qy > 0))
            {
                const float mx = juce::jmax (0.0f, qx), len = std::sqrt (mx * mx + my * my), t = juce::jlimit (0.0f, 1.0f, 1 - (round - len) / thick);
                if (t > 0 && len > 0.001f) { const float shift = pull * t * t / len; int lens[3]; read (c, ((px - std::copysign (mx, px) * shift + hw + (float) far) * kc), ((py - std::copysign (my, py) * shift + hh + (float) far) * kc), lens); const int much = (int) (256 * lensAt (t)); for (int q = 0; q < 3; ++q) got[q] += ((lens[q] - got[q]) * much) >> 8; }
            }
            const auto* a = reinterpret_cast<const juce::PixelARGB*> (w + juce::jmin (x, v.width - 1) * v.pixelStride); const int pass = 256 - a->getAlpha(); auto* rgb = reinterpret_cast<juce::PixelRGB*> (o);
            for (int q = 0; q < 3; ++q) o[q] = (juce::uint8) ((got[q] * pass) >> 8); rgb->setARGB (255, (juce::uint8) juce::jmin (255, rgb->getRed() + a->getRed()), (juce::uint8) juce::jmin (255, rgb->getGreen() + a->getGreen()), (juce::uint8) juce::jmin (255, rgb->getBlue() + a->getBlue()));
        }
    }
}

void View::glass (G& g, Rect r, float radius, Colour tint, float colour, int depth, float dark)
{
    const float shade = juce::jlimit (0.0f, 1.0f, prefs.shade), solid = juce::jlimit (0.0f, 1.0f, prefs.glass); const bool direct = byPixel(); const auto shape = rounded (r, radius);
    if (solid > 0.995f || plain || (int) layers.size() <= depth || layers[(size_t) depth].isNull())      // unie, ou le verre simple des PC trop lents : un voile posé sur l'image en cours
    {
        const auto wall = (prefs.night ? hex (0x191114) : hex (0x11131b)).withMultipliedBrightness (1 - 0.6f * shade); const float a = solid > 0.995f ? 1.0f : juce::jmap (solid, juce::jmap (shade, 0.86f, 0.90f), 1.0f);
        g.setGradientFill (linear (r, 180, { { 0, mix (wall, tint, 0.10f * colour * (1 - 0.6f * shade)).withAlpha (a) }, { 1, wall.withAlpha (a) } })); g.fillPath (shape); return;
    }
    // les vitres se reconnaissent à leur ordre et à leur taille : celle qu'on déplace garde ses images
    const int order = paneTurn++; Pane* pane = nullptr; for (auto& q : panes) if (q.depth == depth && q.order == order && std::abs (q.r.getWidth() - r.getWidth()) < 0.5f && std::abs (q.r.getHeight() - r.getHeight()) < 0.5f) pane = &q;
    if (pane == nullptr) { panes.erase (std::remove_if (panes.begin(), panes.end(), [this] (const Pane& q) { return frames - q.seen > 8; }), panes.end()); panes.push_back ({}); pane = &panes.back(); pane->depth = depth; pane->order = order; } pane->seen = frames; pane->r = r;

    /*  L'épaisseur du bord, et de combien il va chercher l'image vers l'intérieur : plus loin que l'épaisseur, donc à l'envers. Le décalage reste plus petit
        que l'arrondi (sinon les coins se retournent en un point) et à peine plus grand que l'épaisseur (sinon l'image s'écrase et le bord devient haché). */
    const float k = layerScale, ki = direct ? juce::jmin (1.25f, k) : k, hh = r.getHeight() / 2, hw = r.getWidth() / 2, thick = juce::jmin (kThick, juce::jmin (hw, hh) * 0.42f), round = juce::jmin (juce::jmin (hw, hh) * 0.66f, juce::jmax (radius, thick * 1.8f)), pull = juce::jmin (thick * kPull, round * 0.76f);
    if (pane->veil.isNull() || pane->tint != tint || std::abs (pane->colour - colour) > 0.01f || pane->dark != dark || pane->solid != solid || pane->shade != shade || pane->night != prefs.night)
    {
        pane->tint = tint; pane->colour = colour; pane->dark = dark; pane->solid = solid; pane->shade = shade; pane->night = prefs.night;
        pane->veil = veilOf (r, round, thick, tint, colour, juce::jmap (shade, 0.60f, 0.30f) * (1 - 0.45f * juce::jmax (0.0f, dark - 0.5f) * 2), juce::jmap (shade, 0.34f, 0.18f), solid, shade, prefs.night, juce::jmax (2, direct ? (int) std::ceil (r.getWidth() * ki - 0.01f) : juce::roundToInt (r.getWidth() / 2)), juce::jmax (2, direct ? (int) std::ceil (r.getHeight() * ki - 0.01f) : juce::roundToInt (r.getHeight() / 2))); if (! direct) pane->veil = juce::NativeImageType().convert (pane->veil);
    }

    // l'étage du dessous, réduit deux fois : net pour la loupe du bord, puis flouté pour le centre (davantage sous un menu, qui passe sur des textes)
    const Rect a = r.expanded (30); const float kc = direct ? k / 2 : juce::jmax (k / 2, juce::jmin (k, 1.0f)), ks = k / 4, blur = depth > 0 ? 7.0f : 4.0f; fitTo (pane->clear, a.getWidth() * kc, a.getHeight() * kc); fitTo (pane->soft, a.getWidth() * ks, a.getHeight() * ks);
    { G q (pane->clear); q.fillAll (Colours::black); q.setImageResamplingQuality (direct ? G::mediumResamplingQuality : G::highResamplingQuality); q.drawImageTransformed (layers[(size_t) depth], juce::AffineTransform::translation (-a.getX() * k, -a.getY() * k).scaled (kc / k)); }
    { G q (pane->soft); q.fillAll (Colours::black); q.setImageResamplingQuality (G::mediumResamplingQuality); q.drawImageTransformed (pane->clear, juce::AffineTransform::scale (ks / kc)); }
    const float ease = depth > 0 ? 2.2f : 1.3f;      // la loupe courbe une image déjà adoucie : rien de haché, même sur des textes
    if (direct) blurInMemory (pane->clear, juce::roundToInt (ease * kc)); else if (auto data = pane->clear.getPixelData()) data->applyGaussianBlurEffect (juce::jmax (1.0f, 3 * ease * kc));
    if (direct) blurInMemory (pane->soft, juce::jmax (1, juce::roundToInt (blur * ks))); else if (auto data = pane->soft.getPixelData()) data->applyGaussianBlurEffect (juce::jmax (1.0f, 3 * blur * ks));

    fitTo (pane->image, r.getWidth() * ki, r.getHeight() * ki);
    if (direct) composeInMemory (pane->image, pane->clear, pane->soft, pane->veil, r, ki, kc, ks, thick, pull, round);
    else
    {
        G q (pane->image); q.addTransform (juce::AffineTransform::translation (-r.getX(), -r.getY()).scaled (k)); q.setImageResamplingQuality (G::mediumResamplingQuality); const auto place = juce::AffineTransform::translation (a.getX(), a.getY()), sharp = juce::AffineTransform::scale (1 / kc).followedBy (place), smooth = juce::AffineTransform::scale (1 / ks).followedBy (place);
        const auto ink = [&] (const juce::Image& im, const juce::AffineTransform& where, float alpha) { juce::FillType f (im, where); f.setOpacity (alpha); q.setFillType (f); };
        /*  La loupe, anneau par anneau, du dehors vers le dedans. À distance d du bord, elle lit l'image `shift` plus loin vers l'intérieur.
            Le long d'un côté c'est un simple décalage ; dans un coin, un agrandissement autour du centre de l'arrondi : le calcul est exact. */
        const Rect core = r.reduced (round); const Pt corners[4] { core.getTopLeft(), core.getTopRight(), core.getBottomLeft(), core.getBottomRight() };
        for (float d = 0, step = 0; d < thick; d += step)
        {
            step = juce::jlimit (0.5f, 2.0f, 0.65f * thick * thick / (pull * juce::jmax (0.01f, thick - d)));      // fin au bord, où l'image file vite ; plus large vers le centre, où elle ne bouge presque plus
            const float at = 1 - (d + step / 2) / thick, shift = pull * at * at, R = round - d, f = 1 - shift / R, wide = step + 0.6f;
            for (const auto c : corners) { ink (pane->clear, sharp.followedBy (juce::AffineTransform::scale (1 / f, 1 / f, c.x, c.y)), 1); if (d <= 0) q.fillRect (box (c.x, c.y, 2 * R, 2 * R)); else q.fillEllipse (box (c.x, c.y, 2 * R, 2 * R)); }
            const struct { Rect strip; float dx, dy; } sides[4] { { { core.getX(), r.getY() + d, core.getWidth(), wide }, 0, -1 }, { { core.getX(), r.getBottom() - d - wide, core.getWidth(), wide }, 0, 1 }, { { r.getX() + d, core.getY(), wide, core.getHeight() }, -1, 0 }, { { r.getRight() - d - wide, core.getY(), wide, core.getHeight() }, 1, 0 } };
            for (const auto& s : sides) if (! s.strip.isEmpty()) { ink (pane->clear, sharp.translated (s.dx * shift, s.dy * shift), 1); q.fillRect (s.strip); }
        }
        // puis le centre, posé par voiles successifs : la loupe s'efface sans qu'on voie où elle s'arrête
        float left = 1; for (float d = thick / 3; d < thick; d += 2) { const float want = lensAt (1 - (d + 1) / thick); if (want >= left) continue; ink (pane->soft, smooth, 1 - want / left); q.fillRoundedRectangle (r.reduced (d), juce::jmax (1.0f, round - d)); left = want; }
        ink (pane->soft, smooth, 1); q.fillRoundedRectangle (r.reduced (thick), round - thick);
        q.setOpacity (1); q.drawImageTransformed (pane->veil, juce::AffineTransform::scale (r.getWidth() / (float) pane->veil.getWidth(), r.getHeight() / (float) pane->veil.getHeight()).translated (r.getX(), r.getY()));
    }
    glassAge = juce::jmax (glassAge, clock - layerMade); g.setFillType (juce::FillType (pane->image, juce::AffineTransform::scale (1 / ki).translated (r.getX(), r.getY()))); g.setImageResamplingQuality (G::mediumResamplingQuality); g.fillPath (shape);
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
