#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace mfxp
{

namespace palette
{
    inline const juce::Colour background { 0xff1c1c1c };
    inline const juce::Colour panel { 0xff2c2c2c };
    inline const juce::Colour titleBar { 0xff363636 };
    inline const juce::Colour edge { 0xff141414 };
    inline const juce::Colour track { 0xff4a4a4a };
    inline const juce::Colour control { 0xff3d3d3d };
    inline const juce::Colour text { 0xffd8d8d8 };
    inline const juce::Colour dim { 0xff8e8e8e };
    inline const juce::Colour accent { 0xffffa133 };
    inline const juce::Colour onAccent { 0xff161616 };
}

class Theme final : public juce::LookAndFeel_V4
{
public:
    static constexpr auto originProperty = "origin";

    Theme();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    static juce::Font font (float height, bool bold = false);
};

}
