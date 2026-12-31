// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// leveler-speed: what the model costs per sample, part by part, on one core.
//
// Each figure is the fastest of several passes over the same two seconds of programme-like noise, so
// other work on the computer disturbs it as little as possible.

#include "dsp/ReferenceLeveler.h"

#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace eburklangleveler::dsp;

namespace
{
constexpr double rate = 48000.0;
double sink = 0.0; // keeps the compiler from dropping the work

/** Nanoseconds per sample of work(x), the fastest of twelve passes. */
template <typename Work>
double cost(const std::vector<double>& x, Work&& work)
{
    double best = 1.0e9;

    for (int pass = 0; pass < 12; ++pass)
    {
        const auto start = std::chrono::steady_clock::now();
        double sum = 0.0;

        for (const double v : x)
            sum += work(v);

        const std::chrono::duration<double, std::nano> taken = std::chrono::steady_clock::now() - start;
        sink += sum;
        best = std::min(best, taken.count() / static_cast<double>(x.size()));
    }

    return best;
}

void report(const char* name, double nanoseconds, double samplesPerSecond)
{
    std::printf("%-44s %8.1f ns   %6.3f %% of a core at 48 kHz\n", name, nanoseconds,
                nanoseconds * samplesPerSecond * 1.0e-7);
}
} // namespace

int main()
{
    std::mt19937 random(7);
    std::normal_distribution<double> noise(0.0, 1.0);
    std::vector<double> x(static_cast<std::size_t>(2.0 * rate));
    double low = 0.0;

    for (std::size_t n = 0; n < x.size(); ++n) // darker than white, loud and quiet by turns
        x[n] = (n / 6000 % 2 == 0 ? 0.6 : 0.06) * (low += 0.2 * (noise(random) - low));

    ControlPath<FittedConstants::Cell<>> loop;
    loop.prepare(FittedConstants::sidechain(), FittedConstants::cell(), rate);
    loop.setMode(Mode::Compress, FittedConstants::limitOhms);
    loop.setSidechainGain(sidechainGain(7.0));
    report("light loop, once", cost(x, [&](double v) { return loop.process(v); }), rate);

    FittedConstants::Cell<> cell;
    cell.prepare(FittedConstants::cell(), rate);
    report("  of which the photocell", cost(x, [&](double v) { return cell.process(v * v * 20.0); }), rate);

    const OutputAmplifier amplifier;
    report("output amplifier, once", cost(x, [&](double v) { return amplifier.process(v); }), rate);

    for (const int factor : {2, 4, 8})
    {
        Oversampler<> o(factor);
        char name[64];
        std::snprintf(name, sizeof name, "oversampler alone, %dx", factor);
        report(name, cost(x, [&](double v) { return o.process(v, [](double w) { return w; }); }), rate);
    }

    for (const int factor : {1, 2, 4, 8})
    {
        ReferenceSettings s;
        s.peakReduction = 7.0;
        s.oversampling = factor;
        ReferenceLeveler model(s, rate);
        char name[64];
        std::snprintf(name, sizeof name, "whole model, %dx", factor);
        report(name, cost(x, [&](double v) { return model.process(v); }), rate);
    }

    for (const int factor : {2, 4})
    {
        ReferenceSettings s;
        s.peakReduction = 7.0;
        s.oversampling = factor;
        StereoReferenceLeveler model(s, rate);
        char name[64];
        std::snprintf(name, sizeof name, "whole model, %dx, stereo in one pass", factor);
        report(name, cost(x, [&](double v) { const Pair y = model.process(Pair{v, -0.5 * v}); return y[0] + y[1]; }), rate);
    }

    return std::isfinite(sink) ? 0 : 1;
}
