#pragma once
#if __has_include ("ui/OniriqueTheme.h")
 #include "ui/OniriqueTheme.h"
#elif __has_include ("UI/OniriqueTheme.h")
 #include "UI/OniriqueTheme.h"
#elif __has_include ("GUI/OniriqueTheme.h")
 #include "GUI/OniriqueTheme.h"
#elif __has_include ("../License/OniriqueTheme.h")
 #include "../License/OniriqueTheme.h"
#else
 #include "OniriqueTheme.h"
#endif

#include "License/LicenseOverlay.h"
#include "PluginProcessor.h"
#include "SpectrumSmoother.h"

#include <array>
#include <map>

namespace onirique::ui
{
// largeur de référence de la fenêtre : toutes les tailles de l'interface sont données pour elle, puis mises à l'échelle
inline constexpr float kEditorBaseW = 1700.0f, kEditorBaseH = 960.0f;

// ---- VOCAL MINI PRO : le noir et rouge d'ONIRIQUE, en plus moderne : noir profond, charbon neutre, rouge sombre pour la
// profondeur ; le rouge vif est l'accent, utilisé avec mesure (arcs, témoins, choix actif) ; rose pâle pour les reflets ;
// blanc cassé pour les textes, gris doux pour le secondaire. Pas de néon : des lueurs discrètes, du verre sombre.
// (Les noms historiques sont gardés : « ember » est l'accent, « lilac » le reflet clair.)
inline const juce::Colour night  { 0xff09080A };   // noir profond (fond)
inline const juce::Colour& blood = onirique::look::litBottom;   // rouge sombre (dégradés, profondeur)
inline const juce::Colour deep   { 0xff121012 };   // charbon très sombre (panneaux)
inline const juce::Colour deep2  { 0xff1C1517 };   // charbon chaud (menus, info-bulles, panneaux ouverts)
inline const juce::Colour mist   { 0xffF2ECEC };   // blanc cassé (textes)
inline const juce::Colour haze   { 0xff978C8F };   // gris doux (informations secondaires)
inline const juce::Colour& ember = onirique::look::ember;   // rouge ONIRIQUE (accent)
inline const juce::Colour& lilac = onirique::look::emberPink;   // rose pâle (queues de reverb, reflets, extrémités d'arcs)
inline const juce::Colour bone   { 0xffFFF4F5 };   // blanc le plus clair (aiguilles, crêtes)
inline const juce::Colour mint   { 0xff7DE3B6 };   // témoin discret « ça agit » (comme le voyant d'un rack)
inline const juce::Colour line   { (juce::uint8) 255, (juce::uint8) 214, (juce::uint8) 218, 0.10f };

// Polices : display (titres), body (libellés), mono (valeurs) : Unbounded, Hanken Grotesk et JetBrains Mono, les polices
// du site ONIRIQUE (fournies avec le module de licence). Elles sont chargées par FontScope (une par interface ouverte,
// rien de statique qui survive au déchargement du plugin) ; sans interface ouverte, des équivalents système.
enum class Face { display, body, mono };
juce::Font font (Face, float height, bool bold = false, float kerning = 0.0f);
struct FontScope
{
    FontScope();
    ~FontScope();
    JUCE_DECLARE_NON_COPYABLE (FontScope)
};
float textWidth (const juce::Font&, const juce::String&);
// police de hauteur maxH, réduite si nécessaire pour que le texte tienne dans maxW (jamais coupé)
juce::Font fitFont (Face, float maxH, float maxW, const juce::String&, bool bold = false, float kerning = 0.0f);

// échelle de la fenêtre (1 = 1480 px de large) : sert de PLANCHER aux tailles de texte, pour qu'un petit bouton
// garde des libellés lisibles
float editorScale (const juce::Component&);

// trait lumineux : plusieurs passes de plus en plus larges et transparentes sous le trait net
void strokeGlow (juce::Graphics&, const juce::Path&, juce::Colour, float width, float intensity);

// ombre portée d'un rectangle arrondi (corner >= 0) ou d'une ellipse (corner < 0) : même rendu que
// juce::DropShadow::drawForPath, mais le flou est calculé une seule fois par forme puis gardé en cache
// (sur Mac, Core Graphics redessine de grandes zones à chaque image : recalculer les flous y faisait ramer l'interface).
// Le cache appartient à l'interface (jamais statique) : ses images disparaissent avec elle, avant que l'hôte
// décharge le plugin (un cache statique libéré au déchargement de la DLL bloquait FL Studio à la suppression).
struct ShadowCache
{
    std::map<std::array<int, 8>, juce::Image> images;
};
void drawCachedShadow (juce::Graphics&, ShadowCache&, const juce::DropShadow&, juce::Rectangle<float> shape, float corner);

// approche exponentielle d'une valeur animée ; renvoie true tant qu'elle bouge
inline bool approach (float& v, float target, float k) noexcept
{
    if (std::abs (target - v) < 1.0e-3f) { const bool moved = v != target; v = target; return moved; }
    v += k * (target - v);
    return true;
}

// ressort légèrement sous-amorti (glissements de pastilles, d'onglets, de pastilles d'ordre) : part vite, dépasse à peine
// (~3 %), se pose sans à-coup. vel : vitesse gardée entre deux images (60 Hz).
inline bool spring (float& v, float& vel, float target, float stiffness = 0.16f, float damping = 0.70f) noexcept
{
    vel = vel * damping + (target - v) * stiffness;
    v += vel;
    if (std::abs (target - v) < 1.0e-3f && std::abs (vel) < 1.0e-3f) { const bool moved = v != target; v = target; vel = 0.0f; return moved; }
    return true;
}
} // namespace onirique::ui

