// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "dsp/Analysis.h"
#include "dsp/BlockDelay.h"
#include "dsp/ReferenceLeveler.h"
#include "dsp/SlidingDelay.h"
#include "dsp/UnitVariations.h"
#include "dsp/VUMeterBallistics.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

/** The plugin around the reference model (dsp::ReferenceLevelerOf).

    A mono or stereo bus, the same in and out. Stereo is two units side by side with the same settings,
    either joined as the original's link joins them (dsp::ControlPath::setLink) or each on its own. Mono is one
    unit: it hears the mean of left and right and is heard on both sides, whatever Stereo says. Bypass stays stereo.

    Units: each instance draws two of dsp::UnitVariations' 25 units when it is made, one per channel, and saves their numbers
    with its state. Tolerance scales how far they differ from the fitted model. A mono track and Mono run on the first.

    Moving controls never click: Peak Reduction, Gain, Mode, Stereo and Mono ramp over rampSeconds, and bypass
    fades to the input, delayed by the reported latency, while the model keeps running. Before the first block after
    prepareToPlay() or reset() there is nothing to glide from: it starts at the values of that moment.

    Oversampling: every factor within maxProcessingRate is built in prepareToPlay(). A new choice waits
    while the transport plays, during an offline render, and in a host without a transport, which is asked
    for a restart instead. With the transport stopped it is made while sound goes on, since an input may be
    monitored live (see Handoff). Once the host has stopped calling, the message thread leaves a note, and
    the next block starts on the new engine. The gain reduction carries on either way, and the new latency
    is reported from the message thread. An offline render runs on one engine from start to end, the one whose
    latency the host knows.

    Only the audio thread touches the engines after prepareToPlay(), so neither side ever waits. */
class EburklangLevelerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    EburklangLevelerProcessor();
    ~EburklangLevelerProcessor() override;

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
        Parameters it doesn't mention go to their defaults, except Tolerance, which goes to 0: such a project was made before
        there were units, and opens as it sounded. Without valid unit numbers the instance keeps its own. */
    bool restoreState(const void* data, int size);

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return state; }

    /** This instance's two units (0 to 24 each). Any thread. */
    eburklangleveler::dsp::UnitPair getUnits() const noexcept;

    /** Changes both units for two others, at random. Message thread; the sound moves over in 2 x unitRampSeconds. For a copied
        plugin, which arrives with the original's units. */
    void redrawUnits();
    static constexpr double unitRampSeconds = 0.05;

    /** Largest gain reduction over the last block, dB, >= 0. */
    float getGainReductionDb() const noexcept { return gainReductionDb.load(std::memory_order_acquire); }

    /** What the meter shows, with a VU meter's own movement: dB below no reduction (<= 0), and the
        output in dBFS. The channel with the most of it. */
    float getGainReductionReading() const noexcept { return gainReading.load(std::memory_order_acquire); }
    float getOutputReading() const noexcept { return outputReading.load(std::memory_order_acquire); }

    /** For the analysis panel. The history always runs; the harmonics only while they are wanted, since they cost
        processor time. */
    const eburklangleveler::dsp::ScopeRing& getScope() const noexcept { return scope; }
    const eburklangleveler::dsp::GainReductionHistory& getHistory() const noexcept { return history; }
    void setHarmonicsWanted(bool wanted) noexcept { harmonicsWanted.store(wanted); }
    bool areHarmonicsWanted() const noexcept { return harmonicsWanted.load(); }
    double getPreparedRate() const noexcept { return preparedRate.load(); }

    /** The analysis drawer's state while the plugin is loaded, so that a reopened interface looks as it was left. Not saved. */
    std::atomic<bool> drawerOpen{false};
    std::atomic<int> drawerPage{0}; ///< 0 harmonics, 1 gain reduction

    static constexpr int maxChunkSize = 512;
    static constexpr double rampSeconds = 0.02;
    static constexpr double maxProcessingRate = 384000.0;
    static constexpr int numEngines = 4; ///< 1x (only at base rates of 352.8 kHz and up), 2x, 4x, 8x

    /** Root tag of the saved state. */
    // The plugin's former name, FINAL: every saved project has it (docs/BRAND_MIGRATION.md).
    static constexpr auto stateType = "LustreLevelerState";

    /** The engine (0...3: factor 1, 2, 4, 8) for an oversampling choice at a base rate. */
    static int engineFor(double sampleRate, int choice) noexcept;

    /** The engine that is heard, or that the next block will start on. */
    int getActiveEngine() const noexcept;
    bool isOversamplingPending() const noexcept;

    /** What the interface says about the oversampling. Factors: 1, 2, 4 or 8. */
    struct OversamplingStatus
    {
        enum class Waiting
        {
            Nothing,
            Playback, ///< until the transport stops
            Restart,  ///< until a host without a transport restarts the plugin
            Render,   ///< until an offline render is over
            Handoff   ///< a moment
        };
        int requested = 4, allowed = 4, running = 4; ///< allowed: what the sample rate leaves of the request
        double sampleRate = 0.0;                     ///< 0: not prepared yet
        Waiting waiting = Waiting::Nothing;
    };
    OversamplingStatus getOversamplingStatus() const noexcept;

    /** From the change of a setting to the end of the handoff, with a stopped transport: at most this. */
    static constexpr double warmSeconds = 0.2, fadeSeconds = 0.02, slideSeconds = 0.1;

    /** Message thread, ticksPerSecond times a second; public for the tests. */
    void updateFromMessageThread();
    static constexpr int ticksPerSecond = 20;

