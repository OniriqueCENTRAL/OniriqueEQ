#pragma once

#include "PluginProcessor.h"
#include "ui/View.h"
#include "ui/Credits.h"

/*  LA FENÊTRE : le graphe de l'EQ (ui/View), la page ONIRIQUE qui s'ouvre en cliquant sur le logo (ui/Credits) et la licence.
    La vue est dessinée à sa taille, puis agrandie d'un bloc par UI SCALE. */
/** La poignée d'angle de la fenêtre, discrète. */
struct WindowLook : juce::LookAndFeel_V4 { void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool drag) override { g.setColour (juce::Colours::white.withAlpha (drag ? 0.5f : over ? 0.35f : 0.12f)); for (float k : { 4.0f, 8.0f }) g.drawLine ((float) w - k - 2, (float) h - 2, (float) w - 2, (float) h - k - 2, 1.0f); } };

class OniriqueEQAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit OniriqueEQAudioProcessorEditor (OniriqueEQAudioProcessor&);
    ~OniriqueEQAudioProcessorEditor() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0a0c11)); }
    void resized() override;
    onirique::view::View& getView() { return view; }
    void openCredits();
    ui::Credits* creditsPage() { return credits.get(); }
    void step (double seconds);
    static constexpr int kMinW = 900, kMinH = 550, kMaxW = 1800, kMaxH = 1200;

private:
    WindowLook windowLook;
    void limits (float scale);
    OniriqueEQAudioProcessor& processor; onirique::view::View view; std::unique_ptr<ui::Credits> credits; float creditsScale() const; void readyCredits(); int waited = 0; double before = 0, last = 0; bool ready = false;
    std::unique_ptr<juce::VBlankAttachment> clock;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OniriqueEQAudioProcessorEditor)
};
