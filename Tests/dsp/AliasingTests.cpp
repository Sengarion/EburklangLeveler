// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// What oversampling leaves over, kept apart from what the circuit really makes:
//   aliases          products above half the sample rate that come back at a wrong frequency
//   intermodulation  products of two tones inside the band, which belong to the sound
// The limits are the values of version 0.1.0 plus about 3 dB, so a change for the worse shows.
// MODEL PROPERTIES, not hardware measurements.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "dsp/ReferenceLeveler.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <numbers>
#include <vector>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double rate = 48000.0, pi = std::numbers::pi;
constexpr int second = 48000;

/** The last of `seconds` seconds, with a Blackman-Harris window: whatever lies more than 5 Hz away from a
    tone is at least 90 dB down, so frequencies needn't fit the window. */
std::vector<double> lastSecond(int oversampling, double peakReduction, const std::function<double(double)>& signal, int seconds = 4)
{
    ReferenceSettings settings;
    settings.peakReduction = peakReduction;
    settings.oversampling = oversampling;
    const auto model = std::make_unique<ReferenceLeveler>(settings, rate);
    std::vector<double> out;

    for (int n = 0; n < seconds * second; ++n)
    {
        const double y = model->process(signal(n / rate));

        if (const int k = n - (seconds - 1) * second; k >= 0)
        {
            const double t = 2.0 * pi * k / second;
            out.push_back(y * (0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t)));
        }
    }

    return out;
}

double power(const std::vector<double>& x, double hz)
{
    const auto turn = std::polar(1.0, -2.0 * pi * hz / rate);
    std::complex<double> phase{1.0, 0.0}, sum;

    for (const double v : x)
    {
        sum += v * phase;
        phase *= turn;
    }

    return std::norm(sum);
}

double db(double part, double whole) { return 10.0 * std::log10(std::max(part, 1.0e-30) / whole); }

double folded(double hz) { return std::abs(hz - rate * std::round(hz / rate)); }

/** Aliases of one tone's harmonics against the tone, dB. */
double aliases(int oversampling, double hz, double level, double peakReduction = 10.0)
{
    const auto x = lastSecond(oversampling, peakReduction, [=](double t) { return level * std::sin(2.0 * pi * hz * t); });
    double sum = 0.0;

    for (int h = 2; h <= 30; ++h)
        if (const double at = folded(h * hz); h * hz > rate / 2.0 && std::abs(std::remainder(at, hz)) > 10.0 && at > 20.0)
            sum += power(x, at);

    return db(sum, power(x, hz));
}

struct TwoTones
{
    double aliases, intermodulation;
};

/** Products a f1 + b f2 up to the ninth order. Aliases that fall on a true product don't count. */
TwoTones twoTones(int oversampling, double f1, double f2, double level, double peakReduction)
{
    const auto x = lastSecond(oversampling, peakReduction,
                              [=](double t) { return 0.5 * level * (std::sin(2.0 * pi * f1 * t) + std::sin(2.0 * pi * f2 * t)); });
    std::vector<double> inside, outside;
    constexpr int order = 9;

    for (int a = -order; a <= order; ++a)
        for (int b = -order; b <= order; ++b)
            if (const double hz = a * f1 + b * f2; std::abs(a) + std::abs(b) >= 2 && std::abs(a) + std::abs(b) <= order && hz > 20.0)
                (hz < rate / 2.0 ? inside : outside).push_back(folded(hz));

    const double tones = power(x, f1) + power(x, f2);
    const auto near = [](double hz, const std::vector<double>& list)
    { return std::any_of(list.begin(), list.end(), [=](double one) { return std::abs(one - hz) < 10.0; }); };
    TwoTones r{0.0, 0.0};
    std::vector<double> counted;

    for (const double hz : inside)
        if (!near(hz, {f1, f2}) && !near(hz, counted))
        {
            counted.push_back(hz);
            r.intermodulation += power(x, hz);
        }

    for (const double hz : outside)
        if (hz > 20.0 && !near(hz, {f1, f2}) && !near(hz, counted))
        {
            counted.push_back(hz);
            r.aliases += power(x, hz);
        }

    return {db(r.aliases, tones), db(r.intermodulation, tones)};
}
} // namespace

