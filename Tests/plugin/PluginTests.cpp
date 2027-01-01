// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The plugin as a host sees it: latency, layouts, bypass, moving controls, state.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "FittedProcessor.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = eburklangleveler::params;
namespace dsp = eburklangleveler::dsp;

namespace
{
void set(EburklangLevelerProcessor& p, const char* id, float value)
{
    auto* parameter = p.getValueTreeState().getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

float get(EburklangLevelerProcessor& p, const char* id)
{
    auto* parameter = p.getValueTreeState().getParameter(id);
    return parameter->convertFrom0to1(parameter->getValue());
}

void setLayout(EburklangLevelerProcessor& p, int channels)
{
    const auto one = juce::AudioChannelSet::canonicalChannelSet(channels);
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(one);
    layout.outputBuses.add(one);
    REQUIRE(p.setBusesLayout(layout));
}

using Signal = std::function<float(int channel, int sample)>;

/** Runs `length` samples through in blocks of `block`; before each block, `moves(first sample)`. */
std::vector<std::vector<float>> run(EburklangLevelerProcessor& p, const Signal& signal, int length, int block,
                                    const std::function<void(int)>& moves = {}, bool bypassed = false)
{
    const int channels = p.getTotalNumInputChannels();
    std::vector<std::vector<float>> out(static_cast<std::size_t>(channels));
    juce::MidiBuffer midi;

    for (int start = 0; start < length; start += block)
    {
        if (moves)
            moves(start);

        const int count = std::min(block, length - start);
        juce::AudioBuffer<float> buffer(channels, count);

        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < count; ++i)
                buffer.setSample(ch, i, signal(ch, start + i));

        if (bypassed)
            p.processBlockBypassed(buffer, midi);
        else
            p.processBlock(buffer, midi);

        for (int ch = 0; ch < channels; ++ch)
            out[static_cast<std::size_t>(ch)].insert(out[static_cast<std::size_t>(ch)].end(), buffer.getReadPointer(ch),
                                                     buffer.getReadPointer(ch) + count);
    }

    return out;
}

Signal sine(double hz, double level, double rate)
{
    return [=](int, int i) { return static_cast<float>(level * std::sin(2.0 * std::numbers::pi * hz * i / rate)); };
}

/** Level of a tone in part of a signal, and its phase. */
std::complex<double> tone(const std::vector<float>& x, double hz, double rate, int from, int count)
{
    std::complex<double> sum;

    for (int i = from; i < from + count; ++i)
        sum += static_cast<double>(x[static_cast<std::size_t>(i)]) * std::polar(1.0, -2.0 * std::numbers::pi * hz * i / rate);

    return 2.0 * sum / static_cast<double>(count);
}

double db(double ratio) { return 20.0 * std::log10(ratio); }
} // namespace

TEST_CASE("Without reduction the plugin passes a tone at its level, at the latency it reports", "[plugin]")
{
    const double rate = GENERATE(44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0);
    const int choice = GENERATE(0, 1, 2), channels = GENERATE(1, 2);
    CAPTURE(rate, choice, channels);

    FittedProcessor p;
    setLayout(p, channels);
    set(p, params::oversampling, static_cast<float>(choice));
    p.prepareToPlay(rate, 256);

    const int count = static_cast<int>(rate / 10.0);
    const auto out = run(p, sine(1000.0, 0.1, rate), 3 * count, 256);

    for (const auto& channel : out)
    {
        const auto measured = tone(channel, 1000.0, rate, 2 * count, count);
        CHECK_THAT(db(std::abs(measured) / 0.1), WithinAbs(0.0, 0.05));

        // Phase left after the reported latency, as a delay. The model's own part is a few microseconds.
        const double expected = -std::numbers::pi / 2.0 - 2.0 * std::numbers::pi * 1000.0 * p.getLatencySamples() / rate;
        const double late = std::remainder(expected - std::arg(measured), 2.0 * std::numbers::pi) / (2.0 * std::numbers::pi * 1000.0);
        CHECK(std::abs(late) < 12.0e-6);
    }
}