// Tout ce qui s'anime reçoit tick() à 60 Hz depuis l'éditeur (une seule horloge pour toute l'interface).
struct Animated
{
    virtual ~Animated() = default;
    virtual void tick() = 0;
};

class OniriqueLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OniriqueLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    juce::Font getPopupMenuFont() override { return onirique::ui::font (onirique::ui::Face::body, 15.0f); }

    // menus (presets) : verre sombre arrondi, pastille braise au survol, point braise sur l'élément actif
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& name) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;
    int getPopupMenuBorderSize() override { return 7; }

private:
    onirique::ui::ShadowCache shadows;   // ombres des boutons et des curseurs
};

// Bouton rotatif (ou curseur vertical, Layout::fader) complet : nom + contrôle + valeur dans une
// pastille. L'arc lumineux suit la valeur en glissant ; il s'illumine au survol et pendant le réglage.
/** Une valeur tapée au clavier, à la place de ce qu'on voit (double-clic) : « 1.2k », « 1200 », « -2.7 », « 3 dB »…
    Entrée valide, Échap annule ; cliquer ailleurs valide aussi. */
void typeValue (juce::Component& over, juce::Rectangle<float> area, juce::RangedAudioParameter* param);

class KnobComponent : public juce::Component, public Animated
{
public:
    enum class Layout { textBelow, textRight, fader, horizontal };   // horizontal : NOM  ━━●━━  [valeur]

    KnobComponent (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& title,
                   const juce::String& minLabel, const juce::String& maxLabel, Layout layout,
                   const juce::String& tooltip, juce::LookAndFeel& lnf, bool bipolar = false);
    ~KnobComponent() override;

    // taille de référence max (diamètre d'un bouton) : aligne un curseur sur les boutons voisins
    void setMaxDiameter (float d) { maxD = d; resized(); }
    // appelé quand le survol / réglage commence ou finit (surbrillance de la bande dans l'afficheur)
    std::function<void (bool)> onFocusChange;
    // activité (ex. réduction en dB) : une LED braise s'allume à côté du nom quand elle dépasse 0.5
    std::function<float()> activity;
    // un texte affiché à la place de la valeur réglée (vide : la valeur réglée), ex. la fréquence suivie en FOLLOW
    std::function<juce::String()> valueOverride;

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;   // double-clic sur la valeur : on la tape

private:
    void setFocus (bool hover, bool drag);

    juce::String shownOverride;
    juce::RangedAudioParameter* param = nullptr;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    juce::String title;
    Layout layout;
    bool dragging = false, hovering = false;
    float shown = 0.0f, glow = 0.0f, act = 0.0f;
    juce::Rectangle<float> nameArea, valueArea;
    float unit = 1.0f, maxD = 1.0e6f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KnobComponent)
};

