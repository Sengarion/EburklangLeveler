// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// What the analysis panel shows, and how it gets from the audio thread to the interface. Display only: nothing here
// reaches the output. No JUCE in Source/dsp/. ScopeRing and GainReductionHistory come from Eburklang Opto.
//
// Both rings have a fixed size, allocated on construction (never on the audio thread). The audio thread writes the
// values (relaxed atomics) and then publishes its write position (release); the interface reads the position (acquire)
// and copies the newest values. A read that overlaps a write at the ring's edge may mix old and new values, never torn ones.

#include "FittedConstants.h"
#include "OutputResponse.h"
#include "Oversampler.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <vector>

namespace eburklangleveler::dsp
{
/** The same signal through a circuit that adds no harmonics, and the difference to the real one.

    Two things add harmonics here: the output amplifier's valves, and the photocell, whose conductance follows the
    light within each cycle, so that the gain ripples. The twin has a straight amplifier, and the gain reduction
    averaged over smoothSeconds (a triangle; the signals wait for its middle). So it is reduced as much as the real
    one, without the ripple. (A ripple at twice a tone's frequency changes the tone itself as much as it makes third
    harmonic, so some of what is added lies at the tone.) What changes faster than that counts as added: harmonics, and for a moment the sudden
    start of a reduction. Under 40 Hz (a ripple under 2 / smoothSeconds) the twin follows the ripple partly, and
    the lowest notes show fewer harmonics than they have. */
class alignas(Pair) CleanTwin
{
public:
    static constexpr double smoothSeconds = 0.025;

    CleanTwin(int factor, double sampleRate)
        : down(factor), length(static_cast<std::size_t>(std::max(2L, std::lround(0.5 * smoothSeconds * sampleRate * factor)))),
          gains(length), means(length), straight(length), real(length)
    {
        response.prepare(FittedConstants::output(), sampleRate * factor);
        reset(splat<Pair>(1.0));
    }

    /** Starts from silence at this gain. */
    void reset(Pair gain) noexcept
    {
        std::fill(gains.begin(), gains.end(), gain);
        std::fill(means.begin(), means.end(), gain);
        std::fill(straight.begin(), straight.end(), Pair{});
        std::fill(real.begin(), real.end(), Pair{});
        gainSum = meanSum = gain * static_cast<double>(length);
        response.reset();
        down.reset();
        at = 0;
        waiting = 0;
    }

    /** One sample at the higher rate: the signal before the gain reduction (with the audio gain), the attenuator's
        gain, and what the circuit made of them. */
    void take(Pair before, Pair gain, Pair after) noexcept
    {
        gainSum += gain - gains[at];
        gains[at] = gain;
        const Pair mean = gainSum * (1.0 / static_cast<double>(length));
        meanSum += mean - means[at];
        means[at] = mean;
        const Pair smooth = meanSum * (1.0 / static_cast<double>(length));
        straight[at] = before;
        real[at] = after;
        at = at + 1 == length ? 0 : at + 1; // now the oldest: length - 1 samples old, the triangle's middle

        const Pair clean = response.process(straight[at] * smooth, smooth);
        const Pair added = real[at] - clean;
        made[waiting++ % made.size()] = Pair{0.5 * (clean[0] + clean[1]), 0.5 * (added[0] + added[1])};
    }

    /** Once per sample at the base rate, after its take()s: {clean, added}, both channels' mean. */
    Pair finish() noexcept
    {
        waiting = 0;
        const Pair result = down.process(Pair{}, [this](Pair) { return made[waiting++ % made.size()]; });
        waiting = 0;
        return result;
    }

private:
    Oversampler<Pair> down;
    OutputResponse<Pair> response;
    std::size_t length, at = 0, waiting = 0;
    std::vector<Pair> gains, means, straight, real;
    alignas(Pair) std::array<Pair, 8> made{}; // alignas: as in ReferenceLeveler.h, for Microsoft's library
    Pair gainSum{}, meanSum{};
};

/** The harmonics view's samples, mono, at the base rate: the clean signal and what the circuit adds (CleanTwin). */
class ScopeRing
{
public:
    static constexpr int size = 1 << 16;

    ScopeRing() : clean(size), added(size) {}

    /** Audio thread: one sample pair. Visible to readers after publish(). */
    void push(float cleanSample, float add) noexcept
    {
        clean[static_cast<std::size_t>(position)].store(cleanSample, std::memory_order_relaxed);
        added[static_cast<std::size_t>(position)].store(add, std::memory_order_relaxed);
        position = (position + 1) & (size - 1);
    }

    void publish() noexcept { published.store(position, std::memory_order_release); }

    /** Audio thread, while nothing reads: silence. */
    void clear() noexcept
    {
        for (std::size_t i = 0; i < static_cast<std::size_t>(size); ++i)
        {
            clean[i].store(0.0f, std::memory_order_relaxed);
            added[i].store(0.0f, std::memory_order_relaxed);
        }

        publish();
    }

