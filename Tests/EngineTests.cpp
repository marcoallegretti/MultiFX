#include "AllocationCounter.h"
#include "Signals.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <utility>

namespace
{

using mfxtest::energy;
using mfxtest::neutral;
using mfxtest::render;
using mfxtest::Stereo;

double tempoDelay (double rate, int division, double bpm, double tapeSpeed)
{
    return 60.0 * rate / std::pow (2.0, division - 1) / (bpm * tapeSpeed);
}

int echoPeriod (double rate, const mfx::Settings& s)
{
    return (int) std::lround (tempoDelay (rate, s.division, s.bpm, s.tapeSpeed)) + 1;
}

double dampingDelay (double rate, double cutoff)
{
    return std::numbers::sqrt2 / (2.0 * std::tan (std::numbers::pi * cutoff / rate));
}

std::unique_ptr<mfx::Engine> prepared (double rate, const mfx::Settings& s)
{
    auto e = std::make_unique<mfx::Engine>();
    e->prepare (rate, s);
    return e;
}

double centroid (const std::vector<float>& x, int start, int length)
{
    double moment = 0.0, area = 0.0;
    for (int i = start; i < start + length; ++i)
    {
        const float v = x[(std::size_t) i];
        if (std::abs (v) > 2.5f / 32768.f)
        {
            moment += (double) i * v;
            area += v;
        }
    }
    return moment / area;
}

double echoOffset (double rate, const mfx::Settings& s)
{
    const double d = tempoDelay (rate, s.division, s.bpm, s.tapeSpeed);
    const int width = 64 + (int) (512.0 * std::max (1.0, rate / 48000.0));
    const int echoStart = (int) d - 8;
    Stereo audio (echoStart + width + 16);
    for (int i = 0; i < 64; ++i)
        audio.left[(std::size_t) i] = 0.25f * (1.f - (float) std::cos (2.0 * std::numbers::pi * i / 64.0));
    render (*prepared (rate, s), audio);
    return centroid (audio.left, echoStart, width) - centroid (audio.left, 0, width);
}

Stereo noise (int n, std::uint32_t seed)
{
    Stereo audio (n);
    juce::Random random ((juce::int64) seed);
    for (int i = 0; i < n; ++i)
    {
        audio.left[(std::size_t) i] = random.nextFloat() - 0.5f;
        audio.right[(std::size_t) i] = random.nextFloat() - 0.5f;
    }
    return audio;
}

Stereo fullScaleNoise (int n, std::uint32_t seed)
{
    auto audio = noise (n, seed);
    for (int i = 0; i < n; ++i)
    {
        audio.left[(std::size_t) i] *= 2.f;
        audio.right[(std::size_t) i] *= 2.f;
    }
    return audio;
}

void shortestEcho (mfx::Settings& s)
{
    s.bpm = mfx::ranges::bpm.maximum;
    s.division = mfx::ranges::division.maximum;
    s.tapeSpeed = mfx::ranges::tapeSpeed.maximum;
}

long long lastAudibleSample (mfx::Engine& engine, long long length)
{
    long long last = -1;
    Stereo chunk (8192);
    for (long long done = 0; done < length; done += chunk.size())
    {
        std::fill (chunk.left.begin(), chunk.left.end(), 0.f);
        std::fill (chunk.right.begin(), chunk.right.end(), 0.f);
        render (engine, chunk);
        for (int i = 0; i < chunk.size(); ++i)
            if (chunk.left[(std::size_t) i] != 0.f || chunk.right[(std::size_t) i] != 0.f)
                last = done + i;
    }
    return last;
}

bool identical (const Stereo& a, const Stereo& b)
{
    return a.left == b.left && a.right == b.right;
}

mfx::Smoother glide (float from, float to)
{
    mfx::Smoother s;
    s.setPole (mfx::smoothingPole (48000.f));
    s.setTarget (from);
    s.snap();
    s.setTarget (to);
    return s;
}

void processBlock (mfx::Engine& engine, const mfx::Settings& s, Stereo& audio) noexcept MFX_NONBLOCKING
{
    engine.setSettings (s);
    engine.process (audio.left.data(), audio.right.data(), audio.size());
}

void resetEngine (mfx::Engine& engine) noexcept MFX_NONBLOCKING
{
    engine.reset();
}

class EngineTests final : public juce::UnitTest
{
public:
    EngineTests() : juce::UnitTest ("Engine", "Engine") {}

    void runTest() override
    {
        echoTiming();
        feedbackAndFreeze();
        routing();
        preChain();
        outputStage();
        controlChanges();
        limits();
        robustness();
    }

private:
    void echoTiming()
    {
        beginTest ("Each echo is centred one sample after the tempo delay plus the feedback low-pass group delay");
        for (double rate : { 44100.0, 96000.0, 384000.0 })
            for (int division = 1; division <= 4; ++division)
                for (float speed : { 0.5f, 1.f, 2.f })
                {
                    auto s = neutral();
                    s.feedback = 0.5f;
                    s.division = division;
                    s.tapeSpeed = speed;
                    expectWithinAbsoluteError (echoOffset (rate, s), tempoDelay (rate, division, s.bpm, speed) + 1.0 + dampingDelay (rate, s.feedbackCutoff), 0.1);
                }

        beginTest ("The slowest echo, 20 BPM at quarter notes and half tape speed, fits at 42 kHz, at 768 kHz and on both sides of a buffer size boundary");
        for (double rate : { 42000.0, 43689.9, 43690.25, 768000.0 })
        {
            auto s = neutral();
            s.feedback = 0.5f;
            s.bpm = 20.f;
            s.division = 1;
            s.tapeSpeed = 0.5f;
            expectWithinAbsoluteError (echoOffset (rate, s), 6.0 * rate + 1.0 + dampingDelay (rate, s.feedbackCutoff), 0.1);
        }
    }

