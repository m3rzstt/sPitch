#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "VocalEngine.h"
#include "Parameters.h"
#include "PresetManager.h"

class SPitchProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    SPitchProcessor();
    ~SPitchProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { processBlock (b, m); }   // bypass is smoothed + latency-aligned inside

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "sPitch"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter (sp::ids::bypass); }

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Pitch classes that are currently valid targets (scale / custom / Auto Key / MIDI). Thread-safe. */
    uint16_t getEffectiveMask() const;
    /** Mask of the manually selected key+scale (or custom notes) only. Thread-safe. */
    uint16_t getBaseMask() const;

    juce::AudioProcessorValueTreeState apvts;
    sp::VocalEngine engine;
    sp::PresetManager presets;

private:
    void handleAsyncUpdate() override { setLatencySamples (engine.latency()); }
    void handleMidi (juce::MidiBuffer&);

    static constexpr int kChunk = 1024;
    static constexpr size_t kRing = 1u << 16;

    std::atomic<float> *pPitch, *pRetune, *pHuman, *pDetune, *pIn, *pOut, *pMix, *pBypass, *pKey, *pScale, *pAutoKey, *pMidi,
                       *pFormant, *pFlex, *pTrans, *pVib, *pA4, *pQuality, *pMonitor;
    std::array<std::atomic<float>*, 12> pCustom {};

    juce::SmoothedValue<float> inGain, outGain, mixS, bypassS;
    std::array<std::array<float, kChunk>, 2> inS {}, wetS {}, dryS {};
    std::array<float, kChunk> gIn {}, gOut {}, gMix {}, gByp {};
    std::array<std::vector<float>, 2> rawRing;     // un-processed input, for latency-aligned bypass
    size_t rawPos = 0;

    std::array<bool, 128> held {};
    std::atomic<uint16_t> heldMask { 0 };
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SPitchProcessor)
};
