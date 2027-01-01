// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Automation through the finished CLAP file: a change belongs to its own sample, wherever that lies in the
// host's block. Up to version 0.1.2 a change could come up to a whole block early (docs/ARCHITECTURE.md).

#include "ClapHost.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdio>

using namespace claphost;

namespace
{
constexpr int block = 512, warmUp = 11 * block, length = warmUp + 8 * block;

/** Two different channels, loud enough for gain reduction. */
Audio music(int samples)
{
    Audio audio;

    for (int n = 0; n < samples; ++n)
    {
        audio[0].push_back(static_cast<float>(0.4 * std::cos(0.17 * n)));
        audio[1].push_back(static_cast<float>(0.1 * std::cos(0.05 * n + 1.0)));
    }

    return audio;
}

/** The first sample from which the two differ by more than `threshold`; -1: nowhere. */
int firstDifference(const Audio& a, const Audio& b, float threshold = 0.0f)
{
    for (std::size_t n = 0; n < a[0].size(); ++n)
        if (std::abs(a[0][n] - b[0][n]) > threshold || std::abs(a[1][n] - b[1][n]) > threshold)
            return static_cast<int>(n);

    return -1;
}

std::vector<int> timesOf(const std::vector<Change>& changes)
{
    std::vector<int> times;

    for (const auto& change : changes)
        times.push_back(change.time);

    return times;
}

// Tolerance 0: every instance draws units of its own, and these tests compare instances.
const std::vector<Change> settings{{0, "Peak Reduction", 0.6}, {0, "Gain", 0.4}, {0, "Tolerance", 0.0}};

std::vector<Change> with(std::vector<Change> more)
{
    more.insert(more.begin(), settings.begin(), settings.end());
    return more;
}

const std::vector<std::pair<std::string, double>> moves{
    {"Gain", 1.0}, {"Peak Reduction", 1.0}, {"Mode", 1.0}, {"Stereo", 1.0}};
} // namespace

TEST_CASE("CLAP: a change takes effect at its own sample", "[clap]")
{
    const auto input = music(length);
    const auto unchanged = render(input, settings, {block});

    for (const auto& [parameter, value] : moves)
        for (const int offset : {0, 1, 15, 16, 17, 100, 255, 256, 257, 385, 400, 497, 510, 511})
        {
            const int time = warmUp + offset;
            const auto changes = with({{time, parameter, value}});
            const auto automated = render(input, changes, {block});
            CAPTURE(parameter, offset);

            // The reference: a host that starts a new block there. Bit for bit the same, before and after.
            CHECK(firstDifference(automated, render(input, changes, {block, {time}})) == -1);

            // Nothing before its time, and something soon after: 108 samples of latency, then the ramp.
            const int first = firstDifference(automated, unchanged);
            CHECK(first >= time);
            CHECK(first < time + 400);
        }
}

TEST_CASE("CLAP: several changes in one block each keep their time", "[clap]")
{
    const auto input = music(length);

    SECTION("different controls, some at the same sample")
    {
        const auto changes = with({{warmUp + 3, "Gain", 0.5},
                                   {warmUp + 37, "Mode", 1.0},
                                   {warmUp + 37, "Peak Reduction", 0.9},
                                   {warmUp + 38, "Gain", 0.2},
                                   {warmUp + 300, "Stereo", 1.0},
                                   {warmUp + 509, "Gain", 0.7},
                                   {warmUp + 509, "Gain", 0.3}, // the later one counts
                                   {warmUp + 511, "Mode", 0.0}});
        const auto automated = render(input, changes, {block});
        CHECK(firstDifference(automated, render(input, changes, {block, timesOf(changes)})) == -1);
        CHECK(firstDifference(automated, render(input, settings, {block})) >= warmUp + 3);
    }

    SECTION("a change at every sample")
    {
        auto changes = settings;

        for (int n = 0; n < 2 * block; ++n)
            changes.push_back({warmUp + n, "Gain", 0.4 + 0.0005 * n});

        const auto automated = render(input, changes, {block});
        CHECK(firstDifference(automated, render(input, changes, {block, timesOf(changes)})) == -1);
        CHECK(firstDifference(automated, render(input, settings, {block})) >= warmUp);
    }
}

