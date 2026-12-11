#include "dsp/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <memory>

namespace
{

constexpr double rate = 48000.0;
constexpr int block = 512;

juce::AudioProcessorParameter* named (juce::AudioPluginInstance& instance, const juce::String& name)
{
    for (auto* p : instance.getParameters())
        if (p->getName (64) == name)
            return p;
    return nullptr;
}

void process (juce::AudioPluginInstance& instance, juce::AudioBuffer<float>& buffer)
{
    juce::MidiBuffer midi;
    instance.processBlock (buffer, midi);
}

double energy (const juce::AudioBuffer<float>& audio, int start, int end)
{
    double sum = 0.0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int i = start; i < end; ++i)
            sum += (double) audio.getSample (ch, i) * audio.getSample (ch, i);
    return sum;
}

struct HostTempo final : juce::AudioPlayHead
{
    explicit HostTempo (double b) : bpm (b) {}

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setIsPlaying (true);
        return info;
    }

    double bpm;
};

class HostingTests final : public juce::UnitTest
{
public:
    HostingTests() : juce::UnitTest ("Hosting", "Hosting") {}

    void runTest() override
    {
        beginTest ("A VST3 host finds the built plug-in under its name and vendor");
        const auto path = juce::SystemStats::getEnvironmentVariable ("MFX_VST3", {});
        expect (path.isNotEmpty(), "MFX_VST3 does not name the built VST3");
        format = std::make_unique<juce::VST3PluginFormat>();
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile (found, path);
        expectEquals (found.size(), 1);
        if (found.size() != 1)
            return;
        description = *found[0];
        expectEquals (description.name, juce::String ("MultiFX"));
        expectEquals (description.manufacturerName, juce::String ("Ivan de Carolis"));

        parameterIds();
        echo (nullptr, mfx::ranges::bpm.initial);
        HostTempo host (93.0);
        echo (&host, host.bpm);
        endlessTail();
        restoredState();
    }

private:
    std::unique_ptr<juce::AudioPluginInstance> load()
    {
        juce::String error;
        auto instance = format->createInstanceFromDescription (description, rate, block, error);
        expect (instance != nullptr, error);
        if (instance != nullptr)
        {
            instance->setPlayConfigDetails (2, 2, rate, block);
            instance->prepareToPlay (rate, block);
        }
        return instance;
    }

    juce::AudioProcessorParameter* parameter (juce::AudioPluginInstance& instance, const juce::String& name)
    {
        auto* p = named (instance, name);
        expect (p != nullptr, "the host does not see " + name);
        return p;
    }