TEST_CASE("The plugin is the reference model: same samples, whatever the block size", "[plugin]")
{
    const int block = GENERATE(1, 37, 512, 513, 4096);
    const bool limit = GENERATE(false, true);
    CAPTURE(block, limit);

    FittedProcessor p;
    set(p, params::peakReduction, 60.0f);
    set(p, params::gain, 6.0f);
    set(p, params::mode, limit ? 1.0f : 0.0f);
    p.prepareToPlay(48000.0, block);

    dsp::ReferenceSettings settings;
    settings.peakReduction = 6.0;
    settings.gainDb = 6.0;
    settings.linked = true;
    settings.mode = limit ? dsp::Mode::Limit : dsp::Mode::Compress;
    dsp::StereoReferenceLeveler model(settings, 48000.0);

    // Bursts, a different tone in each channel.
    const Signal signal = [](int ch, int i)
    { return static_cast<float>((i / 6000) % 2 == 0 ? 0.0 : 0.5 * std::sin((ch == 0 ? 0.031 : 0.27) * i)); };
    const auto out = run(p, signal, 24000, block);
    double worst = 0.0;

    for (int i = 0; i < 24000; ++i)
    {
        const auto expected = model.process(dsp::Pair{static_cast<double>(signal(0, i)), static_cast<double>(signal(1, i))});

        for (std::size_t ch = 0; ch < 2; ++ch)
            worst = std::max(worst, std::abs(expected[ch] - static_cast<double>(out[ch][static_cast<std::size_t>(i)])));
    }

    CHECK(worst < 1.0e-6);
    CHECK(p.getGainReductionDb() > 3.0f);
}

TEST_CASE("Dual-Mono channels don't share their reduction; mono gives what a stereo channel gives", "[plugin]")
{
    FittedProcessor stereo, mono;
    setLayout(mono, 1);

    for (auto* p : {&stereo, &mono})
    {
        set(*p, params::peakReduction, 70.0f);
        set(*p, params::stereo, 1.0f);
        p->prepareToPlay(48000.0, 512);
    }

    const auto loud = sine(500.0, 0.5, 48000.0), quiet = sine(500.0, 0.0005, 48000.0);
    const auto both = run(stereo, [&](int ch, int i) { return ch == 0 ? loud(0, i) : quiet(0, i); }, 24000, 512);
    const auto one = run(mono, loud, 24000, 512);
    CHECK(both[0] == one[0]);
    CHECK_THAT(db(std::abs(tone(both[1], 500.0, 48000.0, 14400, 9600)) / 0.0005), WithinAbs(0.0, 0.1));
    CHECK(db(std::abs(tone(both[0], 500.0, 48000.0, 14400, 9600)) / 0.5) < -6.0);
}

