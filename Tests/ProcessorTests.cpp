#include "AllocationCounter.h"
#include "Signals.h"

#include "plugin/PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <set>

namespace
{

constexpr double rate = 48000.0;

juce::String text (const char* utf8)
{
    return juce::String::fromUTF8 (utf8);
}

juce::RangedAudioParameter& parameter (mfxp::Processor& p, const char* pid)
{
    auto* param = p.state().getParameter (pid);
    jassert (param != nullptr);
    return *param;
}

void set (mfxp::Processor& p, const char* pid, float value)
{
    auto& param = parameter (p, pid);
    param.setValueNotifyingHost (param.convertTo0to1 (value));
}

float valueOf (mfxp::Processor& p, const char* pid)
{
    return p.state().getRawParameterValue (pid)->load();
}

float defaultOf (mfxp::Processor& p, const char* pid)
{
    auto& param = parameter (p, pid);
    return param.convertFrom0to1 (param.getDefaultValue());
}

bool near (float got, float want)
{
    return std::abs (got - want) <= 1.0e-4f * std::max (1.f, std::abs (want));
}

mfxp::Processor& prepare (mfxp::Processor& p, double sampleRate, int block)
{
    p.setRateAndBufferSizeDetails (sampleRate, block);
    p.prepareToPlay (sampleRate, block);
    return p;
}

void play (mfxp::Processor& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept MFX_NONBLOCKING
{
    p.processBlock (buffer, midi);
}

void playBypassed (mfxp::Processor& p, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept MFX_NONBLOCKING
{
    p.processBlockBypassed (buffer, midi);
}

struct HostTempo final : juce::AudioPlayHead
{
    explicit HostTempo (double b) : bpm (b) {}

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        if (known)
            info.setBpm (bpm);
        return info;
    }

    double bpm;
    bool known = true;
};

void hostReset (mfxp::Processor& p) noexcept MFX_NONBLOCKING
{
    p.reset();
}

juce::AudioBuffer<float> sineBuffer (int n)
{
    juce::AudioBuffer<float> b (2, n);
    const auto l = mfxtest::sine (n, 220.0, rate, 0.5f);
    const auto r = mfxtest::sine (n, 330.0, rate, 0.5f);
    b.copyFrom (0, 0, l.data(), n);
    b.copyFrom (1, 0, r.data(), n);
    return b;
}

juce::AudioBuffer<float> constantBuffer (int n, float left, float right)
{
    juce::AudioBuffer<float> b (2, n);
    juce::FloatVectorOperations::fill (b.getWritePointer (0), left, n);
    juce::FloatVectorOperations::fill (b.getWritePointer (1), right, n);
    return b;
}

bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (a.getSample (ch, i) != b.getSample (ch, i))
                return false;
    return true;
}

struct Mapping
{
    const char* id;
    float first;
    float second;
    std::function<float (const mfx::Settings&)> field;
    float fieldOffset;
};

float flag (bool b)
{
    return b ? 1.f : 0.f;
}

const std::vector<Mapping>& mappings()
{
    namespace id = mfxp::id;
    static const std::vector<Mapping> table {
        { id::cutoff, 1500.f, 300.f, [] (const mfx::Settings& s) { return s.cutoff; }, 0.f },
        { id::resonance, 7.5f, 2.25f, [] (const mfx::Settings& s) { return s.resonance; }, 0.f },
        { id::highPass, 1.f, 0.f, [] (const mfx::Settings& s) { return flag (s.highPass); }, 0.f },
        { id::drive, 12.3f, 7.7f, [] (const mfx::Settings& s) { return s.drive; }, 0.f },
        { id::ringFrequency, 700.f, 1500.f, [] (const mfx::Settings& s) { return s.ringFrequency; }, 0.f },
        { id::ringAmount, 0.25f, 0.75f, [] (const mfx::Settings& s) { return s.ringAmount; }, 0.f },
        { id::stutterRate, 9.5f, 2.5f, [] (const mfx::Settings& s) { return s.stutterRate; }, 0.f },
        { id::stutterAmount, 0.75f, 0.4f, [] (const mfx::Settings& s) { return s.stutterAmount; }, 0.f },
        { id::division, 3.f, 0.f, [] (const mfx::Settings& s) { return (float) s.division; }, (float) mfx::ranges::division.minimum },
        { id::feedback, 0.63f, 0.37f, [] (const mfx::Settings& s) { return s.feedback; }, 0.f },
        { id::pitch, -7.f, 5.f, [] (const mfx::Settings& s) { return s.pitch; }, 0.f },
        { id::tapeSpeed, 1.37f, 0.62f, [] (const mfx::Settings& s) { return s.tapeSpeed; }, 0.f },
        { id::feedbackCutoff, 300.f, 700.f, [] (const mfx::Settings& s) { return s.feedbackCutoff; }, 0.f },
        { id::pingPong, 0.f, 1.f, [] (const mfx::Settings& s) { return flag (s.pingPong); }, 0.f },
        { id::freeze, 1.f, 1.f, [] (const mfx::Settings& s) { return flag (s.freeze); }, 0.f },
        { id::bits, 5.f, 11.f, [] (const mfx::Settings& s) { return (float) s.bits; }, 0.f },
        { id::mix, 0.4f, 0.25f, [] (const mfx::Settings& s) { return s.mix; }, 0.f },
        { id::outputGain, -12.5f, 3.5f, [] (const mfx::Settings& s) { return s.outputGainDb; }, 0.f },
        { id::limiter, 0.f, 0.f, [] (const mfx::Settings& s) { return flag (s.limiter); }, 0.f },
    };
    return table;
}

void applyFirst (mfxp::Processor& p)
{
    for (const auto& m : mappings())
        set (p, m.id, m.first);
}

void applySecond (mfxp::Processor& p)
{
    for (const auto& m : mappings())
        set (p, m.id, m.second);
}

class ProcessorTests final : public juce::UnitTest
{
public:
    ProcessorTests() : juce::UnitTest ("Processor", "Processor") {}

