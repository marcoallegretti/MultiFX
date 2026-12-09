#include "Signals.h"

#include "dsp/Transposer.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <memory>
#include <numbers>

namespace
{

double grainAmplitude (const std::vector<float>& y, int start, double frequency, double rate)
{
    constexpr int window = 1024;
    double total = 0.0;
    int count = 0;
    for (int pos = start; pos + window <= (int) y.size(); pos += window, ++count)
    {
        double re = 0.0, im = 0.0, norm = 0.0;
        for (int i = 0; i < window; ++i)
        {
            const double hann = 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * i / window);
            const double w = 2.0 * std::numbers::pi * frequency * i / rate;
            re += hann * y[(std::size_t) (pos + i)] * std::cos (w);
            im += hann * y[(std::size_t) (pos + i)] * std::sin (w);
            norm += hann;
        }
        total += 2.0 * std::sqrt (re * re + im * im) / norm;
    }
    return total / count;
}

class TransposerTests final : public juce::UnitTest
{
public:
    TransposerTests() : juce::UnitTest ("Transposer", "Transposer") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;
        constexpr double f0 = 440.0;
        constexpr int length = 96000;

        beginTest ("At zero semitones the signal passes untouched");
        {
            auto t = std::make_unique<mfx::Transposer>();
            t->reset();
            t->setSemitones (0.f);
            const auto x = mfxtest::sine (4096, f0, rate);
            for (float v : x)
            {
                const auto out = t->process ({ v, -v });
                expectEquals (out.left, v);
                expectEquals (out.right, -v);
            }
        }

        beginTest ("The shift engages only above 0.01 semitones, as in FAUST");
        for (float semitones : { 0.01f, -0.01f, 0.0101f, -0.0101f })
        {
            auto t = std::make_unique<mfx::Transposer>();
            t->reset();
            t->setSemitones (semitones);
            const auto x = mfxtest::sine (4096, f0, rate);
            bool passes = true;
            for (float v : x)
                passes = passes && t->process ({ v, v }).left == v;
            expect (passes == (std::abs (semitones) <= 0.01f));
        }

        beginTest ("Shifted output moves the fundamental by the semitone ratio");
        for (float semitones : { -12.f, -5.f, 7.f, 12.f })
        {
            auto t = std::make_unique<mfx::Transposer>();
            t->reset();
            t->setSemitones (semitones);
            const auto x = mfxtest::sine (length, f0, rate);
            std::vector<float> y (x.size());
            for (std::size_t i = 0; i < x.size(); ++i)
                y[i] = t->process ({ x[i], x[i] }).left;
            const double shifted = f0 * std::pow (2.0, semitones / 12.0);
            const double atShifted = grainAmplitude (y, 4096, shifted, rate);
            const double atOriginal = grainAmplitude (y, 4096, f0, rate);
            expectGreaterThan (atShifted, 0.3);
            expectGreaterThan (atShifted, atOriginal * 4.0);
        }
    }
};

static TransposerTests transposerTests;

}
