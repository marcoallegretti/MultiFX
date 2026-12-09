#include "ParityScenarios.h"

#include <algorithm>
#include <cmath>

namespace mfxtest
{

namespace
{

std::uint32_t hash (std::uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

std::uint32_t seed (int block, std::uint32_t salt)
{
    return hash ((std::uint32_t) block * 2654435761u + salt * 40503u);
}

float between (int block, std::uint32_t salt, float lo, float hi)
{
    return lo + (hi - lo) * (float) (seed (block, salt) >> 8) / 16777216.f;
}

float knob (int block, std::uint32_t salt, float lo, float hi)
{
    return lo + (hi - lo) * (float) (seed (block, salt) % 128u) / 127.f;
}

void defaults (mfx::Settings&, int) {}

void filterAndDrive (mfx::Settings& s, int block)
{
    const int phase = block / 16;
    s.bpm = 150.f;
    s.division = 4;
    s.feedback = 0.6f;
    s.cutoff = std::round (between (phase, 1, 50.f, 12000.f));
    s.resonance = between (phase, 2, 0.5f, 12.f);
    s.highPass = phase % 3 == 1;
    s.drive = between (phase, 3, 1.f, 20.f);
}

void modulation (mfx::Settings& s, int block)
{
    const int phase = block / 24;
    s.bpm = 170.f;
    s.division = 3;
    s.feedback = 0.7f;
    s.ringAmount = phase % 2 == 0 ? 0.25f : 0.75f;
    s.ringFrequency = std::round (between (phase, 4, 20.f, 2000.f));
    s.stutterAmount = 0.7f;
    s.stutterRate = between (phase, 5, 1.f, 16.f);
    s.pitch = std::round (between (phase, 6, -12.f, 12.f));
    s.pingPong = phase % 2 == 0;
}

void tapeAndFreeze (mfx::Settings& s, int block)
{
    const int phase = block / 40;
    s.bpm = 200.f;
    s.division = 4;
    s.feedback = 0.5f;
    s.tapeSpeed = between (phase, 7, 0.5f, 2.f);
    s.feedbackCutoff = std::round (between (phase, 8, 200.f, 12000.f));
    s.freeze = block >= 120 && block < 320;
}

void outputStage (mfx::Settings& s, int block)
{
    const int phase = block / 20;
    s.division = 4;
    s.feedback = 0.8f;
    s.drive = 4.f;
    s.bits = 3 + phase % 14;
    s.mix = between (phase, 9, 0.f, 1.f);
    s.outputGainDb = between (phase, 10, -24.f, 6.f);
    s.limiter = phase % 2 == 0;
}

void lowRate (mfx::Settings& s, int)
{
    s.cutoff = 12000.f;
    s.resonance = 0.8f;
    s.feedbackCutoff = 12000.f;
    s.feedback = 0.7f;
    s.division = 4;
}

void controller (mfx::Settings& s, int block)
{
    if (block % 4 != 0)
        return;
    switch (hash ((std::uint32_t) block) % 20u)
    {
        case 0: s.cutoff = std::round (knob (block, 11, 50.f, 12000.f)); break;
        case 1: s.resonance = knob (block, 12, 0.5f, 12.f); break;
        case 2: s.highPass = ! s.highPass; break;
        case 3: s.drive = knob (block, 13, 1.f, 20.f); break;
        case 4: s.ringFrequency = std::round (knob (block, 14, 20.f, 2000.f)); break;
        case 5: s.ringAmount = knob (block, 15, 0.f, 1.f); break;
        case 6: s.stutterRate = knob (block, 16, 1.f, 16.f); break;
        case 7: s.stutterAmount = knob (block, 17, 0.f, 1.f); break;
        case 8: s.bpm = knob (block, 18, 60.f, 200.f); break;
        case 9: s.division = 1 + (int) (hash ((std::uint32_t) block + 19u) % 4u); break;
        case 10: s.feedback = knob (block, 20, 0.f, 0.95f); break;
        case 11: s.pitch = std::round (knob (block, 21, -12.f, 12.f)); break;
        case 12: s.tapeSpeed = knob (block, 22, 0.5f, 2.f); break;
        case 13: s.feedbackCutoff = std::round (knob (block, 23, 200.f, 12000.f)); break;
        case 14: s.pingPong = ! s.pingPong; break;
        case 15: s.freeze = hash ((std::uint32_t) block + 24u) % 6u == 0u; break;
        case 16: s.bits = 3 + (int) (hash ((std::uint32_t) block + 25u) % 14u); break;
        case 17: s.mix = knob (block, 26, 0.f, 1.f); break;
        case 18: s.limiter = ! s.limiter; break;
        default: s.outputGainDb = knob (block, 27, -24.f, 6.f); break;
    }
}

}

const std::vector<Scenario>& parityScenarios()
{
    static const std::vector<Scenario> scenarios {
        { "defaults", 48000.0, 24000, defaults, -95.0 },
        { "filter and drive", 44100.0, 24000, filterAndDrive, -95.0 },
        { "ring, stutter, pitch and ping-pong", 48000.0, 24000, modulation, -95.0 },
        { "tape speed, damping and freeze", 48000.0, 24000, tapeAndFreeze, -95.0 },
        { "bit depth, mix, gain and limiter", 48000.0, 24000, outputStage, -95.0 },
        { "cutoff above the prewarp limit", 22050.0, 16000, lowRate, -65.0 },
        { "controller moves", 96000.0, 48000, controller, -95.0 },
    };
    return scenarios;
}

std::vector<float> parityNoise (int length, std::uint32_t seed)
{
    std::vector<float> x ((std::size_t) length);
    std::uint32_t state = seed;
    for (auto& v : x)
    {
        state = state * 1664525u + 1013904223u;
        v = (float) (state >> 8) / 16777216.f - 0.5f;
    }
    return x;
}

std::vector<float> renderScenario (const Scenario& scenario)
{
    auto left = parityNoise (scenario.length, 1u);
    auto right = parityNoise (scenario.length, 2u);
    mfx::Settings s;
    scenario.change (s, 0);
    mfx::Engine engine;
    engine.prepare (scenario.rate, s);
    for (int pos = 0, block = 0; pos < scenario.length; pos += parityBlock, ++block)
    {
        scenario.change (s, block);
        engine.setSettings (s);
        const int n = std::min (parityBlock, scenario.length - pos);
        engine.process (left.data() + pos, right.data() + pos, n);
    }
    std::vector<float> strided;
    strided.reserve ((std::size_t) (2 * (scenario.length / parityStride + 1)));
    for (int i = 0; i < scenario.length; i += parityStride)
    {
        strided.push_back (left[(std::size_t) i]);
        strided.push_back (right[(std::size_t) i]);
    }
    return strided;
}

}
