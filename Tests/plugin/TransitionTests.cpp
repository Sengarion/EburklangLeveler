// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Changing the oversampling while sound keeps coming: a stopped transport still carries live inputs.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "FittedProcessor.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <numbers>
#include <thread>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = eburklangleveler::params;

namespace
{
/** A host: a transport, a stream that never pauses, and a message thread that ticks 20 times a second. */
struct Host
{
    explicit Host(double sampleRate, int blockSize, int choice, float peakReduction = 0.0f) : rate(sampleRate), block(blockSize)
    {
        p.setPlayHead(&transport);
        set(params::peakReduction, peakReduction);
        choose(choice);
        p.prepareToPlay(rate, block);
    }

    void set(const char* id, float value)
    {
        auto* parameter = p.getValueTreeState().getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }

    void choose(int choice) { set(params::oversampling, static_cast<float>(choice)); }

    void run(double seconds)
    {
        juce::MidiBuffer midi;

        for (const auto end = made + static_cast<int>(seconds * rate); made < end; made += block)
        {
            juce::AudioBuffer<float> buffer(2, block);

            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample(ch, i, signal(made + i));

            if (bypassed)
                p.processBlockBypassed(buffer, midi);
            else
                p.processBlock(buffer, midi);

            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + block);

            if ((sinceTick += block) >= rate / EburklangLevelerProcessor::ticksPerSecond)
            {
                sinceTick = 0;
                p.updateFromMessageThread();
            }
        }
    }

    eburklangleveler::test::TestPlayHead transport;
    FittedProcessor p;
    double rate;
    int block, made = 0, sinceTick = 0;
    bool bypassed = false;
    std::function<float(int)> signal;
    std::vector<float> out;
};

std::function<float(int)> sine(double hz, double level, double rate)
{
    return [=](int i) { return static_cast<float>(level * std::sin(2.0 * std::numbers::pi * hz * i / rate)); };
}

double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

double rms(const std::vector<float>& x, std::size_t from, std::size_t count)
{
    double sum = 0.0;

    for (std::size_t i = from; i < from + count; ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);

    return std::sqrt(sum / static_cast<double>(count));
}

/** The lowest and highest level of any 2 ms from `from` on, against `level`, dB. */
std::pair<double, double> levels(const std::vector<float>& x, std::size_t from, double rate, double level)
{
    const auto window = static_cast<std::size_t>(0.002 * rate);
    double least = 1.0e9, most = -1.0e9;

    for (std::size_t i = from; i + window <= x.size(); i += 8)
    {
        const double now = db(rms(x, i, window) / level);
        least = std::min(least, now);
        most = std::max(most, now);
    }

    return {least, most};
}

/** The largest second difference: a click stands out in it. */
double roughness(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double worst = 0.0;

    for (std::size_t i = std::max<std::size_t>(from, 2); i < to; ++i)
        worst = std::max(worst, std::abs(static_cast<double>(x[i]) - 2.0 * static_cast<double>(x[i - 1]) + static_cast<double>(x[i - 2])));

    return worst;
}

void checkSteady(const Host& host, std::size_t from, double level)
{
    const auto [least, most] = levels(host.out, from, host.rate, level);
    const double before = roughness(host.out, from - static_cast<std::size_t>(0.2 * host.rate), from);
    const double during = roughness(host.out, from, host.out.size());
    CAPTURE(least, most, before, during);
    CHECK(least > -0.25);
    CHECK(most < 0.25);
    CHECK(during < 1.1 * before);
}
} // namespace

TEST_CASE("Live sound keeps its level through every oversampling change while the transport is stopped", "[transition]")
{
    const double rate = GENERATE(48000.0, 96000.0, 192000.0), hz = GENERATE(1000.0, 4000.0);
    const int from = GENERATE(0, 1, 2), to = GENERATE(0, 1, 2), block = GENERATE(32, 128, 1000);
    const bool bypassed = GENERATE(false, true);

    if (from == to)
        return;

    CAPTURE(rate, hz, from, to, block, bypassed);
    Host host(rate, block, from);
    host.signal = sine(hz, 0.3, rate);
    host.bypassed = bypassed;
    host.run(1.0);
    const auto start = host.out.size();
    const double level = rms(host.out, start - static_cast<std::size_t>(0.1 * rate), static_cast<std::size_t>(0.1 * rate));
    host.choose(to);
    host.run(0.6);
    checkSteady(host, start, level);
    CHECK_FALSE(host.p.isOversamplingPending());
    CHECK(host.p.getActiveEngine() == EburklangLevelerProcessor::engineFor(rate, to));
}

