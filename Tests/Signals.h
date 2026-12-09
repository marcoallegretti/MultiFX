#pragma once

#include "dsp/Engine.h"

#include <vector>

namespace mfxtest
{

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;

    explicit Stereo (int n) : left ((std::size_t) n, 0.f), right ((std::size_t) n, 0.f) {}
    int size() const { return (int) left.size(); }
};

std::vector<float> sine (int n, double frequency, double rate, float amplitude = 1.f);
double amplitudeAt (const std::vector<float>& x, int start, int length, double frequency, double rate);
double energy (const std::vector<float>& x, int start, int length);

mfx::Settings neutral();
void render (mfx::Engine& engine, Stereo& audio, int blockSize = 256);

}
