#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace onirique;

OniriqueEQAudioProcessor::OniriqueEQAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          // SIDECHAIN : l'entrée que les bandes en EXT écoutent (désactivée tant que le DAW ne l'envoie pas)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    places.resize ((size_t) getParameters().size());
    auto take = [this] (const juce::String& id, juce::RangedAudioParameter*& p, std::atomic<float>*& r, Place where)
    {
        p = apvts.getParameter (id); r = apvts.getRawParameterValue (id); jassert (p != nullptr);
        places[(size_t) p->getParameterIndex()] = where; if (where.band >= 0) p->addListener (this);
    };
    for (int b = 0; b < kBands; ++b) for (int f = 0; f < kFields; ++f) take (ids::band (b, f), bandParams[b][f], raw[b][f], { false, b < 8 ? b : -1, f });
    for (int g = 0; g < kGlobals; ++g) take (ids::global (g), globalParams[g], rawGlobal[g], {});
    for (int b = 0; b < 8; ++b) for (int f = 0; f < legacy::kLegacy; ++f) take (legacy::id (b, f), legacyParams[b][f], rawLegacy[b][f], { true, b, f });
    pPower  = apvts.getRawParameterValue (ids::peqPower);
    pBypass = apvts.getRawParameterValue (ids::bypass);
    pOutput = apvts.getRawParameterValue (ids::output);
    pMode   = apvts.getRawParameterValue (ids::phaseMode);
    presets.upgrade = [] (juce::ValueTree& v) { legacy::upgradeSnapshot (v); };   // presets perso, A/B, copier-coller d'avant

    engines[0] = std::make_unique<Engine>();
    apvts.state.setProperty ("preset", "Init", nullptr);   // l'état de départ : les valeurs par défaut
    eqpresets::importOldUserPresets (presets);
    instanceId = instances->add (this);   // visible dans la fenêtre INSTANCES des autres ONIRIQUE EQ
    startTimerHz (30);
}

OniriqueEQAudioProcessor::~OniriqueEQAudioProcessor()
{
    instances->remove (instanceId);   // d'abord : plus personne ne lit ni ne règle cet EQ
    stopTimer();
    for (int b = 0; b < 8; ++b) { for (auto* p : bandParams[b]) p->removeListener (this); for (auto* p : legacyParams[b]) p->removeListener (this); }
}

//==============================================================================
void OniriqueEQAudioProcessor::read (EngineSettings& s) const noexcept
{
    for (int b = 0; b < kBands; ++b)
    {
        auto& to = s.bands[(size_t) b]; const auto own = b < 8 ? legacyOwns[b].load (std::memory_order_relaxed) : 0;
        put (to, fUsed, raw[b][fUsed]->load (std::memory_order_relaxed)); if (! to.used && own == 0) continue;
        for (int f = 1; f < kFields; ++f) put (to, f, raw[b][f]->load (std::memory_order_relaxed));
        // un réglage voyage entre 0 et 1 en simple précision : les décibels et les hertz retrouvent leur valeur ronde
        for (auto* v : { &to.gain, &to.range, &to.thr, &to.freq }) *v = (float) (std::round ((double) *v * 1000.0) / 1000.0); if (to.type == 0 || to.type == 5) to.q = (float) (std::round ((double) to.q * 10000.0) / 10000.0); else if (to.classic) { const double was = to.q * 0.70710678118, near = std::round (was * 100.0) / 100.0; if (std::abs (was - near) < 3.0e-6) to.q = (float) (near / 0.70710678118); }
        if (own != 0) for (int f = 0; f < legacy::kLegacy; ++f) legacy::translate (f, [&] (int k) { return rawLegacy[b][k]->load (std::memory_order_relaxed); }, [&] (int field, float v) { if (own >> field & 1) put (to, field, v); });
    }
    auto g = [this] (int i) { return rawGlobal[i]->load (std::memory_order_relaxed); };
    s.phase = juce::jlimit (0, 2, juce::roundToInt (pMode->load())); s.quality = juce::roundToInt (g (gQuality));
    s.hq = g (gHq) > 0.5f || (g (gHqRender) > 0.5f && isNonRealtime()); s.autoGain = g (gAutoGain) > 0.5f; s.spectralLinear = g (gSpecLinear) > 0.5f;
    s.sensitivity = g (gSensitivity); s.root = juce::roundToInt (g (gRoot)); s.scale = juce::roundToInt (g (gScale)); s.custom = juce::roundToInt (g (gNotes));
    s.split.preset = juce::roundToInt (g (gSplitPreset)); s.split.detector = juce::roundToInt (g (gSplitDetector)); s.split.depth = g (gSplitDepth); s.split.selLow = g (gSplitSelLow); s.split.selHigh = g (gSplitSelHigh);
    s.split.decayLow = g (gSplitDecayLow); s.split.decayHigh = g (gSplitDecayHigh); s.split.smoothness = g (gSplitSmooth);
    s.on = pPower->load() > 0.5f; s.bypass = pBypass->load() > 0.5f; s.output = pOutput->load();
    { const juce::SpinLock::ScopedTryLockType sl (monitorLock); if (sl.isLocked()) s.monitor = monitor; }
}
EngineSettings OniriqueEQAudioProcessor::settingsNow() const noexcept { EngineSettings s; read (s); return s; }

