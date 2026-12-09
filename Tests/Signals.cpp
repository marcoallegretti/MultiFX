#include "Signals.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mfxtest
{

std::vector<float> sine (int n, double frequency, double rate, float amplitude)
{
    std::vector<float> x ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        x[(std::size_t) i] = amplitude * (float) std::sin (2.0 * std::numbers::pi * frequency * i / rate);
    return x;
}

double amplitudeAt (const std::vector<float>& x, int start, int length, double frequency, double rate)
{
    double re = 0.0, im = 0.0;
    for (int i = start; i < start + length; ++i)
    {
        const double w = 2.0 * std::numbers::pi * frequency * i / rate;
        re += x[(std::size_t) i] * std::cos (w);
        im += x[(std::size_t) i] * std::sin (w);
    }
    return 2.0 * std::sqrt (re * re + im * im) / length;
}

double energy (const std::vector<float>& x, int start, int length)
{
    double e = 0.0;
    for (int i = start; i < start + length; ++i)
        e += (double) x[(std::size_t) i] * x[(std::size_t) i];
    return e;
}

mfx::Settings neutral()
{
    mfx::Settings s;
    s.cutoff = 12000.f;
    s.resonance = 0.70710677f;
    s.feedback = 0.f;
    s.mix = 1.f;
    s.limiter = false;
    return s;
}

void render (mfx::Engine& engine, Stereo& audio, int blockSize)
{
    for (int pos = 0; pos < audio.size(); pos += blockSize)
        engine.process (audio.left.data() + pos, audio.right.data() + pos, std::min (blockSize, audio.size() - pos));
}

}
