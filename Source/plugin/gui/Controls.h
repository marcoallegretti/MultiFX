#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace mfxp
{

inline constexpr int captionHeight = 14;
inline constexpr int buttonHeight = 26;

class Dial final : public juce::Slider
{
public:
    static constexpr int dragPixels = 200;
    static constexpr int fineDragPixels = dragPixels * 10;

    void mouseDown (const juce::MouseEvent&) override;
};

class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption);

    void resized() override;

    Dial& dial() { return slider; }
    const juce::Label& caption() const { return label; }

private:
    juce::Label label;
    Dial slider;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

class Toggle final : public juce::TextButton
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption);

private:
    juce::AudioProcessorValueTreeState::ButtonAttachment attachment;
};

class Segmented final : public juce::Component
{
public:
    Segmented (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption);

    void resized() override;

    const juce::Label& caption() const { return label; }
    int segments() const { return (int) buttons.size(); }
    juce::TextButton& segment (int index) { return buttons[(std::size_t) index]; }

private:
    void show (float index);

    juce::Label label;
    std::array<juce::TextButton, 4> buttons;
    juce::ParameterAttachment attachment;
};

}
