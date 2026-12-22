#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include "License/LicenseGuard.h"
#include "Legacy.h"
#include "StockPresets.h"
#include "Instances.h"
#include "EditHistory.h"

class OniriqueEQAudioProcessor : public juce::AudioProcessor,
                                 private juce::AudioProcessorParameter::Listener,
                                 private juce::Timer
{
public:
    OniriqueEQAudioProcessor();
    ~OniriqueEQAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Le bypass du DAW pilote directement le paramètre "Bypass" (fondu propre + latence alignée)
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter (onirique::ids::bypass); }

    const juce::String getName() const override { return "ONIRIQUE EQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- les autres ONIRIQUE EQ de la session (fenêtre INSTANCES)
    juce::SharedResourcePointer<onirique::EqInstances> instances;
    int getInstanceId() const noexcept { return instanceId; }
    void updateTrackProperties (const TrackProperties& p) override
    {
        const juce::ScopedLock sl (trackLock);
        trackName = p.name.value_or (juce::String());
        trackColour = juce::Colour (p.colourARGB.value_or (0u));
        hasTrackColour = p.colourARGB.has_value();
    }
    juce::String getTrackName() const { const juce::ScopedLock sl (trackLock); return trackName; }
    bool getTrackColour (juce::Colour& c) const { const juce::ScopedLock sl (trackLock); c = trackColour; return hasTrackColour; }
    onirique::SpectrumTap shareTap;   // le spectre de sortie, pour la fenêtre INSTANCES d'un autre EQ

    juce::AudioProcessorValueTreeState apvts;
    /** Les presets d'usine et ceux de l'utilisateur, la comparaison A/B. */
    onirique::PresetBank presets { apvts, "EQ", onirique::eqpresets::stockPresets(), onirique::eqpresets::tagNames(),
                                   onirique::eqpresets::notStored() };
    /** ANNULER / RÉTABLIR (gardé ici : fermer la fenêtre ne le perd pas). */
    onirique::EditHistory history { apvts };

    // ---- pour l'interface (fil des messages)
    juce::RangedAudioParameter* param (int band, int field) const noexcept { return bandParams[band][field]; }
    juce::RangedAudioParameter* global (int g) const noexcept { return globalParams[g]; }
    /** Tous les réglages tels que le moteur les lit (y compris une ancienne automation en cours). */
    void read (onirique::EngineSettings&) const noexcept;
    /** Le moteur qui sonne en ce moment. */
    onirique::Engine& engine() noexcept { return *engines[shown]; }
    void setMonitor (const onirique::Monitor& m) { { const juce::SpinLock::ScopedLockType sl (monitorLock); monitor = m; } }
    onirique::Monitor getMonitor() const { const juce::SpinLock::ScopedLockType sl (monitorLock); return monitor; }
    // le DAW envoie un sidechain avec du signal (ces dernières secondes)
    std::atomic<bool> sidechainLive { false };

private:
    // un réglage a bougé : d'où vient-il ? (Legacy.h : une automation d'avant le remaster garde la main sur sa bande)
    struct Place { bool legacy = false; int band = -1, field = -1; };
    void parameterValueChanged (int index, float) override;
    void parameterGestureChanged (int, bool) override {}
    void timerCallback() override;
    void forward();                  // les anciens réglages automatisés -> les nouveaux, pour l'écran et l'enregistrement
    float legacyValue (int band, int field) const noexcept { return legacyParams[band][field]->convertFrom0to1 (legacyParams[band][field]->getValue()); }

    juce::RangedAudioParameter *bandParams[onirique::kBands][onirique::kFields] {}, *globalParams[onirique::kGlobals] {}, *legacyParams[8][onirique::legacy::kLegacy] {};
    std::atomic<float>*raw[onirique::kBands][onirique::kFields] {}, *rawGlobal[onirique::kGlobals] {}, *rawLegacy[8][onirique::legacy::kLegacy] {};
    std::atomic<float> *pPower = nullptr, *pBypass = nullptr, *pOutput = nullptr, *pMode = nullptr;
    std::vector<Place> places;
    std::atomic<juce::uint64> legacyOwns[8] {};    // un bit par nouveau champ : l'ancien réglage le commande
    std::atomic<juce::uint32> legacyMoved[8] {};   // un bit par ancien champ à recopier
    std::atomic<bool> loading { false };

    // Changer ce qui fixe le retard prépare un second moteur à côté ; quand il est plein du même son, on passe de l'un à l'autre
    // en fondu. Le son ne s'arrête jamais.
    void configure();
    onirique::EngineSettings settingsNow() const noexcept;
    std::unique_ptr<onirique::Engine> engines[2];
    int shown = 0; std::atomic<int> active { 0 }; std::atomic<bool> incoming { false }; std::atomic<juce::uint32> lastBlock { 0 };
    int primed = 0, crossed = 0; juce::AudioBuffer<float> second;
    onirique::EngineSettings live, kept[2];

    mutable juce::SpinLock monitorLock; onirique::Monitor monitor;
    double currentRate = 0.0;
    int currentBlock = 512, scSilentSamples = 0;
    int instanceId = 0;
    juce::CriticalSection trackLock;
    juce::String trackName;
    juce::Colour trackColour;
    bool hasTrackColour = false;

public:
    /** Licence ONIRIQUE (acheté, essai, démo) : voir License/LicenseGuard.h. */
    onirique::license::Guard license { "onirique-eq" };

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OniriqueEQAudioProcessor)
};
