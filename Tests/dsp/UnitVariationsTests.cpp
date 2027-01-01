// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The 25 units: the table itself, and what its differences do to the model.

#include "dsp/ReferenceLeveler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double rate = 48000.0;

ReferenceSettings settingsFor(double peakReduction, Mode mode = Mode::Compress, bool linked = true)
{
    ReferenceSettings s;
    s.peakReduction = peakReduction;
    s.mode = mode;
    s.linked = linked;
    s.oversampling = 2;
    return s;
}

void setUnits(StereoReferenceLeveler& model, int first, int second, double amount = 1.0)
{
    model.setUnits(unitCharacter(first, amount), unitCharacter(second, amount));
}

double sine(double hz, int n) { return std::sin(2.0 * std::numbers::pi * hz * n / rate); }

/** Beats and two tones, peaks near full scale. */
double programme(int n)
{
    const double beat = std::fmod(n / rate, 0.5);
    return 0.6 * std::exp(-9.0 * beat) * sine(70.0, n) + 0.2 * sine(440.0, n) + 0.12 * sine(3100.0, n);
}

double inDb(double ratio) { return 20.0 * std::log10(ratio); }

/** A unit made of the fitted one and a single difference. */
UnitCharacter only(double UnitCharacter::*value, double factor)
{
    UnitCharacter c;
    c.*value = factor;
    return c;
}
} // namespace

TEST_CASE("25 units: every characteristic averages to the fitted model, no two are alike", "[units]")
{
    using V = UnitVariations;

    for (std::size_t c = 0; c < V::range.size(); ++c)
    {
        std::array<int, V::count> column{};

        for (std::size_t u = 0; u < column.size(); ++u)
            column[u] = V::levels[u][c];

        std::sort(column.begin(), column.end());

        for (int i = 0; i < V::count; ++i)
            CHECK(column[static_cast<std::size_t>(i)] == i - V::maxLevel);
    }

    const auto apart = [](const std::array<int, 7>& a, const std::array<int, 7>& b)
    {
        double sum = 0.0;

        for (std::size_t c = 0; c < a.size(); ++c)
            sum += (a[c] - b[c]) * (a[c] - b[c]);

        return std::sqrt(sum);
    };

    for (std::size_t a = 0; a < V::levels.size(); ++a)
    {
        CHECK(apart(V::levels[a], {}) >= 12.0);

        for (std::size_t b = 0; b < a; ++b)
            CHECK(apart(V::levels[a], V::levels[b]) >= 12.0);
    }
}

TEST_CASE("At Tolerance 0 every unit is the fitted model, bit for bit", "[units]")
{
    for (const auto mode : {Mode::Compress, Mode::Limit})
    {
        StereoReferenceLeveler plain(settingsFor(6.0, mode), rate), unit(settingsFor(6.0, mode), rate);
        setUnits(unit, 3, 17); // leaves nothing behind either
        bool same = true;

        for (int n = 0; n < 24000; ++n)
        {
            if (n % 100 == 0)
                setUnits(unit, n / 100 % UnitVariations::count, (n / 100 + 7) % UnitVariations::count, 0.0);

            const double x = programme(n);
            const Pair a = plain.process(Pair{x, x}), b = unit.process(Pair{x, x});
            same = same && all(a == b);
        }

        CHECK(same);
    }
}

TEST_CASE("No unit changes the level of a small signal", "[units]")
{
    for (const auto mode : {Mode::Compress, Mode::Limit})
        for (int u = 0; u < UnitVariations::count - 1; u += 2)
        {
            StereoReferenceLeveler model(settingsFor(0.0, mode), rate);
            setUnits(model, u, u + 1);
            Pair sum{};
            double plain = 0.0;

            for (int n = 0; n < 9600; ++n)
            {
                const double x = 1.0e-3 * sine(1000.0, n);
                const Pair y = model.process(Pair{x, x});

                if (n >= 4800)
                {
                    sum += y * y;
                    plain += x * x;
                }
            }

            CHECK_THAT(10.0 * std::log10(sum[0] / plain), WithinAbs(0.0, 0.01));
            CHECK_THAT(10.0 * std::log10(sum[0] / sum[1]), WithinAbs(0.0, 0.0005));
        }
}

