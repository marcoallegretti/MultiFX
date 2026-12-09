#include "dsp/Phasor.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <numbers>

namespace
{

class ModulationTests final : public juce::UnitTest
{
public:
    ModulationTests() : juce::UnitTest ("Modulation", "Modulation") {}

    void runTest() override
    {
        beginTest ("Phasor starts at zero and wraps at the requested rate");
        for (double rate : { 44100.0, 48000.0, 96000.0 })
            for (float frequency : { 1.f, 4.f, 16.f, 20.f, 200.f, 2000.f })
            {
                mfx::Phasor p;
                p.reset();
                const float inverse = 1.f / (float) rate;
                expectEquals (p.next (frequency, inverse), 0);
                int previous = 0, wraps = 0;
                const int seconds = frequency < 10.f ? 4 : 1;
                for (int i = 1; i < (int) rate * seconds; ++i)
                {
                    const int phase = p.next (frequency, inverse);
                    if (phase < previous)
                        ++wraps;
                    previous = phase;
                }
                expectWithinAbsoluteError ((double) wraps, (double) frequency * seconds, 1.0);
            }

        beginTest ("Sine table follows sin(2 pi phase) within one table step");
        {
            const auto& table = mfx::SineTable::get();
            for (int phase = 0; phase < (1 << 30); phase += 12345677)
            {
                const double expected = std::sin (2.0 * std::numbers::pi * phase / (double) (1 << 30));
                expectWithinAbsoluteError ((double) table.at (phase), expected, 1.0e-4);
            }
        }

        beginTest ("Stutter gate is open for the first half of each cycle, to 0.1 %");
        for (float frequency : { 1.f, 4.f, 16.f })
        {
            mfx::Phasor p;
            p.reset();
            const double rate = 48000.0;
            const int period = (int) std::lround (rate / frequency);
            int open = 0;
            for (int i = 0; i < period * 4; ++i)
                if (p.next (frequency, 1.f / (float) rate) < mfx::Phasor::halfCycle)
                    ++open;
            expectWithinAbsoluteError ((double) open / (period * 4), 0.5, 0.001);
        }
    }
};

static ModulationTests modulationTests;

}