// Valeur réglable dans une pastille (glisser verticalement, molette, double-clic = défaut).
class DragValue : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    DragValue (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& tooltip);
    std::function<void (bool)> onFocusChange;
    void setPrefix (const juce::String& p) { prefix = p; repaint(); }   // ex. "GAIN " devant la valeur

    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    float startNorm = 0.0f, glow = 0.0f;
    juce::String prefix;
    bool hovering = false, dragging = false;
};

// Bouton power d'un module : anneau braise lumineux quand le module est actif.
class PowerButton : public juce::ToggleButton, public Animated
{
public:
    PowerButton() { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    void tick() override;

private:
    float on = 1.0f, ripple = 0.0f;   // ripple : onde qui part du bouton quand on l'allume
    bool was = true;
};

// Interrupteur : grand (AUTO GAIN, ON/OFF + correction en dB) ou petit (BYPASS avec LED)
class PillToggle : public juce::ToggleButton, public Animated
{
public:
    enum class Style { big, small, mini };   // mini : interrupteur compact dans une bande de sélecteurs
    PillToggle (const juce::String& label, Style s) : juce::ToggleButton (label), style (s) { setClickingTogglesState (true); }

    void setCaption (const juce::String& c) { if (c != caption) { caption = c; repaint(); } }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    void tick() override;

private:
    Style style;
    juce::String caption;
    float on = 0.0f, ripple = 0.0f;
    bool was = true;
};

// SIDECHAIN d'une bande dynamique : gélule « SC | INT | EXT ». INT : la bande réagit à son propre signal ; EXT : à l'entrée
// sidechain du plugin (la source se choisit dans le DAW). Le « SC » s'allume en braise quand un sidechain arrive vraiment.
class ScSwitch : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    ScSwitch (juce::AudioProcessorValueTreeState&, const juce::String& paramId);
    std::function<bool()> isLive;   // un sidechain avec du signal arrive (processeur)
    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }

private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    bool ext = false, hover = false, live = false;
    float pos = 0.0f;   // la pastille braise glisse de INT (0) à EXT (1)
};

// FOLLOW d'une bande : gélule « FOLLOW | OFF · ×½ · ×1 · ×2 … ×8 ». La bande suit la note chantée multipliée par ce
// chiffre au lieu de rester sur FREQ ; à droite, la note entendue en ce moment. Clic : le menu ; molette : chiffre suivant.
class FollowSwitch : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    FollowSwitch (juce::AudioProcessorValueTreeState&, const juce::String& paramId);
    std::function<float()> voiceHz;   // la note chantée (Hz), 0 : pas de note en ce moment
    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    static juce::String noteName (float hz);

private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int choice = 0;
    bool hover = false;
    float lit = 0.0f;
    juce::String shownNote;
};