TEST_CASE("Mono: one unit hears the mean and plays on both sides, whatever came before; bypass stays stereo", "[plugin]")
{
    const float separate = GENERATE(0.0f, 1.0f);
    const bool harmonics = GENERATE(false, true);
    CAPTURE(separate, harmonics);
    const auto left = sine(500.0, 0.6, 48000.0), right = sine(730.0, 0.2, 48000.0);
    const Signal wide = [&](int ch, int i) { return ch == 0 ? left(0, i) : right(0, i); };
    const Signal mean = [&](int, int i) { return 0.5f * (left(0, i) + right(0, i)); };

    const auto prepared = [&](EburklangLevelerProcessor& p, int channels, float mono)
    {
        setLayout(p, channels);
        set(p, params::peakReduction, 70.0f);
        set(p, params::stereo, separate);
        set(p, params::mono, mono);
        p.setHarmonicsWanted(harmonics);
        p.prepareToPlay(48000.0, 512);
    };

    // On from the start: a mono track of the mean, on both sides.
    FittedProcessor one, track, same;
    prepared(one, 2, 1.0f);
    prepared(track, 1, 0.0f);
    prepared(same, 1, 1.0f);
    const auto out = run(one, wide, 24000, 512), reference = run(track, mean, 24000, 512);
    CHECK(out[0] == out[1]);
    double worst = 0.0;

    for (std::size_t i = 0; i < 24000; ++i)
        worst = std::max(worst, static_cast<double>(std::abs(out[0][i] - reference[0][i])));

    CHECK(worst < 1.0e-6);
    CHECK_THAT(one.getGainReductionReading(), WithinAbs(track.getGainReductionReading(), 1e-3));
    CHECK(one.getGainReductionReading() < -3.0f);
    CHECK(run(same, mean, 24000, 512) == reference); // nothing to add up on a mono track

    // Turned on while the two units are reduced very differently: alike as soon as the ramp is over.
    FittedProcessor later;
    prepared(later, 2, 0.0f);
    const auto changed = run(later, [&](int ch, int i) { return ch == 0 ? left(0, i) : 0.01f * right(0, i); }, 48000, 480,
                             [&](int start) { set(later, params::mono, start >= 24000 ? 1.0f : 0.0f); });
    CHECK_FALSE(std::equal(changed[0].begin(), changed[0].begin() + 24000, changed[1].begin()));
    CHECK(std::equal(changed[0].begin() + 24960, changed[0].end(), changed[1].begin() + 24960));

    FittedProcessor bypassed;
    prepared(bypassed, 2, 1.0f);
    const auto dry = run(bypassed, wide, 4800, 480, {}, true);
    const auto late = static_cast<std::size_t>(bypassed.getLatencySamples());

    for (std::size_t ch = 0; ch < 2; ++ch)
        for (std::size_t i = late; i < 4800; ++i)
            REQUIRE(juce::exactlyEqual(dry[ch][i], wide(static_cast<int>(ch), static_cast<int>(i - late))));
}

TEST_CASE("Linked channels keep the stereo image", "[plugin]")
{
    FittedProcessor p;
    set(p, params::peakReduction, 70.0f);
    p.prepareToPlay(48000.0, 512);
    const auto left = sine(500.0, 0.5, 48000.0), right = sine(500.0, 0.05, 48000.0);
    const auto out = run(p, [&](int ch, int i) { return ch == 0 ? left(0, i) : right(0, i); }, 48000, 512);
    const double a = std::abs(tone(out[0], 500.0, 48000.0, 38400, 9600)), b = std::abs(tone(out[1], 500.0, 48000.0, 38400, 9600));
    CHECK(db(a / 0.5) < -3.0);
    CHECK_THAT(db(a / b), WithinAbs(20.0, 0.6)); // the photocell's own voltage effect is all that is left
}

TEST_CASE("Layouts: mono or stereo, the same in and out", "[plugin]")
{
    FittedProcessor p;
    const auto allowed = [&](juce::AudioChannelSet in, juce::AudioChannelSet out)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(in);
        layout.outputBuses.add(out);
        return p.checkBusesLayoutSupported(layout);
    };
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    CHECK(allowed(mono, mono));
    CHECK(allowed(stereo, stereo));
    CHECK_FALSE(allowed(mono, stereo));
    CHECK_FALSE(allowed(stereo, mono));
    CHECK_FALSE(allowed(juce::AudioChannelSet::create5point1(), juce::AudioChannelSet::create5point1()));
}

TEST_CASE("Bypass is the input itself, late by the reported latency, and fades in and out", "[plugin]")
{
    FittedProcessor p;
    set(p, params::peakReduction, 80.0f);
    p.prepareToPlay(48000.0, 300);
    const auto signal = sine(440.0, 0.4, 48000.0);
    const auto late = static_cast<std::size_t>(p.getLatencySamples());

    const auto out = run(p, signal, 9000, 300, {}, true);

    for (std::size_t i = late; i < 9000; ++i)
        REQUIRE(juce::exactlyEqual(out[0][i], signal(0, static_cast<int>(i - late))));

    // On and off while a tone runs: no step larger than the tone's own.
    double largest = 0.0;
    float previous = out[0].back();
    juce::MidiBuffer midi;

    for (int block = 0; block < 40; ++block)
    {
        juce::AudioBuffer<float> buffer(2, 300);

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 300; ++i)
                buffer.setSample(ch, i, signal(ch, 9000 + 300 * block + i));

        if ((block / 5) % 2 == 0)
            p.processBlock(buffer, midi);
        else
            p.processBlockBypassed(buffer, midi);

        for (int i = 0; i < 300; ++i)
        {
            largest = std::max(largest, static_cast<double>(std::abs(buffer.getSample(0, i) - previous)));
            previous = buffer.getSample(0, i);
        }
    }

    CHECK(largest < 1.1 * 0.4 * 2.0 * std::numbers::pi * 440.0 / 48000.0);
}