    void runTest() override
    {
        layout();
        frequencies();
        texts();
        mapping();
        processing();
        bypass();
        tempo();
        state();
        tail();
    }

private:
    void layout()
    {
        struct Expected
        {
            const char* id;
            juce::String name;
            juce::String group;
            float minimum;
            float maximum;
            float initial;
            float step;
            int discreteSteps;
        };
        namespace id = mfxp::id;
        const Expected expected[] = {
            { id::cutoff, "Cutoff", "Filtro", 50.f, 12000.f, 800.f, 1.f, 0 },
            { id::resonance, "Risonanza", "Filtro", 0.5f, 12.f, 3.f, 0.01f, 0 },
            { id::highPass, "Passa-alto", "Filtro", 0.f, 1.f, 0.f, 1.f, 2 },
            { id::drive, "Drive", "Distorsione", 1.f, 20.f, 1.f, 0.1f, 0 },
            { id::ringFrequency, "Ring Mod Frequenza", "Ring Mod", 20.f, 2000.f, 200.f, 1.f, 0 },
            { id::ringAmount, text ("Ring Mod Quantit\xc3\xa0"), "Ring Mod", 0.f, 1.f, 0.f, 0.01f, 0 },
            { id::stutterRate, text ("Stutter Velocit\xc3\xa0"), "Stutter", 1.f, 16.f, 4.f, 0.1f, 0 },
            { id::stutterAmount, text ("Stutter Quantit\xc3\xa0"), "Stutter", 0.f, 1.f, 0.f, 0.01f, 0 },
            { id::division, "Divisione", "Delay", 0.f, 3.f, 1.f, 1.f, 4 },
            { id::feedback, "Feedback", "Delay", 0.f, 0.95f, 0.5f, 0.01f, 0 },
            { id::pitch, "Pitch", "Delay", -12.f, 12.f, 0.f, 1.f, 25 },
            { id::tapeSpeed, text ("Velocit\xc3\xa0 nastro"), "Delay", 0.5f, 2.f, 1.f, 0.01f, 0 },
            { id::feedbackCutoff, "Filtro feedback", "Delay", 200.f, 12000.f, 12000.f, 1.f, 0 },
            { id::pingPong, "Ping-Pong", "Delay", 0.f, 1.f, 0.f, 1.f, 2 },
            { id::freeze, "Freeze", "Delay", 0.f, 1.f, 0.f, 1.f, 2 },
            { id::bits, "Bit", "Bitcrush", 3.f, 16.f, 16.f, 1.f, 14 },
            { id::mix, "Mix", "", 0.f, 1.f, 0.5f, 0.01f, 0 },
            { id::outputGain, "Volume uscita", "", -24.f, 6.f, 0.f, 0.1f, 0 },
            { id::limiter, "Limiter", "", 0.f, 1.f, 1.f, 1.f, 2 },
        };

        beginTest ("Every FAUST control is a host parameter in FAUST's order and groups, with its Italian name, range, default and step");
        {
            mfxp::Processor p;
            const auto& all = p.getParameters();
            expectEquals (all.size(), (int) std::size (expected));
            for (int i = 0; i < juce::jmin (all.size(), (int) std::size (expected)); ++i)
            {
                const auto& e = expected[i];
                auto* param = dynamic_cast<juce::RangedAudioParameter*> (all[i]);
                expect (param != nullptr && param->getParameterID() == e.id, e.id);
                if (param == nullptr)
                    continue;
                expectEquals (param->getName (64), e.name);
                const auto groups = p.getParameterTree().getGroupsForParameter (param);
                expectEquals (groups.isEmpty() ? juce::String() : groups.getFirst()->getName(), e.group);
                const auto& range = param->getNormalisableRange();
                expectEquals (range.start, e.minimum);
                expectEquals (range.end, e.maximum);
                expectEquals (range.interval, e.step);
                expect (near (param->convertFrom0to1 (param->getDefaultValue()), e.initial), e.id);
                expect (param->isDiscrete() == (e.discreteSteps > 0), e.id);
                if (e.discreteSteps > 0)
                    expectEquals (param->getNumSteps(), e.discreteSteps);
                expect (param->isAutomatable());
            }
        }

        beginTest ("Linear controls put the middle of their travel at the middle of their range");
        {
            mfxp::Processor p;
            for (const auto& e : expected)
                if (e.discreteSteps == 0 && e.step < 1.f)
                    expect (std::abs (parameter (p, e.id).convertFrom0to1 (0.5f) - 0.5f * (e.minimum + e.maximum)) <= 0.5f * e.step + 1.0e-5f, e.id);
        }

        beginTest ("Every parameter keeps a distinct name in eight characters, abbreviated by hand where the full name is longer");
        {
            mfxp::Processor p;
            const std::pair<const char*, juce::String> shortNames[] = {
                { mfxp::id::cutoff, "Cutoff" },          { mfxp::id::resonance, "Rison." },           { mfxp::id::highPass, "P. alto" },
                { mfxp::id::drive, "Drive" },            { mfxp::id::ringFrequency, "RingFreq" },     { mfxp::id::ringAmount, text ("Ring Qt\xc3\xa0") },
                { mfxp::id::stutterRate, "Stut Vel" },   { mfxp::id::stutterAmount, text ("Stut Qt\xc3\xa0") },
                { mfxp::id::division, "Divis." },            { mfxp::id::feedback, "Feedback" },
                { mfxp::id::pitch, "Pitch" },            { mfxp::id::tapeSpeed, "V.nastro" },         { mfxp::id::feedbackCutoff, "Filt. FB" },
                { mfxp::id::pingPong, "PingPong" },      { mfxp::id::freeze, "Freeze" },              { mfxp::id::bits, "Bit" },
                { mfxp::id::mix, "Mix" },                { mfxp::id::outputGain, "Volume" },          { mfxp::id::limiter, "Limiter" },
            };
            std::set<juce::String> distinct;
            for (const auto& [pid, name] : shortNames)
            {
                expectEquals (parameter (p, pid).getName (8), name);
                distinct.insert (parameter (p, pid).getName (8));
            }
            expectEquals ((int) distinct.size(), p.getParameters().size());
            expectEquals (parameter (p, mfxp::id::ringAmount).getName (64), text ("Ring Mod Quantit\xc3\xa0"));
        }
    }

