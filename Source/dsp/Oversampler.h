// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// 1x, 2x, 4x or 8x oversampling: a cascade of linear-phase half-band filters (windowed sinc, Kaiser).
// Every other tap of a half-band filter is zero except the middle one, half of the samples going up
// are zero, and half of those coming down are thrown away. Only the work that is left is done, on
// eight samples at a time. No JUCE in Source/dsp/.

#include "Lanes.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace eburklangleveler::dsp
{
/** The part of a half-band filter that takes work: its odd taps, as many as halfLength. T is double,
    or Pair for both channels at once. */
template <typename T = double>
class HalfBand
{
public:
    /** The first stage works right at the band edge and needs a long filter; later ones don't.
        halfLength, a multiple of 8, is the delay in samples at the higher rate. */
    explicit HalfBand(int halfLength)
        : length(static_cast<std::size_t>(halfLength)), taps(length), line(2 * length)
    {
        if (halfLength < 8 || halfLength % 8 != 0)
            throw std::invalid_argument("a half-band filter's half length is a multiple of 8");

        const auto bessel = [](double x)
        {
            double sum = 1.0, term = 1.0;

            for (int k = 1; k < 40; ++k)
                sum += term *= (0.5 * x / k) * (0.5 * x / k);

            return sum;
        };
        constexpr double beta = 10.0; // about 100 dB of rejection
        double total = 0.5;

        for (std::size_t k = 0; k < length; ++k)
        {
            const int i = 2 * static_cast<int>(k) + 1 - halfLength; // from the middle tap
            const double t = 0.5 * std::numbers::pi * i;
            const double r = static_cast<double>(i) / (halfLength + 1);
            total += taps[k] = 0.5 * std::sin(t) / t * bessel(beta * std::sqrt(1.0 - r * r)) / bessel(beta);
        }

        for (auto& t : taps)
            t /= total;

        line.assign(line.size(), T{});

        middle = 0.5 / total;
    }

    /** Takes one sample at the lower rate. */
    void push(T in) noexcept
    {
        at = at == 0 ? length - 1 : at - 1;
        line[at] = line[at + length] = in; // twice, so the newest `length` samples lie in one piece
    }

    /** The odd taps over the newest samples. */
    T odd() const noexcept
    {
        if constexpr (std::is_same_v<T, double>)
        {
            Lanes sum{};

            for (std::size_t k = 0; k < length; k += laneCount)
            {
                Lanes a, b;
                std::memcpy(&a, &taps[k], sizeof a);
                std::memcpy(&b, &line[at + k], sizeof b);
                sum += a * b;
            }

            return ((sum[0] + sum[1]) + (sum[2] + sum[3])) + ((sum[4] + sum[5]) + (sum[6] + sum[7]));
        }
        else
        {
            T sum[4]{};

            for (std::size_t k = 0; k < length; k += 4)
                for (std::size_t j = 0; j < 4; ++j)
                    sum[j] += taps[k + j] * line[at + k + j];

            return (sum[0] + sum[1]) + (sum[2] + sum[3]);
        }
    }

    /** The middle tap: the sample from `age` pushes ago. */
    T centre(std::size_t age) const noexcept { return middle * line[at + age]; }

    void reset() noexcept
    {
        line.assign(line.size(), T{});
        at = 0;
    }

    int delay() const noexcept { return static_cast<int>(length); }

private:
    std::size_t length;
    std::vector<double> taps;
    std::vector<T> line;
    double middle = 0.5;
    std::size_t at = 0;
};

template <typename T = double>
class Oversampler
{
public:
    explicit Oversampler(int newFactor) : factor(newFactor)
    {
        if (factor != 1 && factor != 2 && factor != 4 && factor != 8)
            throw std::invalid_argument("oversampling must be 1, 2, 4 or 8");

        for (int f = 2; f <= factor; f *= 2)
            stages.emplace_back(f == 2 ? 96 : 24);
    }

    /** Runs one input sample through work(sample) at the higher rate and returns one output sample. */
    template <typename Work>
    T process(T in, Work&& work) noexcept
    {
        return stage(0, in, work);
    }

    void reset() noexcept
    {
        for (auto& s : stages)
            for (auto* f : {&s.up, &s.downEven, &s.downOdd})
                f->reset();
    }

    /** Whole input samples from input to output. Both filters of a stage delay by the same amount, and
        the lengths are chosen so the sum is a whole number at the input's rate. */
    int latency() const noexcept
    {
        int total = 0;

        for (std::size_t s = 0; s < stages.size(); ++s)
            total += (2 * stages[s].up.delay()) >> (s + 1);

        return total;
    }

    int getFactor() const noexcept { return factor; }

private:
    struct Stage
    {
        explicit Stage(int halfLength)
            : up(halfLength), downEven(halfLength), downOdd(halfLength),
              half(static_cast<std::size_t>(halfLength) / 2)
        {
        }

        HalfBand<T> up, downEven, downOdd;
        std::size_t half; ///< the middle tap's delay, at the lower rate
    };

    template <typename Work>
    T stage(std::size_t index, T in, Work& work) noexcept
    {
        if (index == stages.size())
            return work(in);

        auto& s = stages[index];
        s.up.push(in);
        s.downEven.push(stage(index + 1, 2.0 * s.up.centre(s.half), work));
        const T out = s.downEven.centre(s.half) + s.downOdd.odd();
        s.downOdd.push(stage(index + 1, 2.0 * s.up.odd(), work));
        return out;
    }

    int factor;
    std::vector<Stage> stages;
};
} // namespace eburklangleveler::dsp