TEST_CASE("Moving any control during a tone makes no click", "[plugin]")
{
    const auto* id = GENERATE(params::peakReduction, params::gain, params::mode, params::stereo, params::mono);
    CAPTURE(id);
    FittedProcessor p;
    set(p, params::peakReduction, 50.0f);
    p.prepareToPlay(48000.0, 480);

    // A click is wide-band: watch the second difference, which a 100 Hz tone hardly has.
    const auto roughness = [&](bool moving)
    {
        p.reset();
        const auto out = run(p, [tone100 = sine(100.0, 0.3, 48000.0)](int ch, int i) { return ch == 0 ? tone100(0, i) : 0.0f; }, 48000, 480,
                             [&](int start)
                             {
                                 if (!moving || start < 24000)
                                     return;

                                 const bool up = (start / 4800) % 2 == 0;
                                 set(p, id, id == params::mode || id == params::stereo || id == params::mono ? (up ? 1.0f : 0.0f) : id == params::gain ? (up ? 6.0f : 0.0f)
                                                                                                    : (up ? 70.0f : 50.0f));
                             })[0];
        double worst = 0.0;

        for (std::size_t i = 24002; i < out.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(out[i] - 2.0f * out[i - 1] + out[i - 2])));

        return worst;
    };
    const double still = roughness(false), moved = roughness(true);
    CAPTURE(still, moved);
    CHECK(moved < 5.0 * still + 1.0e-4); // a jump of 6 dB would be about 0.15
}

TEST_CASE("Samples that aren't numbers never reach the output and leave nothing behind", "[plugin]")
{
    FittedProcessor p;
    set(p, params::peakReduction, 60.0f);
    p.prepareToPlay(48000.0, 256);
    const auto good = sine(300.0, 0.3, 48000.0);
    const auto out = run(p,
                         [&](int ch, int i)
                         {
                             if (i == 1000)
                                 return std::numeric_limits<float>::quiet_NaN();
                             if (i == 2000)
                                 return std::numeric_limits<float>::infinity();
                             if (i == 3000)
                                 return 1.0e30f;
                             return good(ch, i);
                         },
                         96000, 256);

    for (const auto& channel : out)
    {
        CHECK(std::all_of(channel.begin(), channel.end(), [](float x) { return std::isfinite(x); }));
        CHECK(std::abs(tone(channel, 300.0, 48000.0, 91200, 4800)) > 0.01);
    }
}

TEST_CASE("Oversampling waits for the transport to stop, and the reduction carries on", "[plugin]")
{
    eburklangleveler::test::TestPlayHead transport;
    transport.playing = true;
    FittedProcessor p;
    p.setPlayHead(&transport);
    set(p, params::peakReduction, 60.0f);
    p.prepareToPlay(48000.0, 480);
    CHECK(p.getLatencySamples() == 108);

    const auto loud = sine(400.0, 0.4, 48000.0);
    run(p, loud, 48000, 480);
    set(p, params::oversampling, 0.0f);
    run(p, loud, 4800, 480);
    p.updateFromMessageThread();
    CHECK(p.isOversamplingPending());
    CHECK(p.getLatencySamples() == 108);
    const float before = p.getGainReductionReading();

    transport.playing = false;
    run(p, loud, 19200, 480); // both engines run side by side for a while (TransitionTests.cpp)
    p.updateFromMessageThread();
    CHECK_FALSE(p.isOversamplingPending());
    CHECK(p.getActiveEngine() == 1);
    CHECK(p.getLatencySamples() == 96);
    CHECK_THAT(p.getGainReductionReading(), WithinAbs(before, 0.4));
}

