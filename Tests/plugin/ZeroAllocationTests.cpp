// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Processing never allocates. Global operator new is replaced for this executable; it counts only
// while armed, around the process calls.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PluginProcessor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace
{
std::atomic<bool> armed{false};
std::atomic<long> allocations{0};

void* counted(std::size_t size, std::size_t alignment)
{
    if (armed.load(std::memory_order_relaxed))
        allocations.fetch_add(1, std::memory_order_relaxed);

    void* p = nullptr;

    if (alignment <= alignof(std::max_align_t))
        p = std::malloc(size == 0 ? 1 : size);
#ifdef _WIN32
    else
        p = _aligned_malloc(size, alignment);
#else
    else if (posix_memalign(&p, alignment, size) != 0)
        p = nullptr;
#endif

    if (p == nullptr)
        throw std::bad_alloc();

    return p;
}

// Ordinary memory must come from malloc and go to free: Windows' libraries mix those with new and delete.
void releaseAligned(void* p, std::size_t alignment) noexcept
{
#ifdef _WIN32
    if (alignment > alignof(std::max_align_t))
        return _aligned_free(p);
#else
    static_cast<void>(alignment);
#endif
    std::free(p);
}
} // namespace

void* operator new(std::size_t size) { return counted(size, 1); }
void* operator new[](std::size_t size) { return counted(size, 1); }
void* operator new(std::size_t size, std::align_val_t a) { return counted(size, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t size, std::align_val_t a) { return counted(size, static_cast<std::size_t>(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t a) noexcept { releaseAligned(p, static_cast<std::size_t>(a)); }
void operator delete[](void* p, std::align_val_t a) noexcept { releaseAligned(p, static_cast<std::size_t>(a)); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { releaseAligned(p, static_cast<std::size_t>(a)); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { releaseAligned(p, static_cast<std::size_t>(a)); }

TEST_CASE("Processing allocates nothing while every control moves", "[realtime]")
{
    const int blockSize = GENERATE(16, 64, 512, 513, 4096);
    eburklangleveler::test::TestPlayHead transport; // stopped, so the oversampling changes in between
    EburklangLevelerProcessor p;
    p.setPlayHead(&transport);
    p.prepareToPlay(48000.0, blockSize);
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    int changes = 0;

    // Long enough for several changes, each with all its stages.
    for (int block = 0; block < std::max(64, 240000 / blockSize); ++block)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                buffer.setSample(ch, i, 0.25f * std::sin(0.01f * static_cast<float>(i + block)));

        for (auto* parameter : p.getParameters())
            parameter->setValueNotifyingHost(static_cast<float>((block * 7 + parameter->getParameterIndex()) % 11) / 10.0f);

        if (block % 9 == 4)
            p.redrawUnits(); // message thread

        const int before = p.getActiveEngine();
        allocations = 0;
        armed = true;

        if (block == 16)
            p.reset();

        p.setHarmonicsWanted(block / 5 % 2 == 0); // as the interface does, at any moment

        if (block % 3 == 1)
            p.processBlockBypassed(buffer, midi);
        else
            p.processBlock(buffer, midi);

        armed = false;
        REQUIRE(allocations.load() == 0);
        changes += p.getActiveEngine() != before ? 1 : 0;
    }

    CHECK(changes > 4);
}