    void frequencies()
    {
        beginTest ("Frequency controls are logarithmic to the nearest hertz: each of 127 controller steps moves by the same ratio");
        mfxp::Processor p;
        for (const auto* pid : { mfxp::id::cutoff, mfxp::id::ringFrequency, mfxp::id::feedbackCutoff })
        {
            auto& param = parameter (p, pid);
            const auto& range = param.getNormalisableRange();
            const double ratio = std::pow ((double) range.end / range.start, 1.0 / 127.0);
            bool even = true;
            for (int k = 0; k < 127; ++k)
            {
                const double low = param.convertFrom0to1 ((float) k / 127.f);
                const double high = param.convertFrom0to1 ((float) (k + 1) / 127.f);
                even = even && high <= (low + 0.5) * ratio + 0.5 && high >= (low - 0.5) * ratio - 0.5;
            }
            expect (even, pid);
            expectEquals (param.convertFrom0to1 (0.f), range.start);
            expectEquals (param.convertFrom0to1 (1.f), range.end);
            expectEquals (param.convertFrom0to1 (0.5f), std::round (std::sqrt (range.start * range.end)));
            expectEquals (param.convertFrom0to1 (param.convertTo0to1 (1234.4f)), 1234.f);
        }
    }

    void texts()
    {
        beginTest ("Values read with their unit once and parse back from what is shown, a k suffix or a leading plus");
        mfxp::Processor p;
        auto shown = [&p] (const char* pid, float value)
        {
            auto& param = parameter (p, pid);
            return param.getText (param.convertTo0to1 (value), 64);
        };
        auto parsed = [&p] (const char* pid, const juce::String& t)
        {
            auto& param = parameter (p, pid);
            return param.convertFrom0to1 (param.getValueForText (t));
        };
        namespace id = mfxp::id;

        expectEquals (shown (id::cutoff, 800.f), juce::String ("800 Hz"));
        expectEquals (shown (id::cutoff, 2500.f), juce::String ("2.50 kHz"));
        expectEquals (shown (id::cutoff, 12000.f), juce::String ("12.0 kHz"));
        expectEquals (shown (id::resonance, 3.f), juce::String ("3.00"));
        expectEquals (shown (id::highPass, 1.f), juce::String ("On"));
        expectEquals (shown (id::drive, 12.3f), juce::String ("12.3"));
        expectEquals (shown (id::ringAmount, 0.5f), juce::String ("50 %"));
        expectEquals (shown (id::stutterRate, 4.f), juce::String ("4.0 Hz"));
        expectEquals (mfxp::divisionNames().joinIntoString (" "), juce::String ("1/4 1/8 1/16 1/32"));
        expectEquals (shown (id::division, 1.f), juce::String ("1/8"));
        expectEquals (shown (id::pitch, 7.f), juce::String ("+7 st"));
        expectEquals (shown (id::pitch, 0.f), juce::String ("0 st"));
        expectEquals (shown (id::pitch, -7.f), juce::String ("-7 st"));
        expectEquals (shown (id::tapeSpeed, 1.f), juce::String ("1.00x"));
        expectEquals (shown (id::bits, 16.f), juce::String ("16 bit"));
        expectEquals (shown (id::mix, 0.5f), juce::String ("50 %"));
        expectEquals (shown (id::outputGain, -12.5f), juce::String ("-12.5 dB"));

        expectEquals (parsed (id::cutoff, "2.5k"), 2500.f);
        expectEquals (parsed (id::cutoff, "2.50 kHz"), 2500.f);
        expectEquals (parsed (id::cutoff, "800 Hz"), 800.f);
        expectEquals (parsed (id::ringAmount, "50 %"), 0.5f);
        expectEquals (parsed (id::pitch, "+7"), 7.f);
        expectEquals (parsed (id::pitch, "-7 st"), -7.f);
        expectEquals (parsed (id::bits, "8 bit"), 8.f);
        expectEquals (parsed (id::division, "1/16"), 2.f);
        expect (near (parsed (id::outputGain, "-12.5 dB"), -12.5f));

        bool roundTrip = true;
        for (const auto& m : mappings())
            for (const float v : { m.first, m.second })
                roundTrip = roundTrip && near (parsed (m.id, shown (m.id, v)), v);
        expect (roundTrip);

        for (auto* param : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                expect (ranged->getLabel().isEmpty(), ranged->getParameterID());
    }

    void mapping()
    {
        beginTest ("Every parameter reaches its own engine setting, at the defaults and at two sets of values that tell neighbours apart");
        {
            mfxp::Processor p;
            const mfx::Settings defaults;
            auto check = [this, &p] (std::function<float (const Mapping&)> expected, const juce::String& configuration)
            {
                const auto s = mfxp::ParameterSet (p.state()).settings();
                for (const auto& m : mappings())
                    expect (near (m.field (s), expected (m)), configuration + " " + m.id);
            };
            check ([&defaults] (const Mapping& m) { return m.field (defaults); }, "defaults");
            applyFirst (p);
            check ([] (const Mapping& m) { return m.first + m.fieldOffset; }, "first");
            applySecond (p);
            check ([] (const Mapping& m) { return m.second + m.fieldOffset; }, "second");
        }

        beginTest ("Integer parameters hold their defaults when not finite and their range ends when huge");
        {
            namespace r = mfx::ranges;
            mfxp::Processor p;
            auto store = [&p] (float v)
            {
                for (const auto* pid : { mfxp::id::division, mfxp::id::pitch, mfxp::id::bits })
                    p.state().getRawParameterValue (pid)->store (v);
                return mfxp::ParameterSet (p.state()).settings();
            };
            const float inf = std::numeric_limits<float>::infinity();
            for (const float bad : { std::numeric_limits<float>::quiet_NaN(), inf, -inf })
            {
                const auto s = store (bad);
                expectEquals (s.division, r::division.initial);
                expectEquals (s.pitch, r::pitch.initial);
                expectEquals (s.bits, r::bits.initial);
            }
            const auto huge = store (3.0e38f);
            expectEquals (r::division.limit (huge.division), r::division.maximum);
            expectEquals (r::pitch.limit (huge.pitch), r::pitch.maximum);
            expectEquals (r::bits.limit (huge.bits), r::bits.maximum);
            const auto negative = store (-3.0e38f);
            expectEquals (r::division.limit (negative.division), r::division.minimum);
            expectEquals (r::pitch.limit (negative.pitch), r::pitch.minimum);
            expectEquals (r::bits.limit (negative.bits), r::bits.minimum);
        }
    }

    void processing()
    {
        constexpr int block = 512;

        beginTest ("The processor output is the engine output, with zero latency");
        {
            mfxp::Processor p;
            applyFirst (p);
            set (p, mfxp::id::freeze, 0.f);
            prepare (p, rate, block);
            expectEquals (p.getLatencySamples(), 0);
            mfx::Engine engine;
            engine.prepare (rate, mfxp::ParameterSet (p.state()).settings());
            juce::MidiBuffer midi;
            bool same = true;
            for (int b = 0; b < 40; ++b)
            {
                auto buffer = sineBuffer (block);
                auto reference = buffer;
                play (p, buffer, midi);
                engine.process (reference.getWritePointer (0), reference.getWritePointer (1), block);
                same = same && identical (buffer, reference);
            }
            expect (same);
        }

        beginTest ("Processing, bypassing and a host reset allocate nothing");
        {
            mfxp::Processor p;
            prepare (p, rate, block);
            set (p, mfxp::id::pitch, 7.f);
            auto buffer = sineBuffer (block);
            juce::MidiBuffer midi;
            long allocations = 0;
            {
                mfxtest::AllocationScope scope;
                play (p, buffer, midi);
                playBypassed (p, buffer, midi);
                hostReset (p);
                for (int b = 0; b < 4; ++b)
                    playBypassed (p, buffer, midi);
                play (p, buffer, midi);
                allocations = scope.count();
            }
            expectEquals ((int) allocations, 0);
        }

        beginTest ("A host reset clears the echoes before the next block, and only once: an impulse after it echoes one period later");
        {
            namespace r = mfx::ranges;
            mfxp::Processor p;
            set (p, mfxp::id::feedback, 0.9f);
            set (p, mfxp::id::mix, 1.f);
            prepare (p, rate, block);
            juce::MidiBuffer midi;
            for (int b = 0; b < 40; ++b)
            {
                auto buffer = sineBuffer (block);
                play (p, buffer, midi);
            }
            hostReset (p);
            juce::AudioBuffer<float> silence (2, block);
            silence.clear();
            play (p, silence, midi);
            expectEquals (silence.getMagnitude (0, block), 0.f);

            const int period = (int) std::lround (mfx::secondsPerMinute * mfx::beatsPerEcho (r::division.initial) / r::bpm.initial * rate);
            const int blocks = period / block + 2;
            juce::AudioBuffer<float> recorded (2, blocks * block);
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buffer (2, block);
                buffer.clear();
                if (b == 0)
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.setSample (ch, 0, 1.f);
                play (p, buffer, midi);
                for (int ch = 0; ch < 2; ++ch)
                    recorded.copyFrom (ch, b * block, buffer, ch, 0, block);
            }
            expectGreaterThan (recorded.getMagnitude (period - 16, 272), 1.0e-3f);
        }

        beginTest ("Mono input is processed exactly as the same signal on both sides");
        {
            mfxp::Processor mono, stereo;
            auto layouts = mono.getBusesLayout();
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
            expect (mono.setBusesLayout (layouts));
            for (auto* p : { &mono, &stereo })
            {
                set (*p, mfxp::id::feedback, 0.7f);
                set (*p, mfxp::id::pingPong, 1.f);
                prepare (*p, rate, block);
            }
            juce::MidiBuffer midi;
            bool same = true;
            for (int b = 0; b < 20; ++b)
            {
                auto fromMono = sineBuffer (block);
                auto fromStereo = fromMono;
                fromStereo.copyFrom (1, 0, fromStereo, 0, 0, block);
                play (mono, fromMono, midi);
                play (stereo, fromStereo, midi);
                same = same && identical (fromMono, fromStereo);
            }
            expect (same);
            expectGreaterThan (stereo.getTotalNumInputChannels(), 1);
        }

        beginTest ("Only mono or stereo in and stereo out are accepted");
        {
            mfxp::Processor p;
            auto layouts = p.getBusesLayout();
            expect (p.checkBusesLayoutSupported (layouts));
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
            expect (p.checkBusesLayoutSupported (layouts));
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::disabled();
            expect (! p.checkBusesLayoutSupported (layouts));
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::create5point1();
            expect (! p.checkBusesLayoutSupported (layouts));
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            layouts.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
            expect (! p.checkBusesLayoutSupported (layouts));
        }

        beginTest ("An invalid sample rate leaves the audio untouched");
        {
            mfxp::Processor p;
            p.prepareToPlay (0.0, block);
            auto buffer = sineBuffer (block);
            const auto before = buffer;
            juce::MidiBuffer midi;
            play (p, buffer, midi);
            expect (identical (buffer, before));
        }
    }

