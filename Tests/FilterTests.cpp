#include "Signals.h"

#include "dsp/Filters.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <complex>
#include <numbers>

namespace
{

using mfxtest::amplitudeAt;
using mfxtest::sine;

std::complex<double> denominator (double omega, double k)
{
    return { 1.0 - omega * omega, k * omega };
}

double warped (double f, double fc, double rate)
{
    return std::tan (std::numbers::pi * f / rate) / std::tan (std::numbers::pi * fc / rate);
}

class FilterTests final : public juce::UnitTest
{
public:
    FilterTests() : juce::UnitTest ("Filters", "Filters") {}

    void runTest() override
    {
        constexpr double rate = 48000.0;
        constexpr int settle = 24000, length = 24000;
        const float piOverRate = std::numbers::pi_v<float> / (float) rate;

        beginTest ("Resonant low-pass and high-pass match the prewarped analogue response");
        for (float q : { 0.5f, 0.70710677f, 3.f, 12.f })
            for (float fc : { 200.f, 1000.f, 8000.f })
                for (double ratio : { 0.25, 1.0, 2.0 })
                {
                    const double f = fc * ratio;
                    if (f >= rate * 0.45)
                        continue;
                    mfx::ResonantFilter filter;
                    filter.setCoefficients (mfx::prewarp (piOverRate, fc), q);
                    const auto x = sine (settle + length, f, rate);
                    std::vector<float> low (x.size()), high (x.size());
                    mfx::SvfState a, b;
                    for (std::size_t i = 0; i < x.size(); ++i)
                    {
                        low[i] = filter.process (a, x[i], 1.f, 0.f);
                        high[i] = filter.process (b, x[i], 0.f, 1.f);
                    }
                    const double omega = warped (f, fc, rate);
                    const auto d = denominator (omega, 1.0 / q);
                    const double expectedLow = 1.0 / std::abs (d);
                    const double expectedHigh = omega * omega / std::abs (d);
                    expectWithinAbsoluteError (amplitudeAt (low, settle, length, f, rate), expectedLow, expectedLow * 0.01 + 1.0e-4);
                    expectWithinAbsoluteError (amplitudeAt (high, settle, length, f, rate), expectedHigh, expectedHigh * 0.01 + 1.0e-4);
                }

        beginTest ("Resonant filter passes DC on low-pass and blocks it on high-pass");
        {
            mfx::ResonantFilter filter;
            filter.setCoefficients (mfx::prewarp (piOverRate, 800.f), 3.f);
            mfx::SvfState a, b;
            float low = 0.f, high = 0.f;
            for (int i = 0; i < 48000; ++i)
            {
                low = filter.process (a, 0.25f, 1.f, 0.f);
                high = filter.process (b, 0.25f, 0.f, 1.f);
            }
            expectWithinAbsoluteError (low, 0.25f, 1.0e-5f);
            expectWithinAbsoluteError (high, 0.f, 1.0e-5f);
        }

        beginTest ("Feedback low-pass is a Butterworth: -3 dB at its cutoff");
        for (float fc : { 200.f, 2000.f, 12000.f })
            for (double ratio : { 0.5, 1.0, 1.5 })
            {
                const double f = fc * ratio;
                if (f >= rate * 0.45)
                    continue;
                mfx::ButterworthLowpass filter;
                filter.setCoefficient (mfx::prewarp (piOverRate, fc));
                const auto x = sine (settle + length, f, rate);
                std::vector<float> y (x.size());
                mfx::SvfState s;
                for (std::size_t i = 0; i < x.size(); ++i)
                    y[i] = filter.process (s, x[i]);
                const double expected = 1.0 / std::abs (denominator (warped (f, fc, rate), std::numbers::sqrt2));
                expectWithinAbsoluteError (amplitudeAt (y, settle, length, f, rate), expected, expected * 0.01 + 1.0e-4);
            }

        beginTest ("Cutoffs above the FAUST warp limit are held at the limit");
        expectEquals (mfx::prewarp (std::numbers::pi_v<float> / 22050.f, 12000.f), std::tan (mfx::prewarpLimit));
        expectLessThan (mfx::prewarp (std::numbers::pi_v<float> / 22050.f, 10000.f), std::tan (mfx::prewarpLimit));
        expectEquals (mfx::prewarp (piOverRate, -10.f), 0.f);

        beginTest ("Filter state is cleared only when both of its values are below 1e-30");
        {
            const float residue = 5.0e-31f;
            mfx::SvfState both { residue, -residue };
            both.clearResidue();
            expect (both.s1 == 0.f && both.s2 == 0.f);

            mfx::SvfState first { residue, 1.0e-20f };
            first.clearResidue();
            expect (first.s1 == residue && first.s2 == 1.0e-20f);

            mfx::SvfState second { -1.0e-20f, residue };
            second.clearResidue();
            expect (second.s1 == -1.0e-20f && second.s2 == residue);

            mfx::SvfState aboveThreshold { 2.0e-30f, 0.f };
            aboveThreshold.clearResidue();
            expect (aboveThreshold.s1 == 2.0e-30f);
        }
    }
};

static FilterTests filterTests;

}
