#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace mfx
{

struct Frame
{
    float left;
    float right;
};

class Transposer
{
public:
    static constexpr int size = 4096;
    static constexpr int mask = size - 1;
    static constexpr float window = 1024.f;
    static constexpr float crossfade = 256.f;
    static constexpr float activeThreshold = 0.01f;
    static constexpr float octavesPerSemitone = 0.083333336f;

    void reset()
    {
        left.fill (0.f);
        right.fill (0.f);
        position = 0;
        delay = 0.f;
    }

    void setSemitones (float semitones)
    {
        step = (window + 1.f) - (float) std::pow (2.0, (double) (octavesPerSemitone * semitones));
        active = std::abs (semitones) > activeThreshold;
    }

    Frame process (Frame in)
    {
        left[(std::size_t) position] = in.left;
        right[(std::size_t) position] = in.right;
        delay = std::fmod (step + delay, window);

        Frame out = in;
        if (active)
        {
            const float nearFloor = std::floor (delay);
            const int nearIndex = (int) delay;
            const float nearWeight = 1.f - delay + nearFloor;
            const float nearFraction = delay - nearFloor;

            const float farDelay = window + delay;
            const float farFloor = std::floor (farDelay);
            const int farIndex = (int) farDelay;
            const float farWeight = -(window - 1.f) - delay + farFloor;
            const float farFraction = window - farFloor + delay;

            const float fade = std::min (delay / crossfade, 1.f);
            out.left = read (left, nearIndex, nearIndex + 1, nearWeight, nearFraction) * fade
                     + read (left, farIndex, farIndex + 1, farWeight, farFraction) * (1.f - fade);
            out.right = read (right, nearIndex, nearIndex + 1, nearWeight, nearFraction) * fade
                      + read (right, farIndex, farIndex + 1, farWeight, farFraction) * (1.f - fade);
        }
        position = (position + 1) & mask;
        return out;
    }

private:
    float read (const std::array<float, size>& line, int a, int b, float wa, float wb) const
    {
        return line[(std::size_t) ((position - a) & mask)] * wa + wb * line[(std::size_t) ((position - b) & mask)];
    }

    std::array<float, size> left {};
    std::array<float, size> right {};
    int position = 0;
    float delay = 0.f;
    float step = window;
    bool active = false;
};

}