    void bypass()
    {
        constexpr int block = 480;
        constexpr float dryLeft = 0.5f;
        constexpr float dryRight = -0.3f;
        const float fadeSamples = (float) (mfxp::Processor::bypassFadeSeconds * rate);

        auto driven = [] (mfxp::Processor& p, int prepared)
        {
            set (p, mfxp::id::drive, 20.f);
            set (p, mfxp::id::feedback, 0.f);
            set (p, mfxp::id::mix, 1.f);
            set (p, mfxp::id::limiter, 0.f);
            prepare (p, rate, prepared);
        };

        struct Settled
        {
            float left = 0.f;
            float right = 0.f;
        };
        auto settle = [&] (mfxp::Processor& p, juce::MidiBuffer& midi)
        {
            Settled wet;
            for (int b = 0; b < 20; ++b)
            {
                auto buffer = constantBuffer (block, dryLeft, dryRight);
                play (p, buffer, midi);
                wet = { buffer.getSample (0, block - 1) - dryLeft, buffer.getSample (1, block - 1) - dryRight };
            }
            return wet;
        };

        struct Steps
        {
            Settled previous;
            float left = 0.f;
            float right = 0.f;

            void add (const juce::AudioBuffer<float>& buffer, int n)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float l = buffer.getSample (0, i) - dryLeft;
                    const float r = buffer.getSample (1, i) - dryRight;
                    left = juce::jmax (left, std::abs (l - previous.left));
                    right = juce::jmax (right, std::abs (r - previous.right));
                    previous = { l, r };
                }
            }
        };
        auto smooth = [&] (const Steps& steps, const Settled& wet)
        {
            return steps.left < std::abs (wet.left) / fadeSamples * 1.01f + 1.0e-6f
                && steps.right < std::abs (wet.right) / fadeSamples * 1.01f + 1.0e-6f;
        };

