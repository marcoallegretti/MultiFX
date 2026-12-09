#pragma once

#include "dsp/Engine.h"

#include <cstdint>
#include <vector>

namespace mfxtest
{

struct Scenario
{
    const char* name;
    double rate;
    int length;
    void (*change) (mfx::Settings&, int block);
    double maximumErrorDb;
};

inline constexpr int parityBlock = 64;
inline constexpr int parityStride = 8;

const std::vector<Scenario>& parityScenarios();
std::vector<float> parityNoise (int length, std::uint32_t seed);
std::vector<float> renderScenario (const Scenario& scenario);

}