// Bulle au-dessus du point de la bande sélectionnée : marche / arrêt, fréquence, écoute (casque, maintenir), retirer la
// bande (x) ; Q (et gain) ; pente des coupes (flèches) ou type de la bande (menu). Pointe vers le point de la bande.
class BandBubble : public juce::Component, public Animated
{
public:
    BandBubble (juce::AudioProcessorValueTreeState&, std::atomic<bool>& listenHold);
    void setBand (int b) { if (b != band) { band = b; shownText.clear(); repaint(); } }
    void setPointsDown (bool down) { if (down != pointsDown) { pointsDown = down; resized(); repaint(); } }
    void setUnit (float u) { unitHint = u; }   // l'unité de l'analyseur (pour idealWidth avant d'avoir une taille)
    std::function<void()> onRemoved;   // bande retirée (x) : le panneau se ferme
    std::function<void()> onResize;    // le texte a changé de largeur : l'analyseur replace la bulle
    float idealWidth() const;
    std::function<float (float)> xOfHz, hzOfX;
    std::function<float (int band)> liveHz;   // la fréquence où est la bande (FOLLOW : là où la voix l'a menée)

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;   // double-clic sur la fréquence, le gain ou le Q : on le tape

private:
    enum Zone { none = -1, power, listen, close, slopeUp, slopeDown, typeMenu, dragFreq, dragGain, dragQ };
    Zone zoneAt (juce::Point<float>) const noexcept;
    float get (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    float shownHz() const { return liveHz ? liveHz (band) : get (onirique::ids::peqFreq[band]); }   // FOLLOW : la fréquence suivie
    void set (const juce::String& id, float v);
    float bubbleUnit() const { return getHeight() > 0 ? (float) getHeight() / 52.0f : unitHint; }   // 42 de barre + 10 de bosse
    juce::Path outline;   // la forme de la bulle du bas : verre arrondi, bosse douce au-dessus de la valeur

    juce::AudioProcessorValueTreeState& apvts;
    std::atomic<bool>& hold;
    int band = 2, hover = -1;
    float unitHint = 1.0f;
    bool pointsDown = true, listening = false, listenWas = false;
    bool sweeping = false;
    float sweepStartX = 0.0f;
    Zone dragging = none;
    float dragFrom = 0.0f;
    juce::Rectangle<float> zGain, zQ;
    juce::String shownText;
    juce::Rectangle<float> box, zPower, zListen, zClose, zUp, zDown, zType, zFreq, zValue, zSlope;
    juce::String valueText() const;
};

// Panneau flottant de la bande sélectionnée (en bas de l'analyseur, plein écran) : marche / arrêt, type et pente à gauche ;
// FREQ, GAIN, Q au centre (le GAIN, plus grand, sous la bosse du panneau) ; bande précédente / suivante, fermer, mode
// dynamique et son seuil à droite. Une rangée de réglages par bande, seule celle de la bande choisie est visible.
class BandPanel : public juce::Component, public Animated
{
public:
    BandPanel (juce::AudioProcessorValueTreeState&);
    ~BandPanel() override;
    void setBand (int b);
    void setOpen (bool shouldOpen);
    bool isOpen() const noexcept { return open; }
    std::function<void (int)> onBand;     // < >
    std::function<void()> onClose;        // x
    std::function<bool()> sidechainLive;   // un sidechain avec du signal arrive (le « SC » s'allume)
    std::function<float (bool sc)> voiceHz;   // la note chantée (Hz, 0 : pas de note) : l'entrée, ou le sidechain
    std::function<float (int band)> bandHz;   // la fréquence où est la bande en ce moment (FOLLOW)

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override { return shape.contains ((float) x, (float) y); }

private:
    enum Zone { none = -1, prev, next, close, typeMenu, slopeCycle };
    Zone zoneAt (juce::Point<float>) const noexcept;
    float get (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    juce::AudioProcessorValueTreeState& apvts;
    OniriqueLookAndFeel lnf;   // les boutons rotatifs du panneau
    struct Set
    {
        std::unique_ptr<KnobComponent> freq, gain, q;
        std::unique_ptr<DragValue> thr, range;
        std::unique_ptr<ScSwitch> sc;   // SIDECHAIN de la bande dynamique : INT / EXT
        std::unique_ptr<FollowSwitch> follow;   // FOLLOW : la bande suit la note chantée
        PowerButton power;
        PillToggle dyn { "DYN", PillToggle::Style::mini };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt, dynAtt;
    };
    std::array<std::unique_ptr<Set>, 8> sets;
    int band = 2, hover = -1, shownType = -1, shownSlope = -1;
    bool open = false;
    float shown = 0.0f;   // apparition (fondu + léger glissement vers le haut)
    juce::Path shape;
    juce::Rectangle<float> body, zPrev, zNext, zClose, zType, zSlope, gainCentre;
};

// Analyseur en temps réel + EQ paramétrique : spectres d'entrée et de sortie (FFT 8192, lissage 1/6 d'octave et
// retombée douce, courbes lissées), courbe EXACTE de l'EQ paramétrique (mêmes filtres que l'audio, gain dynamique en
// direct). Les points numérotés se tirent à la souris ; clic droit = menu
// de la bande (type, pente, mode dynamique). fullScreen : version plein écran (plus de repères, étiquettes de bande).
class SpectrumAnalyzer : public juce::Component, public juce::TooltipClient, public Animated
{
public:
    SpectrumAnalyzer (OniriqueEQAudioProcessor&, bool fullScreen = false);
    ~SpectrumAnalyzer() override;

