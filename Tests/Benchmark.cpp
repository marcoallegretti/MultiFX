#include "dsp/Engine.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

namespace
{

struct Scenario
{
    const char* name;
    mfx::Settings settings;
    bool sweep;
};

double measure (double rate, int blockSize, const Scenario& scenario)
{
    auto engine = std::make_unique<mfx::Engine>();
    engine->prepare (rate, scenario.settings);
    const int total = (int) rate * 20;
    std::vector<float> left ((std::size_t) blockSize), right ((std::size_t) blockSize);
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    auto settings = scenario.settings;

    double busy = 0.0;
    for (int pos = 0, block = 0; pos < total; pos += blockSize, ++block)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            left[(std::size_t) i] = noise (rng);
            right[(std::size_t) i] = noise (rng);
        }
        if (scenario.sweep)
        {
            const float t = (float) (block % 64) / 63.f;
            settings.cutoff = 50.f + 11950.f * t;
            settings.feedbackCutoff = 12000.f - 11800.f * t;
            settings.pitch = (float) ((block / 64) % 25 - 12);
            settings.tapeSpeed = 0.5f + 1.5f * t;
            settings.ringFrequency = 20.f + 1980.f * t;
        }
        const auto start = std::chrono::steady_clock::now();
        engine->setSettings (settings);
        engine->process (left.data(), right.data(), blockSize);
        busy += std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    }
    return busy / ((double) total / rate);
}

}

int main()
{
    mfx::Settings defaults;
    mfx::Settings everything;
    everything.highPass = true;
    everything.drive = 8.f;
    everything.ringAmount = 0.5f;
    everything.stutterAmount = 0.5f;
    everything.pitch = 7.f;
    everything.pingPong = true;
    everything.bits = 8;
    everything.feedback = 0.9f;

    const Scenario scenarios[] = {
        { "defaults", defaults, false },
        { "every stage active", everything, false },
        { "every stage active, controls swept each block", everything, true },
    };

    for (double rate : { 48000.0, 96000.0 })
        for (int blockSize : { 32, 256 })
            for (const auto& s : scenarios)
                std::printf ("%6.0f Hz  block %3d  %-48s %6.3f %% of one core\n", rate, blockSize, s.name, 100.0 * measure (rate, blockSize, s));
    return 0;
}