    void feedbackAndFreeze()
    {
        beginTest ("Each repeat is the feedback amount quieter");
        for (float feedback : { 0.25f, 0.5f, 0.95f })
        {
            auto s = neutral();
            s.cutoff = 2000.f;
            s.feedback = feedback;
            s.division = 4;
            auto engine = prepared (48000.0, s);
            const int d = echoPeriod (48000.0, s);
            Stereo audio (d * 4);
            audio.left[0] = 0.5f;
            render (*engine, audio);
            const double first = energy (audio.left, d - d / 2, d);
            const double second = energy (audio.left, 2 * d - d / 2, d);
            expectWithinAbsoluteError (std::sqrt (second / first), (double) feedback, 0.01);
        }

        beginTest ("Freeze keeps new input out of the loop");
        {
            auto s = neutral();
            s.cutoff = 2000.f;
            s.feedback = 0.5f;
            s.division = 4;
            const int d = echoPeriod (48000.0, s);
            const int settle = 48000 * 2;

            auto run = [&] (bool secondHit)
            {
                auto engine = prepared (48000.0, s);
                Stereo first (d / 2);
                first.left[0] = 0.5f;
                render (*engine, first);
                auto frozen = s;
                frozen.freeze = true;
                engine->setSettings (frozen);
                Stereo held (settle + d * 4);
                if (secondHit)
                    held.left[(std::size_t) settle + 100] = 0.5f;
                render (*engine, held);
                return held;
            };

            const auto plain = run (false);
            const auto hit = run (true);
            bool same = true;
            for (int i = settle; i < plain.size(); ++i)
                same = same && plain.left[(std::size_t) i] == hit.left[(std::size_t) i];
            expect (same);
            expectGreaterThan (energy (plain.left, settle, d), 1.0e-4);
        }

        beginTest ("Freeze circulates the loop at a gain of 0.999 per repeat");
        {
            auto s = neutral();
            s.bpm = 120.f;
            s.division = 4;
            const int period = echoPeriod (48000.0, s);
            auto engine = prepared (48000.0, s);
            Stereo fill (period * 2);
            fill.left = mfxtest::sine (period * 2, 200.0, 48000.0, 0.3f);
            render (*engine, fill);
            auto frozen = s;
            frozen.freeze = true;
            engine->setSettings (frozen);
            Stereo held (period * 60);
            render (*engine, held);
            const double early = energy (held.left, period * 10, period);
            const double late = energy (held.left, period * 50, period);
            expectGreaterThan (early, 1.0);
            expectWithinAbsoluteError (std::pow (late / early, 1.0 / 80.0), 0.999, 1.0e-4);
        }
    }

    void routing()
    {
        beginTest ("Ping-pong sends each repeat to the other side");
        {
            auto s = neutral();
            s.feedback = 0.5f;
            s.division = 4;
            s.pingPong = true;
            auto engine = prepared (48000.0, s);
            const int d = echoPeriod (48000.0, s);
            Stereo audio (d * 3);
            audio.left[0] = 0.5f;
            render (*engine, audio);
            expectEquals (energy (audio.left, d - d / 2, d), 0.0);
            expectGreaterThan (energy (audio.right, d - d / 2, d), 1.0e-3);
            expectGreaterThan (energy (audio.left, 2 * d - d / 2, d), 1.0e-4);
            expectEquals (energy (audio.right, 2 * d - d / 2, d), 0.0);
        }

        beginTest ("Without ping-pong each side keeps its own repeats");
        {
            auto s = neutral();
            s.feedback = 0.5f;
            s.division = 4;
            auto engine = prepared (48000.0, s);
            Stereo audio (48000);
            audio.left[0] = 0.5f;
            render (*engine, audio);
            expectEquals (energy (audio.right, 0, audio.size()), 0.0);
        }
    }

