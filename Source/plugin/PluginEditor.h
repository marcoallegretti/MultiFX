#pragma once

#include "PluginProcessor.h"
#include "gui/Controls.h"
#include "gui/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

namespace mfxp
{

class Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor&);
    ~Editor() override;

    static constexpr int margin = 8, headerHeight = 32, gap = 6, padding = 6, titleHeight = 20;
    static constexpr int cellWidth = 76, rowHeight = 88, columns = 13, devices = 7;
    static constexpr int canvasWidth = 2 * margin + columns * cellWidth + devices * 2 * padding + (devices - 1) * gap;
    static constexpr int canvasHeight = headerHeight + titleHeight + 2 * padding + 2 * rowHeight + margin;
    static constexpr int minimumWidth = canvasWidth * 3 / 4;
    static constexpr int maximumWidth = canvasWidth * 2;

    struct Device
    {
        juce::String title;
        juce::Rectangle<int> bounds;
    };

    void paint (juce::Graphics&) override;
    void resized() override;

    const std::vector<Device>& deviceList() const { return deviceAreas; }
    juce::Component* control (const juce::String& parameterId) const;

private:
    class Canvas final : public juce::Component
    {
    public:
        explicit Canvas (Editor& e) : editor (e) { setOpaque (true); }
        void paint (juce::Graphics& g) override { editor.paintCanvas (g); }

    private:
        Editor& editor;
    };

    struct Placement
    {
        juce::Component* component;
        int column, row, span;
    };

    void paintCanvas (juce::Graphics&);
    Knob& knob (const char* parameterId, const juce::String& caption);
    Segmented& segmented (const char* parameterId, const juce::String& caption);
    Toggle& toggle (const char* parameterId, const juce::String& caption);

    Processor& owner;
    Theme look;
    Canvas canvas { *this };
    std::vector<std::unique_ptr<juce::Component>> controls;
    std::vector<Device> deviceAreas;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};

}
