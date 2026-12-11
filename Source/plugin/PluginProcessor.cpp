#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <cmath>
#include <limits>
#include <utility>

namespace mfxp
{

namespace
{
constexpr int minimumBlockCapacity = 64;
constexpr auto editorWidthKey = "editorWidth";

bool isFiniteNumber (const juce::var& value)
{
    const auto text = value.toString();
    const auto start = text.getCharPointer().findEndOfWhitespace();
    auto end = start;
    const double number = juce::CharacterFunctions::readDoubleValue (end);
    return end != start && end.findEndOfWhitespace().isEmpty() && std::abs (number) <= std::numeric_limits<float>::max();
}
}

Processor::Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "MultiFX", createLayout()),
      parameterSet (parameters)
{
}

void Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (! (sampleRate > 0.0) || ! std::isfinite (sampleRate))
    {
        prepared = false;
        return;
    }
    engine.prepare (sampleRate, settings());
    dryCopy.setSize (2, juce::jmax (minimumBlockCapacity, samplesPerBlock));
    fadeStep = 1.f / (float) juce::jmax (1, (int) std::lround (bypassFadeSeconds * sampleRate));
    firstBlock = true;
    resetPending = false;
    prepared = true;
}

void Processor::reset()
{
    resetPending = true;
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

double Processor::getTailLengthSeconds() const
{
    const double rate = getSampleRate();
    auto slowest = parameterSet.settings();
    slowest.bpm = mfx::ranges::bpm.minimum;
    const double tail = mfx::tailSeconds (slowest, rate);
    if (! std::isfinite (tail) || ! (rate > 0.0))
        return tail;
    return std::min (tail, (double) std::numeric_limits<int>::max() / rate);
}

mfx::Settings Processor::settings() const
{
    auto s = parameterSet.settings();
    s.bpm = hostTempo.load (std::memory_order_relaxed);
    return s;
}

void Processor::followHostTempo()
{
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm(); bpm.hasValue() && std::isfinite (*bpm) && *bpm > 0.0)
                hostTempo.store ((float) juce::jlimit ((double) mfx::ranges::bpm.minimum, (double) mfx::ranges::bpm.maximum, *bpm), std::memory_order_relaxed);
}

void Processor::copyMonoInput (juce::AudioBuffer<float>& buffer) const
{
    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() > 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
}

void Processor::render (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    const int n = buffer.getNumSamples();
    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    const bool starting = std::exchange (firstBlock, false);
    if (starting)
        processedShare = bypassed ? 0.f : 1.f;

    if (bypassed)
    {
        const bool dry = processedShare <= 0.f;
        resetPending = dry;
        if (dry)
            return;
    }

    engine.setSettings (settings());
    if (resetPending.exchange (false) || starting)
        engine.reset();

    if (! bypassed && processedShare >= 1.f)
    {
        engine.process (left, right, n);
        return;
    }

    const float target = bypassed ? 0.f : 1.f;
    const int capacity = dryCopy.getNumSamples();
    for (int pos = 0; pos < n; pos += capacity)
    {
        const int length = juce::jmin (capacity, n - pos);
        dryCopy.copyFrom (0, 0, left + pos, length);
        dryCopy.copyFrom (1, 0, right + pos, length);
        engine.process (left + pos, right + pos, length);
        const auto* dryLeft = dryCopy.getReadPointer (0);
        const auto* dryRight = dryCopy.getReadPointer (1);
        for (int i = 0; i < length; ++i)
        {
            processedShare = target > processedShare ? juce::jmin (target, processedShare + fadeStep)
                                                     : juce::jmax (target, processedShare - fadeStep);
            left[pos + i] = dryLeft[i] + processedShare * (left[pos + i] - dryLeft[i]);
            right[pos + i] = dryRight[i] + processedShare * (right[pos + i] - dryRight[i]);
        }
    }
}

void Processor::handleBlock (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() < 2)
        return;
    copyMonoInput (buffer);
    followHostTempo();
    if (prepared.load (std::memory_order_relaxed))
        render (buffer, bypassed);
}

void Processor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
    {
        if (const int width = editorWidth(); width > 0)
            xml->setAttribute (editorWidthKey, width);
        copyXmlToBinary (*xml, destData);
    }
}

void Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;

    if (xml->hasAttribute (editorWidthKey))
    {
        savedEditorWidth.store (juce::jmax (0, xml->getIntAttribute (editorWidthKey)));
        xml->removeAttribute (editorWidthKey);
    }
    const juce::Identifier idKey { "id" };
    const juce::Identifier valueKey { "value" };
    auto tree = juce::ValueTree::fromXml (*xml);
    for (int i = tree.getNumChildren(); --i >= 0;)
        if (tree.getChild (i).hasType ("PARAM") && parameters.getParameter (tree.getChild (i).getProperty (idKey).toString()) == nullptr)
            tree.removeChild (i, nullptr);
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
        {
            auto child = tree.getChildWithProperty (idKey, ranged->getParameterID());
            if (child.isValid() && ! isFiniteNumber (child.getProperty (valueKey)))
                child.setProperty (valueKey, ranged->convertFrom0to1 (ranged->getDefaultValue()), nullptr);
        }
    parameters.replaceState (tree);
}

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new Editor (*this);
}

}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new mfxp::Processor();
}