TEST_CASE("Oversampling changes from the message thread once the host has stopped calling", "[plugin]")
{
    eburklangleveler::test::TestPlayHead transport;
    FittedProcessor p;
    p.setPlayHead(&transport);
    p.prepareToPlay(48000.0, 480);
    run(p, sine(400.0, 0.1, 48000.0), 480, 480);
    set(p, params::oversampling, 2.0f);

    for (int tick = 0; tick < 4; ++tick)
        p.updateFromMessageThread();

    CHECK(p.getActiveEngine() == 3);
    CHECK(p.getLatencySamples() == 114);
}

TEST_CASE("The processing rate stays within 384 kHz", "[plugin]")
{
    CHECK(EburklangLevelerProcessor::engineFor(48000.0, 2) == 3);
    CHECK(EburklangLevelerProcessor::engineFor(96000.0, 2) == 2);
    CHECK(EburklangLevelerProcessor::engineFor(192000.0, 1) == 1);
    CHECK(EburklangLevelerProcessor::engineFor(384000.0, 1) == 0);
}

TEST_CASE("Meter: the output reads its RMS in dBFS, the reduction what the model takes away", "[plugin]")
{
    FittedProcessor p;
    p.prepareToPlay(48000.0, 512);
    const double level = std::sqrt(2.0) * std::pow(10.0, -18.0 / 20.0);
    run(p, sine(1000.0, level, 48000.0), 96000, 512);
    CHECK_THAT(p.getOutputReading(), WithinAbs(-18.0, 0.1));
    CHECK_THAT(p.getGainReductionReading(), WithinAbs(0.0, 0.01));

    set(p, params::peakReduction, 60.0f);
    const auto out = run(p, sine(1000.0, level, 48000.0), 240000, 512);
    const double lost = db(std::abs(tone(out[0], 1000.0, 48000.0, 192000, 4800)) / level);
    CHECK(lost < -1.0);
    CHECK_THAT(p.getGainReductionReading(), WithinAbs(lost, 0.1));
}

//==============================================================================
TEST_CASE("Parameters: these eight, with their ranges, defaults and texts", "[parameters]")
{
    FittedProcessor p;
    REQUIRE(p.getParameters().size() == static_cast<int>(std::size(params::allIds)));

    for (const auto* id : params::allIds)
        REQUIRE(p.getValueTreeState().getParameter(id) != nullptr);

    CHECK_THAT(get(p, params::peakReduction), WithinAbs(0.0, 1e-6));
    CHECK_THAT(get(p, params::gain), WithinAbs(0.0, 1e-5));
    CHECK_THAT(get(p, params::mode), WithinAbs(0.0, 0.0));
    CHECK_THAT(get(p, params::oversampling), WithinAbs(1.0, 0.0));

    set(p, params::gain, 12.5f);
    CHECK(p.getValueTreeState().getParameter(params::gain)->getCurrentValueAsText() == "+12.5 dB");
    set(p, params::oversampling, 2.0f);
    CHECK(p.getValueTreeState().getParameter(params::oversampling)->getCurrentValueAsText() == "8x");

    auto* const mono = p.getValueTreeState().getParameter(params::mono);
    CHECK_THAT(get(p, params::mono), WithinAbs(0.0, 0.0));
    CHECK(mono->getCurrentValueAsText() == "Off");
    CHECK(mono->getValueForText("On") > 0.5f);

    // Hosts number them in this order, and keep automation as 0 to 1: 1 has meant two units apart since 0.1.0 ("Separate" up to 0.2.1).
    auto* const tolerance = p.getValueTreeState().getParameter(params::tolerance);
    CHECK(p.getParameters()[6] == mono);
    CHECK(p.getParameters()[7] == tolerance);
    CHECK_THAT(tolerance->getDefaultValue(), WithinAbs(1.0, 0.0));
    CHECK(tolerance->getText(0.5f, 64) == "50 %");
    auto* const stereo = p.getValueTreeState().getParameter(params::stereo);
    stereo->setValueNotifyingHost(1.0f);
    CHECK(stereo->getCurrentValueAsText() == "Dual-Mono");
}

