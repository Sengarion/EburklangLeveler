// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// A whole-sample delay for blocks, one channel. The past stays in one piece in front of the block,
// so writing and each reading are one or two copies. No JUCE in Source/dsp/.

#include <algorithm>
#include <cstddef>
#include <vector>

namespace eburklangleveler::dsp
{
class BlockDelay
{
public:
    /** Allocates. */
    void prepare(int maxDelay, int maxBlock)
    {
        past = static_cast<std::size_t>(std::max(0, maxDelay));
        line.assign(past + static_cast<std::size_t>(maxBlock), 0.0f);
        block = 0;
    }

    void reset() noexcept { std::fill(line.begin(), line.end(), 0.0f); }

    /** Takes the next n (at most maxBlock) samples. */
    void write(const float* in, int n) noexcept
    {
        std::copy(line.begin() + block, line.begin() + block + static_cast<std::ptrdiff_t>(past), line.begin());
        block = n;
        std::copy(in, in + n, line.begin() + static_cast<std::ptrdiff_t>(past));
    }

    /** The block last written, 0...maxDelay samples late; as often and as differently late as wanted. */
    void read(float* out, int delay) const noexcept
    {
        const auto from = line.begin() + static_cast<std::ptrdiff_t>(past) -
                          std::clamp<std::ptrdiff_t>(delay, 0, static_cast<std::ptrdiff_t>(past));
        std::copy(from, from + block, out);
    }

private:
    std::vector<float> line; ///< the last `past` samples, then the block
    std::size_t past = 0;
    std::ptrdiff_t block = 0;
};
} // namespace eburklangleveler::dsp
