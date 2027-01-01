// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// What a host sets or loads between prepareToPlay() and the first audio counts from the first sample. Until then there is
// nothing to glide from, so the output is that of an instance that had these settings when it was prepared, bit for bit.
// After Eburklang Opto 0.2.9. Figures: EburklangLevelerPluginTests "[first-block-report]".

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "Parameters.h"
#include "PluginProcessor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <numbers>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = eburklangleveler::params;
using Processor = EburklangLevelerProcessor;

namespace
{
using Settings = std::vector<std::pair<const char*, float>>;
using Audio = std::array<std::vector<float>, 2>;

struct Case
{
    const char* name;
    Settings settings;
    bool opposite = false, bypassed = false;
};

/** Each away from its default, where the other instance is prepared. Linked is the default, so its case and Dual-Mono's differ
    in where the late instance comes from (see `Late::from`). */
const std::vector<Case>& cases()
{
    static const std::vector<Case> all{
        {"Gain +20 dB", {{params::gain, 20.0f}}},
        {"Peak Reduction 70", {{params::peakReduction, 70.0f}}},
        {"Peak Reduction 100", {{params::peakReduction, 100.0f}}},
        {"Limit, Peak Reduction 80", {{params::peakReduction, 80.0f}, {params::mode, 1.0f}}},
        {"Dual-Mono, Peak Reduction 80", {{params::peakReduction, 80.0f}, {params::stereo, 1.0f}}},
        {"Linked, Peak Reduction 80", {{params::peakReduction, 80.0f}, {params::stereo, 0.0f}}},
        {"Mono", {{params::mono, 1.0f}, {params::peakReduction, 60.0f}}},
        {"Mono, left and right opposite", {{params::mono, 1.0f}, {params::peakReduction, 60.0f}}, true},
        {"Bypass", {{params::peakReduction, 80.0f}, {params::gain, 20.0f}}, false, true},
        {"Tolerance 0", {{params::peakReduction, 70.0f}, {params::tolerance, 0.0f}}},
        {"Tolerance 50", {{params::peakReduction, 70.0f}, {params::tolerance, 50.0f}}},
        {"Everything",
         {{params::peakReduction, 85.0f}, {params::gain, 12.0f}, {params::mode, 1.0f}, {params::stereo, 1.0f}, {params::tolerance, 100.0f}}},
    };
    return all;
}

void set(Processor& p, const Settings& settings)
{
    for (const auto& [id, value] : settings)
    {
        auto* parameter = p.getValueTreeState().getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }
}

juce::MemoryBlock stateOf(Processor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation(block);
    return block;
}

void load(Processor& p, const juce::MemoryBlock& block)
{
    REQUIRE(p.restoreState(block.getData(), static_cast<int>(block.getSize())));
}

void empty(Processor& p)
{
    juce::AudioBuffer<float> nothing(2, 0);
    juce::MidiBuffer midi;
    p.processBlock(nothing, midi);
}

/** Loud from the first sample on, and different left and right. */
float programme(int ch, double seconds, bool opposite)
{
    const double w = 2.0 * std::numbers::pi * seconds;
    const double x = (ch == 0 || opposite ? 0.4 : 0.25) * std::cos(700.0 * w) + 0.15 * std::cos((ch == 0 || opposite ? 90.0 : 2100.0) * w);
    return static_cast<float>(opposite && ch == 1 ? -x : x);
}

Audio run(Processor& p, double rate, double seconds, const Case& c, int block = 256)
{
    juce::AudioBuffer<float> buffer(2, block);
    juce::MidiBuffer midi;
    Audio out;

    for (int start = 0; start < static_cast<int>(seconds * rate); start += block)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                buffer.setSample(ch, i, programme(ch, (start + i) / rate, c.opposite));

        if (c.bypassed)
            p.processBlockBypassed(buffer, midi);
        else
            p.processBlock(buffer, midi);

        for (int ch = 0; ch < 2; ++ch)
            out[static_cast<std::size_t>(ch)].insert(out[static_cast<std::size_t>(ch)].end(), buffer.getReadPointer(ch),
                                                     buffer.getReadPointer(ch) + block);
    }

    return out;
}

double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

enum class Way
{
    State,
    StateAfterReset,
    Controls
};

enum class Transport
{
    None,
    Stopped,
    Playing,
    Offline
};

/** How the late instance gets its settings. */
struct Late
{
    Way way = Way::State;
    Transport transport = Transport::Playing;
    bool emptyBefore = false, emptyAfter = false; ///< calls without samples, before and after the settings come
    int from = 1;                                 ///< its oversampling when it is prepared
    bool dualBefore = false;                      ///< prepared in Dual-Mono instead of Linked
};

