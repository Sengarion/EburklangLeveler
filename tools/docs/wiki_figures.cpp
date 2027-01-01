// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Calculates the wiki's tables again with the plugin's model, for check_wiki.py. 48 kHz, Tolerance 0. Prints JSON: one list
// of numbers per table, row by row.

#include "dsp/ReferenceLeveler.h"

#include <complex>
#include <cstdio>
#include <functional>
#include <future>
#include <numbers>
#include <string>
#include <vector>

using namespace eburklangleveler::dsp;

namespace
{
constexpr double rate = 48000.0;

ReferenceSettings settings(double dial, Mode mode = Mode::Compress, bool linked = false)
{
    ReferenceSettings s;
    s.peakReduction = dial / 10.0;
    s.mode = mode;
    s.linked = linked;
    return s;
}

double amplitude(double dbfs) { return std::numbers::sqrt2 * std::pow(10.0, dbfs / 20.0); } // RMS 1 = 0 dBFS

/** Level of the left channel in dB, output against input, over the last 0.1 s. */
double level(const ReferenceSettings& s, double dbfs, double hz, double left, double right, double seconds)
{
    StereoReferenceLeveler model(s, rate);
    const int length = static_cast<int>(seconds * rate), last = 4800;
    double in = 0.0, out = 0.0;

    for (int n = 0; n < length; ++n)
    {
        const double x = amplitude(dbfs) * std::sin(2.0 * std::numbers::pi * hz * n / rate), y = model.process(Pair{left * x, right * x})[0];

        if (n >= length - last)
        {
            in += left * left * x * x;
            out += y * y;
        }
    }

    return 10.0 * std::log10(out / in);
}

/** Gain reduction: how much quieter the output is than at Peak Reduction 0. */
double settled(const ReferenceSettings& s, double dbfs, double hz = 1000.0, double left = 1.0, double right = 1.0, double seconds = 12.0)
{
    auto open = s;
    open.peakReduction = 0.0;
    return level(open, dbfs, hz, left, right, 2.0) - level(s, dbfs, hz, left, right, seconds);
}

/** Second and third harmonic against the tone, dB. */
std::vector<double> harmonics(const ReferenceSettings& s, double dbfs, double hz, double seconds)
{
    StereoReferenceLeveler model(s, rate);
    const int length = static_cast<int>(seconds * rate);
    std::array<std::complex<double>, 3> sum{};

    for (int n = 0; n < length; ++n)
    {
        const double w = 2.0 * std::numbers::pi * hz * n / rate, x = amplitude(dbfs) * std::sin(w), y = model.process(Pair{x, x})[0];

        if (n >= length - 24000)
            for (std::size_t h = 0; h < 3; ++h)
                sum[h] += y * std::polar(1.0, -w * static_cast<double>(h + 1));
    }

    return {20.0 * std::log10(std::abs(sum[1] / sum[0])), 20.0 * std::log10(std::abs(sum[2] / sum[0]))};
}

/** The mean over 1 ms around each moment after the start of a tone, and the settled value. */
std::vector<double> attack(double dial)
{
    StereoReferenceLeveler model(settings(dial), rate);
    std::vector<double> reduction;

    for (int n = 0; n < 20000; ++n)
    {
        const double x = amplitude(-12.0) * std::sin(2.0 * std::numbers::pi * 1000.0 * n / rate);
        model.process(Pair{x, x});
        reduction.push_back(-20.0 * std::log10(model.getGain()[0]));
    }

    std::vector<double> out;

    for (const double ms : {1.0, 2.0, 5.0, 10.0, 50.0, 300.0})
    {
        const int middle = static_cast<int>(ms * 48.0) + model.latency() / 2; // the loop hears the sound half the latency late
        double sum = 0.0;

        for (int n = middle - 24; n < middle + 24; ++n)
            sum += reduction[static_cast<std::size_t>(n)];

        out.push_back(sum / 48.0);
    }

    out.push_back(settled(settings(dial), -12.0));
    return out;
}

/** The steepest ratio between levels 1 dB apart, -45 to -3 dBFS, light loop alone. */
double steepest(double dial, Mode mode)
{
    auto s = settings(dial, mode);
    s.amplifier = s.response = false;
    s.oversampling = 2;
    double most = 1.0, before = 0.0;

    for (int db = -45; db <= -3; ++db)
    {
        const double now = settled(s, db);

        if (db > -45)
            most = std::max(most, 1.0 / (1.0 - (now - before)));

        before = now;
    }

    return most;
}
} // namespace