TEST_CASE("The gain reduction and the sound carry on: after a change it is as if the new factor had always run", "[transition]")
{
    const int from = GENERATE(0, 1, 2), to = GENERATE(0, 1, 2);

    if (from == to)
        return;

    CAPTURE(from, to);
    Host changing(48000.0, 128, from, 70.0f), never(48000.0, 128, from, 70.0f), always(48000.0, 128, to, 70.0f);
    juce::Random random(3);
    std::vector<float> noise(static_cast<std::size_t>(3 * 48000));

    // Noise that swells and fades, so that the photocell is never at rest.
    for (std::size_t i = 0; i < noise.size(); ++i)
        noise[i] = 0.7f * (random.nextFloat() - 0.5f) * (1.0f + 0.9f * std::sin(static_cast<float>(i) * 0.0004f));

    for (auto* host : {&changing, &never, &always})
        host->signal = [&](int i) { return noise[static_cast<std::size_t>(i)]; };

    for (auto* host : {&changing, &never, &always})
        host->run(1.0);

    // Two factors differ a little by themselves (each block's largest reduction, at different latencies).
    // The change may add nothing to that.
    changing.choose(to);
    double usual = 0.0, worst = 0.0;

    for (int step = 0; step < 300; ++step)
    {
        for (auto* host : {&changing, &never, &always})
            host->run(128.0 / 48000.0);

        const auto wanted = static_cast<double>(always.p.getGainReductionDb());
        usual = std::max(usual, std::abs(static_cast<double>(never.p.getGainReductionDb()) - wanted));
        worst = std::max(worst, std::abs(static_cast<double>(changing.p.getGainReductionDb()) - wanted));
    }

    CAPTURE(usual);
    CHECK(changing.p.getGainReductionDb() > 3.0f);
    CHECK(usual < 0.3);
    CHECK(worst < usual + 0.02);

    double difference = 0.0, whole = 0.0;

    for (std::size_t i = changing.out.size() - 9600; i < changing.out.size(); ++i)
    {
        difference += std::pow(static_cast<double>(changing.out[i] - always.out[i]), 2.0);
        whole += std::pow(static_cast<double>(always.out[i]), 2.0);
    }

    CAPTURE(worst, 10.0 * std::log10(difference / whole));
    CHECK(10.0 * std::log10(difference / whole) < -60.0);
}

TEST_CASE("A choice made while playing is carried out on the live sound after the stop", "[transition]")
{
    Host host(48000.0, 128, 1);
    host.signal = sine(1000.0, 0.3, 48000.0);
    host.transport.playing = true;
    host.run(1.0);
    const auto start = host.out.size();
    const double level = rms(host.out, start - 4800, 4800);
    host.choose(0);
    host.run(0.5);
    CHECK(host.p.isOversamplingPending());
    CHECK(host.p.getActiveEngine() == 2);
    CHECK(host.p.getLatencySamples() == 108);
    host.transport.playing = false;
    host.run(0.5);
    checkSteady(host, start, level);
    CHECK_FALSE(host.p.isOversamplingPending());
    CHECK(host.p.getLatencySamples() == 96);
}

TEST_CASE("Starting the transport in the middle of a change disturbs nothing", "[transition]")
{
    const double after = GENERATE(0.05, 0.21, 0.27);
    Host host(48000.0, 64, 2);
    host.signal = sine(2000.0, 0.3, 48000.0);
    host.run(1.0);
    const auto start = host.out.size();
    const double level = rms(host.out, start - 4800, 4800);
    host.choose(0);
    host.run(after);
    host.transport.playing = true;
    host.run(0.5);
    checkSteady(host, start, level);
    CHECK(host.p.getActiveEngine() == 1);
}