    /** Any thread: the newest n samples of both, oldest first. Returns n, or 0 if n is out of
        range. */
    int readLatest(float* cleanOut, float* add, int n) const noexcept
    {
        if (n <= 0 || n > size)
            return 0;

        const int end = published.load(std::memory_order_acquire);

        for (int i = 0; i < n; ++i)
        {
            const auto j = static_cast<std::size_t>((end - n + i + size) & (size - 1));
            cleanOut[i] = clean[j].load(std::memory_order_relaxed);
            add[i] = added[j].load(std::memory_order_relaxed);
        }

        return n;
    }

private:
    std::vector<std::atomic<float>> clean, added;
    std::atomic<int> published{0};
    int position = 0; ///< audio thread only
};

/** The gain reduction view's history: per segment of about segmentSeconds, the largest gain
    reduction of each compressor channel and the input's peak. */
class GainReductionHistory
{
public:
    static constexpr int size = 4096; ///< 20 s of segments
    static constexpr double segmentSeconds = 0.005;

    struct Entry
    {
        float grDb[2]{};       ///< >= 0
        float inputPeak = 0.0f; ///< linear, full scale = 1
    };

    GainReductionHistory() : grDb0(size), grDb1(size), peak(size) {}

    /** Message thread (prepareToPlay): the segment length at this rate; clears the history. */
    void prepare(double sampleRate) noexcept
    {
        segmentLength = std::max(1, static_cast<int>(std::lround(segmentSeconds * sampleRate)));
        actualSegmentSeconds.store(static_cast<double>(segmentLength) / sampleRate,
                                   std::memory_order_relaxed);

        for (std::size_t i = 0; i < static_cast<std::size_t>(size); ++i)
        {
            grDb0[i].store(0.0f, std::memory_order_relaxed);
            grDb1[i].store(0.0f, std::memory_order_relaxed);
            peak[i].store(0.0f, std::memory_order_relaxed);
        }

        position = 0;
        count = 0;
        minGain[0] = minGain[1] = 1.0;
        maxPeak = 0.0;
        published.store(0, std::memory_order_release);
        written.store(0, std::memory_order_release);
    }

    /** Audio thread, per base-rate sample: the two channels' gains (linear, <= 1) and the
        input's peak magnitude. A segment is stored when it is complete. */
    void push(double gain0, double gain1, double inputMagnitude) noexcept
    {
        minGain[0] = std::min(minGain[0], gain0);
        minGain[1] = std::min(minGain[1], gain1);
        maxPeak = std::max(maxPeak, inputMagnitude);

        if (++count < segmentLength)
            return;

        const auto j = static_cast<std::size_t>(position);
        grDb0[j].store(toGrDb(minGain[0]), std::memory_order_relaxed);
        grDb1[j].store(toGrDb(minGain[1]), std::memory_order_relaxed);
        peak[j].store(static_cast<float>(maxPeak), std::memory_order_relaxed);
        position = (position + 1) & (size - 1);
        count = 0;
        minGain[0] = minGain[1] = 1.0;
        maxPeak = 0.0;
        written.store(written.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    /** Audio thread, once per block: makes the stored segments visible. */
    void publish() noexcept { published.store(position, std::memory_order_release); }

    /** Any thread: the newest n segments, oldest first. Returns n, or 0 if n is out of range. */
    int readLatest(Entry* out, int n) const noexcept
    {
        if (n <= 0 || n > size)
            return 0;

        const int end = published.load(std::memory_order_acquire);

        for (int i = 0; i < n; ++i)
        {
            const auto j = static_cast<std::size_t>((end - n + i + size) & (size - 1));
            out[i].grDb[0] = grDb0[j].load(std::memory_order_relaxed);
            out[i].grDb[1] = grDb1[j].load(std::memory_order_relaxed);
            out[i].inputPeak = peak[j].load(std::memory_order_relaxed);
        }

        return n;
    }

    /** Segments stored since prepare() (for tests and to see whether audio runs). */
    long long getWritten() const noexcept { return written.load(std::memory_order_relaxed); }

    /** The segment length in seconds at the prepared rate (a whole number of samples). */
    double getSegmentSeconds() const noexcept
    {
        return actualSegmentSeconds.load(std::memory_order_relaxed);
    }

private:
    static float toGrDb(double gain) noexcept
    {
        return gain >= 1.0 ? 0.0f
                           : static_cast<float>(-20.0 * std::log10(std::max(gain, 1.0e-6)));
    }

    std::vector<std::atomic<float>> grDb0, grDb1, peak;
    std::atomic<int> published{0};
    std::atomic<long long> written{0};
    std::atomic<double> actualSegmentSeconds{segmentSeconds};

    // Audio thread only.
    int position = 0;
    int count = 0;
    int segmentLength = 240;
    std::array<double, 2> minGain{1.0, 1.0};
    double maxPeak = 0.0;
};
} // namespace eburklangleveler::dsp
