#pragma once

#include "Filters.h"
#include "Phasor.h"
#include "Ranges.h"
#include "Smoother.h"
#include "Transposer.h"

#include <array>
#include <vector>

namespace mfx
{

struct Settings
{
    float cutoff = ranges::cutoff.initial;
    float resonance = ranges::resonance.initial;
    bool highPass = ranges::highPass.initial;
    float drive = ranges::drive.initial;
    float ringFrequency = ranges::ringFrequency.initial;
    float ringAmount = ranges::ringAmount.initial;
    float stutterRate = ranges::stutterRate.initial;
    float stutterAmount = ranges::stutterAmount.initial;
    float bpm = ranges::bpm.initial;
    int division = ranges::division.initial;
    float feedback = ranges::feedback.initial;
    float pitch = ranges::pitch.initial;
    float tapeSpeed = ranges::tapeSpeed.initial;
    float feedbackCutoff = ranges::feedbackCutoff.initial;
    bool pingPong = ranges::pingPong.initial;
    bool freeze = ranges::freeze.initial;
    int bits = ranges::bits.initial;
    float mix = ranges::mix.initial;
    float outputGainDb = ranges::outputGainDb.initial;
    bool limiter = ranges::limiter.initial;
};

inline constexpr float secondsPerMinute = 60.f;

inline float beatsPerEcho (int division)
{
    return std::ldexp (1.f, 1 - ranges::division.limit (division));
}

double tailSeconds (const Settings& settings, double sampleRate);

class Engine
{
public:
    Engine();

    void prepare (double sampleRate, const Settings& settings);
    void reset();
    void setSettings (const Settings& settings);
    void process (float* left, float* right, int numSamples);

private:
    std::array<Smoother*, 18> smoothers();
    void refreshCoefficients();
    Frame readDelay (float delay) const;
    void writeDelay (Frame frame);
    float crush (float x) const;

    float rate = 48000.f;
    float piOverRate = 0.f;
    float inverseRate = 0.f;

    Smoother cutoff, resonance, highPass, drive;
    Smoother ringFrequency, ringAmount, stutterRate, stutterAmount, gate;
    Smoother bpm, tapeSpeed, feedback, pitch, feedbackCutoff, pingPong, freeze;
    Smoother mix, outputGain;

    float delayAtOneBpm = 0.f;
    float levels = 32768.f;
    float inverseLevels = 1.f / 32768.f;
    bool limiter = true;
    float appliedCutoff = 0.f, appliedResonance = 0.f, appliedPitch = 0.f, appliedDampingCutoff = 0.f;

    ResonantFilter resonantFilter;
    ButterworthLowpass dampingFilter;
    SvfState resonantLeft, resonantRight, dampingLeft, dampingRight;
    Phasor ringPhasor, gatePhasor;
    const SineTable* sine = nullptr;
    Transposer transposer;

    std::vector<float> delayLeft, delayRight;
    int delayMask = 0;
    int longestTap = 0;
    int writePosition = 0;
    int writtenSinceReset = 0;
};

}
