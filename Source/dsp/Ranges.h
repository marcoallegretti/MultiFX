#pragma once

#if defined (__FAST_MATH__) || (defined (__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__) || defined (_M_FP_FAST)
 #error "MultiFX needs IEEE NaN and infinity semantics; build without fast-math"
#endif

#include <algorithm>
#include <cmath>

namespace mfx
{

struct Range
{
    float minimum;
    float maximum;
    float initial;

    float limit (float value) const { return std::isfinite (value) ? std::clamp (value, minimum, maximum) : initial; }
};

struct IntegerRange
{
    int minimum;
    int maximum;
    int initial;

    int limit (int value) const { return std::clamp (value, minimum, maximum); }
};

struct Switch
{
    bool initial;
};

namespace ranges
{

inline constexpr Range cutoff { 50.f, 12000.f, 800.f };
inline constexpr Range resonance { 0.5f, 12.f, 3.f };
inline constexpr Switch highPass { false };
inline constexpr Range drive { 1.f, 20.f, 1.f };
inline constexpr Range ringFrequency { 20.f, 2000.f, 200.f };
inline constexpr Range ringAmount { 0.f, 1.f, 0.f };
inline constexpr Range stutterRate { 1.f, 16.f, 4.f };
inline constexpr Range stutterAmount { 0.f, 1.f, 0.f };
inline constexpr Range bpm { 20.f, 999.f, 128.f };
inline constexpr IntegerRange division { 1, 4, 2 };
inline constexpr Range feedback { 0.f, 0.95f, 0.5f };
inline constexpr Range pitch { -12.f, 12.f, 0.f };
inline constexpr Range tapeSpeed { 0.5f, 2.f, 1.f };
inline constexpr Range feedbackCutoff { 200.f, 12000.f, 12000.f };
inline constexpr Switch pingPong { false };
inline constexpr Switch freeze { false };
inline constexpr IntegerRange bits { 3, 16, 16 };
inline constexpr Range mix { 0.f, 1.f, 0.5f };
inline constexpr Range outputGainDb { -24.f, 6.f, 0.f };
inline constexpr Switch limiter { true };

}

}