        beginTest ("Bypass ramps each side to its own dry signal over 20 ms and then passes it bit for bit");
        {
            mfxp::Processor p;
            driven (p, block);
            juce::MidiBuffer midi;
            const auto wet = settle (p, midi);
            expectGreaterThan (std::abs (wet.left), 0.1f);
            expectGreaterThan (std::abs (wet.right), 0.1f);
            Steps steps { wet };
            bool dry = true;
            for (int b = 0; b < 4; ++b)
            {
                auto buffer = constantBuffer (block, dryLeft, dryRight);
                playBypassed (p, buffer, midi);
                steps.add (buffer, block);
                if (b >= 2)
                    dry = dry && identical (buffer, constantBuffer (block, dryLeft, dryRight));
            }
            expect (dry);
            expect (smooth (steps, wet));
        }

        beginTest ("A host reset as bypass engages, as the AU wrapper sends it, still fades from the processed signal");
        {
            mfxp::Processor p;
            driven (p, block);
            juce::MidiBuffer midi;
            const auto wet = settle (p, midi);
            hostReset (p);
            Steps steps { wet };
            for (int b = 0; b < 3; ++b)
            {
                auto buffer = constantBuffer (block, dryLeft, dryRight);
                playBypassed (p, buffer, midi);
                steps.add (buffer, block);
            }
            expect (smooth (steps, wet));
        }

        beginTest ("Leaving bypass during the fade returns to the processed signal it left");
        {
            mfxp::Processor p;
            driven (p, block);
            juce::MidiBuffer midi;
            const auto wet = settle (p, midi);
            hostReset (p);
            Steps steps { wet };
            auto partial = constantBuffer (block / 2, dryLeft, dryRight);
            playBypassed (p, partial, midi);
            steps.add (partial, block / 2);
            for (int b = 0; b < 4; ++b)
            {
                auto buffer = constantBuffer (block, dryLeft, dryRight);
                play (p, buffer, midi);
                steps.add (buffer, block);
            }
            expect (smooth (steps, wet));
            expect (near (steps.previous.left, wet.left) && near (steps.previous.right, wet.right));
        }

