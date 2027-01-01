// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Units through the plugin: every new instance draws two of the 25, they are saved and come back, Mono runs on the
// first, and a redraw doesn't click. After Eburklang Opto's tests.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "FittedProcessor.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "UnitPool.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <set>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
using eburklangleveler::dsp::UnitPair;
namespace params = eburklangleveler::params;
using Processor = EburklangLevelerProcessor;

namespace
{
constexpr double fs = 48000.0;
constexpr int blockSize = 512;
using Audio = std::vector<std::vector<float>>;

void set(Processor& p, const char* id, float value)
{
    auto* parameter = p.getValueTreeState().getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

std::unique_ptr<juce::XmlElement> stateOf(Processor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation(block);
    return juce::AudioProcessor::getXmlFromBinary(block.getData(), static_cast<int>(block.getSize()));
}

void load(Processor& p, const juce::XmlElement& xml)
{
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary(xml, block);
    REQUIRE(p.restoreState(block.getData(), static_cast<int>(block.getSize())));
}

/** Gives p these units, as a saved project would. */
void load(Processor& p, UnitPair units)
{
    const auto xml = stateOf(p);
    xml->setAttribute("unitA", units.first + 1);
    xml->setAttribute("unitB", units.second + 1);
    load(p, *xml);
}

/** Beats over a tone, the same on both channels. */
float programme(int n)
{
    const double t = n / fs, beat = std::fmod(t, 0.25);
    return static_cast<float>(0.6 * std::exp(-12.0 * beat) * std::sin(2.0 * std::numbers::pi * 60.0 * t) +
                              0.15 * std::sin(2.0 * std::numbers::pi * 700.0 * t));
}

Audio render(Processor& p, double seconds)
{
    const int channels = p.getTotalNumInputChannels();
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    Audio out(static_cast<std::size_t>(channels));

    for (int start = 0; start < static_cast<int>(seconds * fs); start += blockSize)
    {
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < blockSize; ++i)
                buffer.setSample(ch, i, programme(start + i));

        p.processBlock(buffer, midi);

        for (int ch = 0; ch < channels; ++ch)
            out[static_cast<std::size_t>(ch)].insert(out[static_cast<std::size_t>(ch)].end(), buffer.getReadPointer(ch),
                                                     buffer.getReadPointer(ch) + blockSize);
    }

    return out;
}

std::unique_ptr<Processor> make(UnitPair units, bool monoTrack = false)
{
    auto p = std::make_unique<Processor>();

    if (monoTrack)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(juce::AudioChannelSet::mono());
        layout.outputBuses.add(juce::AudioChannelSet::mono());
        REQUIRE(p->setBusesLayout(layout));
    }

    set(*p, params::peakReduction, 60.0f);
    load(*p, units);
    p->prepareToPlay(fs, blockSize);
    return p;
}

/** RMS of a - b relative to a, dB. */
double differenceDb(const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0.0, s = 1.0e-30;

    for (std::size_t i = 0; i < a.size(); ++i)
    {
        d += std::pow(static_cast<double>(a[i]) - static_cast<double>(b[i]), 2.0);
        s += std::pow(static_cast<double>(a[i]), 2.0);
    }

    return 10.0 * std::log10(d / s + 1.0e-30);
}

bool shareAUnit(UnitPair a, UnitPair b)
{
    return a.first == b.first || a.first == b.second || a.second == b.first || a.second == b.second;
}
} // namespace

TEST_CASE("Twelve open instances hold 24 different units; a closed one's go back", "[units]")
{
    std::vector<std::unique_ptr<Processor>> open;
    std::set<int> held;

    for (int i = 0; i < 12; ++i)
    {
        open.push_back(std::make_unique<Processor>());
        const auto units = open.back()->getUnits();
        REQUIRE(units.isValid());
        held.insert({units.first, units.second});
    }

    CHECK(held.size() == 24);

    // One unit is free, and a closed instance frees its two: the next draw is from those three.
    const auto freed = open.front()->getUnits();
    std::set<int> available{freed.first, freed.second};

    for (int u = 0; u < 25; ++u)
        if (held.count(u) == 0)
            available.insert(u);

    open.front().reset();
    open.front() = std::make_unique<Processor>();
    CHECK(available.count(open.front()->getUnits().first) == 1);
    CHECK(available.count(open.front()->getUnits().second) == 1);

    // More instances than there are units for still get two different ones each.
    for (int i = 0; i < 12; ++i)
        open.push_back(std::make_unique<Processor>());

    for (const auto& p : open)
        CHECK(p->getUnits().isValid());
}

