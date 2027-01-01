// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Compiled twice by compare_versions.py, once per version, each time with that version's Source folder and with NAMESPACE
// renamed to SIDE, so that both fit into one program. Once more with MAIN for the part that compares.

#include <cstdint>
#include <vector>

struct Job
{
    double rate;
    int factor;
    bool limit, linked;
    double peakReduction, gainDb;
};

/** The input, the same for both: beats, a rising tone, a high tone and noise, different on the two channels. Peaks near full scale. */
std::vector<double> makeInput(double rate, int frames);

#ifndef MAIN

#include "dsp/ReferenceLeveler.h"

void SIDE(const Job& job, const std::vector<double>& in, std::vector<double>& out)
{
    using namespace NAMESPACE::dsp;
    ReferenceSettings s;
    s.peakReduction = job.peakReduction;
    s.gainDb = job.gainDb;
    s.mode = job.limit ? Mode::Limit : Mode::Compress;
    s.oversampling = job.factor;
    s.linked = job.linked;
    StereoReferenceLeveler model(s, job.rate);
#ifdef HAS_UNITS // Tolerance 0, whatever the units
    model.setUnits(unitCharacter(3, 0.0), unitCharacter(17, 0.0));
#endif

    for (std::size_t i = 0; i < in.size(); i += 2)
    {
        const auto y = model.process(Pair{in[i], in[i + 1]});
        out[i] = y[0];
        out[i + 1] = y[1];
    }
}

#else

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <numbers>
#include <thread>

void before(const Job&, const std::vector<double>&, std::vector<double>&);
void after(const Job&, const std::vector<double>&, std::vector<double>&);

std::vector<double> makeInput(double rate, int frames)
{
    std::vector<double> in(2 * static_cast<std::size_t>(frames));
    std::uint64_t random = 88172645463325252ull;
    const auto noise = [&random]
    {
        random ^= random << 13;
        random ^= random >> 7;
        random ^= random << 17;
        return static_cast<double>(random >> 11) / 4503599627370496.0 - 1.0;
    };

    for (int n = 0; n < frames; ++n)
    {
        const double t = n / rate, beat = std::exp(-8.0 * std::fmod(t, 0.25)), w = 2.0 * std::numbers::pi;
        in[2 * static_cast<std::size_t>(n)] = 0.6 * beat * std::sin(w * 70.0 * t) + 0.2 * std::sin(w * 300.0 * t * (1.0 + t)) + 0.05 * noise();
        in[2 * static_cast<std::size_t>(n) + 1] = 0.3 * beat * std::sin(w * 110.0 * t) + 0.3 * std::sin(w * 3100.0 * t) + 0.05 * noise();
    }

    return in;
}

int main(int argc, char** argv)
{
    const double seconds = argc > 1 ? std::atof(argv[1]) : 1.0;
    std::vector<Job> jobs;
    std::map<double, std::vector<double>> inputs;

    for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0})
    {
        inputs[rate] = makeInput(rate, static_cast<int>(seconds * rate));

        for (const int factor : {2, 4, 8}) // the plugin's choices, up to its limit
            if (rate * factor <= 384000.0)
                for (const bool limit : {false, true})
                    for (const bool linked : {false, true})
                        for (const double dial : {0.0, 3.0, 5.0, 7.0, 10.0})
                            for (const double gain : {0.0, 20.0})
                                jobs.push_back({rate, factor, limit, linked, dial, gain});
    }

    std::atomic<std::size_t> next{0};
    std::mutex lock;
    long long samples = 0, unlike = 0;
    double largest = 0.0, loudest = 0.0;
    const auto work = [&]
    {
        for (std::size_t j = next++; j < jobs.size(); j = next++)
        {
            const auto& in = inputs.at(jobs[j].rate);
            std::vector<double> a(in.size()), b(in.size());
            before(jobs[j], in, a);
            after(jobs[j], in, b);
            long long different = 0;
            double most = 0.0, peak = 0.0;

            for (std::size_t i = 0; i < a.size(); ++i)
            {
                different += std::memcmp(&a[i], &b[i], sizeof(double)) != 0;
                const double d = std::abs(a[i] - b[i]);
                most = std::isfinite(d) ? std::max(most, d) : 1.0e300;
                peak = std::max(peak, std::abs(a[i]));
            }

            const std::scoped_lock guard(lock);
            samples += static_cast<long long>(a.size());
            unlike += different;
            largest = std::max(largest, most);
            loudest = std::max(loudest, peak);
        }
    };
    std::vector<std::thread> threads;

    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() / 2); ++i)
        threads.emplace_back(work);

    for (auto& thread : threads)
        thread.join();

    std::printf("{\"combinations\": %zu, \"samples_compared\": %lld, \"non_identical_samples\": %lld, \"largest_difference\": %.17g, \"loudest_output\": %.4f}\n",
                jobs.size(), samples, unlike, largest, loudest);
}

#endif
