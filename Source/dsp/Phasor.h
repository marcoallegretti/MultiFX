#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace mfx
{

class SineTable
{
public:
    static constexpr int size = 65536;
    static constexpr int phaseShift = 14;
    static constexpr float step = 9.58738e-05f;

    static const SineTable& get()
    {
        static const SineTable table;
        return table;
    }

    float at (int phase) const { return values[(std::size_t) (phase >> phaseShift)]; }

private:
    SineTable()
    {
        for (int i = 0; i < size; ++i)
            values[(std::size_t) i] = std::sin (step * (float) i);
    }

    std::array<float, size> values {};
};

class Phasor
{
public:
    static constexpr int phaseMask = (1 << 30) - 1;
    static constexpr int halfCycle = 1 << 29;
    static constexpr float phaseScale = 1.0737418e+09f;
    static constexpr int fractionBits = 24;
    static constexpr int fractionMask = (1 << fractionBits) - 1;
    static constexpr float fractionScale = 16777216.f;

    void reset()
    {
        fraction = 0;
        phase = 0;
        started = false;
    }

    int next (float frequency, float inverseRate)
    {
        if (! started)
        {
            started = true;
            return phase;
        }
        const float increment = inverseRate * frequency;
        const float scaled = phaseScale * (increment - std::rint (increment));
        const float whole = std::floor (scaled);
        const int carry = fraction + (int) (fractionScale * (scaled - whole));
        fraction = carry & fractionMask;
        phase = (phase + (int) whole + (carry >> fractionBits)) & phaseMask;
        return phase;
    }

private:
    int fraction = 0;
    int phase = 0;
    bool started = false;
};

}