TEST_CASE("The pool ignores pairs that can't exist, and never owes a unit", "[units]")
{
    auto& pool = UnitPool::get();
    pool.hold({3, 3});
    pool.hold({-1, 25});
    pool.release({-1, 25});
    pool.release({7, 8}); // held by nobody
    std::vector<UnitPair> drawn;
    std::set<int> seen;

    for (int i = 0; i < 13; ++i)
    {
        drawn.push_back(pool.draw());
        seen.insert({drawn.back().first, drawn.back().second});
        CHECK(static_cast<int>(seen.size()) == std::min(2 * (i + 1), 25));
    }

    for (const auto pair : drawn)
        pool.release(pair);
}

namespace
{
constexpr int numUnits = eburklangleveler::dsp::UnitVariations::count;

/** How many of these pairs' channels have a unit. */
int timesIn(const std::vector<UnitPair>& pairs, int unit)
{
    int times = 0;

    for (const auto pair : pairs)
        times += (pair.first == unit) + (pair.second == unit);

    return times;
}

/** The pool's count of every unit is what the pairs taken and not given back add up to. */
void checkAccounts(const UnitPool& pool, const std::vector<UnitPair>& open)
{
    for (int unit = 0; unit < numUnits; ++unit)
        CHECK(pool.holdersOf(unit) == timesIn(open, unit));
}
} // namespace

TEST_CASE("A redraw gives neither former unit, even when they are among the least used", "[units][redraw]")
{
    // One unit is free or held twice like the rest; the former pair's are held once. So the second draw, or both, would
    // otherwise have to take a former one.
    for (const bool oneFree : {true, false})
        for (int seed = 0; seed < 100; ++seed)
        {
            UnitPool pool(seed);
            std::vector<UnitPair> open{{0, 1}};

            for (int twice = 0; twice < 2; ++twice)
                for (int unit = 2; unit < 24; unit += 2)
                    open.push_back({unit, unit + 1});

            if (!oneFree)
                open.insert(open.end(), {{24, 2}, {24, 3}});

            for (const auto pair : open)
                pool.hold(pair);

            const auto next = pool.redraw(open.front());
            REQUIRE(next.isValid());
            REQUIRE_FALSE(shareAUnit(next, {0, 1}));

            if (oneFree)
                REQUIRE(next.first == 24);

            open.front() = next;
            checkAccounts(pool, open);
        }
}

TEST_CASE("Redraws among 1, 12, 13 and 25 instances", "[units][redraw]")
{
    for (const int instances : {1, 12, 13, 25})
        for (const int seed : {1, 2, 3, 4})
        {
            CAPTURE(instances, seed);
            UnitPool pool(seed);
            std::vector<UnitPair> open;

            for (int i = 0; i < instances; ++i)
                open.push_back(pool.draw());

            checkAccounts(pool, open);
            std::set<int> seen;

            for (int i = 0; i < 20 * instances; ++i)
            {
                auto& pair = open[static_cast<std::size_t>(i % instances)];
                const auto old = pair;
                const auto before = open;
                pair = pool.redraw(old);
                REQUIRE(pair.isValid());
                REQUIRE_FALSE(shareAUnit(pair, old));
                seen.insert({pair.first, pair.second});

                // Both are the least used of the 23 others.
                std::vector<int> uses;

                for (int unit = 0; unit < numUnits; ++unit)
                    if (unit != old.first && unit != old.second)
                        uses.push_back(timesIn(before, unit));

                std::sort(uses.begin(), uses.end());
                REQUIRE(timesIn(before, pair.first) == uses[0]);
                REQUIRE(timesIn(before, pair.second) == uses[1]);
            }

            CHECK(seen.size() > 15); // still random
            checkAccounts(pool, open);

            for (const auto pair : open)
                pool.release(pair);

            checkAccounts(pool, {});
        }
}

TEST_CASE("Redraw after copies: each instance gives back only its own hold", "[units][redraw]")
{
    UnitPool pool(5);
    std::vector<UnitPair> open(4, UnitPair{6, 18}); // an original and three copies, as after duplicating a track

    for (const auto pair : open)
        pool.hold(pair);

    for (std::size_t copy = 1; copy < open.size(); ++copy)
    {
        open[copy] = pool.redraw(open[copy]);

        for (std::size_t other = 0; other < copy; ++other)
            CHECK_FALSE(shareAUnit(open[copy], open[other])); // there are enough free ones

        checkAccounts(pool, open);
    }
}

