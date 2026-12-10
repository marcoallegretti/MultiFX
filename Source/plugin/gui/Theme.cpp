#include "Theme.h"

namespace mfxp
{

Theme::Theme()
{
    setColour (juce::Slider::textBoxTextColourId, palette::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, palette::accent.withAlpha (0.4f));
    setColour (juce::TextEditor::focusedOutlineColourId, palette::accent);
    setColour (juce::CaretComponent::caretColourId, palette::text);
}

juce::Font Theme::font (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

void Theme::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                              float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float stroke = juce::jmax (2.f, radius * 0.13f);
    const float arcRadius = radius - stroke * 0.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float origin = startAngle + (float) (double) slider.getProperties()[originProperty] * (endAngle - startAngle);
    const juce::PathStrokeType strokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::butt);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.f, startAngle, endAngle, true);
    g.setColour (palette::track);
    g.strokePath (track, strokeType);

    if (std::abs (angle - origin) > 1.0e-4f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.f, juce::jmin (origin, angle), juce::jmax (origin, angle), true);
        g.setColour (palette::accent);
        g.strokePath (value, strokeType);
    }

    const auto tip = centre.getPointOnCircumference (arcRadius - stroke * 1.2f, angle);
    const auto base = centre.getPointOnCircumference (radius * 0.18f, angle);
    g.setColour (slider.isMouseOverOrDragging() ? juce::Colours::white : palette::text);
    g.drawLine ({ base, tip }, juce::jmax (1.5f, stroke * 0.7f));
}

void Theme::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
{
    const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = button.getToggleState();
    auto fill = on ? palette::accent : palette::control;
    if (highlighted || down)
        fill = fill.brighter (on ? 0.12f : 0.18f);
    g.setColour (fill);
    g.fillRect (r);
    g.setColour (on ? palette::accent.darker (0.3f) : palette::edge);
    g.drawRect (r, 1.f);
}

void Theme::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setFont (font (12.f, button.getToggleState()));
    g.setColour (button.getToggleState() ? palette::onAccent : palette::text);
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (2, 0), juce::Justification::centred, 1, 0.8f);
}

juce::Label* Theme::createSliderTextBox (juce::Slider& slider)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (slider);
    l->setFont (font (12.f));
    l->setMinimumHorizontalScale (0.8f);
    return l;
}

}
