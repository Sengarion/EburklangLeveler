// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "dsp/BlockDelay.h"
#include "dsp/ReferenceLeveler.h"
#include "dsp/VUMeterBallistics.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

/** The plugin around the reference model (dsp::ReferenceLevelerOf).

    A mono or stereo bus, the same in and out. Stereo is two units side by side with the same settings,
    either joined as the original's link joins them (dsp::ControlPath::setLink) or each on its own.

    Moving controls never click: Peak Reduction, Gain, Mode and Stereo ramp over rampSeconds, and bypass
    fades to the input, delayed by the reported latency, while the model keeps running.

    Oversampling: every factor within maxProcessingRate is built in prepareToPlay(). A new choice waits
    while audio is running (a playing transport, an offline render, or a host without a transport)
    and is made when it isn't: at the start of a block while the transport is stopped, or on the
    message thread once the host has stopped calling. The gain reduction carries on, and the new latency is
    reported from the message thread. A host without a transport is asked for a restart instead. */
class LustreLevelerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    LustreLevelerProcessor();
    ~LustreLevelerProcessor() override;

    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destination) override;
    void setStateInformation(const void* data, int size) override { restoreState(data, size); }

    /** False, with everything left as it was, if the data isn't a complete state of this plugin.
        Parameters it doesn't mention go to their defaults. */
    bool restoreState(const void* data, int size);

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return state; }

    /** Largest gain reduction over the last block, dB, >= 0. */
    float getGainReductionDb() const noexcept { return gainReductionDb.load(std::memory_order_acquire); }

    /** What the meter shows, with a VU meter's own movement: dB below no reduction (<= 0), and the
        output in dBFS. The channel with the most of it. */
    float getGainReductionReading() const noexcept { return gainReading.load(std::memory_order_acquire); }
    float getOutputReading() const noexcept { return outputReading.load(std::memory_order_acquire); }

    static constexpr int maxChunkSize = 512;
    static constexpr double rampSeconds = 0.02;
    static constexpr double maxProcessingRate = 384000.0;
    static constexpr int numEngines = 4; ///< 1x (only at base rates of 352.8 kHz and up), 2x, 4x, 8x

    /** Root tag of the saved state. */
    static constexpr auto stateType = "LustreLevelerState";

    /** The engine (0...3: factor 1, 2, 4, 8) for an oversampling choice at a base rate. */
    static int engineFor(double sampleRate, int choice) noexcept;

    int getActiveEngine() const noexcept { return activeEngine.load(); }
    bool isOversamplingPending() const noexcept;

    /** Message thread, ticksPerSecond times a second; public for the tests. */
    void updateFromMessageThread();
    static constexpr int ticksPerSecond = 20;

private:
    using Pair = lustreleveler::dsp::Pair;
    using Engine = lustreleveler::dsp::StereoReferenceLeveler;

    void timerCallback() override { updateFromMessageThread(); }
    int idleTicksToCommit() const noexcept;
    void setTargets() noexcept;
    void applyControls() noexcept;
    void commitOversampling() noexcept;
    void resetEverything() noexcept;
    void process(juce::AudioBuffer<float>& buffer, bool bypassed) noexcept;
    void processChunk(float* const* channels, int numChannels, int numSamples) noexcept;
    Engine& engine() noexcept { return *engines[static_cast<std::size_t>(current)]; }

    juce::AudioProcessorValueTreeState state;
    std::atomic<float>*peakReductionValue = nullptr, *gainValue = nullptr, *modeValue = nullptr, *stereoValue = nullptr,
                      *oversamplingValue = nullptr;

    std::array<std::optional<Engine>, numEngines> engines;
    int current = 2;
    double baseRate = 0.0;

    juce::SmoothedValue<double> sidechainGain, audioGain, limitOhms, link;
    juce::SmoothedValue<float> bypassAmount;
    float lastPeakReduction = -1.0f; ///< the dial position sidechainGain was worked out for
    bool firstBlock = true;

    std::array<lustreleveler::dsp::BlockDelay, 2> dryDelay;
    std::array<std::array<float, maxChunkSize>, 2> dry{}, gains{};
    std::array<lustreleveler::dsp::VUMeterBallistics, 2> gainNeedle, outputNeedle;

    std::atomic<float> gainReductionDb{0.0f}, gainReading{0.0f}, outputReading{-120.0f};

    /** Held by every process call (which only tries, and never waits) and by the message thread while it
        changes the oversampling for a host that has stopped calling. */
    juce::SpinLock engineLock;
    std::atomic<double> preparedRate{0.0}, longestBlockSeconds{0.0};
    std::atomic<int> activeEngine{2}, latencyToReport{0};
    std::atomic<juce::uint32> processCalls{0};
    std::atomic<bool> lastBlockRunning{false}, hostHasTransport{true}, resetPending{false};
    juce::uint32 lastProcessCalls = 0;
    int idleTicks = 0, restartRequestedFor = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LustreLevelerProcessor)
};

// With less alignment a Pair crashes on Windows.
static_assert(alignof(LustreLevelerProcessor) >= alignof(lustreleveler::dsp::Pair));