    // clic dans le vide (pas sur un point) : ferme le panneau de bande
    std::function<void()> onBackgroundClick;
    BandBubble bubble;   // au-dessus du point de la bande sélectionnée
    // clic dans le vide (ici ou ailleurs dans le plugin) : la bulle se ferme ; elle revient dès qu'on choisit une bande
    void closeBubble() noexcept { bubbleClosed = true; }

    // EQ paramétrique : bande sélectionnée (affichée dans la barre de réglage de la carte)
    std::function<void (int)> onSelect;
    int getSelected() const noexcept { return selected; }
    void select (int band);
    void setSelectedSilently (int band) { selected = juce::jlimit (0, kPeq - 1, band); eqDirty = true; }
    // un seul analyseur lit les prises à la fois (celui qui est affiché)
    void setActive (bool a) { active = a; }

    void paint (juce::Graphics&) override;
    void tick() override;
    juce::String getTooltip() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;   // Suppr / Retour arrière : retire les bandes choisies ; Échap : plus de sélection

    // menu de bande : type, pente (coupe-bas / coupe-haut), mode dynamique, allumer / couper, remise à zéro
    // le menu s'ouvre à l'endroit du clic (screenPos), plus jamais au bord de l'analyseur
    static void showBandMenu (juce::Component& target, juce::AudioProcessorValueTreeState&, int band, juce::Point<int> screenPos);

private:
    // ---- plusieurs bandes à la fois : un cadre tiré dans le vide les sélectionne (Maj+clic : une de plus / de moins) ;
    //      tirer l'une les déplace toutes, clic droit : les réglages groupés (DYN, FOLLOW, type…)
    std::array<bool, onirique::ParametricEQ::kBands> multi {};
    bool lasso = false;
    juce::Point<float> lassoA, lassoB;
    std::array<float, onirique::ParametricEQ::kBands> groupF0 {}, groupG0 {};
    int multiCount() const noexcept { int n = 0; for (bool m : multi) n += m ? 1 : 0; return n; }
    void clearMulti() { if (multiCount() > 0) { multi.fill (false); eqDirty = true; repaint(); } }
    void showGroupMenu (juce::Point<int> screenPos);
    void removeSelectedBands();   // les bandes choisies (ou la bande sélectionnée) reviennent à leurs réglages d'origine, coupées
    static constexpr int kOrder = 13, kN = 1 << kOrder, kPts = 384, kPeq = onirique::ParametricEQ::kBands;
    static constexpr float kEqRange = 20.0f;

    void buildMap (double fs);
    bool analyse (onirique::SpectrumTap&, std::vector<float>& hist, int& writePos, std::array<float, kPts>& spec);   // true : le spectre a bougé
    int tickCount = 0;
    bool updateCurves (double fs);
    void paintGrid (juce::Graphics&);
    void paintEq (juce::Graphics&);
    float hzAt (int i) const noexcept { return 20.0f * std::pow (1000.0f, (float) i / (float) (kPts - 1)); }
    float param (const char* id) const { return processor.apvts.getRawParameterValue (id)->load(); }
    float unit() const noexcept;
    juce::Rectangle<float> plotArea() const noexcept;
    float xOf (float hz) const noexcept;
    float hzOf (float x) const noexcept;
    float yEq (float db) const noexcept;
    float dbOf (float y) const noexcept;
    float ySpec (float db) const noexcept;
    onirique::ParametricEQ::Band band (int b) const;
    juce::Point<float> nodePos (int b) const;
    int nodeAt (juce::Point<float>) const;
    void setParam (const char* id, float v, bool gesture = true);
    juce::Path smoothPath (const std::array<float, kPts>& ys, bool closeToBottom, float bottom, int step = 1) const;
    void flushDrag();

