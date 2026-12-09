#include "dsp/Smoother.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <limits>

namespace
{

int samplesToReach (mfx::Smoother& s, float level, int limit)
{
    for (int n = 1; n <= limit; ++n)
        if (s.next() >= level)
            return n;
    return -1;
}

class SmoothingTests final : public juce::UnitTest
{
public:
    SmoothingTests() : juce::UnitTest ("Smoothing", "Smoothing") {}

    void runTest() override
    {
        const float level = 1.f - std::exp (-1.f);

        beginTest ("Parameter glide reaches 1 - 1/e after 1/44.1 s at every rate");
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            const float r = mfx::clampedRate (rate);
            mfx::Smoother s;
            s.setPole (mfx::smoothingPole (r));
            s.setTarget (0.f);
            s.snap();
            s.setTarget (1.f);
            const double expected = rate / 44.1;
            expectWithinAbsoluteError ((double) samplesToReach (s, level, (int) rate), expected, expected * 0.01 + 1.0);
        }

        beginTest ("Tape speed glide reaches 1 - 1/e after 0.15 s");
        for (double rate : { 44100.0, 96000.0 })
        {
            mfx::Smoother s;
            s.setPole (mfx::tapeSpeedPole (mfx::clampedRate (rate)));
            s.setTarget (0.f);
            s.snap();
            s.setTarget (1.f);
            expectWithinAbsoluteError ((double) samplesToReach (s, level, (int) rate), 0.15 * rate, 0.15 * rate * 0.01 + 1.0);
        }

        beginTest ("A glide lands exactly on its target and stays there");
        {
            mfx::Smoother s;
            s.setPole (mfx::smoothingPole (48000.f));
            s.setTarget (800.f);
            s.snap();
            s.setTarget (12000.f);
            float v = 0.f;
            for (int n = 0; n < 48000 * 4; ++n)
                v = s.next();
            expectEquals (v, 12000.f);
            expectEquals (s.value(), 12000.f);
            bool stays = true;
            for (int n = 0; n < 1000; ++n)
                stays = stays && s.next() == 12000.f;
            expect (stays);
        }

        beginTest ("A glide to zero lands on zero without passing through denormals");
        {
            volatile float smallestNormal = std::numeric_limits<float>::min();
            expect (smallestNormal * 0.5f != 0.f);
            mfx::Smoother s;
            s.setPole (mfx::smoothingPole (48000.f));
            s.setTarget (1.f);
            s.snap();
            s.setTarget (0.f);
            bool normal = true;
            float v = 1.f;
            for (int n = 0; n < 48000 * 4; ++n)
            {
                v = s.next();
                normal = normal && (v == 0.f || std::abs (v) >= std::numeric_limits<float>::min());
            }
            expect (normal);
            expectEquals (v, 0.f);
        }

        beginTest ("Snap jumps straight to the target");
        {
            mfx::Smoother s;
            s.setPole (mfx::smoothingPole (48000.f));
            s.setTarget (0.25f);
            s.snap();
            expectEquals (s.value(), 0.25f);
            expectEquals (s.next(), 0.25f);
            expectEquals (s.next(), 0.25f);
        }

        beginTest ("Sample rates are clamped to 50 Hz to 768 kHz");
        expectEquals (mfx::clampedRate (384000.0), 384000.f);
        expectEquals (mfx::clampedRate (768000.0), 768000.f);
        expectEquals (mfx::clampedRate (1.0e6), 768000.f);
        expectEquals (mfx::clampedRate (10.0), 50.f);
        expectEquals (mfx::clampedRate (44100.0), 44100.f);
    }
};

static SmoothingTests smoothingTests;

}
