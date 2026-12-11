#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace
{

using E = mfxp::Editor;

juce::String captionOf (juce::Component& c)
{
    if (auto* k = dynamic_cast<mfxp::Knob*> (&c))
        return k->caption().getText();
    if (auto* s = dynamic_cast<mfxp::Segmented*> (&c))
        return s->caption().getText();
    if (auto* t = dynamic_cast<mfxp::Toggle*> (&c))
        return t->getButtonText();
    return {};
}

juce::String deviceOf (mfxp::Processor& p, juce::AudioProcessorParameter* param)
{
    const auto groups = p.getParameterTree().getGroupsForParameter (param);
    return groups.isEmpty() ? juce::String ("Uscita") : groups.getLast()->getName();
}

int heightFor (int width)
{
    return juce::roundToInt ((double) width * E::canvasHeight / E::canvasWidth);
}

juce::String idOf (juce::AudioProcessorParameter* param)
{
    return dynamic_cast<juce::RangedAudioParameter*> (param)->getParameterID();
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> downAt, juce::ModifierKeys mods)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.f, 0.f, 0.f, 0.f, 0.f, &c, &c, now, downAt, now, 1, at != downAt };
}

void drag (mfxp::Dial& dial, float pixelsUp, juce::ModifierKeys pressed, juce::ModifierKeys dragged)
{
    const juce::Point<float> start (dial.getWidth() * 0.5f, dial.getHeight() * 0.5f);
    const auto middle = start.translated (0.f, -pixelsUp * 0.5f);
    const auto end = start.translated (0.f, -pixelsUp);
    const auto button = juce::ModifierKeys::leftButtonModifier;
    dial.mouseDown (mouse (dial, start, start, pressed.withFlags (button)));
    dial.mouseDrag (mouse (dial, middle, start, pressed.withFlags (button)));
    dial.mouseDrag (mouse (dial, end, start, dragged.withFlags (button)));
    dial.mouseUp (mouse (dial, end, start, dragged));
}

juce::Label* valueBox (mfxp::Dial& dial)
{
    for (auto* child : dial.getChildren())
        if (auto* box = dynamic_cast<juce::Label*> (child))
            return box;
    return nullptr;
}

std::unique_ptr<juce::XmlElement> stateOf (mfxp::Processor& p)
{
    juce::MemoryBlock data;
    p.getStateInformation (data);
    return juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
}

void load (mfxp::Processor& p, const juce::XmlElement& xml)
{
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (xml, data);
    p.setStateInformation (data.getData(), (int) data.getSize());
}

class EditorTests final : public juce::UnitTest
{
public:
    EditorTests() : juce::UnitTest ("Editor", "Editor") {}

