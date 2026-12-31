// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// leveler-synthetic: what the reference model does with test signals no recording contains.
// MODEL PREDICTIONS, never hardware measurements.
//
//   leveler-synthetic out.json
//
// Levels are sine RMS in dBFS of the recordings' scale (a full-scale sine is -3). Tests of the light
// loop run at 48 kHz without oversampling, as the fit did; distortion and aliasing use the oversampler.

#include "dsp/ReferenceLeveler.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <thread>

using namespace eburklangleveler::dsp;

namespace
{
constexpr double pi = std::numbers::pi;

double amplitude(double rmsDb) { return std::sqrt(2.0) * std::pow(10.0, rmsDb / 20.0); }

ReferenceSettings loopOnly(double peakReduction, Mode mode)
{
    ReferenceSettings s;
    s.peakReduction = peakReduction;
    s.mode = mode;
    s.oversampling = 1;
    s.amplifier = false;
    return s;
}

/** Output over input level in dB for consecutive frames of a signal; level(t) in dBFS RMS. */
std::vector<double> gainTrace(const ReferenceSettings& s, double rate, double hz, double seconds,
                              const std::function<double(double)>& level, double frame = 0.005)
{
    ReferenceLeveler model(s, rate);
    const int hop = static_cast<int>(std::lround(frame * rate));
    std::vector<double> trace;
    double in = 0.0, out = 0.0;

    for (int n = 0; n < static_cast<int>(seconds * rate); ++n)
    {
        const double t = n / rate;
        const double x = amplitude(level(t)) * std::sin(2.0 * pi * hz * t);
        const double y = model.process(x);
        in += x * x;
        out += y * y;

        if ((n + 1) % hop == 0)
        {
            trace.push_back(10.0 * std::log10(out / in));
            in = out = 0.0;
        }
    }

    return trace;
}

double settled(const ReferenceSettings& s, double hz, double level)
{
    const auto t = gainTrace(s, 48000.0, hz, 3.0, [&](double) { return level; });
    double sum = 0.0;

    for (std::size_t i = t.size() - 100; i < t.size(); ++i) // 0.5 s: whole cycles of 20 Hz
        sum += std::pow(10.0, t[i] / 10.0);

    return 10.0 * std::log10(sum / 100.0);
}

/** Spectrum powers at whole-cycle frequencies of the last n samples of a steady signal. */
struct Spectrum
{
    std::vector<double> signal;
    double total = 0.0;

    double at(int cycles) const
    {
        double re = 0.0, im = 0.0;
        const auto n = signal.size();

        for (std::size_t i = 0; i < n; ++i)
        {
            const double w = 2.0 * pi * std::fmod(static_cast<double>(cycles) * static_cast<double>(i), static_cast<double>(n)) / static_cast<double>(n);
            re += signal[i] * std::cos(w);
            im += signal[i] * std::sin(w);
        }

        return 2.0 * (re * re + im * im) / (static_cast<double>(n) * static_cast<double>(n));
    }
};

/** One second long, so a tone at a whole number of Hz has whole cycles and cycles = Hz. */
Spectrum steady(const ReferenceSettings& s, const std::function<double(double)>& signal)
{
    constexpr int rate = 48000;
    ReferenceLeveler model(s, rate);
    Spectrum r;

    for (int n = 0; n < 4 * rate; ++n)
    {
        const double y = model.process(signal(static_cast<double>(n % rate) / rate));

        if (n >= 3 * rate)
        {
            r.signal.push_back(y);
            r.total += y * y / rate;
        }
    }

    return r;
}

double dbRatio(double a, double b) { return 10.0 * std::log10(std::max(a, 1e-30) / b); }

struct Report
{
    std::vector<std::function<std::string()>> jobs;

    void add(std::function<std::string()> job) { jobs.push_back(std::move(job)); }

    std::string run()
    {
        std::vector<std::string> out(jobs.size());
        std::vector<std::thread> pool;
        std::atomic<std::size_t> next{0};

        for (unsigned t = 0; t < std::max(2u, std::thread::hardware_concurrency() - 6); ++t)
            pool.emplace_back([&] { for (std::size_t i; (i = next++) < jobs.size();) out[i] = jobs[i](); });

        for (auto& t : pool)
            t.join();

        std::string all;

        for (std::size_t i = 0; i < out.size(); ++i)
            all += (i ? ",\n" : "") + out[i];

        return "[" + all + "]";
    }
};

template <typename... Args>
std::string text(const char* format, Args... args)
{
    char line[512];
    std::snprintf(line, sizeof line, format, args...);
    return line;
}

const char* name(Mode m) { return m == Mode::Limit ? "limit" : "compress"; }
} // namespace