        beginTest ("Leaving bypass resumes from a cleared engine, without the echoes of the bypassed input");
        {
            mfxp::Processor p;
            set (p, mfxp::id::feedback, 0.9f);
            set (p, mfxp::id::mix, 1.f);
            prepare (p, rate, block);
            juce::MidiBuffer midi;
            for (int b = 0; b < 100; ++b)
            {
                auto buffer = sineBuffer (block);
                play (p, buffer, midi);
            }
            for (int b = 0; b < 100; ++b)
            {
                auto buffer = sineBuffer (block);
                playBypassed (p, buffer, midi);
            }
            float loudest = 0.f;
            for (int b = 0; b < 100; ++b)
            {
                juce::AudioBuffer<float> silence (2, block);
                silence.clear();
                play (p, silence, midi);
                loudest = juce::jmax (loudest, silence.getMagnitude (0, block));
            }
            expectEquals (loudest, 0.f);
        }

        beginTest ("A block larger than the prepared size is crossfaded exactly like one the processor was prepared for");
        {
            mfxp::Processor small, large;
            driven (small, 64);
            driven (large, block);
            juce::MidiBuffer midi;
            bool same = true;
            for (int b = 0; b < 12; ++b)
            {
                auto first = sineBuffer (block);
                auto second = first;
                if (b < 5 || b >= 9)
                {
                    play (small, first, midi);
                    play (large, second, midi);
                }
                else
                {
                    playBypassed (small, first, midi);
                    playBypassed (large, second, midi);
                }
                same = same && identical (first, second);
            }
            expect (same);
        }

