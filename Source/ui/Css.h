#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

//  Les outils de dessin de la maquette (dégradés, ombres, flous, grain), traduits pour JUCE.
//  Les angles et les rayons suivent les conventions du CSS : 0° vers le haut, sens horaire, flou = 2 sigma.
namespace css
{
using juce::Colour;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;

inline Colour hex (juce::uint32 rgb, float a = 1.0f) { return Colour (0xff000000u | rgb).withAlpha (a); }
inline Colour white (float a) { return juce::Colours::white.withAlpha (a); }
inline Colour black (float a) { return juce::Colours::black.withAlpha (a); }

struct Stop { float at; Colour c; };
using Stops = std::vector<Stop>;

juce::ColourGradient linear (Rect r, float degrees, const Stops&);
juce::FillType ellipse (Pt centre, float rx, float ry, const Stops&);
Colour sample (const Stops&, float at);

/** Remplit un rectangle arrondi. */
void fill (juce::Graphics&, Rect, float radius, const juce::FillType&);
juce::Path rounded (Rect, float radius);

/** Une forme floutée, d'une seule couleur. */
void blurred (juce::Graphics&, const juce::Path&, float sigma, Colour);
/** box-shadow : décalage, flou, étalement. */
void shadow (juce::Graphics&, Rect, float radius, float dx, float dy, float blur, float spread, Colour);
void insetShadow (juce::Graphics&, Rect, float radius, float dx, float dy, float blur, float spread, Colour);
/** Filet intérieur net. */
/** Un morceau d'un rail arrondi, arrondi lui aussi quand il touche un bout. Remplace une découpe arrondie, qui coûte cher sous Windows. */
juce::Path partOf (Rect rail, float radius, Rect part, float own = 0);
void ring (juce::Graphics&, Rect, float radius, float width, Colour);

enum class Blend { multiply, overlay, softLight };
/** Grain : bruit fractal, mélangé à l'image. Les fréquences sont en cycles par pixel de maquette. */
struct Grain { float fx, fy; int octaves; int seed; float grey, gain, offset, opacity; Blend blend; };
void grain (juce::Image&, float scale, Rect area, const Grain&);

enum class Weight { medium, semibold, bold, extrabold };
/** À garder tant que la fenêtre existe. */
std::shared_ptr<void> holdAssets();
juce::Font font (float px, Weight, float letterSpacingEm = 0.0f, bool italic = false);
juce::Font display (float px, float letterSpacingEm = 0.0f);

void text (juce::Graphics&, const juce::String&, Rect, const juce::Font&, Colour, juce::Justification = juce::Justification::centred);
void glowText (juce::Graphics&, const juce::String&, Rect, const juce::Font&, Colour, Colour glow, float blur, juce::Justification = juce::Justification::centred);

float scaleOf (juce::Graphics&);
/** Image de travail à la densité de l'écran. */
juce::Image canvas (float w, float h, float scale, const std::function<void (juce::Graphics&)>&);
void draw (juce::Graphics&, const juce::Image&, Pt at, float scale, float alpha = 1.0f);

/** Les images déjà peintes, partagées par toutes les vues. recall : null si elle n'y est pas. keep : la garde, sous la forme
    que la carte graphique dessine sans la recopier à chaque fois. */
extern bool inMemory;      // vrai pendant un dessin fait par le processeur : les images gardées restent alors en mémoire, sans aller-retour par la carte graphique
juce::Image recall (const juce::String& key, float scale);
juce::Image keep (const juce::String& key, float scale, const juce::Image&);

/** Pixels physiques par unité, à l'écran, pour un composant. */
float density (const juce::Component&);

/** Le logo ONIRIQUE, teinté : une forme vectorielle, nette à toutes les tailles. */
void logo (juce::Graphics&, Rect, Colour);
void screw (juce::Graphics&, Pt topLeft, float size, float slotDegrees, int style);

/** Une valeur qui rejoint sa cible en douceur. */
struct Glide
{
    float v = 0.0f, target = 0.0f;
    void snap (float x) { v = target = x; }
    bool step (float dt, float tau)
    {
        if (v == target) return false;
        v += (target - v) * (1.0f - std::exp (-dt / tau));
        if (std::abs (v - target) < 0.0006f) v = target;
        return true;
    }
};
} // namespace css