    OniriqueEQAudioProcessor& processor;
    const bool full;
    bool active = true;
    juce::dsp::FFT fft { kOrder };
    std::vector<float> window, histIn, histOut, scratch, fftBuf;
    onirique::ui::SpectrumSmoother smoother;   // lissage gaussien des spectres, poids calculés une fois
    double mapFs = 0.0;
    int writeIn = 0, writeOut = 0;
    float windowGain = 1.0f;
    std::array<float, kPts> specIn {}, specOut {}, curve {}, maxCurve {}, selCurve {};
    std::array<float, kPeq * 8 + 2> lastSig {};
    juce::Image gridLayer, eqLayer;   // calques : grille (taille) et courbes d'EQ (réglages) ; seuls les spectres sont redessinés à chaque image
    bool eqDirty = true;
    float eqAmt = 1.0f;
    bool anyDyn = false;
    int selected = 2, hoverNode = -1, dragNode = -1;
    float nodeGlow[kPeq] {}, liveGain[kPeq] {};
    juce::Point<float> dragStart;
    float dragF0 = 1000.0f, dragG0 = 0.0f;
    // point tiré : la position voulue est retenue à chaque mouvement, et envoyée à l'hôte une fois par image
    // (une souris rapide envoie des centaines de mouvements par seconde : autant de notifications pour le DAW)
    float pendingF = 0.0f, pendingG = 0.0f;
    bool pending = false;
    int qFlashBand = -1, qFlashFrames = 0;   // étiquette "Q x.xx" affichée pendant le réglage à la molette
    void placeBubble();
    bool bubbleClosed = false;
};

// Barre de réglage d'une bande de l'EQ paramétrique : n° + LED (on/off) + type (menu), "DYN" quand elle est dynamique.
class PeqBandChip : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    explicit PeqBandChip (juce::AudioProcessorValueTreeState& s) : apvts (s)
    {
        setTooltip ("Parametric band: click the LED to switch it on/off, click the name for its menu "
                    "(type, slope, dynamic mode).");
    }
    void setBand (int b) { band = b; repaint(); }
    void setHighlighted (bool h) { if (h != highlighted) { highlighted = h; repaint(); } }
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::AudioProcessorValueTreeState& apvts;
    int band = 2;
    float lit = 0.0f;
    bool highlighted = false;
    juce::String shownType;
};

// Petit bouton à pictogramme (plein écran / sortie du plein écran), même verre sombre que les pastilles.
class IconButton : public juce::Button, public Animated
{
public:
    enum class Icon { expand, collapse, headphones, undo, redo };   // headphones : interrupteur (écoute de la bande), braise quand il est allumé
    explicit IconButton (Icon i) : juce::Button ("icon"), icon (i) { if (i == Icon::headphones) setClickingTogglesState (true); }
    void setText (const juce::String& t) { text = t; repaint(); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    void tick() override;

private:
    Icon icon;
    juce::String text;
    float glow = 0.0f, lit = 0.0f;
};

// Choix du traitement (menu déroulant) : ZERO LATENCY / NATURAL PHASE / LINEAR PHASE. Pastille avec le mode actif et un
// chevron ; le menu s'ouvre dessous, le mode actif coché.
class PhaseModeBox : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    explicit PhaseModeBox (juce::AudioProcessorValueTreeState&);
    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseEnter (const juce::MouseEvent&) override { hovering = true; }
    void mouseExit (const juce::MouseEvent&) override  { hovering = false; }
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::RangedAudioParameter* param = nullptr;
    int shown = -1;
    float glow = 0.0f;
    bool hovering = false, open = false;
};

// L'EQ (page principale) : titre + choix du traitement et filtres utilisés, grand analyseur, les 8 bandes réglables.
// TOUS LES ONIRIQUE EQ DE LA SESSION (bouton INSTANCES) : une ligne par EQ, avec le nom et la couleur de sa piste quand le DAW
// les donne, sa courbe et son spectre de sortie. Les points se règlent d'ici sur n'importe quel EQ (glisser : fréquence et
// gain, molette : Q). À droite, la liste des noms : un clic amène la ligne de cet EQ. (InstanceList.cpp, Instances.h)
class InstanceList : public juce::Component, private juce::Timer
{
public:
    explicit InstanceList (OniriqueEQAudioProcessor&);
    ~InstanceList() override;
    void setOpen (bool);
    bool isOpen() const noexcept { return open; }
    std::function<void()> onClose;   // fermée par sa croix

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr int kPts = 160, kFftOrder = 11, kFft = 1 << kFftOrder;
    static constexpr float kRowH = 132.0f;
    struct Row
    {
        int id = 0;
        bool self = false, power = true;
        juce::String name;
        juce::Colour colour;
        double fs = 48000.0;
        std::array<onirique::ParametricEQ::Band, 8> bands {};
        std::array<float, 8> live {};
        std::array<float, kPts> curve {};
    };
    struct Spectrum
    {
        std::vector<float> hist;
        int pos = 0, fresh = 0;
        std::array<float, kPts> db {};
    };