TEST_CASE("Plugins that come, copy, redraw and go leave no unit held", "[units][redraw][state]")
{
    auto& pool = UnitPool::get();
    std::vector<int> before;

    for (int unit = 0; unit < numUnits; ++unit)
        before.push_back(pool.holdersOf(unit));

    for (const int instances : {1, 12, 13, 25})
    {
        std::vector<std::unique_ptr<Processor>> open;

        for (int i = 0; i < instances; ++i)
        {
            open.push_back(std::make_unique<Processor>());

            if (i % 3 == 1)
                load(*open.back(), *stateOf(*open.front())); // a copy

            if (i % 2 == 0)
                open.back()->redrawUnits();
        }

        int held = 0;

        for (int unit = 0; unit < numUnits; ++unit)
            held += pool.holdersOf(unit) - before[static_cast<std::size_t>(unit)];

        CHECK(held == 2 * instances);
        open.clear();

        for (int unit = 0; unit < numUnits; ++unit)
            CHECK(pool.holdersOf(unit) == before[static_cast<std::size_t>(unit)]);
    }
}

TEST_CASE("Twelve open plugins: REDRAW never keeps a unit; a loaded project gives the saved ones back", "[units][redraw][state]")
{
    std::vector<std::unique_ptr<Processor>> open;

    for (int i = 0; i < 12; ++i)
        open.push_back(std::make_unique<Processor>());

    // The review's measurement: 240 redraws, the original pair loaded again after each.
    auto& plugin = *open.front();
    const auto original = plugin.getUnits();
    const auto saved = stateOf(plugin);
    int kept = 0;

    for (int i = 0; i < 240; ++i)
    {
        plugin.redrawUnits();
        kept += shareAUnit(plugin.getUnits(), original) ? 1 : 0;
        load(plugin, *saved);
        REQUIRE(plugin.getUnits() == original);
    }

    CHECK(kept == 0);

    // A copy has the original's units whoever holds them, and its own redraw leaves the original alone.
    Processor copy;
    load(copy, *saved);
    CHECK(copy.getUnits() == original);
    copy.redrawUnits();
    CHECK_FALSE(shareAUnit(copy.getUnits(), original));
    CHECK(plugin.getUnits() == original);
}

TEST_CASE("The draw is random: a lone instance gets many different pairs", "[units]")
{
    std::set<std::pair<int, int>> pairs;

    for (int i = 0; i < 40; ++i) // of 600: fewer than 20 different ones is all but impossible
    {
        const Processor p;
        pairs.insert({p.getUnits().first, p.getUnits().second});
    }

    CHECK(pairs.size() > 20);
}

TEST_CASE("Units are saved and come back; without valid ones the instance keeps its own", "[units][state]")
{
    Processor source, target;
    REQUIRE_FALSE(source.getUnits() == target.getUnits());
    load(target, *stateOf(source));
    CHECK(target.getUnits() == source.getUnits());
    const auto own = target.getUnits();

    for (const auto bad : {UnitPair{-1, 3}, UnitPair{3, 25}, UnitPair{4, 4}})
    {
        load(target, bad);
        CHECK(target.getUnits() == own);
    }

    load(target, juce::XmlElement(Processor::stateType));
    CHECK(target.getUnits() == own);
}

TEST_CASE("Redrawn, saved and opened again: the new units and the same sound", "[units][redraw][state]")
{
    const auto p = make({6, 18});
    p->redrawUnits();
    const auto redrawn = p->getUnits();
    CHECK_FALSE(shareAUnit(redrawn, {6, 18}));
    const auto saved = stateOf(*p);
    p->prepareToPlay(fs, blockSize);

    Processor reopened;
    load(reopened, *saved);
    reopened.prepareToPlay(fs, blockSize);
    CHECK(reopened.getUnits() == redrawn);
    const auto sound = render(reopened, 1.0);
    CHECK(sound == render(*p, 1.0));
    CHECK_FALSE(sound == render(*make({6, 18}), 1.0));
}

TEST_CASE("A project from before there were units sounds as it did", "[units][state][legacy]")
{
    FittedProcessor fitted;
    set(fitted, params::peakReduction, 60.0f);
    auto xml = stateOf(fitted);
    xml->removeAttribute("unitA");
    xml->removeAttribute("unitB");
    xml->removeChildElement(xml->getChildByAttribute("id", params::tolerance), true);
    REQUIRE(xml->getChildByAttribute("id", params::tolerance) == nullptr);

    Processor before, after;
    load(before, *xml);
    before.prepareToPlay(fs, blockSize);
    after.prepareToPlay(fs, blockSize); // CLAP hosts load the project afterwards
    load(after, *xml);
    fitted.prepareToPlay(fs, blockSize);
    const auto expected = render(fitted, 1.0);
    CHECK(render(before, 1.0) == expected);
    CHECK(expected[0] == expected[1]);

    // The other controls take their 20 ms to get there; the units must not add to that.
    const auto late = render(after, 2.0);
    CHECK(late[0] == late[1]);
}