TEST_CASE("A loud signal through the amplifier: units differ in level once it saturates, as tubes do", "[units]")
{
    // Units 12 and 16, no reduction, 1 kHz with a peak of 0.1. From +20 dB on the output passes digital full scale.
    struct Step
    {
        double gainDb, least, most;
    };

    for (const auto [gainDb, least, most] : {Step{0.0, 0.0, 0.001}, {20.0, 0.0, 0.01}, {26.0, 0.01, 0.05}, {30.0, 0.2, 0.4}, {40.0, 0.7, 1.1}})
    {
        auto settings = settingsFor(0.0);
        settings.gainDb = gainDb;
        settings.oversampling = 4;
        StereoReferenceLeveler model(settings, rate);
        setUnits(model, 11, 15);
        Pair sum{};

        for (int n = 0; n < 24000; ++n)
        {
            const double x = 0.1 * sine(1000.0, n);
            const Pair y = model.process(Pair{x, x});

            if (n >= 12000)
                sum += y * y;
        }

        const double apart = 10.0 * std::log10(sum[0] / sum[1]);
        CAPTURE(gainDb, apart);
        CHECK(apart >= least);
        CHECK(apart <= most);
    }
}

TEST_CASE("Each characteristic does what it says, and only to its own channel", "[units]")
{
    // Left is the fitted model, right has one difference. A tone for 3 s, then silence.
    struct Result
    {
        double settled, first, attack, soon, late;
    };
    const auto measure = [](const UnitCharacter& right, Mode mode)
    {
        StereoReferenceLeveler model(settingsFor(6.0, mode, false), rate), plain(settingsFor(6.0, mode, false), rate);
        model.setUnits({}, right);
        bool untouched = true;
        Result r{};

        for (int n = 0; n < 4 * 48000; ++n)
        {
            const double x = n < 3 * 48000 ? 0.5 * sine(1000.0, n) : 0.0;
            const Pair y = model.process(Pair{x, x}), z = plain.process(Pair{x, x});
            untouched = untouched && !(y[0] < z[0]) && !(y[0] > z[0]);
            const double difference = inDb(model.getGain()[1] / model.getGain()[0]);

            if (n == 96)
                r.first = difference;
            else if (n == 480)
                r.attack = difference;
            else if (n == 3 * 48000 - 1)
                r.settled = difference;
            else if (n == 3 * 48000 + 2400)
                r.soon = difference;
            else if (n == 3 * 48000 + 24000)
                r.late = difference;
        }

        CHECK(untouched);
        return r;
    };

    using U = UnitCharacter;
    const auto light = measure(only(&U::lightSensitivity, 1.06), Mode::Compress);
    CHECK(light.settled < -0.05); // more light, more reduction
    CHECK(light.settled > -0.6);

    const auto slow = measure(only(&U::cellTime, 1.10), Mode::Compress);
    CHECK(slow.first > 0.2); // less reduced so far
    CHECK(slow.attack > 0.05);
    CHECK(slow.soon < -0.1); // and more, afterwards
    CHECK_THAT(slow.settled, WithinAbs(0.0, 0.05));

    const auto late = measure(only(&U::onset, 1.10), Mode::Compress);
    CHECK(late.first > 0.2);
    CHECK_THAT(late.attack, WithinAbs(0.0, 0.03)); // over within 10 ms
    CHECK_THAT(late.settled, WithinAbs(0.0, 0.01));

    const auto fuller = measure(only(&U::trapDensity, 1.15), Mode::Compress);
    CHECK(fuller.late < -0.1);
    CHECK_THAT(fuller.settled, WithinAbs(0.0, 0.05));

    const auto ohms = measure(only(&U::limitOhms, 1.10), Mode::Limit);
    CHECK(std::abs(ohms.settled) > 0.001);
    CHECK_THAT(measure(only(&U::limitOhms, 1.10), Mode::Compress).settled, WithinAbs(0.0, 1.0e-12));

    // The amplifier isn't in the light loop.
    CHECK_THAT(measure(only(&U::tubeDrive, 1.15), Mode::Compress).settled, WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("Two linked units stay close: a matter of tolerance, not of sound", "[units]")
{
    for (const double dial : {4.0, 7.0, 10.0})
        for (int u = 0; u < UnitVariations::count; u += 4)
        {
            StereoReferenceLeveler model(settingsFor(dial), rate);
            setUnits(model, u, (u + 9) % UnitVariations::count);
            double most = 0.0;

            // Without the first beat, which meets dark cells: there the attack alone can differ by 2 dB for a millisecond.
            for (int n = 0; n < 72000; ++n)
            {
                model.process(Pair{programme(n), programme(n)});

                if (n >= 24000)
                    most = std::max(most, std::abs(inDb(model.getGain()[1] / model.getGain()[0])));
            }

            CAPTURE(dial, u);
            CHECK(most > 0.01);
            CHECK(most < 2.0);
        }
}

// What the documents say: EburklangLevelerDSPTests "[units][report]"
TEST_CASE("Differences between all pairs of units", "[.][units][report]")
{
    const auto print = [](const char* name, std::vector<double> v)
    {
        std::sort(v.begin(), v.end());
        std::printf("  %-34s %.3f / %.3f / %.3f\n", name, v.front(), v[v.size() / 2], v.back());
    };

    for (const auto mode : {Mode::Compress, Mode::Limit})
        for (const double dial : {3.0, 5.0, 7.0, 10.0})
        {
            std::vector<double> mean, largest, side, first, apart;
            double reduction = 0.0;

            for (int a = 0; a < UnitVariations::count; ++a)
                for (int b = a + 1; b < UnitVariations::count; ++b)
                {
                    StereoReferenceLeveler model(settingsFor(dial, mode), rate);
                    setUnits(model, a, b);
                    double sum = 0.0, most = 0.0, start = 0.0, over = 0.0, mid2 = 0.0, side2 = 0.0, reduced = 0.0;
                    constexpr int length = 2 * 48000, from = 24000;

                    for (int n = 0; n < length; ++n)
                    {
                        const double x = programme(n);
                        const Pair y = model.process(Pair{x, x}), g = model.getGain();

                        const double d = inDb(g[1] / g[0]);

                        if (n < 4800)
                        {
                            start = std::max(start, std::abs(d));
                            over += std::abs(d) > 1.0 ? 1000.0 / rate : 0.0;
                        }

                        if (n < from)
                            continue;

                        sum += d;
                        reduced -= 0.5 * inDb(g[0] * g[1]);
                        most = std::max(most, std::abs(d));
                        mid2 += (y[0] + y[1]) * (y[0] + y[1]);
                        side2 += (y[0] - y[1]) * (y[0] - y[1]);
                    }

                    mean.push_back(std::abs(sum / (length - from)));
                    largest.push_back(most);
                    first.push_back(start);
                    apart.push_back(over);
                    side.push_back(10.0 * std::log10(side2 / mid2));
                    reduction += reduced / (length - from);
                }

            std::printf("%s, Peak Reduction %.0f, %.1f dB reduced: smallest / middle / largest of %d pairs\n",
                        mode == Mode::Limit ? "Limit" : "Compress", 10.0 * dial, reduction / static_cast<double>(mean.size()),
                        static_cast<int>(mean.size()));
            print("mean gain difference, dB", mean);
            print("largest at any moment, dB", largest);
            print("side against mid, dB", side);
            print("first 100 ms after silence, dB", first);
            print("  of them more than 1 dB apart, ms", apart);
        }

    // A steady tone, and what each unit adds to it.
    std::vector<double> second, third;

    for (int u = 0; u < UnitVariations::count; ++u)
    {
        StereoReferenceLeveler model(settingsFor(6.0), rate);
        setUnits(model, u, (u + 1) % UnitVariations::count);
        std::array<double, 3> re{}, im{};

        for (int n = 0; n < 96000; ++n)
        {
            const double x = 0.5 * sine(200.0, n), y = model.process(Pair{x, x})[0];

            if (n >= 48000)
                for (std::size_t h = 0; h < 3; ++h)
                {
                    const double w = 2.0 * std::numbers::pi * 200.0 * static_cast<double>(h + 1) * n / rate;
                    re[h] += y * std::cos(w);
                    im[h] += y * std::sin(w);
                }
        }

        const auto level = [&](std::size_t h) { return inDb(std::hypot(re[h], im[h]) / std::hypot(re[0], im[0])); };
        second.push_back(level(1));
        third.push_back(level(2));
    }

    std::printf("Steady 200 Hz at Peak Reduction 60, over the 25 units: smallest / middle / largest\n");
    print("second harmonic, dB", second);
    print("third harmonic, dB", third);
}