int main(int argc, char** argv)
try
{
    if (argc != 2)
        throw std::runtime_error("usage: leveler-synthetic out.json");

    // Timed first and alone, before the other tests load the machine.
    std::string cpu;

    for (const int factor : {1, 2, 4, 8})
    {
        ReferenceSettings s;
        s.oversampling = factor;
        ReferenceLeveler model(s, 48000.0);
        double sink = 0.0;
        const auto start = std::chrono::steady_clock::now();

        for (int n = 0; n < 96000; ++n)
            sink += model.process(0.3 * std::sin(0.13 * n));

        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        cpu += text("%s{\"oversampling\": %d, \"percent_of_realtime\": %.3f, \"latency\": %d, \"check\": %d}", factor == 1 ? "" : ", ",
                    factor, 100.0 * seconds / 2.0, model.latency(), std::isfinite(sink) ? 1 : 0);
    }

    Report curves, bursts, pairs, history, tones, harmonics, mixes, aliasing, rates;

    for (const Mode mode : {Mode::Compress, Mode::Limit})
    {
        for (const double pr : {2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0})
            for (double level = -60.0; level <= -3.0; level += 3.0)
                curves.add([=] { return text("{\"mode\": \"%s\", \"pr\": %g, \"in\": %g, \"gain\": %.4f}", name(mode), pr, level, settled(loopOnly(pr, mode), 1000.0, level)); });

        for (const double hz : {20., 30., 50., 80., 100., 200., 500., 1000., 2000., 5000., 10000., 15000., 18000.})
            tones.add([=] { return text("{\"mode\": \"%s\", \"hz\": %g, \"gain\": %.4f}", name(mode), hz, settled(loopOnly(6.0, mode), hz, -18.0)); });
    }

    const auto reduction = [](const std::vector<double>& t, double at)
    { return t[std::min(t.size() - 1, static_cast<std::size_t>(at / 0.005))]; };
    constexpr double quiet = -50.0, loud = -15.0;

    for (const double length : {0.001, 0.003, 0.01, 0.03, 0.1, 0.3, 1.0, 3.0, 10.0})
        bursts.add([=]
        {
            const auto t = gainTrace(loopOnly(7.0, Mode::Compress), 48000.0, 1000.0, 1.0 + length + 15.0,
                                     [=](double s) { return s >= 1.0 && s < 1.0 + length ? loud : quiet; });
            const double end = 1.0 + length;
            const auto first = static_cast<std::size_t>(std::ceil(end / 0.005 - 1e-9));
            const double after = t[first];
            std::size_t half = first;

            while (half < t.size() && t[half] < 0.5 * after)
                ++half;

            return text("{\"burst_s\": %g, \"after\": %.3f, \"half_ms\": %.0f, \"left_1s\": %.3f, \"left_3s\": %.3f, \"left_5s\": %.3f, \"left_10s\": %.3f}",
                        length, after, 5.0 * static_cast<double>(half - first), reduction(t, end + 1), reduction(t, end + 3), reduction(t, end + 5), reduction(t, end + 10));
        });

    for (const double gap : {0.02, 0.05, 0.1, 0.3, 1.0, 3.0})
        pairs.add([=]
        {
            const auto t = gainTrace(loopOnly(7.0, Mode::Compress), 48000.0, 1000.0, 2.0 + gap,
                                     [=](double s) { const double u = s - 1.0; return (u >= 0 && u < 0.03) || (u >= 0.03 + gap && u < 0.06 + gap) ? loud : quiet; });
            return text("{\"gap_s\": %g, \"first_10ms\": %.3f, \"second_10ms\": %.3f}", gap, reduction(t, 1.0051), reduction(t, 1.0351 + gap));
        });

    for (const double before : {0.0, 0.1, 1.0, 10.0})
        history.add([=]
        {
            // Loud for this long, 0.5 s quiet, then the same 0.3 s burst: does the past show?
            const auto t = gainTrace(loopOnly(7.0, Mode::Compress), 48000.0, 1000.0, before + 3.0,
                                     [=](double s) { const double u = s - before - 0.5; return s < before || (u >= 0 && u < 0.3) ? loud : quiet; });
            return text("{\"loud_before_s\": %g, \"before_burst\": %.3f, \"left_0.2s_after\": %.3f, \"left_1s_after\": %.3f}", before, reduction(t, before + 0.49), reduction(t, before + 1.0), reduction(t, before + 1.8));
        });

    for (const double pr : {0.0, 5.0, 10.0})
        for (const int hz : {100, 1000})
            for (const double level : {-24.0, -12.0})
                harmonics.add([=]
                {
                    ReferenceSettings s;
                    s.peakReduction = pr;
                    const auto r = steady(s, [=](double t) { return amplitude(level) * std::sin(2.0 * pi * hz * t); });
                    const double f = r.at(hz);
                    return text("{\"pr\": %g, \"hz\": %d, \"in\": %g, \"h2\": %.1f, \"h3\": %.1f, \"h4\": %.1f, \"h5\": %.1f}", pr, hz, level,
                                dbRatio(r.at(2 * hz), f), dbRatio(r.at(3 * hz), f), dbRatio(r.at(4 * hz), f), dbRatio(r.at(5 * hz), f));
                });

    for (const double pr : {0.0, 5.0, 10.0})
        mixes.add([=]
        {
            ReferenceSettings s;
            s.peakReduction = pr;
            const double a = amplitude(-15.0);
            const auto smpte = steady(s, [=](double t) { return a * (0.8 * std::sin(2 * pi * 60 * t) + 0.2 * std::sin(2 * pi * 7000 * t)); });
            const auto twin = steady(s, [=](double t) { return 0.5 * a * (std::sin(2 * pi * 14000 * t) + std::sin(2 * pi * 15000 * t)); });
            const double side = smpte.at(6940) + smpte.at(7060) + smpte.at(6880) + smpte.at(7120);
            return text("{\"pr\": %g, \"smpte_60_7000\": %.1f, \"difference_1k\": %.1f, \"third_order_13k_16k\": %.1f}", pr, dbRatio(side, smpte.at(7000)),
                        dbRatio(twin.at(1000), twin.at(14000) + twin.at(15000)), dbRatio(twin.at(13000) + twin.at(16000), twin.at(14000) + twin.at(15000)));
        });

    for (const int factor : {1, 2, 4, 8})
        for (const int hz : {5003, 11003, 15013})
            aliasing.add([=]
            {
                ReferenceSettings s;
                s.peakReduction = 10.0;
                s.oversampling = factor;
                auto r = steady(s, [=](double t) { return amplitude(-6.0) * std::sin(2.0 * pi * hz * t); });

                // The gain still drifts a little after seconds, which spreads every tone. A Hann window
                // keeps that within a few Hz, so what aliases can be read at its own frequency.
                for (std::size_t i = 0; i < r.signal.size(); ++i)
                    r.signal[i] *= 1.0 - std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(r.signal.size()));

                const double fundamental = r.at(hz);
                double aliases = 0.0;

                for (int h = 2; h <= 30; ++h) // harmonics above half the sample rate, folded back
                {
                    const int folded = std::abs(h * hz - 48000 * ((h * hz + 24000) / 48000));

                    if (h * hz > 24000 && folded % hz != 0)
                        aliases += r.at(folded);
                }

                return text("{\"oversampling\": %d, \"hz\": %d, \"aliases\": %.1f}", factor, hz, dbRatio(aliases, fundamental));
            });

    for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0})
        rates.add([=]
        {
            const auto burst = [](double s) { return s >= 0.5 && s < 1.0 ? loud : quiet; };
            const auto a = gainTrace(loopOnly(7.0, Mode::Compress), rate, 1000.0, 3.0, burst, 0.010); // whole samples at 44.1 kHz
            const auto b = gainTrace(loopOnly(7.0, Mode::Compress), 384000.0, 1000.0, 3.0, burst, 0.010);
            double worst = 0.0;

            for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
                worst = std::max(worst, std::abs(a[i] - b[i]));

            return text("{\"rate\": %g, \"largest_difference\": %.3f}", rate, worst);
        });

    std::ostringstream all;
    all << "{\"note\": \"model predictions, not hardware measurements\",\n\"cpu\": [" << cpu << "],\n\"static\": " << curves.run()
        << ",\n\"bursts\": " << bursts.run() << ",\n\"pairs\": " << pairs.run() << ",\n\"history\": " << history.run()
        << ",\n\"frequency\": " << tones.run() << ",\n\"harmonics\": " << harmonics.run() << ",\n\"intermodulation\": " << mixes.run()
        << ",\n\"aliasing\": " << aliasing.run() << ",\n\"sample_rates\": " << rates.run() << "}\n";
    std::ofstream(argv[1]) << all.str();
    const auto from = all.str().find("\"bursts\"");
    std::cout << "[" << cpu << "]\n" << all.str().substr(from);
}
catch (const std::exception& e)
{
    std::cerr << "error: " << e.what() << '\n';
    return 1;
}
