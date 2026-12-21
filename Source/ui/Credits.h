#pragma once
#include "Css.h"

namespace ui
{
/** La fenêtre de crédits : le logo arrive du fond de l'espace, se pose, et le générique apparaît.
    Tout est peint d'avance ; pendant l'animation on ne déplace que des images et quelques traits de lumière. */
class Credits final : public juce::Component
{
public:
    Credits (int width, int height, juce::Colour tint = {});
    void prepare (float density) { while (prepareStep (density)) {} }
    bool prepareStep (float density);                           // peint d'avance un morceau de la page ; faux quand tout est prêt : rien à attendre au clic
    juce::Colour getTint() const { return chosen; }
    void open (const juce::Image& behind, float density);      // behind : la scène telle qu'elle est, à photographier avant
    void close() { if (leaving.target < 1) leaving.target = 1; }
    bool active() const { return isVisible() && leaving.target < 1; }
    void tick (float dt);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { close(); }
    bool keyPressed (const juce::KeyPress&) override { close(); return true; }
    static constexpr float arrival = 1.05f;                     // l'instant où le logo se pose (s)
private:
    struct Star { float angle, reach, depth, size; };
    float zoomAt (float time) const;
    juce::Image front, scene, veil, mark, halo, ring, words[5];
    juce::Colour glow, violet, air, airFar; juce::Colour chosen; int prepared = 0; std::vector<Star> stars; float grain = 0, time = 0, travel = 0; css::Glide leaving;
};
} // namespace ui
