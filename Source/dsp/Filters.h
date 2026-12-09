#pragma once

#include <algorithm>
#include <cmath>

namespace mfx
{

inline constexpr float prewarpLimit = 1.5676547f;
inline constexpr float butterworthDamping = 1.4142135f;

inline float prewarp (float piOverRate, float frequency)
{
    return std::tan (std::max (0.f, std::min (piOverRate * frequency, prewarpLimit)));
}

inline constexpr float stateResidue = 1.0e-30f;

struct SvfState
{
    float s1 = 0.f;
    float s2 = 0.f;

    void clearResidue()
    {
        if (std::abs (s1) < stateResidue && std::abs (s2) < stateResidue)
            s1 = s2 = 0.f;
    }
};

class ResonantFilter
{
public:
    void setCoefficients (float g, float resonance)
    {
        q = resonance;
        const float k = 1.f / q;
        m = std::max (std::abs (k), 1.f);
        m2 = m * m;
        gm = m * g;
        normaliser = 1.f / (1.f + g * (k + g));
    }

    float process (SvfState& s, float x, float lowPass, float highPass) const
    {
        const float hp = x - (s.s1 / q + (gm * s.s1 + s.s2) / m) / m;
        const float v1 = s.s1 + gm * hp * normaliser;
        s.s1 = 2.f * v1 - s.s1;
        const float v2 = s.s2 + gm * v1;
        s.s2 = 2.f * v2 - s.s2;
        return v2 * lowPass / m2 + hp * normaliser * highPass;
    }

private:
    float q = 1.f;
    float m = 1.f;
    float m2 = 1.f;
    float gm = 0.f;
    float normaliser = 1.f;
};

class ButterworthLowpass
{
public:
    void setCoefficient (float gain)
    {
        g = gain;
        a = butterworthDamping + g;
        normaliser = 1.f / (1.f + g * a);
    }

    float process (SvfState& s, float x) const
    {
        const float v = g * (x - (a * s.s1 + s.s2)) * normaliser;
        const float v1 = s.s1 + v;
        s.s1 += 2.f * v;
        const float t = g * v1;
        const float y = s.s2 + t;
        s.s2 += 2.f * t;
        return y;
    }

private:
    float g = 0.f;
    float a = butterworthDamping;
    float normaliser = 1.f;
};

}
