#include "Engine.h"

#include "FlushToZero.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mfx
{

namespace
{

constexpr float pi = 3.1415927f;
constexpr float filterGain = 0.7f;
constexpr float distortionGain = 0.7f;
constexpr float freezeLoopGain = 0.999f;
constexpr float inputCeiling = 1.0e4f;
constexpr double ringPeakFactor = 8.0;
constexpr double filterSettleSamples = 3.0;
constexpr double roundingMargin = 0.25;
constexpr double transposerLongestTap = Transposer::window + Transposer::crossfade + 1.0;

int nextPowerOfTwo (int n)
{
    int p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

float onOff (bool b) { return b ? 1.f : 0.f; }

float decibelsToGain (float decibels) { return (float) std::pow (10.0, (double) (0.05f * decibels)); }

float sanitise (float x) { return std::isfinite (x) ? std::clamp (x, -inputCeiling, inputCeiling) : 0.f; }

}

double tailSeconds (const Settings& s, double sampleRate)
{
    if (! (ranges::mix.limit (s.mix) > 0.f))
        return 0.0;
    if (s.freeze)
        return std::numeric_limits<double>::infinity();

    const float rate = clampedRate (sampleRate);
    const double g = prewarp (pi / rate, ranges::cutoff.limit (s.cutoff));
    const double resonance = ranges::resonance.limit (s.resonance);
    const double k = 1.0 / resonance;
    const double poleDecay = 0.5 * std::log ((1.0 + g * k + g * g) / (1.0 - g * k + g * g));
    const double decayCeiling = 0.5 * std::log (roundingMargin / std::numeric_limits<float>::epsilon());
    const double decayPerSample = std::min (poleDecay, decayCeiling);
    const double nepers = std::log (ringPeakFactor * inputCeiling * std::max (1.0, g) * std::max (resonance, k * k) / stateResidue);
    const double ring = ((nepers + std::log (nepers)) / decayPerSample + filterSettleSamples) / rate;
    const double feedback = ranges::feedback.limit (s.feedback);
    if (! (feedback > 0.0))
        return ring;

    const double loopPeak = distortionGain / (1.0 - feedback);
    const double repeats = std::ceil (std::log (std::numeric_limits<float>::min() / loopPeak) / std::log (feedback));
    const double transposerDelay = std::abs (ranges::pitch.limit (s.pitch)) > Transposer::activeThreshold
                                       ? transposerLongestTap / rate
                                       : 0.0;
    const double period = secondsPerMinute * beatsPerEcho (s.division) / (ranges::bpm.limit (s.bpm) * ranges::tapeSpeed.limit (s.tapeSpeed))
                        + transposerDelay;
    return ring + repeats * period;
}

Engine::Engine()
{
    prepare (48000.0, {});
}

std::array<Smoother*, 18> Engine::smoothers()
{
    return { &cutoff, &resonance, &highPass, &drive, &ringFrequency, &ringAmount, &stutterRate, &stutterAmount, &gate,
             &bpm, &tapeSpeed, &feedback, &pitch, &feedbackCutoff, &pingPong, &freeze, &mix, &outputGain };
}

void Engine::prepare (double sampleRate, const Settings& settings)
{
    rate = clampedRate (sampleRate);
    piOverRate = pi / rate;
    inverseRate = 1.f / rate;
    sine = &SineTable::get();

    for (auto* s : smoothers())
        s->setPole (smoothingPole (rate));
    tapeSpeed.setPole (tapeSpeedPole (rate));

    const double slowestEcho = secondsPerMinute * beatsPerEcho (ranges::division.minimum) / (ranges::bpm.minimum * ranges::tapeSpeed.minimum);
    const int capacity = nextPowerOfTwo ((int) std::ceil (slowestEcho * rate) + 3);
    delayLeft.assign ((std::size_t) capacity, 0.f);
    delayRight.assign ((std::size_t) capacity, 0.f);
    delayMask = capacity - 1;
    longestTap = capacity - 2;
    setSettings (settings);
    reset();
}

void Engine::reset()
{
    writePosition = 0;
    writtenSinceReset = 0;
    resonantLeft = resonantRight = dampingLeft = dampingRight = {};
    ringPhasor.reset();
    gatePhasor.reset();
    transposer.reset();
    gate.setTarget (1.f);
    for (auto* s : smoothers())
        s->snap();
    refreshCoefficients();
}

void Engine::refreshCoefficients()
{
    appliedCutoff = cutoff.value();
    appliedResonance = resonance.value();
    appliedPitch = pitch.value();
    appliedDampingCutoff = feedbackCutoff.value();
    resonantFilter.setCoefficients (prewarp (piOverRate, appliedCutoff), appliedResonance);
    transposer.setSemitones (appliedPitch);
    dampingFilter.setCoefficient (prewarp (piOverRate, appliedDampingCutoff));
}

void Engine::setSettings (const Settings& s)
{
    cutoff.setTarget (ranges::cutoff.limit (s.cutoff));
    resonance.setTarget (ranges::resonance.limit (s.resonance));
    highPass.setTarget (onOff (s.highPass));
    drive.setTarget (ranges::drive.limit (s.drive));
    ringFrequency.setTarget (ranges::ringFrequency.limit (s.ringFrequency));
    ringAmount.setTarget (ranges::ringAmount.limit (s.ringAmount));
    stutterRate.setTarget (ranges::stutterRate.limit (s.stutterRate));
    stutterAmount.setTarget (ranges::stutterAmount.limit (s.stutterAmount));
    bpm.setTarget (ranges::bpm.limit (s.bpm));
    tapeSpeed.setTarget (ranges::tapeSpeed.limit (s.tapeSpeed));
    feedback.setTarget (ranges::feedback.limit (s.feedback));
    pitch.setTarget (ranges::pitch.limit (s.pitch));
    feedbackCutoff.setTarget (ranges::feedbackCutoff.limit (s.feedbackCutoff));
    pingPong.setTarget (onOff (s.pingPong));
    freeze.setTarget (onOff (s.freeze));
    mix.setTarget (ranges::mix.limit (s.mix));
    outputGain.setTarget (decibelsToGain (ranges::outputGainDb.limit (s.outputGainDb)));

    delayAtOneBpm = secondsPerMinute * rate * beatsPerEcho (s.division);
    levels = std::ldexp (1.f, ranges::bits.limit (s.bits) - 1);
    inverseLevels = 1.f / levels;
    limiter = s.limiter;
}

Frame Engine::readDelay (float delay) const
{
    const int whole = (int) std::min ((float) longestTap, std::max (-1.f, delay));
    const int firstTap = 1 + std::clamp (whole, 0, longestTap);
    const int secondTap = 1 + std::clamp (whole + 1, 0, longestTap);
    const float floored = std::floor (delay);
    const float firstWeight = 1.f - delay + floored;
    const float secondWeight = delay - floored;
    auto read = [this] (const std::vector<float>& line, int tap)
    {
        return tap <= writtenSinceReset ? line[(std::size_t) ((writePosition - tap) & delayMask)] : 0.f;
    };
    return { read (delayLeft, firstTap) * firstWeight + secondWeight * read (delayLeft, secondTap),
             read (delayRight, firstTap) * firstWeight + secondWeight * read (delayRight, secondTap) };
}

void Engine::writeDelay (Frame frame)
{
    delayLeft[(std::size_t) writePosition] = frame.left;
    delayRight[(std::size_t) writePosition] = frame.right;
    writePosition = (writePosition + 1) & delayMask;
    writtenSinceReset = std::min (writtenSinceReset + 1, delayMask + 1);
}

float Engine::crush (float x) const
{
    return std::clamp (inverseLevels * std::floor (levels * x), -1.f, 1.f);
}

void Engine::process (float* left, float* right, int numSamples)
{
    const ScopedFlushToZero flushToZero;
    for (int i = 0; i < numSamples; ++i)
    {
        const float inLeft = sanitise (left[i]);
        const float inRight = sanitise (right[i]);

        const float filterCutoff = cutoff.next();
        const float filterResonance = resonance.next();
        if (filterCutoff != appliedCutoff || filterResonance != appliedResonance)
        {
            appliedCutoff = filterCutoff;
            appliedResonance = filterResonance;
            resonantFilter.setCoefficients (prewarp (piOverRate, filterCutoff), filterResonance);
        }
        const float highPassMix = highPass.next();
        const float lowPassMix = 1.f - highPassMix;
        const float driveGain = drive.next();

        const float ringDepth = ringAmount.next();
        const float ring = (1.f - ringDepth) + ringDepth * sine->at (ringPhasor.next (ringFrequency.next(), inverseRate));
        gate.setTarget (gatePhasor.next (stutterRate.next(), inverseRate) < Phasor::halfCycle ? 1.f : 0.f);
        const float stutterDepth = stutterAmount.next();
        const float stutter = 1.f - stutterDepth * (1.f - gate.next());

        const float frozen = freeze.next();
        const float shape = distortionGain * ring * stutter * (1.f - frozen);
        const Frame pre { std::tanh (filterGain * resonantFilter.process (resonantLeft, inLeft, lowPassMix, highPassMix) * driveGain) * shape,
                          std::tanh (filterGain * resonantFilter.process (resonantRight, inRight, lowPassMix, highPassMix) * driveGain) * shape };

        const Frame tap = readDelay (delayAtOneBpm / (bpm.next() * tapeSpeed.next()));

        const float semitones = pitch.next();
        if (semitones != appliedPitch)
        {
            appliedPitch = semitones;
            transposer.setSemitones (semitones);
        }
        const Frame shifted = transposer.process (tap);

        const float dampingCutoff = feedbackCutoff.next();
        if (dampingCutoff != appliedDampingCutoff)
        {
            appliedDampingCutoff = dampingCutoff;
            dampingFilter.setCoefficient (prewarp (piOverRate, dampingCutoff));
        }
        const Frame damped { dampingFilter.process (dampingLeft, shifted.left), dampingFilter.process (dampingRight, shifted.right) };
        resonantLeft.clearResidue();
        resonantRight.clearResidue();
        dampingLeft.clearResidue();
        dampingRight.clearResidue();

        const float feedbackGain = feedback.next();
        const float loop = feedbackGain + frozen * (freezeLoopGain - feedbackGain);
        const float cross = pingPong.next();
        const float straight = 1.f - cross;
        const Frame echo { loop * (damped.left * straight + cross * damped.right) + pre.left,
                           loop * (damped.right * straight + cross * damped.left) + pre.right };
        writeDelay (echo);

        const float wet = mix.next();
        const float dry = 1.f - wet;
        const float gain = outputGain.next();
        const float outLeft = (inLeft * dry + wet * crush (echo.left)) * gain;
        const float outRight = (inRight * dry + wet * crush (echo.right)) * gain;
        left[i] = limiter ? std::tanh (outLeft) : outLeft;
        right[i] = limiter ? std::tanh (outRight) : outRight;
    }
}

}