    void preChain()
    {
        beginTest ("DC through the low-pass and drive settles at 0.7 tanh(0.7 x drive)");
        for (float drive : { 1.f, 5.f, 20.f })
        {
            auto s = neutral();
            s.cutoff = 800.f;
            s.drive = drive;
            auto engine = prepared (48000.0, s);
            Stereo audio (48000);
            std::fill (audio.left.begin(), audio.left.end(), 0.5f);
            render (*engine, audio);
            const float expected = 0.7f * std::tanh (0.7f * 0.5f * drive);
            expectWithinAbsoluteError (audio.left.back(), expected, 2.f / 32768.f);
        }

        beginTest ("High-pass mode removes DC");
        {
            auto s = neutral();
            s.cutoff = 800.f;
            s.highPass = true;
            auto engine = prepared (48000.0, s);
            Stereo audio (48000);
            std::fill (audio.left.begin(), audio.left.end(), 0.5f);
            render (*engine, audio);
            expectWithinAbsoluteError (audio.left.back(), 0.f, 2.f / 32768.f);
        }

        beginTest ("Ring modulation at full amount multiplies by the oscillator");
        for (float frequency : { 20.f, 200.f, 2000.f })
        {
            auto s = neutral();
            s.cutoff = 800.f;
            s.ringAmount = 1.f;
            s.ringFrequency = frequency;
            auto engine = prepared (48000.0, s);
            Stereo audio (48000);
            std::fill (audio.left.begin(), audio.left.end(), 0.5f);
            render (*engine, audio);
            const double level = 0.7 * std::tanh (0.35);
            expectWithinAbsoluteError (mfxtest::amplitudeAt (audio.left, 24000, 24000, frequency, 48000.0), level, level * 0.01);
        }

        beginTest ("Ring modulation keeps 1 - amount of the signal and moves the rest to the sidebands");
        for (float amount : { 0.25f, 0.5f, 0.75f })
        {
            auto s = neutral();
            s.ringAmount = amount;
            s.ringFrequency = 200.f;
            auto engine = prepared (48000.0, s);
            Stereo audio (72000);
            audio.left = mfxtest::sine (72000, 1000.0, 48000.0, 0.1f);
            render (*engine, audio);
            const double carrier = mfxtest::amplitudeAt (audio.left, 24000, 48000, 1000.0, 48000.0);
            const double sidebands = 0.5 * (mfxtest::amplitudeAt (audio.left, 24000, 48000, 800.0, 48000.0)
                                            + mfxtest::amplitudeAt (audio.left, 24000, 48000, 1200.0, 48000.0));
            const double expected = 2.0 * (1.0 - amount) / amount;
            expectWithinAbsoluteError (carrier / sidebands, expected, expected * 0.02);
        }

        beginTest ("Stutter at full amount opens the first half of each cycle and closes the second");
        {
            auto s = neutral();
            s.cutoff = 800.f;
            s.stutterAmount = 1.f;
            s.stutterRate = 1.f;
            auto engine = prepared (48000.0, s);
            Stereo audio (48000);
            std::fill (audio.left.begin(), audio.left.end(), 0.5f);
            render (*engine, audio);
            const double level = 0.7 * std::tanh (0.35);
            const double open = energy (audio.left, 12000, 12000) / 12000.0;
            const double closed = energy (audio.left, 36000, 12000) / 12000.0;
            expectGreaterThan (std::sqrt (open), level * 0.99);
            expectLessThan (std::sqrt (closed), level * 0.01);
        }
    }

    void outputStage()
    {
        beginTest ("Bit depth floors the wet signal onto 2^(bits - 1) steps");
        {
            auto run = [] (int bits)
            {
                auto s = neutral();
                s.bits = bits;
                s.feedback = 0.7f;
                s.division = 4;
                s.drive = 3.f;
                auto engine = prepared (48000.0, s);
                Stereo audio (24000);
                audio.left = mfxtest::sine (24000, 330.0, 48000.0, 0.8f);
                render (*engine, audio);
                return audio.left;
            };
            const auto fine = run (16);
            for (int bits : { 3, 5, 8 })
            {
                const auto coarse = run (bits);
                const float steps = std::pow (2.f, (float) bits - 1.f);
                int mismatches = 0;
                for (std::size_t i = 0; i < fine.size(); ++i)
                    mismatches += coarse[i] == std::clamp (std::floor (fine[i] * steps) / steps, -1.f, 1.f) ? 0 : 1;
                expectEquals (mismatches, 0);
            }
        }

        beginTest ("The wet signal is clipped to full scale");
        {
            auto s = neutral();
            s.drive = 20.f;
            s.feedback = 0.95f;
            s.division = 4;
            auto engine = prepared (48000.0, s);
            Stereo audio (96000);
            audio.left = mfxtest::sine (96000, 110.0, 48000.0, 1.f);
            render (*engine, audio);
            float peak = 0.f;
            for (float v : audio.left)
                peak = std::max (peak, std::abs (v));
            expectEquals (peak, 1.f);
        }

        beginTest ("At zero mix with the limiter off the input passes bit for bit up to 80 dB over full scale, scaled only by the output gain");
        for (float db : { 0.f, -6.f, 6.f })
            for (float amplitude : { 0.9f, 8.f, 9000.f })
            {
                auto s = neutral();
                s.mix = 0.f;
                s.outputGainDb = db;
                auto engine = prepared (48000.0, s);
                Stereo audio (4800);
                audio.left = mfxtest::sine (4800, 1000.0, 48000.0, amplitude);
                const auto in = audio.left;
                render (*engine, audio);
                const float gain = (float) std::pow (10.0, (double) (0.05f * db));
                bool exact = true;
                for (std::size_t i = 0; i < in.size(); ++i)
                    exact = exact && audio.left[i] == in[i] * gain;
                expect (exact);
            }

        beginTest ("The limiter is tanh on the final sum");
        {
            auto s = neutral();
            s.mix = 0.f;
            s.outputGainDb = 6.f;
            s.limiter = true;
            auto engine = prepared (48000.0, s);
            Stereo audio (4800);
            audio.left = mfxtest::sine (4800, 1000.0, 48000.0, 1.f);
            const auto in = audio.left;
            render (*engine, audio);
            const float gain = std::pow (10.f, 0.05f * 6.f);
            bool matches = true;
            for (std::size_t i = 0; i < in.size(); ++i)
                matches = matches && std::abs (audio.left[i] - std::tanh (in[i] * gain)) < 1.0e-6f && std::abs (audio.left[i]) < 1.f;
            expect (matches);
        }
    }