int main()
{
    std::vector<std::pair<std::string, std::vector<std::future<std::vector<double>>>>> tables;
    const auto table = [&](const char* name) { tables.emplace_back(name, std::vector<std::future<std::vector<double>>>{}); };
    const auto add = [&](std::function<std::vector<double>()> f) { tables.back().second.push_back(std::async(std::launch::async, std::move(f))); };

    table("levels");
    for (const double db : {-42.0, -36.0, -30.0, -24.0, -18.0, -12.0, -6.0})
        add([=] { return std::vector{settled(settings(30), db), settled(settings(50), db), settled(settings(70), db), settled(settings(100), db)}; });

    table("modes");
    for (const auto mode : {Mode::Compress, Mode::Limit})
        for (int dial = 20; dial <= 100; dial += 10)
            add([=] { return std::vector{settled(settings(dial, mode), -18.0)}; });

    table("frequency");
    for (const double hz : {20.0, 40.0, 100.0, 200.0, 1000.0, 5000.0, 10000.0, 15000.0})
        add([=] { return std::vector{settled(settings(60), -18.0, hz)}; });

    table("stereo");
    for (const auto [right, linked] : {std::pair{1.0, true}, {0.0, true}, {-1.0, true}, {0.0, false}})
        add([=] { return std::vector{settled(settings(50, Mode::Compress, linked), -18.0, 1000.0, 1.0, right),
                                     settled(settings(70, Mode::Compress, linked), -18.0, 1000.0, 1.0, right)}; });

    table("attack");
    for (const double dial : {30.0, 50.0, 70.0, 100.0})
        add([=] { return attack(dial); });

    table("amplifier");
    for (const double db : {-18.0, -12.0, -6.0, -3.0, 0.0, 3.0})
        add([=] { auto s = settings(0); s.response = false; return harmonics(s, db, 1000.0, 1.0); });

    table("harmonics");
    for (const double dial : {0.0, 30.0, 50.0, 70.0, 100.0})
        for (const double hz : {100.0, 1000.0})
            add([=] { return harmonics(settings(dial), -18.0, hz, 12.0); });

    table("ratio");
    for (const auto mode : {Mode::Compress, Mode::Limit})
        for (const double dial : {30.0, 50.0, 70.0, 100.0})
            add([=] { return std::vector{steepest(dial, mode)}; });

    table("drive"); // units 12 and 16 apart in level, no reduction, a peak of 0.1
    for (const double gain : {0.0, 20.0, 26.0, 30.0, 35.0, 40.0})
        add([=]
            {
                auto s = settings(0, Mode::Compress, true);
                s.gainDb = gain;
                StereoReferenceLeveler model(s, rate);
                model.setUnits(unitCharacter(11, 1.0), unitCharacter(15, 1.0));
                Pair sum{};

                for (int n = 0; n < 48000; ++n)
                {
                    const double x = 0.1 * std::sin(2.0 * std::numbers::pi * 1000.0 * n / rate);
                    const Pair y = model.process(Pair{x, x});

                    if (n >= 24000)
                        sum += y * y;
                }

                return std::vector{10.0 * std::log10(sum[0] / sum[1])};
            });

    table("latency");
    for (const int factor : {2, 4, 8})
        add([=] { auto s = settings(0); s.oversampling = factor; return std::vector{static_cast<double>(StereoReferenceLeveler(s, rate).latency())}; });

    std::printf("{");

    for (std::size_t t = 0; t < tables.size(); ++t)
    {
        std::printf("%s\"%s\": [", t ? ",\n " : "", tables[t].first.c_str());
        bool first = true;

        for (auto& part : tables[t].second)
            for (const double v : part.get())
            {
                std::printf("%s%.6g", first ? "" : ", ", v);
                first = false;
            }

        std::printf("]");
    }

    std::printf("}\n");
}
