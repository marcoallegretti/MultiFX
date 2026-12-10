#include "Parameters.h"

#include <cmath>
#include <limits>
#include <utility>

namespace mfxp
{

namespace
{

using Attributes = juce::AudioParameterFloatAttributes;

constexpr float integerParameterLimit = 1.0e6f;

template <typename Parameter>
class Abbreviated final : public Parameter
{
public:
    template <typename... Args>
    explicit Abbreviated (juce::String abbreviation, Args&&... args)
        : Parameter (std::forward<Args> (args)...), shortName (std::move (abbreviation))
    {
    }

    juce::String getName (int maximumStringLength) const override
    {
        const auto full = Parameter::getName (std::numeric_limits<int>::max());
        return full.length() <= maximumStringLength || shortName.isEmpty() ? full.substring (0, maximumStringLength)
                                                                            : shortName.substring (0, maximumStringLength);
    }

private:
    juce::String shortName;
};

class Stepped : public juce::AudioParameterInt
{
public:
    using juce::AudioParameterInt::AudioParameterInt;

    bool isDiscrete() const override { return true; }
};

using Float = Abbreviated<juce::AudioParameterFloat>;
using Integer = Abbreviated<Stepped>;
using Boolean = Abbreviated<juce::AudioParameterBool>;
using Choice = Abbreviated<juce::AudioParameterChoice>;

float parseNumber (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    const float v = t.getFloatValue();
    return t.containsChar ('k') ? v * 1000.f : v;
}

juce::String hertz (float v, int)
{
    if (v < 1000.f)
        return juce::String (juce::roundToInt (v)) + " Hz";
    return juce::String (v / 1000.f, v < 10000.f ? 2 : 1) + " kHz";
}

juce::NormalisableRange<float> logarithmic (const mfx::Range& r)
{
    juce::NormalisableRange<float> range (
        r.minimum, r.maximum,
        [] (float start, float end, float proportion) { return start * std::pow (end / start, proportion); },
        [] (float start, float end, float value) { return std::log (value / start) / std::log (end / start); },
        [] (float start, float end, float value) { return juce::jlimit (start, end, std::round (value)); });
    range.interval = 1.f;
    return range;
}

std::unique_ptr<juce::AudioParameterFloat> frequency (const char* pid, const juce::String& name, const mfx::Range& r,
                                                      const juce::String& shortName = {})
{
    return std::make_unique<Float> (shortName, juce::ParameterID { pid, 1 }, name, logarithmic (r), r.initial,
                                    Attributes().withStringFromValueFunction (hertz).withValueFromStringFunction (parseNumber));
}

std::unique_ptr<juce::AudioParameterFloat> amount (const char* pid, const juce::String& name, const mfx::Range& r,
                                                   const juce::String& shortName = {})
{
    return std::make_unique<Float> (
        shortName, juce::ParameterID { pid, 1 }, name, juce::NormalisableRange<float> (r.minimum, r.maximum, 0.01f), r.initial,
        Attributes()
            .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.f)) + " %"; })
            .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue() / 100.f; }));
}

std::unique_ptr<juce::AudioParameterFloat> plain (const char* pid, const juce::String& name, const mfx::Range& r, float step,
                                                  const juce::String& unit, int decimals, const juce::String& shortName = {})
{
    return std::make_unique<Float> (
        shortName, juce::ParameterID { pid, 1 }, name, juce::NormalisableRange<float> (r.minimum, r.maximum, step), r.initial,
        Attributes()
            .withStringFromValueFunction ([unit, decimals] (float v, int) { return juce::String (v, decimals) + unit; })
            .withValueFromStringFunction (parseNumber));
}

std::unique_ptr<juce::AudioParameterInt> integer (const char* pid, const juce::String& name, const auto& r,
                                                  std::function<juce::String (int, int)> text)
{
    return std::make_unique<Integer> (
        juce::String(), juce::ParameterID { pid, 1 }, name, (int) r.minimum, (int) r.maximum, (int) r.initial,
        juce::AudioParameterIntAttributes().withStringFromValueFunction (std::move (text)));
}

std::unique_ptr<juce::AudioParameterBool> toggle (const char* pid, const juce::String& name, const mfx::Switch& s,
                                                  const juce::String& shortName = {})
{
    return std::make_unique<Boolean> (shortName, juce::ParameterID { pid, 1 }, name, s.initial);
}

}