struct Result
{
    Audio early, late;
    int latencyEarly = 0, latencyLate = 0, engineEarly = 0, engineLate = 0;
};

/** The same settings and units before and after prepareToPlay(). */
Result compare(const Case& c, int oversampling, const Late& how, double rate = 48000.0, double seconds = 0.3)
{
    Processor source, early, late;
    eburklangleveler::test::TestPlayHead transport;
    set(source, c.settings);
    set(source, {{params::oversampling, static_cast<float>(oversampling)}});
    const auto saved = stateOf(source);

    for (auto* p : {&early, &late})
    {
        transport.playing = how.transport == Transport::Playing || how.transport == Transport::Offline;

        if (how.transport != Transport::None)
            p->setPlayHead(&transport);

        p->setNonRealtime(how.transport == Transport::Offline);
    }

    load(early, saved);
    early.prepareToPlay(rate, 256);

    set(late, {{params::oversampling, static_cast<float>(how.from)}, {params::stereo, how.dualBefore ? 1.0f : 0.0f}});

    if (how.way == Way::Controls) // a control can't carry the units
    {
        const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        const auto own = stateOf(late);
        const auto with = juce::AudioProcessor::getXmlFromBinary(own.getData(), static_cast<int>(own.getSize()));

        for (const auto* unit : {"unitA", "unitB"})
            with->setAttribute(unit, xml->getIntAttribute(unit));

        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary(*with, block);
        load(late, block);
    }

    late.prepareToPlay(rate, 256);

    if (how.emptyBefore)
        empty(late);

    if (how.way == Way::Controls)
        set(late, c.settings);
    else
        load(late, saved);

    if (how.way == Way::StateAfterReset)
        late.reset();

    if (how.emptyAfter)
        empty(late);

    CHECK(early.getUnits() == late.getUnits());
    Result result{run(early, rate, seconds, c), run(late, rate, seconds, c)};
    result.latencyEarly = early.getLatencySamples();
    result.latencyLate = late.getLatencySamples();
    result.engineEarly = early.getActiveEngine();
    result.engineLate = late.getActiveEngine();
    return result;
}

double worstBetween(const Result& r, std::size_t ch, std::size_t from, std::size_t to)
{
    double worst = 0.0;

    for (std::size_t i = from; i < std::min(to, r.early[ch].size()); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(r.early[ch][i]) - static_cast<double>(r.late[ch][i])));

    return worst;
}

void checkIdentical(const Result& r, const Case& c)
{
    CHECK(r.latencyEarly == r.latencyLate);
    CHECK(r.engineEarly == r.engineLate);

    for (std::size_t ch = 0; ch < 2; ++ch)
    {
        // The first sound comes when the reported latency says, so nothing silent is being compared.
        const auto first = static_cast<std::ptrdiff_t>(r.latencyEarly);
        const auto loudest = *std::max_element(r.early[ch].begin() + first, r.early[ch].begin() + first + 64);

        if (!(c.opposite && c.settings.front().first == params::mono))
            CHECK(loudest > 0.05f);
        else
            CHECK_THAT(loudest, WithinAbs(0.0, 0.0));

        INFO("channel " << ch << ": largest difference " << db(worstBetween(r, ch, 0, r.early[ch].size())) << " dBFS");
        const bool identical = r.early[ch] == r.late[ch]; // not inside CHECK, which would print every sample
        CHECK(identical);
    }
}
} // namespace

TEST_CASE("Settings that arrive before the first audio count from the first sample", "[first-block][state]")
{
    const auto index = GENERATE(Catch::Generators::range(0, 12));
    REQUIRE(cases().size() == 12);
    const auto& c = cases()[static_cast<std::size_t>(index)];
    const auto way = GENERATE(Way::State, Way::StateAfterReset, Way::Controls);
    const auto transport = GENERATE(Transport::None, Transport::Stopped, Transport::Playing, Transport::Offline);
    Late how{way, transport};
    how.dualBefore = index == 5; // comes back to Linked
    CAPTURE(c.name, static_cast<int>(way), static_cast<int>(transport));
    checkIdentical(compare(c, 1, how), c);
}

TEST_CASE("The same at every oversampling, changed by the state or not, with calls without samples in between",
          "[first-block][state]")
{
    const int from = GENERATE(0, 1, 2), to = GENERATE(0, 1, 2);
    const bool emptyBefore = GENERATE(false, true), emptyAfter = GENERATE(false, true);
    const auto transport = GENERATE(Transport::None, Transport::Playing, Transport::Offline);
    CAPTURE(from, to, emptyBefore, emptyAfter, static_cast<int>(transport));
    const auto& c = cases().back();
    Late how{Way::State, transport, emptyBefore, emptyAfter, from};
    const auto r = compare(c, to, how);
    CHECK(r.engineLate == to + 1);
    checkIdentical(r, c);
}

