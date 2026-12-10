#include "Controls.h"

#include "Theme.h"

namespace mfxp
{

namespace
{

void styleCaption (juce::Label& label, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (Theme::font (11.f));
    label.setColour (juce::Label::textColourId, palette::dim);
    label.setJustificationType (juce::Justification::centred);
    label.setMinimumHorizontalScale (0.7f);
    label.setInterceptsMouseClicks (false, false);
    label.setAccessible (false);
}

}

void Dial::mouseDown (const juce::MouseEvent& e)
{
    setMouseDragSensitivity (e.mods.isShiftDown() ? fineDragPixels : dragPixels);
    juce::Slider::mouseDown (e);
}

Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption)
    : attachment (state, parameterId, slider)
{
    auto* p = state.getParameter (parameterId);
    setComponentID (parameterId);
    styleCaption (label, caption);
    addAndMakeVisible (label);

    slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 16);
    slider.setRotaryParameters (juce::degreesToRadians (225.f), juce::degreesToRadians (495.f), true);
    slider.setVelocityModeParameters (1.0, 1, 0.0, false);
    slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    slider.setTitle (p->getName (64));
    const auto& range = p->getNormalisableRange();
    slider.getProperties().set (Theme::originProperty, range.start < 0.f && range.end > 0.f ? (double) range.convertTo0to1 (0.f) : 0.0);
    addAndMakeVisible (slider);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (captionHeight));
    slider.setBounds (r);
}

Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption)
    : juce::TextButton (caption), attachment (state, parameterId, *this)
{
    setComponentID (parameterId);
    setClickingTogglesState (true);
    setTitle (state.getParameter (parameterId)->getName (64));
}

Segmented::Segmented (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& caption)
    : attachment (*state.getParameter (parameterId), [this] (float v) { show (v); })
{
    auto* p = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (parameterId));
    jassert (p != nullptr && p->choices.size() == (int) buttons.size());
    setComponentID (parameterId);
    setTitle (p->getName (64));
    styleCaption (label, caption);
    addAndMakeVisible (label);

    for (int i = 0; i < (int) buttons.size(); ++i)
    {
        auto& b = buttons[(std::size_t) i];
        b.setButtonText (p->choices[i]);
        b.setTitle (p->getName (64) + " " + p->choices[i]);
        b.onClick = [this, i] { attachment.setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    attachment.sendInitialUpdate();
}

void Segmented::show (float index)
{
    const int selected = juce::roundToInt (index);
    for (int i = 0; i < (int) buttons.size(); ++i)
        buttons[(std::size_t) i].setToggleState (i == selected, juce::dontSendNotification);
}

void Segmented::resized()
{
    auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), buttonHeight);
    label.setBounds (r.getX(), r.getY() - captionHeight - 2, r.getWidth(), captionHeight);
    const int w = r.getWidth() / (int) buttons.size();
    for (auto& b : buttons)
        b.setBounds (r.removeFromLeft (w).reduced (1, 0));
}

}