    void controlChanges()
    {
        beginTest ("Output gain glides on the FAUST smoother instead of jumping");
        {
            auto s = neutral();
            s.mix = 0.f;
            auto engine = prepared (48000.0, s);
            Stereo before (1024);
            std::fill (before.left.begin(), before.left.end(), 0.5f);
            render (*engine, before);
            s.outputGainDb = -24.f;
            engine->setSettings (s);
            Stereo after (8192);
            std::fill (after.left.begin(), after.left.end(), 0.5f);
            render (*engine, after);
            auto expected = glide (1.f, std::pow (10.f, 0.05f * -24.f));
            float worst = 0.f;
            for (float v : after.left)
                worst = std::max (worst, std::abs (v - 0.5f * expected.next()));
            expectLessThan (worst, 1.0e-6f);
        }

        beginTest ("Mix glides on the FAUST smoother between the dry and wet signals");
        {
            const auto in = mfxtest::sine (8192, 440.0, 48000.0, 0.5f);
            auto run = [&] (float from, float to)
            {
                auto s = neutral();
                s.mix = from;
                auto engine = prepared (48000.0, s);
                Stereo head (1024);
                std::copy (in.begin(), in.begin() + 1024, head.left.begin());
                render (*engine, head);
                s.mix = to;
                engine->setSettings (s);
                Stereo tail (8192 - 1024);
                std::copy (in.begin() + 1024, in.end(), tail.left.begin());
                render (*engine, tail);
                return tail.left;
            };
            const auto dry = run (0.f, 0.f);
            const auto wet = run (1.f, 1.f);
            const auto moving = run (0.f, 1.f);
            auto m = glide (0.f, 1.f);
            float worst = 0.f;
            for (std::size_t i = 0; i < moving.size(); ++i)
            {
                const float w = m.next();
                worst = std::max (worst, std::abs (moving[i] - (dry[i] * (1.f - w) + wet[i] * w)));
            }
            float apart = 0.f;
            for (std::size_t i = 0; i < dry.size(); ++i)
                apart = std::max (apart, std::abs (dry[i] - wet[i]));
            expectGreaterThan (apart, 0.1f);
            expectLessThan (worst, 1.0e-6f);
        }

        beginTest ("Output does not depend on how the host splits its blocks");
        {
            auto s = neutral();
            s.ringAmount = 0.5f;
            s.stutterAmount = 0.5f;
            s.stutterRate = 7.f;
            s.feedback = 0.7f;
            s.feedbackCutoff = 3000.f;
            s.division = 3;
            s.pingPong = true;
            s.bits = 10;
            s.limiter = true;
            const auto in = noise (512 * 94, 5);
            auto run = [&] (bool split)
            {
                auto engine = prepared (48000.0, s);
                auto audio = in;
                const int sizes[] = { 1, 7, 64, 129, 311 };
                for (int pos = 0, segment = 0; pos < audio.size(); pos += 512, ++segment)
                {
                    auto changed = s;
                    changed.cutoff = segment % 2 == 0 ? 500.f : 9000.f;
                    changed.pitch = segment % 3 == 0 ? 7.f : -5.f;
                    engine->setSettings (changed);
                    for (int done = 0, piece = 0; done < 512; ++piece)
                    {
                        const int n = split ? std::min (sizes[piece % 5], 512 - done) : 512;
                        engine->process (audio.left.data() + pos + done, audio.right.data() + pos + done, n);
                        done += n;
                    }
                }
                return audio;
            };
            expect (identical (run (false), run (true)));
        }
    }

    void limits()
    {
        beginTest ("Defaults are the FAUST defaults");
        {
            const mfx::Settings s;
            expectEquals (s.cutoff, 800.f);
            expectEquals (s.resonance, 3.f);
            expect (! s.highPass);
            expectEquals (s.drive, 1.f);
            expectEquals (s.ringFrequency, 200.f);
            expectEquals (s.ringAmount, 0.f);
            expectEquals (s.stutterRate, 4.f);
            expectEquals (s.stutterAmount, 0.f);
            expectEquals (s.bpm, 128.f);
            expectEquals (s.division, 2);
            expectEquals (s.feedback, 0.5f);
            expectEquals (s.pitch, 0.f);
            expectEquals (s.tapeSpeed, 1.f);
            expectEquals (s.feedbackCutoff, 12000.f);
            expect (! s.pingPong);
            expect (! s.freeze);
            expectEquals (s.bits, 16);
            expectEquals (s.mix, 0.5f);
            expectEquals (s.outputGainDb, 0.f);
            expect (s.limiter);
        }

        beginTest ("Settings beyond their range behave exactly like the FAUST limits, except the tempo, which the host sets anywhere from 20 to 999 BPM");
        {
            using Set = void (*) (mfx::Settings&, float);
            struct Limit
            {
                Set set;
                float minimum;
                float maximum;
            };
            const Limit limits[] {
                { [] (mfx::Settings& s, float v) { s.cutoff = v; }, 50.f, 12000.f },
                { [] (mfx::Settings& s, float v) { s.resonance = v; }, 0.5f, 12.f },
                { [] (mfx::Settings& s, float v) { s.drive = v; }, 1.f, 20.f },
                { [] (mfx::Settings& s, float v) { s.ringFrequency = v; }, 20.f, 2000.f },
                { [] (mfx::Settings& s, float v) { s.ringAmount = v; }, 0.f, 1.f },
                { [] (mfx::Settings& s, float v) { s.stutterRate = v; }, 1.f, 16.f },
                { [] (mfx::Settings& s, float v) { s.stutterAmount = v; }, 0.f, 1.f },
                { [] (mfx::Settings& s, float v) { s.bpm = v; }, 20.f, 999.f },
                { [] (mfx::Settings& s, float v) { s.division = (int) v; }, 1.f, 4.f },
                { [] (mfx::Settings& s, float v) { s.feedback = v; }, 0.f, 0.95f },
                { [] (mfx::Settings& s, float v) { s.pitch = v; }, -12.f, 12.f },
                { [] (mfx::Settings& s, float v) { s.tapeSpeed = v; }, 0.5f, 2.f },
                { [] (mfx::Settings& s, float v) { s.feedbackCutoff = v; }, 200.f, 12000.f },
                { [] (mfx::Settings& s, float v) { s.bits = (int) v; }, 3.f, 16.f },
                { [] (mfx::Settings& s, float v) { s.mix = v; }, 0.f, 1.f },
                { [] (mfx::Settings& s, float v) { s.outputGainDb = v; }, -24.f, 6.f },
            };
            const auto in = noise (24000, 19);
            auto renderWith = [&] (Set set, float value)
            {
                auto s = neutral();
                s.ringAmount = 0.5f;
                s.stutterAmount = 0.5f;
                s.drive = 3.f;
                s.feedback = 0.6f;
                s.pitch = 5.f;
                s.division = 3;
                s.bits = 12;
                s.mix = 0.7f;
                set (s, value);
                auto audio = in;
                render (*prepared (48000.0, s), audio);
                return audio;
            };
            for (const auto& limit : limits)
            {
                const float span = limit.maximum - limit.minimum;
                expect (identical (renderWith (limit.set, limit.minimum - span), renderWith (limit.set, limit.minimum)));
                expect (identical (renderWith (limit.set, limit.maximum + span), renderWith (limit.set, limit.maximum)));
            }
        }
    }