TEST_CASE("The same units render the same; others, and left and right, don't", "[units]")
{
    const auto a = make({0, 1}), b = make({0, 1}), c = make({2, 3});
    const auto outA = render(*a, 2.0), outC = render(*c, 2.0);
    CHECK(outA == render(*b, 2.0));

    // Well above the noise of any 24-bit chain, and still a matter of tolerance.
    for (const double d : {differenceDb(outA[0], outC[0]), differenceDb(outA[1], outC[1]), differenceDb(outA[0], outA[1])})
    {
        CAPTURE(d);
        CHECK(d > -60.0);
        CHECK(d < -20.0);
    }

    for (auto* p : {a.get(), c.get()})
    {
        set(*p, params::tolerance, 0.0f);
        p->prepareToPlay(fs, blockSize);
    }

    const auto zero = render(*a, 1.0);
    CHECK(zero == render(*c, 1.0));
    CHECK(zero[0] == zero[1]);
}

TEST_CASE("A project loaded after prepareToPlay has its units from the first sample on", "[units][state]")
{
    const auto early = make({4, 11}), late = make({20, 2});
    load(*late, {4, 11});
    CHECK(render(*early, 0.5) == render(*late, 0.5));
}

TEST_CASE("Mono and a mono track run on the first unit", "[units][mono]")
{
    // Linked as well: the second unit mustn't pull at the first through the link.
    const auto choice = GENERATE(params::Stereo::Linked, params::Stereo::DualMono);
    const auto stereo = make({5, 9}), mono = make({5, 9}), otherSecond = make({5, 17}), track = make({5, 9}, true);

    for (auto* p : {mono.get(), otherSecond.get(), track.get()})
        set(*p, params::stereo, static_cast<float>(choice));

    set(*stereo, params::stereo, static_cast<float>(params::Stereo::DualMono));

    for (auto* p : {mono.get(), otherSecond.get()})
        set(*p, params::mono, 1.0f);

    for (auto* p : {stereo.get(), mono.get(), otherSecond.get(), track.get()})
        p->prepareToPlay(fs, blockSize);

    const auto m = render(*mono, 1.0);
    CHECK(m[0] == m[1]);
    CHECK(m == render(*otherSecond, 1.0)); // the second has no say
    CHECK(m[0] == render(*track, 1.0)[0]);
    CHECK(m[0] == render(*stereo, 1.0)[0]); // the same sound on both sides: its left is the same unit
}

TEST_CASE("Redrawn while playing: two other units, no click, and then as if they had always been there", "[units]")
{
    const bool byTolerance = GENERATE(false, true);
    const auto p = make({10, 14});
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    int n = 0;
    const auto largestError = [&](int blocks) // what a sine's second difference doesn't explain
    {
        const double w = 2.0 * std::numbers::pi * 200.0 / fs;
        double largest = 0.0;
        std::array<std::array<double, 2>, 2> last{};

        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i, ++n)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample(ch, i, static_cast<float>(0.3 * std::sin(w * n)));

            p->processBlock(buffer, midi);

            for (std::size_t ch = 0; ch < 2; ++ch)
                for (int i = 0; i < blockSize; ++i)
                {
                    const auto y = static_cast<double>(buffer.getSample(static_cast<int>(ch), i));

                    if (b > 0 || i > 1)
                        largest = std::max(largest, std::abs(y - 2.0 * std::cos(w) * last[ch][1] + last[ch][0]));

                    last[ch] = {last[ch][1], y};
                }
        }

        return largest;
    };
    largestError(300);
    const double steady = largestError(50);
    const auto before = p->getUnits();

    if (byTolerance)
        set(*p, params::tolerance, 0.0f);
    else
        p->redrawUnits();

    const double during = largestError(30);
    CAPTURE(byTolerance, steady, during);
    CHECK(during < 1.5 * steady);

    if (byTolerance)
        return;

    for (const int unit : {p->getUnits().first, p->getUnits().second})
    {
        CHECK(unit != before.first);
        CHECK(unit != before.second);
    }

    // The swap is over after 2 x 50 ms and a few blocks: a fresh instance with these units ends up the same.
    const auto fresh = make(p->getUnits());
    largestError(900);
    const auto changed = buffer;
    juce::AudioBuffer<float> other(2, blockSize);

    for (int start = 0; start < n; start += blockSize)
    {
        for (int i = 0; i < blockSize; ++i)
            for (int ch = 0; ch < 2; ++ch)
                other.setSample(ch, i, static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 200.0 / fs * (start + i))));

        fresh->processBlock(other, midi);
    }

    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < blockSize; i += 16)
            CHECK_THAT(changed.getSample(ch, i), WithinAbs(static_cast<double>(other.getSample(ch, i)), 2.0e-5));
}
