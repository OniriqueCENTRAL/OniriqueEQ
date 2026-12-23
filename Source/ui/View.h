#pragma once

#include "Kit.h"
#include "Analyzer.h"
#include "../PluginProcessor.h"

namespace onirique::view
{
struct Cursors;
/** Les réglages de l'affichage, gardés sur cet ordinateur (ils ne changent pas le son du projet). */
inline std::atomic<int> accentStamp { 0 };             // une couleur choisie dans une fenêtre passe aux autres EQ ouverts
struct Preferences
{
    static constexpr juce::uint32 firstRed = 0xffE5384A;     // le rouge ONIRIQUE : la couleur par défaut
    bool pre = true, post = true, single = true, preview = true, dismiss = true, hints = true; int side = 1;      // SIDECHAIN : Off, Auto, On
    float speed = 0.5f, tilt = 4.5f, floor = 90, visibility = 0.5f, glass = 0.0f, shade = 0.0f, contrast = 0.5f, scale = 1.0f; juce::uint32 accent = firstRed, spectrum = firstRed; int lang = 0;      // 0 : le bleu des premiers essais ; lang : 0 comme le PC, 1 anglais, 2 français
    bool night = true, mono = true;   // night : le fond des premières versions, une nuit et des lueurs dans la couleur de l'interface ; mono : une seule couleur partout
    bool original() const { return accent == firstRed && spectrum == firstRed && night && mono; } bool untouched() const { return accent == 0 && spectrum == 0 && ! night && ! mono; }
    void setOriginal (bool on) { accent = spectrum = on ? firstRed : 0; night = mono = on; }
    bool fresh = false;                 // fresh : première ouverture de cette version, la teinte de l'ancienne est reprise
    void load(); void save() const; bool keep = true;      // keep : faux dans les essais, qui ne doivent rien écrire sur ce PC
};

/*  LA FENÊTRE DE L'EQ : un seul graphe sur toute la surface, l'en-tête posé dessus, la fiche de la bande choisie en bas.
    View.cpp : le graphe et les gestes. Panels.cpp : l'en-tête, la fiche et ses volets. Menus.cpp : tout ce qui s'ouvre. */
class View final : public Screen
{
public:
    explicit View (OniriqueEQAudioProcessor&);
    Pt someZone (juce::Random& r) const { return zones.empty() ? Pt() : zones[(size_t) r.nextInt ((int) zones.size())].r.getCentre(); }
    String zoneUnder (Pt at2) const { const auto* z = find (at2); return z != nullptr ? z->id : String(); }
    ~View() override;
    void tick (double seconds);
    void paint (G&) override; int frames = 0; double glassAge = 0; bool simple() const { return plain; } const auto& glassPanes() const { return panes; } double rhythm() const;      // pour les essais : le nombre d'images, et l'âge de ce que montre le verre
    void resized() override;
    void mouseDown (const Mouse&) override; void mouseDrag (const Mouse&) override; void mouseUp (const Mouse&) override; void mouseMove (const Mouse&) override; void mouseExit (const Mouse&) override;
    void mouseDoubleClick (const Mouse&) override; void mouseWheelMove (const Mouse&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<void()> onLogo; std::function<void (float)> onScale;
    Preferences prefs;
    Colour water (Colour otherwise) const { return prefs.spectrum != 0 ? Colour (prefs.spectrum).withMultipliedSaturation (prefs.night ? 1.0f : 0.85f).withMultipliedBrightness (prefs.night ? 1.0f : 0.55f) : otherwise; }      // le spectre
    Colour accent() const { return prefs.accent != 0 ? Colour (prefs.accent) : hex (0x5b8cff); }
    enum Pop { pNone, pSplit, pProcessing, pSettings, pBrowser, pSpan, pShape, pSlope, pLayer, pChannel, pStyle, pSplitPreset, pDetector, pSidechain, pPitch, pBand, pGraph, pBandChannel, pBandLayer, pBandMirror, pBandDuplicate, pColour, pRoot, pScale, pInstances, pWhy, pLicence };
    void open (Pop kind, Rect at) { pops.push_back ({ kind, at }); }
    void close (size_t keep = 0) { if (pops.size() > keep) pops.resize (keep); }
    bool showing (Pop k) const { for (auto& q : pops) if (q.kind == k) return true; return false; }
    void select (int b, bool keep = false);
    void licenceOpen() { close(); open (pLicence, {}); }
    void instancesOpen() { close(); open (pInstances, {}); }

    // ---- pour les essais : mettre la vue dans un état précis
    void showForTest (const String& what);

private:
    using Set = std::vector<int>;
    struct Open { Pop kind; Rect at; };
    // ---- View.cpp : le graphe
    struct Layout { float w = 0, h = 0, zero = 0, step = 0, floor = 0; } at;       // zero : la ligne 0 dB ; step : pixels par dB ; floor : le haut de la règle
    void measure();
    float xOf (float hz) const { return at.w * std::log (hz / 10.0f) / std::log (3000.0f); }
    float hzOf (float x) const { return 10.0f * std::pow (3000.0f, juce::jlimit (0.0f, 1.0f, x / at.w)); }
    float yOf (float db) const { return at.zero - db * at.step; }
    float dbOf (float y) const { return (at.zero - y) / at.step; }
    Pt node (int b) const; float nodeDb (int b) const; float nodeHz (int b) const; Pt handle (int b) const; Pt earPlace (int b) const;
    Colour colour (int b) const;
    struct Trace { BandSettings key; bool valid = false; std::vector<float> db; };
    const std::vector<float>& trace (int b, int which, float hz, float gain);      // 0 : au repos, 1 : en ce moment, 2 : RANGE en entier
    void trait (G&, int b, const std::vector<float>& db, Colour, float w, bool dashed);
    juce::Path pathOf (const std::vector<float>& db, bool closed) const; std::vector<Pt> thin (const std::vector<float>& heights, float slack) const; std::vector<Pt> pointsOf (const std::vector<float>& db) const; juce::Path between (juce::Path there, const std::vector<float>& back) const;
    void paintGraph (G&); void paintDecor (G&); void paintSpectrum (G&); void paintHeat (G&); void paintBands (G&); void paintSums (G&); void paintNodes (G&); void paintRuler (G&); void paintPiano (G&); void paintScale (G&); void paintCursor (G&); void paintTracking (G&); void paintSideRange (G&); void paintTip (G&);
    void glowLine (G&, const juce::Path&, Colour, float w, float strength);
    void graphDown (const Mouse&); void graphDrag (const Mouse&); void graphUp (const Mouse&);
    int nodeAt (Pt) const; int newShape (float hz) const; int addBand (float hz, float db, int shape = -1);
    bool dimmed (int b) const;
    int activeChannel() const { return cur >= 0 ? s.bands[(size_t) cur].channel : focus; }

    // ---- les réglages
    float val (int b, int f) const { auto* q = p.param (b, f); return q->convertFrom0to1 (q->getValue()); }
    void put (juce::RangedAudioParameter*, float v); void put (int b, int f, float v) { put (p.param (b, f), v); }
    void put (int g, float v) { put (p.global (g), v); } float val (int g) const { auto* q = p.global (g); return q->convertFrom0to1 (q->getValue()); }
    void all (int f, float v) { for (int b : chosen()) put (b, f, v); }
    void nudge (int f, float by, float lo, float hi, bool ratio); void reset (int f);
    void letGo();
    Set chosen() const; void remove (Set); void copyBands (const Set&); void pasteBands(); Set duplicate (const Set&, int channel = -1, int layer = -1); void invert (const Set&); void mirror (const Set&, bool channelToo); void toggle (const Set&);
    void setDynamics (int b, bool on); void setClassicOff (int b) { if (b >= 0 && s.bands[(size_t) b].classic) put (b, fClassic, 0); }
    void setTracking (int b, bool on); void setSaturation (int b, bool on);
    bool anySat() const; bool anySplit() const; int satCount() const;
    void hear (Monitor m); void toggleHear (Monitor m) { hear (monitor == m ? Monitor() : m); }
    void type (Rect, const String&, std::function<void (const String&)>, float px, J = J::centred);      // saisir une valeur au clavier

    // ---- Panels.cpp
    void paintHeader (G&); void paintFocus (G&); void paintCard (G&); void paintDynamics (G&, Rect); void paintSaturation (G&, Rect); void sheet (G&, Rect, Colour, float on);
    Rect cardRect() const;
    void pill (G&, const String& id, Rect, const String& text, Colour, bool on, std::function<void()>, float px = 9.0f);
    void bar (G&, const String& id, Rect, float v, float lo, float hi, float def, Colour, std::function<void (float)>, bool centred = false, bool thin = false);
    void slider (G&, const String& id, const String& name, Rect, float v, Colour, std::function<void (float)>, float def, bool below, const String& shown = {});
    void value (G&, const String& id, const String& name, Rect, const String& shown, int field, bool usable, std::function<void (float)> move, std::function<void (const String&)> typed);
    void iconZone (G&, const String& id, Rect, const std::function<void (G&, Rect, Colour)>&, Colour, bool on, std::function<void()>, const String& hint);

    // ---- Menus.cpp
    void paintStages (G&); void paintCards (G&); void paintPops (G&, int from, int upTo);
    Rect panel (G&, const String& id, Rect, Colour edge, float radius = 11);
    void list (G&, const String& id, Rect anchor, const juce::StringArray&, int now, Colour, std::function<void (int)>, float w = 0, size_t keep = 0, bool centred = true, const juce::StringArray& tags = {});
    Rect fit (Rect) const;
    void popSplit (G&, Rect); void popProcessing (G&, Rect); void popSettings (G&, Rect); void popBrowser (G&, Rect); void popSlope (G&, Rect); void popShape (G&, Rect); void popSidechain (G&, Rect); void popPitch (G&, Rect); void popBand (G&, Rect); void popGraph (G&, Rect); void popInstances (G&); void popColour (G&, Rect); void popWhy (G&, Rect); void popRoot (G&, Rect);
    void segment (G&, const String& id, Rect, const juce::StringArray&, int now, Colour, std::function<void (int)>, float px = 8.4f);
    void toggleSwitch (G&, const String& id, Rect row, const String& text, bool on, Colour, std::function<void()>);
    void veil (size_t keep);
    bool row (G&, const String& id, Rect, const String& text, bool usable, std::function<void()>, bool more = false, const String& keys = {});
    void check (G&, const String& id, Rect, const String& text, bool on, std::function<void()>, const String& hint = {});
    String latencyText() const;

    OniriqueEQAudioProcessor& p; std::shared_ptr<void> assets; std::shared_ptr<Cursors> arrows; EngineSettings s; Analyzer pre, post, sideSpectrum;
    int cur = -1, lit = -1, focus = 0, focusLayer = 0, handleLit = -1; std::vector<bool> sel; float span = 12; bool frozen = false, piano = false; Monitor monitor; std::vector<Open> pops; int popAt = 0;
    std::array<std::array<Trace, 3>, kBands> traces; Colour decorTint; juce::Image decor, keys; float decorScale = 0, keysScale = 0; double clock = 0, movedAt = 0, restedAt = 0; int resting = -1; bool asleep = false, inMemory = false; float level = 0, peakHold[2] { -100, -100 }; bool clipped = false;
    // un geste sur le graphe
    enum Drag { dNone, dNode, dRange, dLasso, dCreate, dHear, dLow, dHigh, dBoth, dScLow, dScHigh, dScBoth } drag = dNone; Pt from; std::vector<BandSettings> start; int grabbed = -1; float hearQ = 1; Rect lasso; bool moved = false, locked = false, axisX = false;
    std::vector<juce::RangedAudioParameter*> touched; std::unique_ptr<juce::TextEditor> editor; std::function<void (const String&)> editorDone;
    std::vector<BandSettings> board; String browse, search; float browseScroll = 0; int tips = 0; int historyTick = 0, licenceTick = 0; float instScroll = 0;
    juce::StringArray presetNames; double presetsAt = -10; String savedName; Rect cardNow; bool canUndoNow = false, canRedoNow = false;
    struct Guest { Analyzer spectrum; }; std::map<int, std::unique_ptr<Guest>> guests; int guest = -1, guestBand = -1; float guestTop = 0;
    void applyPreset (const String&);

    // ---- Glass.cpp : le verre des petites fenêtres, et l'activation
    struct Pane { Rect r; int depth = 0, order = 0, seen = 0; juce::Image image, veil, clear, soft; Colour tint; float colour = 0, dark = 0, solid = 0, shade = 0; bool night = false; }; std::vector<Pane> panes; int paneTurn = 0;
    std::vector<juce::Image> layers; float layerScale = 1; double layerMade = 0, cost = 0.005, tickMs = 0;      // les étages de l'image en cours : le graphe, les fiches, puis chaque menu
    static constexpr double kTooSlow = 0.024; bool plain = false; double heavy = 0;      // plain : ce PC peine, les vitres deviennent un simple voile (jusqu'à la prochaine ouverture)
    void glass (G&, Rect, float radius, Colour tint, float colour, int depth, float dark = 0.52f);
    int accentSeen = accentStamp.load(); license::Status licence; bool licenceSeen = false; void checkLicence(); void paintLicencePill (G&, float left, float right); void popLicence (G&);
};
} // namespace onirique::view