    void robustness()
    {
        beginTest ("Random settings every block keep the output finite and within its gain bound, and it drains to silence");
        {
            namespace r = mfx::ranges;
            juce::Random random (23);
            auto engine = prepared (48000.0, mfx::Settings {});
            Stereo audio (256);
            const float gainBound = std::pow (10.f, 0.05f * r::outputGainDb.maximum) * 1.0001f;
            bool bounded = true;
            for (int block = 0; block < 2000; ++block)
            {
                auto pick = [&] (const mfx::Range& range)
                {
                    return random.nextBool() ? (random.nextBool() ? range.minimum : range.maximum)
                                             : range.minimum + (range.maximum - range.minimum) * random.nextFloat();
                };
                auto pickInteger = [&] (const mfx::IntegerRange& range) { return random.nextInt ({ range.minimum, range.maximum + 1 }); };
                mfx::Settings s;
                s.cutoff = pick (r::cutoff);
                s.resonance = pick (r::resonance);
                s.highPass = random.nextBool();
                s.drive = pick (r::drive);
                s.ringFrequency = pick (r::ringFrequency);
                s.ringAmount = pick (r::ringAmount);
                s.stutterRate = pick (r::stutterRate);
                s.stutterAmount = pick (r::stutterAmount);
                s.bpm = pick (r::bpm);
                s.division = pickInteger (r::division);
                s.feedback = pick (r::feedback);
                s.pitch = std::round (pick (r::pitch));
                s.tapeSpeed = pick (r::tapeSpeed);
                s.feedbackCutoff = pick (r::feedbackCutoff);
                s.pingPong = random.nextBool();
                s.freeze = random.nextInt (8) == 0;
                s.bits = pickInteger (r::bits);
                s.mix = pick (r::mix);
                s.outputGainDb = pick (r::outputGainDb);
                s.limiter = random.nextBool();
                for (int i = 0; i < audio.size(); ++i)
                {
                    audio.left[(std::size_t) i] = random.nextFloat() * 2.f - 1.f;
                    audio.right[(std::size_t) i] = random.nextFloat() * 2.f - 1.f;
                }
                processBlock (*engine, s, audio);
                const float bound = s.limiter ? 1.f : gainBound;
                for (int i = 0; i < audio.size(); ++i)
                    bounded = bounded && std::abs (audio.left[(std::size_t) i]) <= bound && std::abs (audio.right[(std::size_t) i]) <= bound;
            }
            expect (bounded);

            mfx::Settings drain;
            drain.feedback = 0.f;
            engine->setSettings (drain);
            Stereo silence (48000 * 3);
            render (*engine, silence);
            float tail = 0.f;
            for (int i = 48000 * 2; i < silence.size(); ++i)
                tail = std::max ({ tail, std::abs (silence.left[(std::size_t) i]), std::abs (silence.right[(std::size_t) i]) });
            expectEquals (tail, 0.f);
        }

        beginTest ("Once the echoes have decayed, silence in gives exact silence out at 3 bits, from 44.1 to 768 kHz, in slow and resonant filter corners");
        {
            std::uint32_t seed = 23;
            int loud = 0;
            for (const double rate : { 44100.0, 192000.0, 768000.0 })
                for (const auto [cutoff, resonance] : { std::pair { 50.f, 0.5f }, std::pair { 50.f, 3.f }, std::pair { 3000.f, 12.f } })
                    for (const bool highPass : { false, true })
                        for (const float feedbackCutoff : { 200.f, 12000.f })
                        {
                            mfx::Settings s;
                            s.cutoff = cutoff;
                            s.resonance = resonance;
                            s.highPass = highPass;
                            s.bpm = 200.f;
                            s.division = 4;
                            s.feedback = 0.2f;
                            s.feedbackCutoff = feedbackCutoff;
                            s.bits = 3;
                            s.mix = 1.f;
                            s.limiter = false;
                            const int samplesPerSecond = (int) rate;
                            auto engine = prepared (rate, s);
                            auto played = noise (samplesPerSecond / 2, seed++);
                            render (*engine, played);
                            Stereo silence (samplesPerSecond * 4);
                            render (*engine, silence);
                            bool silent = true;
                            for (int i = samplesPerSecond * 3; i < silence.size(); ++i)
                                silent = silent && silence.left[(std::size_t) i] == 0.f && silence.right[(std::size_t) i] == 0.f;
                            loud += silent ? 0 : 1;
                        }
            expectEquals (loud, 0);
        }

        beginTest ("After bursts, held, resonant and Nyquist inputs up to the 1e4 ceiling, the output reaches exact zero within the tail, which over-reports it by less than 60 %, or two and a half times through the pitch shifter at the 999 BPM shortest echo, from 22.05 to 192 kHz");
        {
            namespace r = mfx::ranges;
            enum class Input { burst, held, ceiling, resonant, resonantCeiling, nyquistCeiling };
            struct Case
            {
                const char* name;
                double rate;
                Input input;
                std::function<void (mfx::Settings&)> apply;
                double slack = 1.6;
            };
            const auto filterOnly = [] (mfx::Settings& s, float cutoff, float resonance)
            {
                s.feedback = 0.f;
                s.cutoff = cutoff;
                s.resonance = resonance;
            };
            const Case cases[] = {
                { "defaults", 48000.0, Input::burst, [] (mfx::Settings&) {} },
                { "defaults after held input", 48000.0, Input::held, [] (mfx::Settings&) {} },
                { "3 bits", 48000.0, Input::burst, [] (mfx::Settings& s) { s.bits = r::bits.minimum; s.mix = 1.f; s.limiter = false; } },
                { "feedback 0.9", 48000.0, Input::burst, [] (mfx::Settings& s) { s.feedback = 0.9f; } },
                { "highest feedback at the shortest echo", 48000.0, Input::burst, [] (mfx::Settings& s) { s.feedback = r::feedback.maximum; shortestEcho (s); } },
                { "highest feedback at the shortest echo after held input", 48000.0, Input::held, [] (mfx::Settings& s) { s.feedback = r::feedback.maximum; shortestEcho (s); } },
                { "pitch +7 at half speed after held input", 48000.0, Input::held, [] (mfx::Settings& s) { s.pitch = 7.f; s.tapeSpeed = 0.5f; } },
                { "pitch -12 at double speed", 48000.0, Input::burst, [] (mfx::Settings& s) { s.pitch = -12.f; s.tapeSpeed = 2.f; } },
                { "ping-pong through a dark loop", 48000.0, Input::burst, [] (mfx::Settings& s) { s.pingPong = true; s.feedbackCutoff = r::feedbackCutoff.minimum; s.feedback = 0.8f; } },
                { "hot and resonant", 48000.0, Input::burst, [] (mfx::Settings& s) { s.drive = r::drive.maximum; s.outputGainDb = r::outputGainDb.maximum; s.limiter = false; s.resonance = r::resonance.maximum; s.cutoff = r::cutoff.maximum; } },
                { "ringing low-pass", 48000.0, Input::burst, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.maximum); s.bits = r::bits.minimum; } },
                { "ringing low-pass after its resonance", 48000.0, Input::resonant, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.maximum); s.bits = r::bits.minimum; } },
                { "ringing low-pass after its resonance at the 1e4 input ceiling", 48000.0, Input::resonantCeiling, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.maximum); } },
                { "ringing low-pass after held input", 48000.0, Input::held, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.maximum); s.bits = r::bits.minimum; } },
                { "ringing high-pass at the top cutoff after its resonance", 48000.0, Input::resonant, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.maximum, r::resonance.maximum); s.highPass = true; } },
                { "slow high-pass after held input", 48000.0, Input::held, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.minimum); s.highPass = true; } },
                { "slow low-pass after held input", 48000.0, Input::held, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.minimum); } },
                { "slow low-pass after held input at the 1e4 input ceiling", 48000.0, Input::ceiling, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.minimum); } },
                { "defaults without feedback", 48000.0, Input::burst, [] (mfx::Settings& s) { s.feedback = 0.f; } },
                { "slow high-pass after held input at 44.1 kHz", 44100.0, Input::held, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.minimum); s.highPass = true; } },
                { "ringing high-pass at the top cutoff after its resonance at 44.1 kHz", 44100.0, Input::resonant, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.maximum, r::resonance.maximum); s.highPass = true; } },
                { "shortest echo through the pitch shifter at 44.1 kHz after held input", 44100.0, Input::held,
                  [] (mfx::Settings& s) { s.pitch = r::pitch.minimum; shortestEcho (s); s.feedback = r::feedback.maximum; }, 2.5 },
                { "critically damped cutoff above Nyquist after Nyquist input at the 1e4 ceiling at 22.05 kHz", 22050.0, Input::nyquistCeiling, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.maximum, r::resonance.minimum); } },
                { "ringing low-pass after its resonance at 192 kHz", 192000.0, Input::resonant, [&] (mfx::Settings& s) { filterOnly (s, r::cutoff.minimum, r::resonance.maximum); } },
                { "pitch -12 at double speed at 192 kHz", 192000.0, Input::burst, [] (mfx::Settings& s) { s.pitch = -12.f; s.tapeSpeed = 2.f; } },
            };
            for (const auto& c : cases)
            {
                mfx::Settings s;
                c.apply (s);
                const double rate = c.rate;
                auto engine = prepared (rate, s);
                Stereo played (0);
                if (c.input == Input::burst)
                    played = fullScaleNoise ((int) rate / 10, 31);
                else
                {
                    played = Stereo ((int) rate);
                    const bool ceiling = c.input == Input::ceiling || c.input == Input::resonantCeiling || c.input == Input::nyquistCeiling;
                    const float level = ceiling ? 1.0e4f : 1.f;
                    for (int i = 0; i < played.size(); ++i)
                    {
                        float v = level;
                        if (c.input == Input::resonant || c.input == Input::resonantCeiling)
                            v *= (float) std::sin (2.0 * std::numbers::pi * s.cutoff * i / rate);
                        else if (c.input == Input::nyquistCeiling)
                            v *= (i & 1) != 0 ? 1.f : -1.f;
                        played.left[(std::size_t) i] = v;
                        played.right[(std::size_t) i] = -v;
                    }
                }
                render (*engine, played);
                const auto tailSamples = (long long) std::ceil (mfx::tailSeconds (s, rate) * rate);
                const long long last = lastAudibleSample (*engine, tailSamples + (long long) rate);
                expect (last >= 0 && last < tailSamples, c.name);
                expect ((double) tailSamples < c.slack * (double) (last + 1), c.name);
            }
        }

        beginTest ("Near a quarter of the rate, where the filter's poles sit at or near the origin, the output after each of 72 sines per case at the 1e4 ceiling, in three steps and 24 lengths, reaches exact zero within the tail, which exceeds the latest of those endings by at most 16 samples");
        {
            namespace r = mfx::ranges;
            constexpr int firstLength = 4085;
            constexpr int lengths = 24;
            constexpr long long overReport = 16;
            struct Case
            {
                const char* name;
                double rate;
                float cutoff;
                bool highPass;
            };
            const Case cases[] = {
                { "the top cutoff at 48 kHz", 48000.0, r::cutoff.maximum, false },
                { "nine float steps above a quarter of 44.1 kHz", 44100.0, 11025.0088f, false },
                { "10936.8 Hz at 44.1 kHz, where the uncapped tail has its thinnest margin", 44100.0, 10936.8f, false },
                { "11018 Hz high-pass at 44.1 kHz, where the capped tail has its thinnest margin", 44100.0, 11018.f, true },
            };
            for (const auto& c : cases)
            {
                mfx::Settings s;
                s.feedback = 0.f;
                s.cutoff = c.cutoff;
                s.highPass = c.highPass;
                s.resonance = r::resonance.minimum;
                s.bits = r::bits.minimum;
                s.mix = 1.f;
                const auto tailSamples = (long long) std::ceil (mfx::tailSeconds (s, c.rate) * c.rate);
                long long last = -1;
                for (int length = firstLength; length < firstLength + lengths; ++length)
                    for (const double step : { 0.3, 1.1, 2.9 })
                    {
                        auto engine = prepared (c.rate, s);
                        Stereo played (length);
                        for (int i = 0; i < length; ++i)
                        {
                            const float v = 1.0e4f * (float) std::sin (step * i);
                            played.left[(std::size_t) i] = v;
                            played.right[(std::size_t) i] = -v;
                        }
                        render (*engine, played);
                        last = std::max (last, lastAudibleSample (*engine, 8192));
                    }
                expect (last >= 0 && last < tailSamples, c.name);
                expect (tailSamples <= last + 1 + overReport, c.name);
            }
        }

        beginTest ("The tail reads a non-finite setting as its default and an out-of-range one as its range end");
        {
            namespace r = mfx::ranges;
            const float nan = std::numeric_limits<float>::quiet_NaN();
            const float inf = std::numeric_limits<float>::infinity();
            struct Field
            {
                float mfx::Settings::* member;
                mfx::Range range;
            };
            const Field fields[] = { { &mfx::Settings::cutoff, r::cutoff },       { &mfx::Settings::resonance, r::resonance },
                                     { &mfx::Settings::feedback, r::feedback },   { &mfx::Settings::bpm, r::bpm },
                                     { &mfx::Settings::tapeSpeed, r::tapeSpeed }, { &mfx::Settings::pitch, r::pitch },
                                     { &mfx::Settings::mix, r::mix } };
            const auto tail = [] (const mfx::Settings& s) { return mfx::tailSeconds (s, 48000.0); };
            mfx::Settings base;
            base.pitch = 5.f;
            for (const auto& f : fields)
            {
                const auto with = [&] (float v)
                {
                    auto s = base;
                    s.*(f.member) = v;
                    return s;
                };
                expectEquals (tail (with (nan)), tail (with (f.range.initial)));
                expectEquals (tail (with (inf)), tail (with (f.range.initial)));
                expectEquals (tail (with (-inf)), tail (with (f.range.initial)));
                expectEquals (tail (with (1.0e30f)), tail (with (f.range.maximum)));
                expectEquals (tail (with (-1.0e30f)), tail (with (f.range.minimum)));
            }
            for (const int division : { -1000, 0, 5, 1000 })
            {
                auto s = base;
                s.division = division;
                auto limited = base;
                limited.division = r::division.limit (division);
                expectEquals (tail (s), tail (limited));
            }
        }

        beginTest ("A non-finite input sample is processed as silence and never reaches the feedback loop");
        {
            auto s = mfx::Settings {};
            s.feedback = 0.8f;
            s.pitch = 7.f;
            s.ringAmount = 0.3f;
            const auto clean = noise (48000, 7);
            auto poisoned = clean;
            auto silenced = clean;
            const float bad[] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() };
            for (int k = 0; k < 3; ++k)
            {
                const auto at = (std::size_t) (100 + 1900 * k);
                poisoned.left[at] = poisoned.right[at + 1] = bad[k];
                silenced.left[at] = silenced.right[at + 1] = 0.f;
            }
            render (*prepared (48000.0, s), poisoned);
            render (*prepared (48000.0, s), silenced);
            expect (identical (poisoned, silenced));
        }

        beginTest ("Input far beyond full scale is capped at 1e4 and keeps the output finite");
        {
            auto s = mfx::Settings {};
            s.feedback = 0.95f;
            s.cutoff = 12000.f;
            s.resonance = 12.f;
            s.limiter = false;
            auto audio = noise (48000, 9);
            auto capped = audio;
            auto below = audio;
            audio.left[1000] = 3.0e38f;
            audio.right[2000] = -3.0e38f;
            capped.left[1000] = 1.0e4f;
            capped.right[2000] = -1.0e4f;
            below.left[1000] = 5.0e3f;
            below.right[2000] = -5.0e3f;
            render (*prepared (48000.0, s), audio);
            render (*prepared (48000.0, s), capped);
            render (*prepared (48000.0, s), below);
            bool finite = true;
            for (int i = 0; i < audio.size(); ++i)
                finite = finite && std::isfinite (audio.left[(std::size_t) i]) && std::isfinite (audio.right[(std::size_t) i]);
            expect (finite);
            expect (identical (audio, capped));
            expect (! identical (below, capped));
        }

        beginTest ("Non-finite settings fall back to their defaults");
        {
            const float nan = std::numeric_limits<float>::quiet_NaN();
            const float inf = std::numeric_limits<float>::infinity();
            mfx::Settings bad;
            bad.cutoff = nan;
            bad.resonance = inf;
            bad.drive = -inf;
            bad.ringFrequency = nan;
            bad.ringAmount = nan;
            bad.stutterRate = inf;
            bad.stutterAmount = nan;
            bad.bpm = nan;
            bad.feedback = inf;
            bad.pitch = nan;
            bad.tapeSpeed = nan;
            bad.feedbackCutoff = -inf;
            bad.mix = nan;
            bad.outputGainDb = -inf;
            const auto in = noise (24000, 11);
            auto reference = in;
            render (*prepared (48000.0, mfx::Settings {}), reference);
            auto fromPrepare = in;
            render (*prepared (48000.0, bad), fromPrepare);
            auto fromUpdate = in;
            auto engine = prepared (48000.0, mfx::Settings {});
            engine->setSettings (bad);
            render (*engine, fromUpdate);
            expect (identical (reference, fromPrepare));
            expect (identical (reference, fromUpdate));
        }

        beginTest ("Processing runs with denormals flushed to zero");
        {
            auto s = neutral();
            s.mix = 0.f;
            auto engine = prepared (48000.0, s);
            Stereo audio (256);
            std::fill (audio.left.begin(), audio.left.end(), 1000.f * std::numeric_limits<float>::denorm_min());
            std::fill (audio.right.begin(), audio.right.end(), -1000.f * std::numeric_limits<float>::denorm_min());
            render (*engine, audio);
            expect (identical (audio, Stereo (256)));
        }

        beginTest ("Processing, control changes and reset allocate nothing");
        {
            auto s = mfx::Settings {};
            s.pitch = 7.f;
            s.ringAmount = 0.5f;
            s.stutterAmount = 0.5f;
            auto engine = prepared (48000.0, s);
            Stereo audio (4096);
            audio.left = mfxtest::sine (4096, 220.0, 48000.0, 0.5f);
            long allocations = 0;
            {
                mfxtest::AllocationScope scope;
                s.cutoff = 3000.f;
                s.division = 4;
                s.bits = 6;
                processBlock (*engine, s, audio);
                resetEngine (*engine);
                processBlock (*engine, s, audio);
                allocations = scope.count();
            }
            expectEquals ((int) allocations, 0);
        }

        beginTest ("Reset returns the engine to its freshly prepared state");
        {
            auto s = neutral();
            s.pitch = 7.f;
            s.feedbackCutoff = 2000.f;
            s.ringAmount = 0.5f;
            s.ringFrequency = 300.f;
            s.stutterAmount = 0.5f;
            s.feedback = 0.8f;
            s.pingPong = true;
            s.division = 3;
            s.bpm = 127.3f;
            const auto in = noise (24000, 17);
            auto fresh = in;
            render (*prepared (48000.0, s), fresh);
            for (int warmupLength : { 4000, 10000, 300000 })
            {
                auto used = prepared (48000.0, s);
                auto warmup = noise (warmupLength, 13);
                render (*used, warmup);
                used->reset();
                auto afterReset = in;
                render (*used, afterReset);
                expect (identical (afterReset, fresh));
            }
        }

        beginTest ("After prepare and after reset, an impulse one sample later comes out exactly one sample later");
        {
            auto s = neutral();
            s.feedback = 0.8f;
            s.feedbackCutoff = 2000.f;
            s.pingPong = true;
            s.division = 3;
            s.bpm = 127.3f;
            constexpr int length = 40000;
            auto response = [&] (int warmupLength, int at)
            {
                auto engine = prepared (48000.0, s);
                if (warmupLength > 0)
                {
                    auto warmup = noise (warmupLength, 19);
                    render (*engine, warmup);
                    engine->reset();
                }
                Stereo audio (length);
                audio.left[(std::size_t) at] = 1.f;
                audio.right[(std::size_t) at] = -0.5f;
                render (*engine, audio);
                return audio;
            };
            for (int warmupLength : { 0, 300000 })
            {
                const auto early = response (warmupLength, 0);
                const auto late = response (warmupLength, 1);
                bool shifted = true;
                for (int i = 0; i + 1 < length; ++i)
                    shifted = shifted && late.left[(std::size_t) i + 1] == early.left[(std::size_t) i]
                              && late.right[(std::size_t) i + 1] == early.right[(std::size_t) i];
                expect (shifted);
            }
        }
    }
};

static EngineTests engineTests;

}
