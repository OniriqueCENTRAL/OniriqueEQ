#include "PluginEditor.h"
#include "OniriqueWindowSize.h"
#include "ui/OniriqueTheme.h"

using namespace onirique;
static const char* const kName = "ONIRIQUE EQ";

OniriqueEQAudioProcessorEditor::OniriqueEQAudioProcessorEditor (OniriqueEQAudioProcessor& p) : AudioProcessorEditor (&p), processor (p), view (p)
{
    setOpaque (true); setLookAndFeel (&windowLook); addAndMakeVisible (view);
    // la teinte choisie dans l'EQ d'avant le remaster reste choisie
    if (view.prefs.fresh && look::file().existsAsFile()) { look::load(); const auto old = look::ember.getARGB(); view.prefs.accent = old == look::swatches[0].argb ? 0 : old; view.prefs.save(); }
    view.onLogo = [this] { openCredits(); }; view.onScale = [this] (float k) { const auto w = (float) view.getWidth(), h = (float) view.getHeight(); limits (k); setSize (juce::roundToInt (w * k), juce::roundToInt (h * k)); resized(); };

    // la taille gardée se lit avant de poser les limites (elles redimensionnent déjà la fenêtre)
    const float k = view.prefs.scale; auto px = [k] (int v) { return juce::roundToInt ((float) v * k); }; const auto size = window::openingSize (p.apvts.state, kName, { px (1200), px (700) }, { px (kMinW), px (kMinH) }, { px (kMaxW), px (kMaxH) });
    setResizable (true, true); limits (k); setSize (size.x, size.y); ready = true; window::remember (p.apvts.state, getWidth(), getHeight());
    clock = std::make_unique<juce::VBlankAttachment> (this, [this] (double t) { if (t - before < view.rhythm() - 0.001) return; before = t; step (t); });
}
OniriqueEQAudioProcessorEditor::~OniriqueEQAudioProcessorEditor() { clock.reset(); setLookAndFeel (nullptr); if (view.prefs.keep) window::rememberOnThisComputer (kName, getWidth(), getHeight()); }
void OniriqueEQAudioProcessorEditor::limits (float k) { setResizeLimits (juce::roundToInt (kMinW * k), juce::roundToInt (kMinH * k), juce::roundToInt (kMaxW * k), juce::roundToInt (kMaxH * k)); }
void OniriqueEQAudioProcessorEditor::step (double t) { static constexpr float most = 0.1f; const float dt = last > 0 ? juce::jlimit (0.001f, most, (float) (t - last)) : 0.016f; last = t; if (credits != nullptr && credits->isVisible()) { credits->tick (dt); if (credits->isVisible()) return; } view.tick (t);
    // la page du logo se peint d'avance, un petit morceau à la fois, quand la fenêtre est ouverte et la souris au repos
    if (++waited > 40 && waited % 6 == 0 && getWidth() > 0 && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) { readyCredits(); credits->prepareStep (css::density (*this) * creditsScale()); } }
void OniriqueEQAudioProcessorEditor::resized()
{
    if (getWidth() <= 0) return; const float k = view.prefs.scale; view.setTransform (juce::AffineTransform::scale (k)); view.setBounds (0, 0, juce::roundToInt ((float) getWidth() / k), juce::roundToInt ((float) getHeight() / k)); if (credits != nullptr) { credits->setVisible (false); credits.reset(); } waited = 0;
    if (ready) window::remember (processor.apvts.state, getWidth(), getHeight());
}
float OniriqueEQAudioProcessorEditor::creditsScale() const { return (float) getHeight() / 940.0f; }
/** La page du logo, à la taille et à la couleur du moment (refaite si l'une des deux a changé). */
void OniriqueEQAudioProcessorEditor::readyCredits()
{
    const auto tint = view.prefs.accent != 0 ? juce::Colour (view.prefs.accent) : juce::Colour(); if (credits != nullptr && credits->getTint() == tint) return;
    const float k = creditsScale(); credits = std::make_unique<ui::Credits> (juce::roundToInt ((float) getWidth() / k), 940, tint); credits->setTransform (juce::AffineTransform::scale (k)); addChildComponent (*credits); credits->setTopLeftPosition (0, 0); waited = 0;
}
void OniriqueEQAudioProcessorEditor::openCredits()
{
    if (credits != nullptr && credits->active()) return;
    readyCredits(); const float d = css::density (*this); credits->open (createComponentSnapshot (getLocalBounds(), true, d), d * creditsScale());
}