    void runTest() override
    {
        beginTest ("The processor creates this editor");
        {
            mfxp::Processor p;
            expect (p.hasEditor());
            std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
            expect (dynamic_cast<E*> (editor.get()) != nullptr);
        }

        beginTest ("Each of the 19 parameters has exactly one control, inside the panel named after its group, captioned with its name or the last words of it, and no two controls overlap; the panels run in signal order");
        {
            mfxp::Processor p;
            E editor (p);
            expectEquals (p.getParameters().size(), 19);
            expectEquals (editor.getChildComponent (0)->getNumChildComponents(), 19);
            juce::Array<juce::Rectangle<int>> placed;
            for (auto* param : p.getParameters())
            {
                auto* control = editor.control (idOf (param));
                expect (control != nullptr, idOf (param));
                if (control == nullptr)
                    continue;
                const auto name = param->getName (1024);
                const auto caption = captionOf (*control);
                expect (caption.isNotEmpty() && (name == caption || name.endsWith (" " + caption)), name + " / " + caption);

                const auto bounds = control->getBounds();
                int containing = 0;
                for (const auto& d : editor.deviceList())
                    if (d.bounds.contains (bounds))
                    {
                        ++containing;
                        expectEquals (d.title, deviceOf (p, param), name);
                    }
                expectEquals (containing, 1, name);
                for (const auto& other : placed)
                    expect (! other.intersects (bounds), name);
                placed.add (bounds);
            }

            const juce::StringArray order { "Filtro", "Distorsione", "Ring Mod", "Stutter", "Delay", "Bitcrush", "Uscita" };
            expectEquals ((int) editor.deviceList().size(), order.size());
            for (int i = 0; i < order.size() && i < (int) editor.deviceList().size(); ++i)
            {
                expectEquals (editor.deviceList()[(std::size_t) i].title, order[i]);
                if (i > 0)
                    expect (editor.deviceList()[(std::size_t) i].bounds.getX() > editor.deviceList()[(std::size_t) i - 1].bounds.getRight());
            }
            expectEquals (editor.deviceList().back().bounds.getRight() + E::margin, E::canvasWidth);
            expectEquals (editor.deviceList().back().bounds.getBottom() + E::margin, E::canvasHeight);
        }

        beginTest ("Moving each control moves its parameter to both range ends and the parameter moving from the host moves the control; each dial's double-click value is its default, and the Divisione segments are labelled with its choices");
        {
            mfxp::Processor p;
            E editor (p);
            for (auto* param : p.getParameters())
            {
                auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param);
                const auto pid = ranged->getParameterID();
                const auto& range = ranged->getNormalisableRange();
                auto* raw = p.state().getRawParameterValue (pid);
                auto* control = editor.control (pid);
                if (auto* k = dynamic_cast<mfxp::Knob*> (control))
                {
                    auto& dial = k->dial();
                    for (const float end : { range.end, range.start })
                    {
                        dial.setValue (end, juce::sendNotificationSync);
                        expectEquals (raw->load(), end, pid);
                    }
                    ranged->setValueNotifyingHost (1.f);
                    expectEquals ((float) dial.getValue(), range.end, pid);
                    expectEquals ((float) dial.getDoubleClickReturnValue(), ranged->convertFrom0to1 (ranged->getDefaultValue()), pid);
                }
                else if (auto* t = dynamic_cast<mfxp::Toggle*> (control))
                {
                    for (const bool on : { ! t->getToggleState(), t->getToggleState() })
                    {
                        t->setToggleState (on, juce::sendNotificationSync);
                        expectEquals (raw->load(), on ? 1.f : 0.f, pid);
                    }
                    ranged->setValueNotifyingHost (t->getToggleState() ? 0.f : 1.f);
                    expect (t->getToggleState() == (raw->load() > 0.5f), pid);
                }
                else if (auto* s = dynamic_cast<mfxp::Segmented*> (control))
                {
                    expectEquals (s->segments(), mfxp::divisionNames().size());
                    for (int i = 0; i < s->segments(); ++i)
                    {
                        expectEquals (s->segment (i).getButtonText(), mfxp::divisionNames()[i]);
                        s->segment (i).onClick();
                        expectEquals (raw->load(), (float) i, pid);
                        for (int j = 0; j < s->segments(); ++j)
                            expect (s->segment (j).getToggleState() == (i == j), pid);
                    }
                    ranged->setValueNotifyingHost (0.f);
                    expect (s->segment (0).getToggleState() && ! s->segment (s->segments() - 1).getToggleState(), pid);
                }
                else
                {
                    expect (false, pid);
                }
            }
        }

        beginTest ("A dial drags a full range over 200 pixels, or 2000 with Shift held at the press; Shift pressed or released mid-drag and the Ctrl and Command keys change nothing, and Alt-click returns it to its default; it steps with the mouse wheel and takes a typed value");
        {
            mfxp::Processor p;
            E editor (p);
            auto& dial = dynamic_cast<mfxp::Knob*> (editor.control (mfxp::id::mix))->dial();
            auto* raw = p.state().getRawParameterValue (mfxp::id::mix);

            using M = juce::ModifierKeys;
            struct Drag
            {
                const char* what;
                M pressed, dragged;
                float result;
            };
            const Drag drags[] = {
                { "plain", {}, {}, 0.4f },
                { "Shift", M::shiftModifier, M::shiftModifier, 0.31f },
                { "Shift pressed mid-drag", {}, M::shiftModifier, 0.4f },
                { "Shift released mid-drag", M::shiftModifier, {}, 0.31f },
                { "Ctrl", M::ctrlModifier, M::ctrlModifier, 0.4f },
                { "Command", M::commandModifier, M::commandModifier, 0.4f },
                { "Ctrl pressed mid-drag", {}, M::ctrlModifier, 0.4f },
                { "Alt", M::altModifier, M::altModifier, 0.5f },
            };
            for (const auto& d : drags)
            {
                dial.setValue (0.3, juce::sendNotificationSync);
                drag (dial, 20.f, d.pressed, d.dragged);
                expectWithinAbsoluteError (raw->load(), d.result, 1.0e-6f, d.what);
            }

            dial.setValue (0.5, juce::sendNotificationSync);
            juce::MouseWheelDetails wheel {};
            wheel.deltaY = 0.1f;
            const juce::Point<float> centre (dial.getWidth() * 0.5f, dial.getHeight() * 0.5f);
            dial.mouseWheelMove (mouse (dial, centre, centre, {}), wheel);
            expect (raw->load() > 0.5f);

            auto* box = valueBox (dial);
            expect (box != nullptr);
            if (box != nullptr)
            {
                expect (box->isEditableOnSingleClick() || box->isEditableOnDoubleClick());
                box->setText ("75 %", juce::sendNotificationSync);
                expectWithinAbsoluteError (raw->load(), 0.75f, 1.0e-6f);
            }
        }