TEST_CASE("Without a transport, or offline, a choice changes no sample until the host pauses or restarts", "[transition]")
{
    const bool offline = GENERATE(false, true);
    CAPTURE(offline);
    Host changing(48000.0, 128, 1, 60.0f), still(48000.0, 128, 1, 60.0f);

    for (auto* host : {&changing, &still})
    {
        host->transport.known = offline;
        host->p.setNonRealtime(offline);
        host->signal = sine(700.0, 0.4, 48000.0);
        host->run(0.5);
    }

    changing.choose(2);
    changing.run(1.0);
    still.run(1.0);
    CHECK(changing.out == still.out);
    CHECK(changing.p.isOversamplingPending());

    // The restart that the host was asked for.
    changing.p.prepareToPlay(48000.0, 128);
    CHECK_FALSE(changing.p.isOversamplingPending());
    CHECK(changing.p.getActiveEngine() == 3);
    CHECK(changing.p.getLatencySamples() == 114);
}

TEST_CASE("Where the sample rate allows no other factor, a choice changes no sample", "[transition]")
{
    Host changing(192000.0, 256, 0, 60.0f), still(192000.0, 256, 0, 60.0f);

    for (auto* host : {&changing, &still})
    {
        host->signal = sine(700.0, 0.4, 192000.0);
        host->run(0.2);
    }

    changing.choose(2);
    changing.run(0.6);
    still.run(0.6);
    CHECK(changing.out == still.out);
    CHECK_FALSE(changing.p.isOversamplingPending());
}

TEST_CASE("Switching back and forth faster than a change takes stays smooth and ends on the last choice", "[transition]")
{
    const double every = GENERATE(0.003, 0.05, 0.215, 0.33);
    CAPTURE(every);
    Host host(48000.0, 128, 1);
    host.signal = sine(1000.0, 0.3, 48000.0);
    host.run(1.0);
    const auto start = host.out.size();
    const double level = rms(host.out, start - 4800, 4800);

    for (int i = 0; i < 24; ++i)
    {
        host.choose((i * 2 + i / 3) % 3);
        host.run(every);
    }

    host.choose(2);
    host.run(1.0);
    checkSteady(host, start, level);
    CHECK(host.p.getActiveEngine() == 3);
    CHECK(host.p.getLatencySamples() == 114);
}

TEST_CASE("Turning a knob or the bypass during a change makes no click", "[transition]")
{
    Host host(48000.0, 128, 1);
    host.signal = sine(300.0, 0.3, 48000.0);
    host.run(1.0);
    const auto start = host.out.size();
    host.choose(0);
    host.run(0.1);
    host.bypassed = true;
    host.run(0.11); // the fade between the engines begins here
    host.bypassed = false;
    host.set(params::gain, 1.0f);
    host.run(0.05);
    host.set(params::gain, 0.0f);
    host.run(0.5);
    CHECK(roughness(host.out, start, host.out.size()) < 1.3 * roughness(host.out, start - 9600, start));
}

TEST_CASE("Long blocks aren't taken for a pause", "[transition]")
{
    // The message thread ticks four times between two blocks.
    Host host(48000.0, 8192, 1);
    host.signal = sine(1000.0, 0.3, 48000.0);
    host.run(1.0);
    const auto start = host.out.size();
    const double level = rms(host.out, start - 4800, 4800);
    host.choose(0);

    for (int i = 0; i < 6; ++i)
    {
        for (int tick = 0; tick < 4; ++tick)
            host.p.updateFromMessageThread();

        host.run(8192.0 / 48000.0);
    }

    checkSteady(host, start, level);
    CHECK(host.p.getActiveEngine() == 1);
}

TEST_CASE("The message thread never makes the audio thread drop a block", "[transition]")
{
    Host host(48000.0, 64, 1);
    host.signal = [](int) { return 0.25f; }; // bypassed, so anything else is a gap
    host.bypassed = true;
    host.run(0.1);
    const auto start = host.out.size();
    std::atomic<bool> done{false};

    // Far busier than the real one, and with real threads.
    std::thread audio(
        [&]
        {
            juce::MidiBuffer midi;

            for (int n = 0; n < 60000; ++n)
            {
                juce::AudioBuffer<float> buffer(2, 64);

                for (int ch = 0; ch < 2; ++ch)
                    juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 0.25f, 64);

                host.p.processBlockBypassed(buffer, midi);
                host.out.push_back(buffer.findMinMax(0, 0, 64).getStart());
                host.out.push_back(buffer.findMinMax(0, 0, 64).getEnd());
            }

            done = true;
        });

    for (int n = 0; !done; ++n)
    {
        if (n % 64 == 0)
            host.choose(n / 64 % 3);

        host.p.updateFromMessageThread();
    }

    audio.join();
    const auto [least, most] = std::minmax_element(host.out.begin() + static_cast<std::ptrdiff_t>(start), host.out.end());
    CHECK_THAT(*least, WithinAbs(0.25, 1.0e-6));
    CHECK_THAT(*most, WithinAbs(0.25, 1.0e-6));
}