private:
    using Pair = eburklangleveler::dsp::Pair;
    using Engine = eburklangleveler::dsp::StereoReferenceLeveler;

    static constexpr std::size_t maxChunk = static_cast<std::size_t>(maxChunkSize);
    using Block = std::array<std::array<float, maxChunk>, 2>;

    /** The moving controls, sample by sample. A copy lets a second engine follow the same moves. */
    struct Controls
    {
        juce::SmoothedValue<double> sidechainGain, audioGain, limitOhms, link, mono;

        /** Tolerance, 0 to 1. To change the units it goes to 0, where all are the same, and back. */
        juce::SmoothedValue<double> spread;
        juce::SmoothedValue<float> bypassAmount;
    };

    /** Changing engines while sound goes on:
        1. warmSeconds: the next engine starts from the present gain reduction and runs along unheard, so
           its filters fill. If it is the later one, the present one's output slides back by the difference.
        2. The next engine takes over the photocell's state, and the two, now in step, crossfade.
        3. If the next engine is the earlier one, its output, held back until now, slides forward.
        Every stage is counted in samples, so block sizes make no difference. */
    struct Handoff
    {
        int next = -1; ///< -1: none
        int position = 0, warm = 1, fade = 1, slide = 1;
        double later = 0.0; ///< the next engine's latency less the present one's

        bool active() const noexcept { return next >= 0; }
        bool both() const noexcept { return position < warm + fade; }
        int end() const noexcept { return warm + fade + (later < 0.0 ? slide : 0); }
        int untilNextStage() const noexcept
        {
            return (position < warm ? warm : position < warm + fade ? warm + fade : end()) - position;
        }
    };

    void timerCallback() override { updateFromMessageThread(); }
    int idleTicksToCommit() const noexcept;
    void setTargets() noexcept;
    void applyControls(int index) noexcept;
    void applyUnits(int index, double spread) noexcept;
    void settleUnits() noexcept; ///< at once to the wanted units and Tolerance
    void startHandoff(int target) noexcept;
    void changeAtOnce(int target) noexcept;
    void advanceHandoff(int numSamples) noexcept;
    int engineTold() const noexcept; ///< the engine with the latency the host was last told
    void tellLatency(int samples);
    void resetEverything() noexcept;
    void restMeters() noexcept;
    void process(juce::AudioBuffer<float>& buffer, bool bypassed) noexcept;
    void processChunk(float* const* channels, int numChannels, int numSamples) noexcept;

    /** One engine's output with the bypass's fade; in and out may be the same. */
    void render(int index, const float* const* in, float* const* out, int numChannels, int numSamples, Controls&,
                Block* gainsOut) noexcept;
    eburklangleveler::dsp::CleanTwin* twinFor(int index) noexcept;
    Engine& engine(int index) noexcept { return *engines[static_cast<std::size_t>(index)]; }
    int wantedEngine() const noexcept;

    juce::AudioProcessorValueTreeState state;
    std::atomic<float>*peakReductionValue = nullptr, *gainValue = nullptr, *modeValue = nullptr, *stereoValue = nullptr,
                      *oversamplingValue = nullptr, *monoValue = nullptr, *toleranceValue = nullptr;

    /** Held in UnitPool. One number, so that both units change together: first + 256 second. */
    std::atomic<int> unitPair{0};
    void setUnits(eburklangleveler::dsp::UnitPair) noexcept;
    eburklangleveler::dsp::UnitPair units; ///< audio side: the ones that are heard

    std::array<std::optional<Engine>, numEngines> engines;
    int current = 2;
    double baseRate = 0.0;

    Controls controls;
    Handoff handoff;
    float lastPeakReduction = -1.0f; ///< the dial position controls.sidechainGain was worked out for
    bool firstBlock = true; ///< no sound yet since prepareToPlay() or a reset

    std::array<eburklangleveler::dsp::BlockDelay, 2> dryDelay;
    std::array<eburklangleveler::dsp::SlidingDelay, 2> presentSlide, nextSlide;
    Block dry{}, gains{}, other{};
    std::array<eburklangleveler::dsp::VUMeterBallistics, 2> gainNeedle, outputNeedle;

    std::array<std::optional<eburklangleveler::dsp::CleanTwin>, numEngines> twins;
    int twinRunning = -1; ///< the engine whose twin has run up to now
    std::atomic<bool> harmonicsWanted{false};
    eburklangleveler::dsp::ScopeRing scope;
    eburklangleveler::dsp::GainReductionHistory history;
    std::array<float, maxChunk> inputPeaks{};

    std::atomic<float> gainReductionDb{0.0f}, gainReading{0.0f}, outputReading{-120.0f};

    /** Held by prepareToPlay(), against hosts that process meanwhile although they mustn't; processing only
        tries it. Nothing else takes it. */
    juce::SpinLock engineLock;

    /** The message thread's note for the next block, if no block has come since `calls`: (calls << 8) +
        engine + 1. 0: none. */
    static juce::uint64 idleNote(juce::uint32 calls, int target) noexcept
    {
        return (static_cast<juce::uint64>(calls) << 8) + static_cast<juce::uint64>(target) + 1;
    }
    std::atomic<juce::uint64> idleChange{0};
    std::atomic<double> preparedRate{0.0}, longestBlockSeconds{0.0};
    std::atomic<int> activeEngine{2};
    std::array<std::atomic<int>, numEngines> latencies{};
    std::atomic<int> toldLatency{0};
    std::atomic<juce::uint32> processCalls{0}, callsAtPrepare{0};
    std::atomic<bool> lastBlockRunning{false}, hostHasTransport{true}, resetPending{false};
    juce::uint32 lastProcessCalls = 0;
    int idleTicks = 0, restartRequestedFor = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EburklangLevelerProcessor)
};

// With less alignment a Pair crashes on Windows.
static_assert(alignof(EburklangLevelerProcessor) >= alignof(eburklangleveler::dsp::Pair));