        beginTest ("Every dial's value box is drawn by the editor's theme, without an outline or a background");
        {
            mfxp::Processor p;
            E editor (p);
            int boxes = 0;
            for (auto* param : p.getParameters())
                if (auto* k = dynamic_cast<mfxp::Knob*> (editor.control (idOf (param))))
                    if (auto* box = valueBox (k->dial()))
                    {
                        ++boxes;
                        expect (&box->getLookAndFeel() == &editor.getLookAndFeel());
                        expect (box->findColour (juce::Label::outlineColourId).isTransparent());
                        expect (box->findColour (juce::Label::backgroundColourId).isTransparent());
                    }
            expectEquals (boxes, 14);
        }

        beginTest ("The value arc of Pitch starts at its middle and that of Volume uscita at 0 dB, four fifths along; every other dial's at its range start");
        {
            mfxp::Processor p;
            E editor (p);
            for (auto* param : p.getParameters())
                if (auto* k = dynamic_cast<mfxp::Knob*> (editor.control (idOf (param))))
                {
                    const auto pid = idOf (param);
                    const double want = pid == mfxp::id::pitch ? 0.5 : pid == mfxp::id::outputGain ? 0.8 : 0.0;
                    expectWithinAbsoluteError ((double) k->dial().getProperties()[mfxp::Theme::originProperty], want, 1.0e-6, pid);
                }
        }

        beginTest ("The editor opens at its canvas size, keeps its aspect from 75 to 200 %, and reopens at the width it was left at, also through the saved state; a state without a width keeps the current one, and a saved width outside the limits opens clamped");
        {
            mfxp::Processor p;
            {
                E editor (p);
                expectEquals (editor.getWidth(), E::canvasWidth);
                expectEquals (editor.getHeight(), E::canvasHeight);
                expectEquals (p.editorWidth(), E::canvasWidth);
                for (const auto& [asked, width] : { std::pair { juce::Rectangle<int> (100000, 100000), E::maximumWidth },
                                                    std::pair { juce::Rectangle<int> (10, 10), E::minimumWidth },
                                                    std::pair { juce::Rectangle<int> (1500, 1500), -1 },
                                                    std::pair { juce::Rectangle<int> (1500, 100), -1 } })
                {
                    editor.setBoundsConstrained (asked);
                    if (width > 0)
                        expectEquals (editor.getWidth(), width);
                    expect (editor.getWidth() >= E::minimumWidth && editor.getWidth() <= E::maximumWidth);
                    expect (std::abs (editor.getHeight() - heightFor (editor.getWidth())) <= 1,
                            juce::String (editor.getWidth()) + " x " + juce::String (editor.getHeight()));
                }
                editor.setBoundsConstrained ({ 1500, heightFor (1500) });
                expectEquals (editor.getWidth(), 1500);
            }
            expectEquals (p.editorWidth(), 1500);
            {
                E editor (p);
                expectEquals (editor.getWidth(), 1500);
            }

            const auto saved = stateOf (p);
            expectEquals (saved->getIntAttribute ("editorWidth"), 1500);
            mfxp::Processor restored;
            load (restored, *saved);
            expectEquals (restored.editorWidth(), 1500);
            expect (! restored.state().state.hasProperty ("editorWidth"));
            {
                E editor (restored);
                expectEquals (editor.getWidth(), 1500);
                expectEquals (editor.getHeight(), heightFor (1500));
            }

            mfxp::Processor fresh;
            const auto unopened = stateOf (fresh);
            expect (! unopened->hasAttribute ("editorWidth"));
            load (restored, *unopened);
            expectEquals (restored.editorWidth(), 1500);

            for (const auto& [stored, opened] : { std::pair { 100000, E::maximumWidth }, std::pair { 10, E::minimumWidth }, std::pair { -5, E::canvasWidth } })
            {
                auto xml = stateOf (p);
                xml->setAttribute ("editorWidth", stored);
                mfxp::Processor q;
                load (q, *xml);
                E editor (q);
                expectEquals (editor.getWidth(), opened, juce::String (stored));
            }
        }