TEST_CASE("CLAP: automation doesn't depend on the host's block size", "[clap]")
{
    for (const double rate : {44100.0, 96000.0, 192000.0})
    {
        const auto input = music(length);
        const auto changes = with({{4001, "Gain", 0.6}, {5003, "Peak Reduction", 1.0}, {5500, "Mode", 1.0}, {6007, "Stereo", 1.0}});
        const auto reference = render(input, changes, {1}, rate);
        CHECK(firstDifference(reference, render(input, settings, {block}, rate)) >= 4001);

        for (const int size : {7, 32, 64, 441, 512, 2048})
        {
            CAPTURE(rate, size);
            CHECK(firstDifference(render(input, changes, {size}, rate), reference) == -1);
        }
    }
}

TEST_CASE("CLAP: a change of oversampling with a stopped transport starts at its own sample", "[clap]")
{
    const auto input = music(40 * block); // the whole handoff: 0.32 s
    const int time = warmUp + 385;

    for (const double choice : {0.0, 2.0})
    {
        const auto changes = with({{time, "Oversampling", choice}});
        const auto automated = render(input, changes, {block}, 48000.0, false);
        CAPTURE(choice);
        CHECK(firstDifference(automated, render(input, changes, {block, {time}}, 48000.0, false)) == -1);
        CHECK(firstDifference(automated, render(input, settings, {block}, 48000.0, false)) >= time);
    }
}

// Not run by ctest: EburklangLevelerClapTests "[report]". EBURKLANGLEVELER_CLAP names another version's file.
TEST_CASE("CLAP: when a change is heard", "[.][report]")
{
    Audio input;

    for (int n = 0; n < length; ++n)
        for (auto& channel : input)
            channel.push_back(static_cast<float>(0.05 * std::cos(0.17 * n)));

    const auto unchanged = render(input, {}, {block});
    std::printf("Gain to its maximum: event at sample -> first difference above 0.0001\n");

    for (const int offset : {0, 1, 15, 16, 17, 256, 385, 511})
        std::printf("  %3d -> %d\n", offset,
                    firstDifference(render(input, {{warmUp + offset, "Gain", 1.0}}, {block}), unchanged, 1.0e-4f) - warmUp);
}

TEST_CASE("CLAP: processor load under dense automation", "[.][report]")
{
    constexpr double rate = 48000.0;
    constexpr int blocks = 94; // a second

    std::printf("Load, stereo, 48 kHz, blocks of 512, share of one core\n  events a block, for each of 1 / 4 parameters\n");

    for (const int every : {0, 512, 128, 64, 32, 16, 4, 1})
    {
        std::printf("  every %3d samples:", every);

        for (const std::size_t used : {std::size_t{1}, moves.size()})
        {
            Plugin plugin(rate, block);
            double best = 1.0e9;
            int turn = 0;

            for (int pass = 0; pass < 6; ++pass)
            {
                auto audio = music(blocks * block);
                double seconds = 0.0;

                for (int b = 0; b < blocks; ++b)
                {
                    std::vector<clap_event_param_value> events;

                    for (int n = 0; every > 0 && n < block; n += every, ++turn)
                        for (std::size_t i = 0; i < used; ++i)
                        {
                            const auto& name = moves[i].first;
                            const double value = i < 2 ? 0.3 + 0.0003 * (turn % 1000) : (turn / 64) % 2;
                            events.push_back(plugin.event({n, name, value}, 0));
                        }

                    const auto start = std::chrono::steady_clock::now();
                    plugin.process(audio[0].data() + b * block, audio[1].data() + b * block, block, events, true);
                    seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                }

                best = std::min(best, seconds);
            }

            std::printf("  %6.2f %%", 100.0 * best * rate / (blocks * block));
        }

        std::printf("\n");
    }
}
