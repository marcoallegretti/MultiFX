#include "PluginEditor.h"

namespace mfxp
{

Editor::Editor (Processor& p)
    : juce::AudioProcessorEditor (p), owner (p)
{
    setOpaque (true);
    addAndMakeVisible (canvas);
    canvas.setBounds (0, 0, canvasWidth, canvasHeight);

    const auto text = [] (const char* utf8) { return juce::String::fromUTF8 (utf8); };
    struct Plan
    {
        juce::String title;
        int width;
        std::vector<Placement> items;
    };
    const std::vector<Plan> plans {
        { "Filtro", 2, { { &knob (id::cutoff, "Cutoff"), 0, 0, 1 },
                         { &knob (id::resonance, "Risonanza"), 1, 0, 1 },
                         { &toggle (id::highPass, "Passa-alto"), 0, 1, 1 } } },
        { "Distorsione", 1, { { &knob (id::drive, "Drive"), 0, 0, 1 } } },
        { "Ring Mod", 1, { { &knob (id::ringFrequency, "Frequenza"), 0, 0, 1 },
                           { &knob (id::ringAmount, text ("Quantit\xc3\xa0")), 0, 1, 1 } } },
        { "Stutter", 1, { { &knob (id::stutterRate, text ("Velocit\xc3\xa0")), 0, 0, 1 },
                          { &knob (id::stutterAmount, text ("Quantit\xc3\xa0")), 0, 1, 1 } } },
        { "Delay", 5, { { &knob (id::bpm, "BPM"), 0, 0, 1 },
                        { &knob (id::feedback, "Feedback"), 1, 0, 1 },
                        { &knob (id::pitch, "Pitch"), 2, 0, 1 },
                        { &knob (id::tapeSpeed, text ("Velocit\xc3\xa0 nastro")), 3, 0, 1 },
                        { &knob (id::feedbackCutoff, "Filtro feedback"), 4, 0, 1 },
                        { &segmented (id::division, "Divisione"), 0, 1, 2 },
                        { &toggle (id::pingPong, "Ping-Pong"), 2, 1, 1 },
                        { &toggle (id::freeze, "Freeze"), 3, 1, 1 } } },
        { "Bitcrush", 1, { { &knob (id::bits, "Bit"), 0, 0, 1 } } },
        { "Uscita", 2, { { &knob (id::mix, "Mix"), 0, 0, 1 },
                         { &knob (id::outputGain, "Volume uscita"), 1, 0, 1 },
                         { &toggle (id::limiter, "Limiter"), 0, 1, 1 } } },
    };

    int x = margin;
    for (const auto& plan : plans)
    {
        const juce::Rectangle<int> area (x, headerHeight, plan.width * cellWidth + 2 * padding, titleHeight + 2 * padding + 2 * rowHeight);
        deviceAreas.push_back ({ plan.title, area });
        const auto origin = area.getTopLeft() + juce::Point<int> (padding, titleHeight + padding);
        for (const auto& item : plan.items)
        {
            const juce::Rectangle<int> cell (origin.x + item.column * cellWidth, origin.y + item.row * rowHeight, item.span * cellWidth, rowHeight);
            if (dynamic_cast<Toggle*> (item.component) != nullptr)
                item.component->setBounds (cell.withSizeKeepingCentre (cellWidth - 12, buttonHeight));
            else
                item.component->setBounds (cell.reduced (2, 0));
        }
        x = area.getRight() + gap;
    }
    jassert (x - gap + margin == canvasWidth);
    setLookAndFeel (&look);

    const int saved = owner.editorWidth();
    const int width = saved > 0 ? juce::jlimit (minimumWidth, maximumWidth, saved) : canvasWidth;
    setSize (width, juce::roundToInt ((double) width * canvasHeight / canvasWidth));
    setResizable (true, true);
    setResizeLimits (minimumWidth, minimumWidth * canvasHeight / canvasWidth, maximumWidth, maximumWidth * canvasHeight / canvasWidth);
    getConstrainer()->setFixedAspectRatio ((double) canvasWidth / (double) canvasHeight);
}

Editor::~Editor()
{
    setLookAndFeel (nullptr);
}

Knob& Editor::knob (const char* parameterId, const juce::String& caption)
{
    auto k = std::make_unique<Knob> (owner.state(), parameterId, caption);
    auto& result = *k;
    canvas.addAndMakeVisible (result);
    controls.push_back (std::move (k));
    return result;
}

Segmented& Editor::segmented (const char* parameterId, const juce::String& caption)
{
    auto s = std::make_unique<Segmented> (owner.state(), parameterId, caption);
    auto& result = *s;
    canvas.addAndMakeVisible (result);
    controls.push_back (std::move (s));
    return result;
}

Toggle& Editor::toggle (const char* parameterId, const juce::String& caption)
{
    auto t = std::make_unique<Toggle> (owner.state(), parameterId, caption);
    auto& result = *t;
    canvas.addAndMakeVisible (result);
    controls.push_back (std::move (t));
    return result;
}

juce::Component* Editor::control (const juce::String& parameterId) const
{
    for (const auto& c : controls)
        if (c->getComponentID() == parameterId)
            return c.get();
    return nullptr;
}

void Editor::paint (juce::Graphics& g)
{
    g.fillAll (palette::background);
}

void Editor::paintCanvas (juce::Graphics& g)
{
    g.fillAll (palette::background);

    auto top = juce::Rectangle<int> (margin, 0, canvasWidth - 2 * margin, headerHeight);
    g.setColour (palette::text);
    g.setFont (Theme::font (16.f, true));
    const auto product = owner.getName();
    const int productWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), product);
    g.drawText (product, top.removeFromLeft (productWidth + 10), juce::Justification::centredLeft, false);
    g.setColour (palette::dim);
    g.setFont (Theme::font (12.f));
    g.drawText ("Ivan de Carolis", top, juce::Justification::centredLeft, false);

    for (const auto& d : deviceAreas)
    {
        g.setColour (palette::panel);
        g.fillRect (d.bounds);
        auto title = d.bounds.withHeight (titleHeight);
        g.setColour (palette::titleBar);
        g.fillRect (title);
        g.setColour (palette::text);
        g.setFont (Theme::font (12.f, true));
        g.drawText (d.title, title.reduced (padding, 0), juce::Justification::centredLeft, true);
        g.setColour (palette::edge);
        g.drawRect (d.bounds, 1);
    }
}

void Editor::resized()
{
    const float scale = juce::jmin ((float) getWidth() / (float) canvasWidth, (float) getHeight() / (float) canvasHeight);
    canvas.setTransform (juce::AffineTransform::scale (scale));
    owner.setEditorWidth (juce::roundToInt (scale * (float) canvasWidth));
}

}
