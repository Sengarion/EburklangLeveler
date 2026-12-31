// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Why does the output amplifier's model have 14 dB of feedback where the 1966 manual says "approximately 20"?
// CALCULATED from the schematic, one change at a time; nothing here is a hardware measurement.
//
//   clang++ -std=c++20 -O2 -ISource -o <somewhere>/amplifier tools/analysis/amplifier_variants.cpp && <somewhere>/amplifier
//
// Columns: feedback counted from the opened loop (the feedback resistor off, R10 still in the cathode); the same
// counted from a grounded first cathode (R10's own feedback counts too); gain; harmonics at +10 dBm; and the level of
// digital full scale at which the second harmonic would be the recorded unit's, with the third harmonic that goes with it.

#include "dsp/OutputAmplifier.h"

#include <cmath>
#include <cstdio>
#include <numbers>

using namespace eburklangleveler::dsp;
using C = OutputAmplifierConstants;

struct Variant
{
    const char* name;
    double follower = C::followerGain, secondCathode = C::secondCathodeOhms, r11 = C::feedbackCathodeOhms, r22 = C::feedbackShuntOhms;
    bool secondBypassed = false;
    double plateScale = 1.0; ///< a valve with this much more current at the same voltages
};

struct Amplifier
{
    explicit Amplifier(const Variant& v) : variant(v)
    {
        const double middle = C::feedbackSeriesOhms * v.r22 / (C::feedbackSeriesOhms + v.r22), series = middle + v.r11;
        feedback = v.r22 / (C::feedbackSeriesOhms + v.r22) * C::firstCathodeOhms / (C::firstCathodeOhms + series);
        first = {C::railVolts, C::plateOhms, C::firstCathodeOhms * series / (C::firstCathodeOhms + series), C::gridLeakOhms,
                 feedback * C::followerRestVolts};
        second = {C::railVolts, C::plateOhms, v.secondCathode, C::gridLeakOhms};
        first.settle();
        second.settle();
    }

    /** A bypassed cathode stands still: the same rest, no resistor for signals. */
    static double swing(const TriodeStage& s, double grid, double cathode, bool bypassed)
    {
        if (!bypassed)
            return s.plateSwing(grid, cathode);

        TriodeStage still = s;
        still.cathodeBiasVolts = s.restCathodeVolts();
        still.cathodeOhms = 0.0;
        return still.plateSwing(grid, cathode);
    }

    double open(double grid, double cathode, bool firstGrounded = false) const
    {
        return variant.follower * swing(second, swing(first, grid, cathode, firstGrounded), 0.0, variant.secondBypassed);
    }

    double closed(double grid) const
    {
        double lo = -400.0, hi = 400.0;

        for (int n = 0; n < 60; ++n)
        {
            const double mid = 0.5 * (lo + hi);
            (open(grid, feedback * mid) > mid ? lo : hi) = mid;
        }

        return 0.5 * (lo + hi);
    }

    Variant variant;
    double feedback = 0.0;
    TriodeStage first{}, second{};
};

struct Harmonics
{
    double second, third;
};

/** dB against the tone, for this many peak volts at the follower. */
Harmonics harmonics(const Amplifier& a, double peak, double gain)
{
    constexpr int n = 256;
    double p[4]{};
    double y[n];

    for (int i = 0; i < n; ++i)
        y[i] = a.closed(peak / gain * std::sin(2.0 * std::numbers::pi * i / n));

    for (int h = 1; h < 4; ++h)
    {
        double re = 0.0, im = 0.0;

        for (int i = 0; i < n; ++i)
        {
            re += y[i] * std::cos(2.0 * std::numbers::pi * h * i / n);
            im += y[i] * std::sin(2.0 * std::numbers::pi * h * i / n);
        }

        p[h] = re * re + im * im;
    }

    return {10.0 * std::log10(p[2] / p[1]), 10.0 * std::log10(p[3] / p[1])};
}

double followerPeak(double dbu) { return std::sqrt(1.2) * std::pow(10.0, dbu / 20.0) * 5.0; }

int main()
{
    const Variant variants[] = {
        {"as in the plugin"},
        {"follower gain 0.98", 0.98},
        {"C across R14 (not drawn)", C::followerGain, C::secondCathodeOhms, C::feedbackCathodeOhms, C::feedbackShuntOhms, true},
        {"R14 1.5k", C::followerGain, 1.5e3},
        {"R11 33k", C::followerGain, C::secondCathodeOhms, 33.0e3},
        {"R22 68k", C::followerGain, C::secondCathodeOhms, C::feedbackCathodeOhms, 68.0e3},
    };
    double wanted = 0.0;
    std::printf("%-26s %8s %10s %8s %8s %8s %12s %10s\n", "", "loop dB", "+R10's dB", "gain dB", "H2 +10", "H3 +10", "full scale", "H3 there");

    for (const auto& v : variants)
    {
        const Amplifier a(v);
        const auto slope = [](auto&& f) { return (f(1.0e-4) - f(-1.0e-4)) / 2.0e-4; };
        const double gain = slope([&](double x) { return a.closed(x); });
        const double opened = slope([&](double x) { return a.open(x, 0.0); });
        const double grounded = slope([&](double x) { return a.open(x, 0.0, true); });
        const auto ten = harmonics(a, followerPeak(10.0), gain);

        if (wanted == 0.0)
            wanted = harmonics(a, followerPeak(11.4 - 12.0), gain).second; // measured 12 dB below full scale: in proportion to level there

        double lo = 0.0, hi = 40.0;

        for (int n = 0; n < 40; ++n)
        {
            const double mid = 0.5 * (lo + hi);
            (harmonics(a, followerPeak(mid - 12.0), gain).second < wanted ? lo : hi) = mid;
        }

        const double third = harmonics(a, followerPeak(lo - 12.0), gain).third;
        std::printf("%-26s %8.1f %10.1f %8.1f %8.1f %8.1f %+8.1f dBu %10.1f\n", v.name, 20.0 * std::log10(opened / gain),
                    20.0 * std::log10(grounded / gain), 20.0 * std::log10(gain), ten.second, ten.third, lo, third);
    }
}