        beginTest ("The canvas fills the editor at every allowed size, and fits inside it when a host sets a size off the aspect, which saves the width the canvas is shown at");
        {
            mfxp::Processor p;
            E editor (p);
            auto* canvas = editor.getChildComponent (0);
            for (const int width : { E::minimumWidth, E::canvasWidth, 1500, E::maximumWidth })
            {
                editor.setSize (width, heightFor (width));
                const auto shown = canvas->getBoundsInParent();
                expect (std::abs (shown.getWidth() - width) <= 1 && std::abs (shown.getHeight() - heightFor (width)) <= 1, juce::String (width));
            }
            for (const auto& size : { juce::Rectangle<int> (2000, E::canvasHeight), juce::Rectangle<int> (E::canvasWidth, 600) })
            {
                editor.setSize (size.getWidth(), size.getHeight());
                const auto shown = canvas->getBoundsInParent();
                expect (editor.getLocalBounds().contains (shown), shown.toString());
                expect (shown.getWidth() == size.getWidth() || shown.getHeight() == size.getHeight(), shown.toString());
                expect (std::abs (p.editorWidth() - shown.getWidth()) <= 1, shown.toString());
            }
        }

        beginTest ("At the smallest, default and largest sizes, the editor paints panel bodies, title bars, and toggles in their on and off colours where the layout puts them, with the background in the header and between panels");
        {
            namespace palette = mfxp::palette;
            mfxp::Processor p;
            E editor (p);
            const auto& devices = editor.deviceList();
            const auto limiter = editor.control (mfxp::id::limiter)->getBounds();
            const auto highPass = editor.control (mfxp::id::highPass)->getBounds();
            expect (p.state().getRawParameterValue (mfxp::id::limiter)->load() > 0.5f);
            expect (p.state().getRawParameterValue (mfxp::id::highPass)->load() < 0.5f);
            struct Sample
            {
                const char* what;
                juce::Point<int> at;
                juce::Colour colour;
            };
            const Sample samples[] = {
                { "header", { E::canvasWidth - 20, 10 }, palette::background },
                { "panel body", { devices[1].bounds.getCentreX(), devices[1].bounds.getBottom() - 20 }, palette::panel },
                { "title bar", { devices[4].bounds.getRight() - 10, devices[4].bounds.getY() + 10 }, palette::titleBar },
                { "gap", { devices[0].bounds.getRight() + E::gap / 2, devices[0].bounds.getCentreY() }, palette::background },
                { "toggle on", limiter.getTopLeft() + juce::Point<int> (4, 4), palette::accent },
                { "toggle off", highPass.getTopLeft() + juce::Point<int> (4, 4), palette::control },
            };
            for (const auto& s : samples)
                if (s.colour != palette::accent && s.colour != palette::control)
                    for (auto* param : p.getParameters())
                        expect (! editor.control (idOf (param))->getBounds().expanded (2).contains (s.at), juce::String (s.what) + " / " + idOf (param));
            for (const int width : { E::minimumWidth, E::canvasWidth, E::maximumWidth })
            {
                editor.setSize (width, heightFor (width));
                const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
                const double scale = (double) width / E::canvasWidth;
                for (const auto& s : samples)
                {
                    const auto pixel = image.getPixelAt ((int) (s.at.x * scale), (int) (s.at.y * scale));
                    expect (pixel == s.colour, juce::String (s.what) + " at " + juce::String (width) + ": " + pixel.toDisplayString (true));
                }
            }
        }
    }
};

static EditorTests editorTests;

}