    void timerCallback() override;
    void refresh();
    void analyse (Spectrum&, double fs);
    void paintRow (juce::Graphics&, const Row&, int index);
    bool hit (juce::Point<float>, int& row, int& band) const;
    void setOn (int id, const char* param, float value, bool begin, bool end);
    float unit() const;
    float rowStep() const;
    juce::Rectangle<float> listArea() const, namesArea() const, rowRect (int) const, plotRect (int) const;
    juce::Point<float> nodePos (const Row&, int band, juce::Rectangle<float> plot) const;

    OniriqueEQAudioProcessor& processor;
    std::vector<Row> rows;
    std::map<int, Spectrum> spectra;
    juce::dsp::FFT fft { kFftOrder };
    std::vector<float> window;
    juce::Rectangle<float> closeRect;
    float scroll = 0.0f, scrollTarget = 0.0f;
    int hoverRow = -1, hoverBand = -1, hoverName = -1, dragRow = -1, dragBand = -1, dragIndex = -1;
    bool open = false, hoverClose = false;
};

class EqFullView : public juce::Component, public Animated
{
public:
    explicit EqFullView (OniriqueEQAudioProcessor&);
    ~EqFullView() override;
    std::function<void (int)> onSelect;
    void selectBand (int b);
    void showBandPanel (int b) { selectBand (b); panel.setOpen (true); }
    void openInstances() { instancesButton.setToggleState (true, juce::dontSendNotification); instanceList.setOpen (true); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    void parentHierarchyChanged() override { resized(); }   // l'échelle vient de la fenêtre du plugin : relayout une fois rattachée

    void mouseDown (const juce::MouseEvent&) override { analyzer.closeBubble(); panel.setOpen (false); }   // clic dans le vide

    SpectrumAnalyzer analyzer;

private:
    juce::String processingText() const;   // ex. "FIR  ·  LINEAR PHASE  ·  8192 TAPS  ·  LATENCY 4096 SAMPLES (85.3 ms)"

    OniriqueEQAudioProcessor& processor;
    PhaseModeBox modeBox;
    PowerButton power;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    IconButton listenButton { IconButton::Icon::headphones };   // écoute de la bande sélectionnée
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> listenAtt;
    BandPanel panel;   // réglages de la bande sélectionnée, flottant en bas de l'analyseur
    PillToggle instancesButton { "INSTANCES", PillToggle::Style::mini };   // tous les ONIRIQUE EQ de la session
    IconButton undoButton { IconButton::Icon::undo }, redoButton { IconButton::Icon::redo };   // annuler / rétablir
    int historyTicks = 0;
    InstanceList instanceList { processor };
    std::vector<Animated*> children;
    juce::Rectangle<float> titleArea, infoArea;
    juce::String info;
    int selected = 2;
};


// Mètre de niveau vertical stéréo (L / R) : crête instantanée, retombée douce (~20 dB/s), maintien de crête 1.5 s,
// zone braise près de 0 dBFS, rouge au-delà ; valeur crête maintenue affichée sous les barres (clic = remise à zéro).
class LevelMeter : public juce::Component, public juce::SettableTooltipClient, public Animated
{
public:
    explicit LevelMeter (std::function<float (int)> consumePeak) : consume (std::move (consumePeak))
    {
        setTooltip ("Peak level (dBFS), left / right. The number is the highest recent peak: click to reset it.");
    }
    void paint (juce::Graphics&) override;
    void tick() override;
    void mouseDown (const juce::MouseEvent&) override { maxDb = -100.0f; repaint(); }

private:
    static float norm (float db) noexcept { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 62.0f); }   // -60 .. +2 dBFS

    std::function<float (int)> consume;
    float levelDb[2] { -100.0f, -100.0f }, holdDb[2] { -100.0f, -100.0f }, maxDb = -100.0f;
    int holdFrames[2] {};
    int maxFrames = 0;
};