TEST_CASE("Value to text to value to text is stable for every parameter", "[parameters]")
{
    FittedProcessor p;

    for (auto* parameter : p.getParameters())
        for (int i = 0; i <= 1000; ++i)
        {
            const auto text = parameter->getText(static_cast<float>(i) / 1000.0f, 64);
            REQUIRE(parameter->getText(parameter->getValueForText(text), 64) == text);
        }
}

TEST_CASE("State comes back whole; data that isn't a state changes nothing", "[state]")
{
    FittedProcessor source, target;
    set(source, params::peakReduction, 43.2f);
    set(source, params::gain, -7.5f);
    set(source, params::mode, 1.0f);
    set(source, params::stereo, 1.0f);
    set(source, params::meter, 1.0f);
    set(source, params::oversampling, 2.0f);
    set(source, params::mono, 1.0f);
    set(source, params::tolerance, 37.0f);
    juce::MemoryBlock saved;
    source.getStateInformation(saved);
    const int size = static_cast<int>(saved.getSize());

    CHECK_FALSE(target.restoreState(nullptr, 0));
    CHECK_FALSE(target.restoreState(saved.getData(), 6));
    CHECK_FALSE(target.restoreState(saved.getData(), size / 2));
    juce::MemoryBlock foreign;
    juce::AudioProcessor::copyXmlToBinary(juce::XmlElement("SomethingElse"), foreign);
    CHECK_FALSE(target.restoreState(foreign.getData(), static_cast<int>(foreign.getSize())));
    CHECK_THAT(get(target, params::peakReduction), WithinAbs(0.0, 1e-6));

    REQUIRE(target.restoreState(saved.getData(), size));

    for (const auto* id : params::allIds)
        CHECK_THAT(get(target, id), WithinAbs(get(source, id), 1e-4));

    // What a state doesn't mention goes to its default, but Tolerance to 0 (UnitTests.cpp).
    juce::MemoryBlock empty;
    juce::AudioProcessor::copyXmlToBinary(juce::XmlElement(EburklangLevelerProcessor::stateType), empty);
    REQUIRE(target.restoreState(empty.getData(), static_cast<int>(empty.getSize())));
    CHECK_THAT(get(target, params::gain), WithinAbs(0.0, 1e-5));
    CHECK_THAT(get(target, params::oversampling), WithinAbs(1.0, 0.0));
    CHECK_THAT(get(target, params::mono), WithinAbs(0.0, 0.0));
    CHECK_THAT(get(target, params::tolerance), WithinAbs(0.0, 0.0));
}

// EburklangLevelerPluginTests "[speed]": what a stereo instance costs on one core.
TEST_CASE("Speed of the whole plugin (hidden)", "[.][speed]")
{
    for (const int block : {32, 512})
        for (const int choice : {0, 1, 2})
        {
            FittedProcessor p;
            set(p, params::peakReduction, 70.0f);
            set(p, params::oversampling, static_cast<float>(choice));
            p.prepareToPlay(48000.0, block);
            juce::AudioBuffer<float> music(2, 48000), buffer(2, block);
            juce::MidiBuffer midi;
            juce::Random random(7);

            for (int i = 0; i < music.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    music.setSample(ch, i, (i / 6000 % 2 == 0 ? 0.6f : 0.06f) * (random.nextFloat() - 0.5f));

            double best = 1.0e9;

            for (int pass = 0; pass < 8; ++pass)
            {
                const auto start = std::chrono::steady_clock::now();
                int done = 0;

                for (; done + block <= music.getNumSamples(); done += block)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom(ch, 0, music, ch, done, block);

                    p.processBlock(buffer, midi);
                }

                const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
                best = std::min(best, taken.count() / done);
            }

            std::printf("%dx, blocks of %3d: %6.1f ns per sample, %.2f %% of a core at 48 kHz\n", 2 << choice, block, best * 1.0e9,
                        best * 48000.0 * 100.0);
        }
}
