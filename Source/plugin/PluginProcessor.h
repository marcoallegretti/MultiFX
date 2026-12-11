#pragma once

#include "Parameters.h"
#include "dsp/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace mfxp
{

class Processor final : public juce::AudioProcessor
{
public:
    Processor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { handleBlock (buffer, false); }
    void processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override { handleBlock (buffer, true); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MultiFX"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& state() { return parameters; }
    mfx::Settings settings() const;
    int editorWidth() const { return savedEditorWidth.load(); }
    void setEditorWidth (int width) { savedEditorWidth.store (width); }

    static constexpr double bypassFadeSeconds = 0.02;

private:
    void handleBlock (juce::AudioBuffer<float>& buffer, bool bypassed);
    void render (juce::AudioBuffer<float>& buffer, bool bypassed);
    void copyMonoInput (juce::AudioBuffer<float>& buffer) const;
    void followHostTempo();

    juce::AudioProcessorValueTreeState parameters;
    ParameterSet parameterSet;
    mfx::Engine engine;

    juce::AudioBuffer<float> dryCopy;
    float processedShare = 1.f;
    float fadeStep {};
    bool firstBlock = true;
    std::atomic<bool> prepared { false };
    std::atomic<bool> resetPending { false };
    std::atomic<int> savedEditorWidth { 0 };
    std::atomic<float> hostTempo { mfx::ranges::bpm.initial };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};

}