TEST_CASE("Aliases of a loud high tone at full Peak Reduction stay as low as in 0.1.0", "[aliasing]")
{
    struct Row
    {
        double hz, x2, x4, x8;
    };
    // The last two don't fit the second they are measured over.
    const auto row = GENERATE(Row{5003.0, -89, -104, -105}, Row{11003.0, -70, -98, -120}, Row{15013.0, -63, -86, -120},
                              Row{9871.37, -77, -105, -120}, Row{17333.71, -72, -81, -120});
    const double level = std::sqrt(2.0) * std::pow(10.0, -6.0 / 20.0);
    CAPTURE(row.hz);
    const double x2 = aliases(2, row.hz, level), x4 = aliases(4, row.hz, level), x8 = aliases(8, row.hz, level);
    CHECK(x2 < row.x2);
    CHECK(x4 < row.x4);
    CHECK(x8 < row.x8);
}

TEST_CASE("Two tones: aliases stay low, and the true intermodulation doesn't depend on the oversampling", "[aliasing]")
{
    struct Row
    {
        double f1, f2, peakReduction, alias2, alias4, intermodulation;
    };
    const auto row = GENERATE(Row{14003.0, 15013.0, 0.0, -110, -120, -56.6}, Row{9007.3, 13109.9, 0.0, -120, -120, -52.0},
                              Row{14003.0, 15013.0, 5.0, -58, -81, -41.4}, Row{9007.3, 13109.9, 5.0, -67, -120, -47.1},
                              Row{14003.0, 15013.0, 10.0, -64, -87, -34.7}, Row{9007.3, 13109.9, 10.0, -66, -120, -44.9});
    const double level = std::sqrt(2.0) * std::pow(10.0, -6.0 / 20.0);
    CAPTURE(row.f1, row.f2, row.peakReduction);
    const auto x2 = twoTones(2, row.f1, row.f2, level, row.peakReduction), x4 = twoTones(4, row.f1, row.f2, level, row.peakReduction);
    CHECK(x2.aliases < row.alias2);
    CHECK(x4.aliases < row.alias4);
    CHECK_THAT(x2.intermodulation, WithinAbs(row.intermodulation, 0.5));
    CHECK_THAT(x4.intermodulation, WithinAbs(row.intermodulation, 0.3));
}

// Aliases, the light loop's one sample of delay and everything else that isn't exact yet, in one number.
TEST_CASE("Five tones and noise: 4x differs little from 8x, and 2x more", "[aliasing]")
{
    const bool noise = GENERATE(false, true);
    CAPTURE(noise);
    std::uint32_t state = 1;
    std::vector<double> input(2 * second);

    for (std::size_t n = 0; n < input.size(); ++n)
    {
        if (noise)
        {
            state = state * 1664525u + 1013904223u;
            input[n] = 0.5 * (state / 2147483648.0 - 1.0);
        }
        else
            for (const double hz : {97.3, 611.7, 2903.1, 7411.9, 12907.7})
                input[n] += 0.14 * std::sin(2.0 * pi * hz * static_cast<double>(n) / rate);
    }

    const auto run = [&](int oversampling)
    {
        ReferenceSettings settings;
        settings.peakReduction = 8.0;
        settings.oversampling = oversampling;
        settings.response = false; // its delay differs by 1.5 millionths of a second between factors: harmless, but not here
        const auto model = std::make_unique<ReferenceLeveler>(settings, rate);
        const auto late = static_cast<std::size_t>(model->latency());
        std::vector<double> out;

        for (std::size_t n = 0; n < input.size() + late; ++n)
            if (const double y = model->process(n < input.size() ? input[n] : 0.0); n >= late + second)
                out.push_back(y);

        return out;
    };
    const auto exact = run(8);
    const auto apart = [&](const std::vector<double>& x)
    {
        double difference = 0.0, whole = 0.0;

        for (std::size_t n = 0; n < x.size(); ++n)
        {
            difference += (x[n] - exact[n]) * (x[n] - exact[n]);
            whole += exact[n] * exact[n];
        }

        return db(difference, whole);
    };
    CHECK(apart(run(4)) < (noise ? -54.0 : -66.0));
    CHECK(apart(run(2)) < (noise ? -39.0 : -50.0));
}