/*  Un ancien réglage qui bouge (automation d'un projet d'avant) prend la main sur les champs qu'il commande, tout de suite dans
    le son. Un nouveau réglage qui s'en écarte la reprend. */
void OniriqueEQAudioProcessor::parameterValueChanged (int index, float)
{
    if (loading.load() || index < 0 || index >= (int) places.size()) return; const auto w = places[(size_t) index]; if (w.band < 0) return;
    auto get = [&] (int k) { return legacyValue (w.band, k); };
    if (w.legacy)
    {
        juce::uint64 bits = 0; legacy::translate (w.field, get, [&] (int f, float) { bits |= (juce::uint64) 1 << f; });
        legacyOwns[w.band].fetch_or (bits); legacyMoved[w.band].fetch_or ((juce::uint32) 1 << w.field); return;
    }
    const auto bit = (juce::uint64) 1 << w.field; if ((legacyOwns[w.band].load() & bit) == 0) return;
    auto* p = bandParams[w.band][w.field]; const float now = p->getValue(); bool same = false;
    for (int f = 0; f < legacy::kLegacy; ++f) legacy::translate (f, get, [&] (int k, float v) { if (k == w.field && std::abs (p->convertTo0to1 (v) - now) < 1.0e-4f) same = true; });
    if (! same) legacyOwns[w.band].fetch_and (~bit);
}
void OniriqueEQAudioProcessor::forward()
{
    for (int b = 0; b < 8; ++b)
    {
        const auto moved = legacyMoved[b].exchange (0); if (moved == 0) continue;
        for (int f = 0; f < legacy::kLegacy; ++f) if (moved >> f & 1) legacy::translate (f, [&] (int k) { return legacyValue (b, k); }, [&] (int field, float v)
        {
            if ((legacyOwns[b].load() >> field & 1) == 0) return; auto* p = bandParams[b][field]; const float to = p->convertTo0to1 (v); if (std::abs (to - p->getValue()) > 1.0e-6f) p->setValueNotifyingHost (to);
        });
    }
}

//==============================================================================
bool OniriqueEQAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (layouts.getMainInputChannelSet() != out) return false;
    // le sidechain : absent, mono ou stéréo
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void OniriqueEQAudioProcessor::configure()      // le son est arrêté : un seul moteur, tout neuf
{
    incoming = false; const int at = active.load(); engines[1 - at].reset(); if (engines[at] == nullptr) engines[at] = std::make_unique<Engine>(); shown = at;
    live = settingsNow(); kept[at] = live; engines[at]->prepare (Plan::from (live), currentRate, currentBlock, juce::jmax (1, getMainBusNumOutputChannels()), live);
    setLatencySamples (engines[at]->getLatency());
}

void OniriqueEQAudioProcessor::prepareToPlay (double sr, int block)
{
    license.refresh();   // beaucoup de DAW rappellent prepareToPlay juste avant un export

    // Toute l'allocation se fait ici ; processBlock n'alloue rien.
    currentRate = sr; currentBlock = juce::jmax (1, block); second.setSize (2, currentBlock);
    configure();
}

void OniriqueEQAudioProcessor::timerCallback()
{
    forward(); if (currentRate <= 0.0) return;
    if (const int at = active.load(); at != shown)      // le nouveau moteur a pris la suite
    {
        shown = at; engines[1 - at].reset(); setLatencySamples (engines[at]->getLatency());
    }
    if (incoming.load()) return; const auto s = settingsNow(); const auto plan = Plan::from (s); if (plan == engines[shown]->getPlan()) return;
    if (juce::Time::getMillisecondCounter() - lastBlock.load() > 400) { const juce::ScopedLock sl (getCallbackLock()); if (juce::Time::getMillisecondCounter() - lastBlock.load() > 400) { configure(); return; } }
    auto next = std::make_unique<Engine>(); next->prepare (plan, currentRate, currentBlock, engines[shown]->channelCount(), s);
    const juce::ScopedLock sl (getCallbackLock()); engines[1 - shown] = std::move (next); kept[1 - shown] = s; primed = crossed = 0; incoming = true;
}

void OniriqueEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int total = buffer.getNumSamples();
    // le son : le bus principal seulement (le sidechain, quand le DAW l'envoie, arrive dans les canaux suivants)
    auto mainBus = getBusBuffer (buffer, true, 0);
    const int numCh = juce::jmin (mainBus.getNumChannels(), 2);

    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, total);
    if (numCh < 1 || total < 1 || currentRate <= 0.0)
        return;
    lastBlock.store (juce::Time::getMillisecondCounter());

    // SIDECHAIN : l'entrée que les bandes en EXT écoutent ; « vivant » tant qu'il porte du signal
    const float* sc[2] { nullptr, nullptr };
    int scCh = 0;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        auto scBus = getBusBuffer (buffer, true, 1);
        scCh = juce::jmin (2, scBus.getNumChannels());
        float pk = 0.0f;
        for (int c = 0; c < scCh; ++c) { sc[c] = scBus.getReadPointer (c); pk = juce::jmax (pk, scBus.getMagnitude (c, 0, total)); }
        scSilentSamples = pk > 1.0e-4f ? 0 : juce::jmin (scSilentSamples + total, 1 << 28);
    }
    else
        scSilentSamples = 1 << 28;
    sidechainLive.store (scCh > 0 && scSilentSamples < (int) (3.0 * getSampleRate()), std::memory_order_relaxed);

    read (live); if (isNonRealtime() && Plan::from (live) != engines[active.load()]->getPlan()) configure();      // un export : le bon moteur dès la première note

    // Un moteur ne reçoit que des réglages faits pour lui : si le plan change (HQ, split...), l'ancien garde les siens
    // jusqu'à la fin du fondu. Sans cela, il changeait de chemin d'un coup, et ça claquait.
    { const auto plan = Plan::from (live); for (int e = 0; e < 2; ++e) if (engines[e] != nullptr && (e == active.load() || incoming.load()) && engines[e]->getPlan() == plan) kept[e] = live; }

    // un hôte peut envoyer plus d'échantillons qu'annoncé : traité par morceaux
    float* ch[2] { mainBus.getWritePointer (0), numCh > 1 ? mainBus.getWritePointer (1) : nullptr };
    for (int start = 0; start < total; start += currentBlock)
    {
        const int n = juce::jmin (currentBlock, total - start), at = active.load();
        float* part[2] { ch[0] + start, ch[1] != nullptr ? ch[1] + start : nullptr };
        const float* scPart[2] { sc[0] != nullptr ? sc[0] + start : nullptr, sc[1] != nullptr ? sc[1] + start : nullptr }; const auto* const* key = scCh > 0 ? scPart : nullptr;
        juce::AudioBuffer<float> view (part, numCh, n); auto* next = incoming.load() ? engines[1 - at].get() : nullptr;
        if (next == nullptr) { engines[at]->process (view, kept[at], key, scCh); continue; }

        float* other[2] { second.getWritePointer (0), second.getWritePointer (1) }; juce::AudioBuffer<float> copy (other, numCh, n); for (int c = 0; c < numCh; ++c) copy.copyFrom (c, 0, view, c, 0, n);
        engines[at]->process (view, kept[at], key, scCh); next->process (copy, kept[1 - at], key, scCh); primed += n;
        if (primed < next->getLatency() + (int) (0.03 * currentRate)) continue;
        const int length = (int) (0.03 * currentRate); for (int i = 0; i < n; ++i) { const float w = juce::jmin (1.0f, (float) ++crossed / (float) length), a = 0.5f - 0.5f * std::cos (w * juce::MathConstants<float>::pi); for (int c = 0; c < numCh; ++c) part[c][i] += a * (other[c][i] - part[c][i]); }
        if (crossed >= length) { active.store (1 - at); incoming.store (false); }
    }
    shareTap.push (ch[0], ch[1], total);    // fenêtre INSTANCES (des autres EQ, ou de celui-ci)
    license.process (buffer, getSampleRate(), isNonRealtime());
}

juce::AudioProcessorEditor* OniriqueEQAudioProcessor::createEditor()
{
    return new OniriqueEQAudioProcessorEditor (*this);
}

//==============================================================================
void OniriqueEQAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    // ce qui est à sa valeur par défaut n'est pas écrit (il y revient à l'ouverture) ; la première bande dit la version
    const auto mark = ids::band (0, fUsed);
    for (int i = state.getNumChildren(); --i >= 0;)
    {
        const auto c = state.getChild (i); if (! c.hasType ("PARAM") || c["id"].toString() == mark) continue;
        if (auto* p = apvts.getParameter (c["id"].toString())) if (std::abs (p->convertTo0to1 ((float) c["value"]) - p->getDefaultValue()) < 1.0e-7f) state.removeChild (i, nullptr);
    }
    presets.writeState (state);   // le côté A/B écouté, et l'autre
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void OniriqueEQAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            // un projet enregistré avec l'ancienne barre : le nom de son preset suit
            if (! state.hasProperty ("preset") && state.hasProperty ("presetName"))
                state.setProperty ("preset", state["presetName"], nullptr);
            presets.readState (state);
            legacy::upgradeState (state);   // un projet d'avant le remaster garde son son
            loading = true; apvts.replaceState (state); loading = false;
            for (int b = 0; b < 8; ++b) { legacyOwns[b] = 0; legacyMoved[b] = 0; }
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OniriqueEQAudioProcessor();
}
