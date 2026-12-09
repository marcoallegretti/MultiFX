#pragma once

#include <algorithm>
#include <cmath>

namespace mfx
{

inline constexpr float minimumRate = 50.f;
inline constexpr float maximumRate = 7.68e5f;

inline float clampedRate (double sampleRate)
{
    return std::min (maximumRate, std::max (minimumRate, (float) sampleRate));
}

inline constexpr float negligible = 1.0e-30f;
inline constexpr float smoothingPerSecond = 44.1f;
inline constexpr float tapeSpeedPerSecond = 6.6666665f;

inline float smoothingPole (float rate) { return 1.f - smoothingPerSecond / rate; }
inline float tapeSpeedPole (float rate) { return (float) std::exp ((double) -(tapeSpeedPerSecond / rate)); }

class Smoother
{
public:
    void setPole (float p) { pole = p; }
    void setTarget (float t) { target = t; }
    void snap() { previous = target; offset = 0.f; }

    float next()
    {
        offset = pole * (previous - target + offset);
        previous = target;
        if (std::abs (offset) < negligible)
            offset = 0.f;
        return target + offset;
    }

    float value() const { return target + offset; }

private:
    float pole = 0.f;
    float target = 0.f;
    float previous = 0.f;
    float offset = 0.f;
};

}