const juce::StringArray& divisionNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray list;
        for (int d = mfx::ranges::division.minimum; d <= mfx::ranges::division.maximum; ++d)
            list.add ("1/" + juce::String (juce::roundToInt (4.f / mfx::beatsPerEcho (d))));
        return list;
    }();
    return names;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    namespace r = mfx::ranges;
    using Group = juce::AudioProcessorParameterGroup;
    const auto text = [] (const char* utf8) { return juce::String::fromUTF8 (utf8); };
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<Group> ("filter", "Filtro", "|",
                                         frequency (id::cutoff, "Cutoff", r::cutoff),
                                         plain (id::resonance, "Risonanza", r::resonance, 0.01f, {}, 2, "Rison."),
                                         toggle (id::highPass, "Passa-alto", r::highPass, "P. alto")));

    layout.add (std::make_unique<Group> ("distortion", "Distorsione", "|",
                                         plain (id::drive, "Drive", r::drive, 0.1f, {}, 1)));

    layout.add (std::make_unique<Group> ("ringMod", "Ring Mod", "|",
                                         frequency (id::ringFrequency, "Ring Mod Frequenza", r::ringFrequency, "RingFreq"),
                                         amount (id::ringAmount, text ("Ring Mod Quantit\xc3\xa0"), r::ringAmount, text ("Ring Qt\xc3\xa0"))));

    layout.add (std::make_unique<Group> ("stutter", "Stutter", "|",
                                         plain (id::stutterRate, text ("Stutter Velocit\xc3\xa0"), r::stutterRate, 0.1f, " Hz", 1, "Stut Vel"),
                                         amount (id::stutterAmount, text ("Stutter Quantit\xc3\xa0"), r::stutterAmount, text ("Stut Qt\xc3\xa0"))));

    layout.add (std::make_unique<Group> ("delay", "Delay", "|",
                                         plain (id::bpm, "BPM", r::bpm, 0.1f, {}, 1),
                                         std::make_unique<Choice> ("Divis.", juce::ParameterID { id::division, 1 }, "Divisione", divisionNames(),
                                                                   r::division.initial - r::division.minimum),
                                         amount (id::feedback, "Feedback", r::feedback),
                                         integer (id::pitch, "Pitch", r::pitch,
                                                  [] (int v, int) { return (v > 0 ? "+" : "") + juce::String (v) + " st"; }),
                                         plain (id::tapeSpeed, text ("Velocit\xc3\xa0 nastro"), r::tapeSpeed, 0.01f, "x", 2, "V.nastro"),
                                         frequency (id::feedbackCutoff, "Filtro feedback", r::feedbackCutoff, "Filt. FB"),
                                         toggle (id::pingPong, "Ping-Pong", r::pingPong, "PingPong"),
                                         toggle (id::freeze, "Freeze", r::freeze)));

    layout.add (std::make_unique<Group> ("bitcrush", "Bitcrush", "|",
                                         integer (id::bits, "Bit", r::bits,
                                                  [] (int v, int) { return juce::String (v) + " bit"; })));

    layout.add (amount (id::mix, "Mix", r::mix),
                plain (id::outputGain, "Volume uscita", r::outputGainDb, 0.1f, " dB", 1, "Volume"),
                toggle (id::limiter, "Limiter", r::limiter));

    return layout;
}

ParameterSet::ParameterSet (juce::AudioProcessorValueTreeState& state)
{
    auto get = [&state] (const char* pid)
    {
        auto* p = state.getRawParameterValue (pid);
        jassert (p != nullptr);
        return p;
    };
    cutoff = get (id::cutoff);
    resonance = get (id::resonance);
    highPass = get (id::highPass);
    drive = get (id::drive);
    ringFrequency = get (id::ringFrequency);
    ringAmount = get (id::ringAmount);
    stutterRate = get (id::stutterRate);
    stutterAmount = get (id::stutterAmount);
    bpm = get (id::bpm);
    division = get (id::division);
    feedback = get (id::feedback);
    pitch = get (id::pitch);
    tapeSpeed = get (id::tapeSpeed);
    feedbackCutoff = get (id::feedbackCutoff);
    pingPong = get (id::pingPong);
    freeze = get (id::freeze);
    bits = get (id::bits);
    mix = get (id::mix);
    outputGain = get (id::outputGain);
    limiter = get (id::limiter);
}

mfx::Settings ParameterSet::settings() const
{
    auto on = [] (const std::atomic<float>* p) { return p->load (std::memory_order_relaxed) >= 0.5f; };
    auto value = [] (const std::atomic<float>* p) { return p->load (std::memory_order_relaxed); };
    auto integer = [&value] (const std::atomic<float>* p, int fallback)
    {
        const float v = value (p);
        return std::isfinite (v) ? juce::roundToInt (juce::jlimit (-integerParameterLimit, integerParameterLimit, v)) : fallback;
    };
    namespace r = mfx::ranges;

    mfx::Settings s;
    s.cutoff = value (cutoff);
    s.resonance = value (resonance);
    s.highPass = on (highPass);
    s.drive = value (drive);
    s.ringFrequency = value (ringFrequency);
    s.ringAmount = value (ringAmount);
    s.stutterRate = value (stutterRate);
    s.stutterAmount = value (stutterAmount);
    s.bpm = value (bpm);
    s.division = integer (division, r::division.initial - r::division.minimum) + r::division.minimum;
    s.feedback = value (feedback);
    s.pitch = (float) integer (pitch, (int) r::pitch.initial);
    s.tapeSpeed = value (tapeSpeed);
    s.feedbackCutoff = value (feedbackCutoff);
    s.pingPong = on (pingPong);
    s.freeze = on (freeze);
    s.bits = integer (bits, r::bits.initial);
    s.mix = value (mix);
    s.outputGainDb = value (outputGain);
    s.limiter = on (limiter);
    return s;
}

}
