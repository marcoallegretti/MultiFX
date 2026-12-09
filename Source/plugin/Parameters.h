#pragma once

#include "dsp/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace mfxp
{

namespace id
{
    inline constexpr auto cutoff = "cutoff";
    inline constexpr auto resonance = "resonance";
    inline constexpr auto highPass = "highPass";
    inline constexpr auto drive = "drive";
    inline constexpr auto ringFrequency = "ringFrequency";
    inline constexpr auto ringAmount = "ringAmount";
    inline constexpr auto stutterRate = "stutterRate";
    inline constexpr auto stutterAmount = "stutterAmount";
    inline constexpr auto bpm = "bpm";
    inline constexpr auto division = "division";
    inline constexpr auto feedback = "feedback";
    inline constexpr auto pitch = "pitch";
    inline constexpr auto tapeSpeed = "tapeSpeed";
    inline constexpr auto feedbackCutoff = "feedbackCutoff";
    inline constexpr auto pingPong = "pingPong";
    inline constexpr auto freeze = "freeze";
    inline constexpr auto bits = "bits";
    inline constexpr auto mix = "mix";
    inline constexpr auto outputGain = "outputGain";
    inline constexpr auto limiter = "limiter";
}

const juce::StringArray& divisionNames();

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

class ParameterSet
{
public:
    explicit ParameterSet (juce::AudioProcessorValueTreeState& state);

    mfx::Settings settings() const;

private:
    std::atomic<float>* cutoff;
    std::atomic<float>* resonance;
    std::atomic<float>* highPass;
    std::atomic<float>* drive;
    std::atomic<float>* ringFrequency;
    std::atomic<float>* ringAmount;
    std::atomic<float>* stutterRate;
    std::atomic<float>* stutterAmount;
    std::atomic<float>* bpm;
    std::atomic<float>* division;
    std::atomic<float>* feedback;
    std::atomic<float>* pitch;
    std::atomic<float>* tapeSpeed;
    std::atomic<float>* feedbackCutoff;
    std::atomic<float>* pingPong;
    std::atomic<float>* freeze;
    std::atomic<float>* bits;
    std::atomic<float>* mix;
    std::atomic<float>* outputGain;
    std::atomic<float>* limiter;
};

}
