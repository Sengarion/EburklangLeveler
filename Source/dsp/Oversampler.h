// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// 1x, 2x, 4x or 8x oversampling for the reference model: a cascade of linear-phase half-band filters
// (windowed sinc, Kaiser). Written for clarity and accuracy, not speed; a plugin can use a faster
// one. No JUCE in Source/dsp/.

#include <cmath>
#include <cstddef>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace lustreleveler::dsp
{
/** One half-band FIR, used at the higher rate. */
class HalfBand
{
public:
    /** The first stage works right at the band edge and needs a long filter; later ones don't. */
    explicit HalfBand(int halfLength) : taps(static_cast<std::size_t>(2 * halfLength + 1)), line(taps.size())
    {
        const auto bessel = [](double x)
        {
            double sum = 1.0, term = 1.0;

            for (int k = 1; k < 40; ++k)
                sum += term *= (0.5 * x / k) * (0.5 * x / k);

            return sum;
        };
        constexpr double beta = 10.0; // about 100 dB of rejection
        double total = 0.0;

        for (int i = -halfLength; i <= halfLength; ++i)
        {
            const double t = 0.5 * std::numbers::pi * i;
            const double r = static_cast<double>(i) / (halfLength + 1);
            total += taps[static_cast<std::size_t>(i + halfLength)] =
                (i == 0 ? 0.5 : 0.5 * std::sin(t) / t) * bessel(beta * std::sqrt(1.0 - r * r)) / bessel(beta);
        }

        for (auto& t : taps)
            t /= total;
    }

    double process(double in) noexcept
    {
        line[at] = in;
        double sum = 0.0;

        for (std::size_t k = 0, i = at; k < taps.size(); ++k, i = i == 0 ? line.size() - 1 : i - 1)
            sum += taps[k] * line[i];

        at = at + 1 == line.size() ? 0 : at + 1;
        return sum;
    }

    void reset() noexcept { line.assign(line.size(), 0.0); at = 0; }
    int delay() const noexcept { return static_cast<int>(taps.size() / 2); }

private:
    std::vector<double> taps, line;
    std::size_t at = 0;
};

class Oversampler
{
public:
    explicit Oversampler(int newFactor) : factor(newFactor)
    {
        if (factor != 1 && factor != 2 && factor != 4 && factor != 8)
            throw std::invalid_argument("oversampling must be 1, 2, 4 or 8");

        for (int f = 2; f <= factor; f *= 2)
        {
            const int length = f == 2 ? 96 : 24;
            up.emplace_back(length);
            down.emplace_back(length);
        }
    }

    /** Runs one input sample through work(sample) at the higher rate and returns one output sample. */
    template <typename Work>
    double process(double in, Work&& work) noexcept
    {
        return stage(0, in, work);
    }

    void reset() noexcept
    {
        for (auto* set : {&up, &down})
            for (auto& f : *set)
                f.reset();
    }

    /** Whole input samples from input to output. Both filters of a stage delay by the same amount, and
        the lengths are chosen so the sum is a whole number at the input's rate. */
    int latency() const noexcept
    {
        int total = 0;

        for (std::size_t s = 0; s < up.size(); ++s)
            total += (up[s].delay() + down[s].delay()) >> (s + 1);

        return total;
    }

    int getFactor() const noexcept { return factor; }

private:
    template <typename Work>
    double stage(std::size_t s, double in, Work& work) noexcept
    {
        if (s == up.size())
            return work(in);

        const double a = stage(s + 1, 2.0 * up[s].process(in), work);
        const double b = stage(s + 1, 2.0 * up[s].process(0.0), work);
        const double out = down[s].process(a);
        down[s].process(b);
        return out;
    }

    int factor;
    std::vector<HalfBand> up, down;
};
} // namespace lustreleveler::dsp