TEST_CASE("The same at other sample rates, down to 1x", "[first-block][state]")
{
    const double rate = GENERATE(44100.0, 96000.0, 192000.0, 384000.0);
    const bool offline = GENERATE(false, true);
    CAPTURE(rate, offline);
    const auto& c = cases().back();
    const auto r = compare(c, 2, {Way::State, offline ? Transport::Offline : Transport::Playing}, rate, 0.1);
    CHECK(r.engineLate == Processor::engineFor(rate, 2));
    checkIdentical(r, c);
}

TEST_CASE("After a reset it plays the same again", "[first-block]")
{
    const double rate = GENERATE(48000.0, 384000.0); // without oversampling the very first sample counts
    CAPTURE(rate);
    const auto& c = cases().back();
    Processor p;
    set(p, c.settings);
    p.prepareToPlay(rate, 256);
    const auto first = run(p, rate, 0.1, c);
    p.reset();
    const bool same = run(p, rate, 0.1, c) == first;
    CHECK(same);
}

TEST_CASE("Once sound is going on, a loaded state still glides", "[first-block][state]")
{
    // A steady input, and a state that only turns the gain up by 12 dB: no jump, and there after 20 ms.
    Processor p, louder;
    set(p, {{params::peakReduction, 0.0f}, {params::tolerance, 0.0f}});
    load(louder, stateOf(p));
    set(louder, {{params::gain, 12.0f}});
    p.prepareToPlay(48000.0, 64);
    juce::MidiBuffer midi;
    std::vector<float> out;

    for (int start = 0; start < 48000; start += 64)
    {
        if (start == 24000)
            load(p, stateOf(louder));

        juce::AudioBuffer<float> buffer(2, 64);

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 64; ++i)
                buffer.setSample(ch, i, static_cast<float>(0.05 * std::sin(2.0 * std::numbers::pi * 200.0 * (start + i) / 48000.0)));

        p.processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + 64);
    }

    const auto peak = [&](int from) { return *std::max_element(out.begin() + from, out.begin() + from + 240); };
    const double before = peak(23000);
    CHECK_THAT(peak(24000 + 108 + 360) / before, WithinAbs(2.5, 0.5)); // on its way
    CHECK_THAT(db(peak(24000 + 108 + 960) / before), WithinAbs(12.0, 0.1));
}

TEST_CASE("After a reset the harmonics view starts afresh too", "[first-block][analysis]")
{
    Processor p;
    set(p, {{params::gain, 20.0f}, {params::tolerance, 0.0f}});
    p.setHarmonicsWanted(true);
    p.prepareToPlay(48000.0, 256);
    run(p, 48000.0, 0.2, cases().front());
    p.reset();
    juce::AudioBuffer<float> silence(2, 256);
    silence.clear();
    juce::MidiBuffer midi;
    p.processBlock(silence, midi);
    CHECK_THAT(silence.getMagnitude(0, 256), WithinAbs(0.0, 0.0));

    std::array<float, 256> tone{}, added{};
    REQUIRE(p.getScope().readLatest(tone.data(), added.data(), 256) == 256);
    CHECK(std::all_of(tone.begin(), tone.end(), [](float x) { return std::abs(x) <= 0.0f; }));
    CHECK(std::all_of(added.begin(), added.end(), [](float x) { return std::abs(x) <= 0.0f; }));
}

TEST_CASE("How far apart they are", "[.][first-block-report]")
{
    // Seconds are long enough for the photocell's history to show; figures in docs/VALIDATION.md.
    std::printf("%-32s %14s %14s %14s %16s\n", "", "first 20 ms", "20-100 ms", "after 100 ms", "below -100 after");

    for (std::size_t i = 0; i < cases().size(); ++i)
    {
        Late how;
        how.dualBefore = i == 5;
        const auto r = compare(cases()[i], 1, how, 48000.0, 6.0);
        double a = 0.0, b = 0.0, c = 0.0, last = 0.0;

        for (std::size_t ch = 0; ch < 2; ++ch)
        {
            a = std::max(a, worstBetween(r, ch, 0, 1068));
            b = std::max(b, worstBetween(r, ch, 1068, 4908));
            c = std::max(c, worstBetween(r, ch, 4908, r.early[ch].size()));

            for (std::size_t n = 0; n < r.early[ch].size(); ++n)
                if (std::abs(r.early[ch][n] - r.late[ch][n]) > 1.0e-5f)
                    last = std::max(last, static_cast<double>(n) / 48000.0);
        }

        std::printf("%-32s %9.1f dBFS %9.1f dBFS %9.1f dBFS %14.2f s\n", cases()[i].name, db(a), db(b), db(c), last);
    }
}