TEST_CASE("After a real pause the next block starts on the new engine, and a stale note is ignored", "[transition]")
{
    Host host(48000.0, 128, 1, 70.0f);
    host.signal = sine(400.0, 0.5, 48000.0);
    host.run(1.0);
    const float before = host.p.getGainReductionDb();
    host.choose(2);

    for (int tick = 0; tick < 6; ++tick)
        host.p.updateFromMessageThread();

    CHECK(host.p.getActiveEngine() == 3);
    CHECK(host.p.getLatencySamples() == 114);
    host.run(128.0 / 48000.0);
    CHECK(host.p.getActiveEngine() == 3);
    CHECK(before > 3.0f);
    CHECK_THAT(host.p.getGainReductionDb(), WithinAbs(before, 1.0)); // the filters fill for 2 ms after a pause
}

TEST_CASE("An offline render runs on one engine from start to end, at the delay the host was told", "[transition]")
{
    // A host that restarts the plugin when a new delay is reported would do so in the middle of the render.
    const int from = GENERATE(0, 1, 2), to = GENERATE(0, 1, 2);
    const double wait = GENERATE(0.0, 0.1, 0.21, 0.25); // between the choice and the render: each stage of a handoff
    constexpr double rate = 48000.0;

    if (from == to)
        return;

    CAPTURE(from, to, wait);
    Host host(rate, 256, from, 60.0f), before(rate, 256, from, 60.0f), after(rate, 256, to, 60.0f);

    for (auto* one : {&host, &before, &after})
    {
        one->signal = sine(700.0, 0.4, rate);

        if (wait > 0.0)
            one->run(0.5); // sound is going on; otherwise the choice comes before the first block
    }

    host.choose(to);

    for (auto* one : {&host, &before, &after})
    {
        one->run(std::max(wait, 0.02)); // stopped, and too short for the message thread to report a change made at once
        one->p.setNonRealtime(true);
        one->transport.playing = true;
    }

    const int told = host.p.getLatencySamples();
    const Host& steady = told == before.p.getLatencySamples() ? before : after; // a change may be over and reported
    REQUIRE(told == steady.p.getLatencySamples());
    CHECK((wait >= 0.25 || &steady == &before));
    const auto start = host.out.size();

    for (int i = 0; i < 20; ++i)
    {
        for (auto* one : {&host, &before, &after})
            one->run(0.05);

        CHECK(host.p.getLatencySamples() == told);
        CHECK(host.p.getActiveEngine() == steady.p.getActiveEngine());
    }

    double worst = 0.0;

    for (std::size_t i = start + 1024; i < host.out.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(host.out[i]) - static_cast<double>(steady.out[i])));

    CHECK(db(worst / 0.4) < -50.0); // no jump, no other delay (6 samples would be -6 dB)

    // Once it is over, the choice is carried out and reported.
    host.p.setNonRealtime(false);
    host.transport.playing = false;
    host.run(0.5);
    CHECK(host.p.getActiveEngine() == to + 1);
    CHECK(host.p.getLatencySamples() == after.p.getLatencySamples());
}

TEST_CASE("A state loaded before the first block tells the host its delay at once", "[transition][state]")
{
    juce::MemoryBlock saved;
    Host(48000.0, 256, 2).p.getStateInformation(saved);

    Host host(48000.0, 256, 1);
    host.signal = sine(700.0, 0.4, 48000.0);
    REQUIRE(host.p.restoreState(saved.getData(), static_cast<int>(saved.getSize())));
    CHECK(host.p.getLatencySamples() == 114);

    host.p.setNonRealtime(true); // and a render that starts right away has the engine of the state
    host.transport.playing = true;
    host.run(0.2);
    CHECK(host.p.getActiveEngine() == 3);
    CHECK(host.p.getLatencySamples() == 114);

    // While blocks are coming, a loaded choice waits like any other.
    Host running(48000.0, 256, 1);
    running.signal = host.signal;
    running.transport.playing = true;
    running.run(0.2);
    REQUIRE(running.p.restoreState(saved.getData(), static_cast<int>(saved.getSize())));
    CHECK(running.p.getLatencySamples() == 108);
}