    void parameterIds()
    {
        beginTest ("The host sees the 19 parameters under their IDs and nothing else of the plug-in's");
        auto instance = load();
        if (instance == nullptr)
            return;
        int wrapperParameters = 0;
        for (auto* p : instance->getParameters())
            if (p == instance->getBypassParameter() || p->getName (64) == "Program")
                ++wrapperParameters;
        expect (wrapperParameters <= 2);
        expectEquals (instance->getParameters().size() - wrapperParameters, (int) std::size (parameters));
        for (const auto& [parameterId, parameterName] : parameters)
            if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (parameter (*instance, juce::String::fromUTF8 (parameterName))))
                expectEquals (hosted->getParameterID(), juce::String (juce::VST3ClientExtensions::convertJuceParameterId (parameterId)),
                              juce::String ("the host sees another ID for ") + parameterId);
    }

    void echo (juce::AudioPlayHead* head, double bpm)
    {
        beginTest (juce::String (head != nullptr ? "At the host's tempo of " + juce::String (bpm) + " BPM" : "With no tempo from the host, at " + juce::String (bpm) + " BPM")
                   + ", the hosted plug-in returns an impulse as an echo one echo period later, 60 dB louder than the 2032 samples before it");
        auto instance = load();
        if (instance == nullptr)
            return;
        instance->setPlayHead (head);
        namespace r = mfx::ranges;
        const int period = (int) std::lround (mfx::secondsPerMinute * mfx::beatsPerEcho (r::division.initial) / bpm * rate);
        const int blocks = period / block + 2;
        juce::AudioBuffer<float> recorded (2, blocks * block);
        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buffer (2, block);
            buffer.clear();
            if (b == 0)
            {
                buffer.setSample (0, 0, 1.f);
                buffer.setSample (1, 0, 1.f);
            }
            process (*instance, buffer);
            for (int ch = 0; ch < 2; ++ch)
                recorded.copyFrom (ch, b * block, buffer, ch, 0, block);
        }
        const double before = energy (recorded, period - 2048, period - 16);
        const double at = energy (recorded, period - 16, period + 256);
        expectGreaterThan (at, 1.0e-4);
        expectLessThan (before, at * 1.0e-6);
    }

    void endlessTail()
    {
        beginTest ("Freeze shows the host an endless tail, and leaving it restores the finite one");
        auto instance = load();
        if (instance == nullptr)
            return;
        const double tail = instance->getTailLengthSeconds();
        expect (tail > 0.0 && std::isfinite (tail));
        auto* freeze = parameter (*instance, "Freeze");
        if (freeze == nullptr)
            return;
        juce::AudioBuffer<float> buffer (2, block);
        buffer.clear();
        freeze->setValueNotifyingHost (1.f);
        process (*instance, buffer);
        expect (std::isinf (instance->getTailLengthSeconds()));
        freeze->setValueNotifyingHost (0.f);
        process (*instance, buffer);
        expectWithinAbsoluteError (instance->getTailLengthSeconds(), tail, 1.0e-3);
    }

    void restoredState()
    {
        beginTest ("A state saved by one hosted instance restores every parameter in another, as displayed");
        auto first = load();
        auto second = load();
        if (first == nullptr || second == nullptr)
            return;
        int step = 0;
        for (const auto& entry : parameters)
            if (auto* p = parameter (*first, juce::String::fromUTF8 (entry.second)))
            {
                const auto target = [p] (int k)
                {
                    const float position = (float) (k % 5 + 1) / 6.f;
                    const float steps = (float) (p->getNumSteps() - 1);
                    return p->isDiscrete() ? std::round (position * steps) / steps : position;
                };
                while (std::abs (target (step) - p->getDefaultValue()) < 1.0e-3f)
                    ++step;
                p->setValueNotifyingHost (target (step++));
                expect (std::abs (p->getValue() - p->getDefaultValue()) >= 1.0e-3f, juce::String::fromUTF8 (entry.second));
            }
        juce::AudioBuffer<float> buffer (2, block);
        buffer.clear();
        process (*first, buffer);
        juce::MemoryBlock state;
        first->getStateInformation (state);
        second->setStateInformation (state.getData(), (int) state.getSize());
        process (*second, buffer);
        for (const auto& entry : parameters)
        {
            const auto name = juce::String::fromUTF8 (entry.second);
            auto* original = parameter (*first, name);
            auto* restored = parameter (*second, name);
            if (original != nullptr && restored != nullptr)
                expectEquals (restored->getText (restored->getValue(), 64), original->getText (original->getValue(), 64), name);
        }
    }

    static constexpr std::pair<const char*, const char*> parameters[] = {
        { "cutoff", "Cutoff" }, { "resonance", "Risonanza" }, { "highPass", "Passa-alto" }, { "drive", "Drive" },
        { "ringFrequency", "Ring Mod Frequenza" }, { "ringAmount", "Ring Mod Quantit\xc3\xa0" },
        { "stutterRate", "Stutter Velocit\xc3\xa0" }, { "stutterAmount", "Stutter Quantit\xc3\xa0" },
        { "division", "Divisione" }, { "feedback", "Feedback" }, { "pitch", "Pitch" },
        { "tapeSpeed", "Velocit\xc3\xa0 nastro" }, { "feedbackCutoff", "Filtro feedback" }, { "pingPong", "Ping-Pong" },
        { "freeze", "Freeze" }, { "bits", "Bit" }, { "mix", "Mix" }, { "outputGain", "Volume uscita" }, { "limiter", "Limiter" }
    };

    std::unique_ptr<juce::VST3PluginFormat> format;
    juce::PluginDescription description;
};

HostingTests hostingTests;

}