        beginTest ("With mono input, bypass passes the input to both sides");
        {
            mfxp::Processor p;
            auto layouts = p.getBusesLayout();
            layouts.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
            expect (p.setBusesLayout (layouts));
            driven (p, block);
            juce::MidiBuffer midi;
            bool mirrored = true;
            for (int b = 0; b < 6; ++b)
            {
                auto buffer = sineBuffer (block);
                const auto input = buffer;
                if (b < 2)
                    play (p, buffer, midi);
                else
                    playBypassed (p, buffer, midi);
                if (b >= 4)
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < block; ++i)
                            mirrored = mirrored && buffer.getSample (ch, i) == input.getSample (0, i);
            }
            expect (mirrored);
        }

        beginTest ("A processor prepared while bypassed passes the dry signal from its first block, also when it was processing before");
        {
            mfxp::Processor p;
            driven (p, block);
            juce::MidiBuffer midi;
            const auto bypassedIsDry = [&]
            {
                bool dry = true;
                for (int b = 0; b < 3; ++b)
                {
                    auto buffer = sineBuffer (block);
                    const auto input = buffer;
                    playBypassed (p, buffer, midi);
                    dry = dry && identical (buffer, input);
                }
                return dry;
            };
            expect (bypassedIsDry());
            prepare (p, rate, block);
            expect (bypassedIsDry());
            for (int b = 0; b < 3; ++b)
            {
                auto buffer = sineBuffer (block);
                play (p, buffer, midi);
            }
            prepare (p, rate, block);
            expect (bypassedIsDry());
        }
    }

    int firstEcho (mfxp::Processor& p, int length)
    {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> recorded (2, length);
        recorded.clear();
        constexpr int block = 512;
        for (int pos = 0; pos < length; pos += block)
        {
            juce::AudioBuffer<float> buffer (2, block);
            buffer.clear();
            if (pos == 0)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample (ch, 0, 1.f);
            play (p, buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                recorded.copyFrom (ch, pos, buffer, ch, 0, juce::jmin (block, length - pos));
        }
        const auto loudest = [&recorded] (int from, int to)
        {
            int at = from;
            for (int i = from; i < to; ++i)
                if (std::abs (recorded.getSample (0, i)) > std::abs (recorded.getSample (0, at)))
                    at = i;
            return at;
        };
        constexpr int dryWindow = 256;
        return loudest (dryWindow, length) - loudest (0, dryWindow);
    }

    void tempo()
    {
        namespace r = mfx::ranges;
        const auto expected = [] (double bpm, int division)
        { return mfx::secondsPerMinute * mfx::beatsPerEcho (division) / bpm * rate; };
        const auto fresh = [] (mfxp::Processor& p, int divisionIndex)
        {
            set (p, mfxp::id::feedback, 0.5f);
            set (p, mfxp::id::mix, 1.f);
            set (p, mfxp::id::division, (float) divisionIndex);
            prepare (p, rate, 512);
        };

        beginTest ("The delay has no tempo control of its own: no parameter and no control is about BPM or tempo");
        {
            mfxp::Processor p;
            for (auto* param : p.getParameters())
            {
                const auto name = param->getName (64).toLowerCase();
                expect (! name.contains ("bpm") && ! name.contains ("tempo"), name);
            }
        }

        beginTest ("Each division echoes on the host's tempo, from 20 to 999 BPM");
        for (const double bpm : { 20.0, 74.0, 93.5, 128.0, 174.0, 999.0 })
            for (int index = 0; index < 4; ++index)
            {
                const double want = expected (bpm, index + r::division.minimum);
                mfxp::Processor p;
                fresh (p, index);
                HostTempo host (bpm);
                p.setPlayHead (&host);
                const int got = firstEcho (p, (int) want + 2048);
                expect (std::abs (got - want) <= 4.0, juce::String (bpm) + " BPM, division " + juce::String (index) + ": echo at " + juce::String (got) + ", expected " + juce::String (want));
            }

        beginTest ("When the host changes tempo, the next echoes follow it");
        {
            mfxp::Processor p;
            fresh (p, 0);
            HostTempo host (90.0);
            p.setPlayHead (&host);
            firstEcho (p, (int) expected (90.0, 1) + 1024);
            host.bpm = 140.0;
            const double want = expected (140.0, 1);
            expectLessOrEqual (std::abs (firstEcho (p, (int) want + 2048) - want), 4.0);
        }

        beginTest ("A host that stops sending its tempo leaves the delay on the last tempo it sent; a host that never sends one gets 128 BPM");
        {
            mfxp::Processor p;
            fresh (p, 0);
            HostTempo host (100.0);
            p.setPlayHead (&host);
            firstEcho (p, (int) expected (100.0, 1) + 1024);
            host.known = false;
            const double want = expected (100.0, 1);
            expectLessOrEqual (std::abs (firstEcho (p, (int) want + 2048) - want), 4.0);

            mfxp::Processor alone;
            fresh (alone, 0);
            const double fallback = expected (r::bpm.initial, 1);
            expectLessOrEqual (std::abs (firstEcho (alone, (int) fallback + 2048) - fallback), 4.0);
        }

        beginTest ("A host tempo outside 20 to 999 BPM is held at the nearest end; a non-finite, zero or negative one is ignored and the last good tempo kept");
        {
            for (const auto& [sent, held] : { std::pair { 5.0, 20.0 }, std::pair { 2000.0, 999.0 } })
            {
                mfxp::Processor p;
                fresh (p, 0);
                HostTempo host (sent);
                p.setPlayHead (&host);
                const double want = expected (held, 1);
                expectLessOrEqual (std::abs (firstEcho (p, (int) want + 2048) - want), 4.0);
                expectEquals (p.settings().bpm, (float) held);
            }
            {
                mfxp::Processor p;
                fresh (p, 0);
                HostTempo host (1.0e300);
                p.setPlayHead (&host);
                juce::AudioBuffer<float> silence (2, 512);
                silence.clear();
                juce::MidiBuffer midi;
                play (p, silence, midi);
                expectEquals (p.settings().bpm, r::bpm.maximum);
            }
            const double invalid[] = { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                                       -std::numeric_limits<double>::infinity(), 0.0, -120.0 };
            for (const double sent : invalid)
            {
                mfxp::Processor p;
                fresh (p, 0);
                HostTempo host (100.0);
                p.setPlayHead (&host);
                juce::AudioBuffer<float> silence (2, 512);
                silence.clear();
                juce::MidiBuffer midi;
                play (p, silence, midi);
                host.bpm = sent;
                play (p, silence, midi);
                expectEquals (p.settings().bpm, 100.f, juce::String (sent));
            }
        }

        beginTest ("The tempo is followed while bypassed too");
        {
            mfxp::Processor p;
            fresh (p, 0);
            HostTempo host (20.0);
            p.setPlayHead (&host);
            juce::AudioBuffer<float> silence (2, 512);
            silence.clear();
            juce::MidiBuffer midi;
            playBypassed (p, silence, midi);
            expectEquals (p.settings().bpm, 20.f);
        }

        beginTest ("A saved state that still holds a BPM value loads without it and is saved without it");
        {
            mfxp::Processor p;
            set (p, mfxp::id::feedback, 0.83f);
            juce::MemoryBlock saved;
            p.getStateInformation (saved);
            set (p, mfxp::id::feedback, 0.2f);
            auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
            expect (xml != nullptr);
            if (xml == nullptr)
                return;
            auto* old = new juce::XmlElement ("PARAM");
            old->setAttribute ("id", "bpm");
            old->setAttribute ("value", 140.0);
            xml->insertChildElement (old, 0);
            juce::MemoryBlock withBpm;
            juce::AudioProcessor::copyXmlToBinary (*xml, withBpm);
            p.setStateInformation (withBpm.getData(), (int) withBpm.getSize());
            juce::MemoryBlock again;
            p.getStateInformation (again);
            auto reloaded = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
            expect (reloaded != nullptr && reloaded->getChildByAttribute ("id", "bpm") == nullptr);
            expect (! p.state().state.getChildWithProperty ("id", "bpm").isValid());
            expectWithinAbsoluteError (valueOf (p, mfxp::id::feedback), 0.83f, 1.0e-6f);
        }
    }

    void state()
    {
        auto saved = [] (mfxp::Processor& p)
        {
            juce::MemoryBlock data;
            p.getStateInformation (data);
            return juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
        };
        auto load = [] (mfxp::Processor& p, const juce::XmlElement& xml)
        {
            juce::MemoryBlock data;
            juce::AudioProcessor::copyXmlToBinary (xml, data);
            p.setStateInformation (data.getData(), (int) data.getSize());
        };

        beginTest ("State round-trips every parameter");
        {
            mfxp::Processor a;
            applyFirst (a);
            mfxp::Processor b;
            load (b, *saved (a));
            bool equal = true;
            for (const auto& m : mappings())
                equal = equal && valueOf (b, m.id) == valueOf (a, m.id);
            expect (equal);
        }

        beginTest ("A value in a saved state that is not one finite number, or is missing, restores that parameter's default and nothing else");
        {
            mfxp::Processor source;
            applyFirst (source);
            const auto original = saved (source);
            for (const auto& broken : mappings())
                for (const juce::String damage : { "nan", "inf", "-inf", "1e39", "", " ", "abc", "-", "12x", "1e", "no value", "missing" })
                {
                    auto xml = std::make_unique<juce::XmlElement> (*original);
                    auto* child = xml->getChildByAttribute ("id", broken.id);
                    expect (child != nullptr, broken.id);
                    if (child == nullptr)
                        continue;
                    if (damage == "missing")
                        xml->removeChildElement (child, true);
                    else if (damage == "no value")
                        child->removeAttribute ("value");
                    else
                        child->setAttribute ("value", damage);

                    mfxp::Processor target;
                    applySecond (target);
                    load (target, *xml);
                    bool restored = near (valueOf (target, broken.id), defaultOf (target, broken.id));
                    for (const auto& m : mappings())
                        if (m.id != broken.id)
                            restored = restored && valueOf (target, m.id) == valueOf (source, m.id);
                    expect (restored, juce::String (broken.id) + " '" + damage + "'");
                }
        }

        beginTest ("A saved value with whitespace around it is still read as that value");
        {
            mfxp::Processor source;
            applyFirst (source);
            auto padded = saved (source);
            for (auto* child : padded->getChildIterator())
                if (child->hasAttribute ("value"))
                    child->setAttribute ("value", " \t" + child->getStringAttribute ("value") + " \n");
            mfxp::Processor target;
            applySecond (target);
            load (target, *padded);
            bool equal = true;
            for (const auto& m : mappings())
                equal = equal && valueOf (target, m.id) == valueOf (source, m.id);
            expect (equal);
        }

        beginTest ("A huge but finite saved value is read as the end of that parameter's range");
        {
            mfxp::Processor source;
            const auto original = saved (source);
            for (const auto& m : mappings())
                for (const auto& [text, end] : { std::pair { "3e38", 1.f }, std::pair { "-3e38", 0.f } })
                {
                    auto xml = std::make_unique<juce::XmlElement> (*original);
                    auto* child = xml->getChildByAttribute ("id", m.id);
                    expect (child != nullptr, m.id);
                    if (child == nullptr)
                        continue;
                    child->setAttribute ("value", text);
                    mfxp::Processor target;
                    load (target, *xml);
                    expectEquals (parameter (target, m.id).getValue(), end, juce::String (m.id) + " " + text);
                }
        }

        beginTest ("A state with another root, or not a state at all, changes nothing and later saves keep the plug-in's root");
        {
            mfxp::Processor source;
            applyFirst (source);
            auto foreign = saved (source);
            foreign->setTagName ("Other");

            mfxp::Processor target;
            applySecond (target);
            load (target, *foreign);
            const char junk[] = "not a state";
            target.setStateInformation (junk, (int) sizeof (junk));
            bool unchanged = true;
            for (const auto& m : mappings())
                unchanged = unchanged && near (valueOf (target, m.id), m.second);
            expect (unchanged);
            expect (saved (target)->hasTagName ("MultiFX"));
        }
    }

    void tail()
    {
        beginTest ("The host is told the engine's tail at the slowest tempo, whatever tempo the host sends, since hosts ask before the first block; endless while frozen, empty at zero mix and capped to a sample count a host can hold");
        {
            mfxp::Processor p;
            prepare (p, rate, 512);
            applySecond (p);
            set (p, mfxp::id::freeze, 0.f);
            const auto settings = [&p]
            {
                auto s = mfxp::ParameterSet (p.state()).settings();
                s.bpm = mfx::ranges::bpm.minimum;
                return s;
            };
            HostTempo fast (mfx::ranges::bpm.maximum);
            p.setPlayHead (&fast);
            juce::AudioBuffer<float> block (2, 512);
            block.clear();
            juce::MidiBuffer blockMidi;
            play (p, block, blockMidi);
            expectEquals (p.getTailLengthSeconds(), mfx::tailSeconds (settings(), rate));
            set (p, mfxp::id::freeze, 1.f);
            expect (std::isinf (p.getTailLengthSeconds()));
            set (p, mfxp::id::mix, 0.f);
            expectEquals (p.getTailLengthSeconds(), 0.0);

            namespace r = mfx::ranges;
            constexpr double fastest = mfx::maximumRate;
            mfxp::Processor slow;
            prepare (slow, fastest, 512);
            set (slow, mfxp::id::feedback, r::feedback.maximum);
            set (slow, mfxp::id::division, 0.f);
            set (slow, mfxp::id::tapeSpeed, r::tapeSpeed.minimum);
            set (slow, mfxp::id::pitch, 7.f);
            const double cap = (double) std::numeric_limits<int>::max() / fastest;
            auto slowest = mfxp::ParameterSet (slow.state()).settings();
            slowest.bpm = r::bpm.minimum;
            expectGreaterThan (mfx::tailSeconds (slowest, fastest), cap);
            expectEquals (slow.getTailLengthSeconds(), cap);
        }

        beginTest ("Through the processor, full-scale input dies out to exact zero within the reported tail");
        {
            mfxp::Processor p;
            set (p, mfxp::id::bits, 3.f);
            constexpr int block = 480;
            prepare (p, rate, block);
            juce::MidiBuffer midi;
            juce::Random random (5);
            for (int b = 0; b < 10; ++b)
            {
                juce::AudioBuffer<float> buffer (2, block);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        buffer.setSample (ch, i, random.nextFloat() * 2.f - 1.f);
                play (p, buffer, midi);
            }
            const auto tailSamples = (long long) std::ceil (p.getTailLengthSeconds() * rate);
            long long last = -1;
            for (long long done = 0; done < tailSamples + (long long) rate; done += block)
            {
                juce::AudioBuffer<float> silence (2, block);
                silence.clear();
                play (p, silence, midi);
                for (int i = 0; i < block; ++i)
                    if (silence.getSample (0, i) != 0.f || silence.getSample (1, i) != 0.f)
                        last = done + i;
            }
            expect (last >= 0 && last < tailSamples);
        }
    }
};

static ProcessorTests processorTests;

}
