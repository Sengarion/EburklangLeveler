// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "PluginProcessor.h"

#include "Parameters.h"
#include "PluginEditor.h"
#include "UnitPool.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace
{
namespace params = eburklangleveler::params;
namespace dsp = eburklangleveler::dsp;

int choiceOf(const std::atomic<float>* value, int count) noexcept
{
    return std::clamp(juce::roundToInt(value->load(std::memory_order_relaxed)), 0, count - 1);
}

float zeroIfNotFinite(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

/** The first channel on both sides, by this much; exactly so at 1. */
dsp::Pair oneUnit(dsp::Pair x, double amount) noexcept
{
    return amount <= 0.0 ? x : dsp::Pair{x[0], amount >= 1.0 ? x[0] : std::lerp(x[1], x[0], amount)};
}

constexpr int oversamplingChoiceCount = 3;

/** The state's own entries for the two units. Saved projects have them: never change. */
constexpr std::array<const char*, 2> unitAttributes{"unitA", "unitB"};

double toleranceOf(const std::atomic<float>* value) noexcept
{
    return std::clamp(static_cast<double>(value->load(std::memory_order_relaxed)) / 100.0, 0.0, 1.0);
}
} // namespace

EburklangLevelerProcessor::EburklangLevelerProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, stateType, params::createParameterLayout())
{
    peakReductionValue = state.getRawParameterValue(params::peakReduction);
    gainValue = state.getRawParameterValue(params::gain);
    modeValue = state.getRawParameterValue(params::mode);
    stereoValue = state.getRawParameterValue(params::stereo);
    monoValue = state.getRawParameterValue(params::mono);
    toleranceValue = state.getRawParameterValue(params::tolerance);
    oversamplingValue = state.getRawParameterValue(params::oversampling);
    setUnits(UnitPool::get().draw());
    startTimerHz(ticksPerSecond);
}

EburklangLevelerProcessor::~EburklangLevelerProcessor()
{
    stopTimer();
    UnitPool::get().release(getUnits());
}

dsp::UnitPair EburklangLevelerProcessor::getUnits() const noexcept
{
    const int both = unitPair.load();
    return {both & 0xff, both >> 8};
}

void EburklangLevelerProcessor::setUnits(dsp::UnitPair pair) noexcept
{
    unitPair.store(pair.first | (pair.second << 8));
}

void EburklangLevelerProcessor::redrawUnits()
{
    setUnits(UnitPool::get().redraw(getUnits()));
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); // the project has something to save
}

int EburklangLevelerProcessor::engineFor(double sampleRate, int choice) noexcept
{
    int index = std::clamp(choice, 0, oversamplingChoiceCount - 1) + 1;

    while (index > 0 && sampleRate * (1 << index) > maxProcessingRate * (1.0 + 1.0e-9))
        --index;

    return index;
}

int EburklangLevelerProcessor::getActiveEngine() const noexcept
{
    const auto note = idleChange.load();
    return note != 0 && (note >> 8) == processCalls.load() ? static_cast<int>(note & 0xff) - 1 : activeEngine.load();
}

bool EburklangLevelerProcessor::isOversamplingPending() const noexcept
{
    const double rate = preparedRate.load();
    return rate > 0.0 && engineFor(rate, choiceOf(oversamplingValue, oversamplingChoiceCount)) != getActiveEngine();
}

EburklangLevelerProcessor::OversamplingStatus EburklangLevelerProcessor::getOversamplingStatus() const noexcept
{
    using Waiting = OversamplingStatus::Waiting;
    const int choice = choiceOf(oversamplingValue, oversamplingChoiceCount);
    OversamplingStatus status;
    status.requested = 2 << choice;
    status.sampleRate = preparedRate.load();

    if (status.sampleRate <= 0.0)
        return status;

    status.allowed = 1 << engineFor(status.sampleRate, choice);
    status.running = 1 << getActiveEngine();

    if (status.allowed != status.running)
        status.waiting = isNonRealtime()             ? Waiting::Render
                         : !lastBlockRunning.load() ? Waiting::Handoff
                         : hostHasTransport.load()  ? Waiting::Playback
                                                    : Waiting::Restart;

    return status;
}

int EburklangLevelerProcessor::wantedEngine() const noexcept
{
    return engineFor(baseRate, choiceOf(oversamplingValue, oversamplingChoiceCount));
}

bool EburklangLevelerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) &&
           layouts.getMainInputChannelSet() == out;
}

//==============================================================================
void EburklangLevelerProcessor::prepareToPlay(double sampleRate, int maximumBlockSize)
{
    int latency = 0;
    {
        const juce::SpinLock::ScopedLockType lock(engineLock);
        preparedRate.store(0.0);
        baseRate = sampleRate;
        longestBlockSeconds.store(std::max(0, maximumBlockSize) / sampleRate);
        lastBlockRunning.store(false);

        // Every factor a choice can lead to, so that a later change allocates nothing.
        const int least = engineFor(sampleRate, 0), most = engineFor(sampleRate, oversamplingChoiceCount - 1);
        int longest = 0;

        for (int index = 0; index < numEngines; ++index)
        {
            auto& one = engines[static_cast<std::size_t>(index)];
            auto& twin = twins[static_cast<std::size_t>(index)];
            one.reset();
            twin.reset();

            if (index < least || index > most)
                continue;

            dsp::ReferenceSettings settings;
            settings.oversampling = 1 << index;
            one.emplace(settings, sampleRate);
            twin.emplace(settings.oversampling, sampleRate);
            latencies[static_cast<std::size_t>(index)].store(one->latency());
            longest = std::max(longest, one->latency());
        }

        current = wantedEngine();
        latency = engine(current).latency();

        for (auto& delay : dryDelay)
            delay.prepare(longest, maxChunkSize);

        history.prepare(sampleRate);
        scope.clear();
        twinRunning = -1;

        for (auto* ramp : {&controls.sidechainGain, &controls.audioGain, &controls.limitOhms, &controls.link, &controls.mono})
            ramp->reset(sampleRate, rampSeconds);

        controls.bypassAmount.reset(sampleRate, rampSeconds);
        controls.spread.reset(sampleRate, unitRampSeconds);
        handoff.warm = std::max(1, juce::roundToInt(warmSeconds * sampleRate));
        handoff.fade = std::max(1, juce::roundToInt(fadeSeconds * sampleRate));
        handoff.slide = std::max(1, juce::roundToInt(slideSeconds * sampleRate));

        for (auto* needles : {&gainNeedle, &outputNeedle})
            for (auto& needle : *needles)
                needle.prepare(sampleRate);

        resetEverything();
        idleChange.store(0);
        activeEngine.store(current);
    }

    callsAtPrepare.store(processCalls.load());
    tellLatency(latency); // outside the lock: the host may call back from here
    preparedRate.store(sampleRate);
}

void EburklangLevelerProcessor::releaseResources()
{
    preparedRate.store(0.0);
}

void EburklangLevelerProcessor::reset()
{
    // From any thread: the next block resets before it does anything else.
    resetPending.store(true);
    restMeters();
}

void EburklangLevelerProcessor::resetEverything() noexcept
{
    resetPending.store(false);

    if (!engines[static_cast<std::size_t>(current)].has_value())
        return;

    setTargets();

    for (auto* ramp : {&controls.sidechainGain, &controls.audioGain, &controls.limitOhms, &controls.link, &controls.mono})
        ramp->setCurrentAndTargetValue(ramp->getTargetValue());

    settleUnits();
    handoff.next = -1;

    // The photocell works out its state at rest with the unit it has at that moment. Without oversampling that reaches the
    // first sample, so it is always the fitted unit's, as when the plugin is new: every start then sounds the same.
    applyUnits(current, 0.0);
    engine(current).reset();
    applyControls(current);
    activeEngine.store(current);
    twinRunning = -1; // the clean twin starts afresh with it
    firstBlock = true;

    for (auto& delay : dryDelay)
        delay.reset();

    for (std::size_t ch = 0; ch < 2; ++ch)
    {
        gainNeedle[ch].reset(1.0);
        outputNeedle[ch].reset();
    }

    restMeters();
}

void EburklangLevelerProcessor::restMeters() noexcept
{
    gainReductionDb.store(0.0f, std::memory_order_release);
    gainReading.store(0.0f, std::memory_order_release);
    outputReading.store(static_cast<float>(dsp::VUConstants::floorDbfs), std::memory_order_release);
}

void EburklangLevelerProcessor::startHandoff(int target) noexcept
{
    if (target == current || !engines[static_cast<std::size_t>(target)].has_value())
        return;

    engine(target).copyEnvelope(engine(current));
    applyControls(target);

    for (auto* slides : {&presentSlide, &nextSlide})
        for (auto& slide : *slides)
            slide.reset();

    handoff.next = target;
    handoff.position = 0;
    handoff.later = engine(target).latency() - engine(current).latency();
}

void EburklangLevelerProcessor::changeAtOnce(int target) noexcept
{
    handoff.next = -1;

    if (target != current && engines[static_cast<std::size_t>(target)].has_value())
    {
        engine(target).copyEnvelope(engine(current));
        current = target;
        applyControls(current);
    }

    activeEngine.store(current);
}

int EburklangLevelerProcessor::engineTold() const noexcept
{
    for (std::size_t index = 0; index < engines.size(); ++index)
        if (engines[index].has_value() && latencies[index].load() == toldLatency.load())
            return static_cast<int>(index);

    return current;
}

void EburklangLevelerProcessor::advanceHandoff(int numSamples) noexcept
{
    if (!handoff.active())
        return;

    handoff.position += numSamples;

    if (handoff.position == handoff.warm)
        engine(handoff.next).copyPhotocell(engine(current));
    else if (handoff.position == handoff.warm + handoff.fade)
        current = handoff.next;

    if (handoff.position >= handoff.end())
    {
        handoff.next = -1;
        activeEngine.store(current);
    }
}

//==============================================================================
int EburklangLevelerProcessor::idleTicksToCommit() const noexcept
{
    // The pause may only be a long block, or, while running, a host working ahead in bursts.
    const double patience = lastBlockRunning.load() ? 1.0 : 0.1;
    return static_cast<int>(std::ceil((patience + 2.0 * longestBlockSeconds.load()) * ticksPerSecond));
}

void EburklangLevelerProcessor::updateFromMessageThread()
{
    const auto calls = processCalls.load(std::memory_order_relaxed);
    const int needed = idleTicksToCommit();
    idleTicks = calls == lastProcessCalls ? std::min(idleTicks + 1, needed) : 0;
    lastProcessCalls = calls;

    if (idleTicks >= needed && !isNonRealtime() && isOversamplingPending())
    {
        const int target = engineFor(preparedRate.load(), choiceOf(oversamplingValue, oversamplingChoiceCount));
        idleChange.store(idleNote(calls, target));
    }

    // A host without a transport may never stop, so ask it for a restart, once per choice;
    // prepareToPlay() then changes over. Announcing a latency change is how JUCE asks.
    const int choice = choiceOf(oversamplingValue, oversamplingChoiceCount);

    if (!isOversamplingPending())
        restartRequestedFor = -1;
    else if (idleTicks == 0 && !hostHasTransport.load() && !isNonRealtime() && restartRequestedFor != choice)
    {
        restartRequestedFor = choice;
        updateHostDisplay(ChangeDetails().withLatencyChanged(true));
    }

    // Never during a render: a host may restart the plugin for it, in the middle of the file.
    if (const int latency = latencies[static_cast<std::size_t>(getActiveEngine())].load();
        preparedRate.load() > 0.0 && !isNonRealtime() && latency != getLatencySamples())
        tellLatency(latency);
}

void EburklangLevelerProcessor::tellLatency(int samples)
{
    toldLatency.store(samples);
    setLatencySamples(samples);
}

//==============================================================================
void EburklangLevelerProcessor::setTargets() noexcept
{
    if (const float dial = peakReductionValue->load(std::memory_order_relaxed);
        !juce::exactlyEqual(dial, lastPeakReduction))
    {
        lastPeakReduction = dial;
        controls.sidechainGain.setTargetValue(dsp::sidechainGain(static_cast<double>(dial) / 10.0));
    }

    // The stored value has been through a float's 0 to 1, so 0 dB can come back as 1e-7 dB.
    const double db = static_cast<double>(gainValue->load(std::memory_order_relaxed));
    controls.audioGain.setTargetValue(std::abs(db) < 1.0e-4 ? 1.0 : std::pow(10.0, db / 20.0));
    controls.limitOhms.setTargetValue(choiceOf(modeValue, 2) == static_cast<int>(params::Mode::Limit)
                                 ? dsp::FittedConstants::limitOhms
                                 : 0.0);
    // One unit works alone: a second one, unheard, would still pull at it through the link.
    const bool alone = monoValue->load(std::memory_order_relaxed) > 0.5f || getMainBusNumInputChannels() < 2;
    controls.link.setTargetValue(!alone && choiceOf(stereoValue, 2) == static_cast<int>(params::Stereo::Linked) ? 1.0 : 0.0);
    controls.mono.setTargetValue(alone ? 1.0 : 0.0);

    const auto wanted = getUnits();

    if (controls.spread.getCurrentValue() <= 0.0)
        units = wanted;

    controls.spread.setTargetValue(units == wanted ? toleranceOf(toleranceValue) : 0.0);
}

void EburklangLevelerProcessor::settleUnits() noexcept
{
    units = getUnits();
    controls.spread.setCurrentAndTargetValue(toleranceOf(toleranceValue));
}

void EburklangLevelerProcessor::applyUnits(int index, double spread) noexcept
{
    engine(index).setUnits(dsp::unitCharacter(units.first, spread), dsp::unitCharacter(units.second, spread));
}

void EburklangLevelerProcessor::applyControls(int index) noexcept
{
    auto& model = engine(index);
    model.setSidechainGain(controls.sidechainGain.getCurrentValue());
    model.setGain(controls.audioGain.getCurrentValue());
    model.setLimitResistance(controls.limitOhms.getCurrentValue());
    model.setLink(controls.link.getCurrentValue());
    applyUnits(index, controls.spread.getCurrentValue());
}

void EburklangLevelerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process(buffer, false);
}

void EburklangLevelerProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process(buffer, true);
}

void EburklangLevelerProcessor::process(juce::AudioBuffer<float>& buffer, bool bypassed) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    const juce::SpinLock::ScopedTryLockType lock(engineLock);

    // Taken only by a prepareToPlay() that the host mustn't call meanwhile.
    if (!lock.isLocked())
    {
        buffer.clear();
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const bool ready = engines[static_cast<std::size_t>(current)].has_value();

    // Hosts also call without samples, to hand over parameters. That isn't a block: a state that comes next is still
    // one from before the first sound.
    if (numSamples == 0 || !ready)
        return;

    // A note counts only if no block has come since it was written: then there really was a pause.
    const auto note = idleChange.load();

    if (note != 0 && (note >> 8) == processCalls.load(std::memory_order_relaxed))
        changeAtOnce(static_cast<int>(note & 0xff) - 1);

    processCalls.fetch_add(1);

    // Before the first block there is nothing to glide from. Hosts prepare the plugin and then load the project or set
    // its controls, so start at the values of now, not at those of prepareToPlay().
    if (firstBlock || resetPending.load(std::memory_order_relaxed))
        resetEverything();

    bool stopped = false, transportKnown = false;

    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
        {
            transportKnown = true;
            stopped = !position->getIsPlaying() && !position->getIsRecording();
        }

    const bool running = !stopped || isNonRealtime();
    lastBlockRunning.store(running);
    hostHasTransport.store(transportKnown);

    if (const double seconds = numSamples / baseRate; seconds > longestBlockSeconds.load(std::memory_order_relaxed))
        longestBlockSeconds.store(seconds);

    // A render keeps to the delay the host knows: no change goes on, and one that wasn't reported yet is undone.
    if (isNonRealtime() && (handoff.active() || engineTold() != current))
        changeAtOnce(engineTold());

    if (!running && !handoff.active())
    {
        if (firstBlock) // nothing in the filters yet that could be missed
            changeAtOnce(wantedEngine());
        else
            startHandoff(wantedEngine());
    }

    controls.bypassAmount.setTargetValue(bypassed ? 1.0f : 0.0f);

    if (firstBlock)
        controls.bypassAmount.setCurrentAndTargetValue(controls.bypassAmount.getTargetValue());

    firstBlock = false;

    const int numChannels = std::min({getMainBusNumInputChannels(), getMainBusNumOutputChannels(),
                                      buffer.getNumChannels(), 2});

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);

    if (numChannels <= 0)
        return;

    gainReductionDb.store(0.0f, std::memory_order_relaxed);

    for (int start = 0, count = 0; start < numSamples; start += count)
    {
        count = std::min(maxChunkSize, numSamples - start);

        if (handoff.active())
            count = std::min(count, handoff.untilNextStage());

        std::array<float*, 2> channels{};

        for (int ch = 0; ch < numChannels; ++ch)
            channels[static_cast<std::size_t>(ch)] = buffer.getWritePointer(ch, start);

        processChunk(channels.data(), numChannels, count);
        advanceHandoff(count);
    }
}

dsp::CleanTwin* EburklangLevelerProcessor::twinFor(int index) noexcept
{
    const bool bypassed = !controls.bypassAmount.isSmoothing() && controls.bypassAmount.getTargetValue() > 0.5f;

    if (!harmonicsWanted.load(std::memory_order_relaxed) || bypassed)
    {
        twinRunning = -1;
        return nullptr;
    }

    auto& twin = *twins[static_cast<std::size_t>(index)];

    if (twinRunning != index)
        twin.reset(engine(index).getGain());

    twinRunning = index;
    return &twin;
}

void EburklangLevelerProcessor::render(int index, const float* const* in, float* const* out, int numChannels, int numSamples,
                                    Controls& moves, Block* gainsOut) noexcept
{
    const auto count = static_cast<std::size_t>(numSamples);
    const auto used = static_cast<std::size_t>(numChannels);
    const float* const left = in[0];
    const float* const right = in[used - 1]; // a mono bus runs on both halves
    auto& model = engine(index);
    auto* const twin = gainsOut != nullptr ? twinFor(index) : nullptr; // not for an engine that is still unheard

    for (std::size_t i = 0; i < count; ++i)
    {
        if (moves.sidechainGain.isSmoothing())
            model.setSidechainGain(moves.sidechainGain.getNextValue());

        if (moves.audioGain.isSmoothing())
            model.setGain(moves.audioGain.getNextValue());

        if (moves.limitOhms.isSmoothing())
            model.setLimitResistance(moves.limitOhms.getNextValue());

        if (moves.link.isSmoothing())
            model.setLink(moves.link.getNextValue());

        if (moves.spread.isSmoothing())
            applyUnits(index, moves.spread.getNextValue());

        Pair in2{static_cast<double>(left[i]), static_cast<double>(right[i])};
        Pair wet;
        const double mono = moves.mono.getNextValue();

        if (mono > 0.0)
        {
            const double mean = 0.5 * (in2[0] + in2[1]);
            in2 = mono >= 1.0 ? Pair{mean, mean} : Pair{std::lerp(in2[0], mean, mono), std::lerp(in2[1], mean, mono)};
        }

        if (twin == nullptr)
            wet = model.process(in2);
        else
        {
            wet = model.process(in2, [twin, mono](Pair before, Pair gain, Pair after)
                                { twin->take(oneUnit(before, mono), oneUnit(gain, mono), oneUnit(after, mono)); });
            const Pair heard = twin->finish();
            scope.push(zeroIfNotFinite(static_cast<float>(heard[0])), zeroIfNotFinite(static_cast<float>(heard[1])));
        }

        wet = oneUnit(wet, mono);
        out[used - 1][i] = static_cast<float>(wet[1]);
        out[0][i] = static_cast<float>(wet[0]);

        if (gainsOut != nullptr)
        {
            const Pair gain = oneUnit(model.getGain(), mono);
            (*gainsOut)[0][i] = static_cast<float>(gain[0]);
            (*gainsOut)[1][i] = static_cast<float>(gain[1]);
        }
    }

    // The last line of defence; the model itself holds its input to what it can take.
    const auto good = [&](std::size_t ch)
    { return std::all_of(out[ch], out[ch] + count, [](float x) { return std::isfinite(x); }); };

    if (!good(0) || !good(used - 1))
    {
        model.reset();
        twinRunning = -1;

        for (std::size_t ch = 0; ch < used; ++ch)
            std::fill(out[ch], out[ch] + count, 0.0f);
    }

    const bool fading = moves.bypassAmount.isSmoothing();

    if (!fading && moves.bypassAmount.getTargetValue() <= 0.5f)
        return;

    for (std::size_t ch = 0; ch < used; ++ch)
        dryDelay[ch].read(dry[ch].data(), model.latency());

    for (std::size_t i = 0; fading && i < count; ++i)
    {
        const float amount = moves.bypassAmount.getNextValue();

        for (std::size_t ch = 0; ch < used; ++ch)
            out[ch][i] = std::lerp(out[ch][i], dry[ch][i], amount);
    }

    for (std::size_t ch = 0; !fading && ch < used; ++ch)
        std::copy(dry[ch].begin(), dry[ch].begin() + numSamples, out[ch]);
}

void EburklangLevelerProcessor::processChunk(float* const* channels, int numChannels, int numSamples) noexcept
{
    setTargets();
    const auto count = static_cast<std::size_t>(numSamples);
    const auto used = static_cast<std::size_t>(numChannels);

    // A sample that isn't a number would stay in the delay lines.
    for (std::size_t ch = 0; ch < used; ++ch)
    {
        std::transform(channels[ch], channels[ch] + count, channels[ch], zeroIfNotFinite);
        dryDelay[ch].write(channels[ch], numSamples);
    }

    const bool bypassed = !controls.bypassAmount.isSmoothing() && controls.bypassAmount.getTargetValue() > 0.5f;

    const bool mono = controls.mono.getTargetValue() > 0.5;

    for (std::size_t i = 0; i < count; ++i) // before the input is overwritten
    {
        inputPeaks[i] = mono && !bypassed ? std::abs(0.5f * (channels[0][i] + channels[used - 1][i]))
                                          : std::max(std::abs(channels[0][i]), std::abs(channels[used - 1][i]));

        if (bypassed && harmonicsWanted.load(std::memory_order_relaxed))
            scope.push(0.5f * (channels[0][i] + channels[used - 1][i]), 0.0f);
    }

    if (!handoff.active())
        render(current, channels, channels, numChannels, numSamples, controls, &gains);
    else
    {
        // How far a slide has come, 0 to 1. It starts a moment late, when the delay's line is full.
        const auto slid = [&](int start, std::size_t i)
        {
            constexpr int filling = 8;
            return std::clamp(static_cast<double>(handoff.position + static_cast<int>(i) - start - filling) /
                                  std::max(1, handoff.slide - 2 * filling),
                              0.0, 1.0);
        };
        const int faded = handoff.warm + handoff.fade;

        if (handoff.both())
        {
            const std::array<float*, 2> ahead{other[0].data(), other[1].data()};
            Controls same = controls;
            render(handoff.next, channels, ahead.data(), numChannels, numSamples, same, nullptr);
            render(current, channels, channels, numChannels, numSamples, controls, &gains);

            for (std::size_t ch = 0; ch < used; ++ch)
                for (std::size_t i = 0; i < count; ++i)
                {
                    const float next = nextSlide[ch].process(other[ch][i], std::max(0.0, -handoff.later));
                    const float present = presentSlide[ch].process(channels[ch][i], std::max(0.0, handoff.later) * slid(0, i));
                    const int into = handoff.position + static_cast<int>(i) - handoff.warm;
                    channels[ch][i] = into <= 0 ? present
                                                : std::lerp(present, next, static_cast<float>(into) / static_cast<float>(handoff.fade));
                }
        }
        else
        {
            render(current, channels, channels, numChannels, numSamples, controls, &gains);

            for (std::size_t ch = 0; ch < used; ++ch)
                for (std::size_t i = 0; i < count; ++i)
                    channels[ch][i] = nextSlide[ch].process(channels[ch][i], -handoff.later * (1.0 - slid(faded, i)));
        }
    }

    for (std::size_t i = 0; i < count; ++i)
        history.push(bypassed ? 1.0 : static_cast<double>(gains[0][i]), bypassed ? 1.0 : static_cast<double>(gains[1][i]),
                     static_cast<double>(inputPeaks[i]));

    history.publish();
    scope.publish();
    double mostReduced = 1.0, loudest = 0.0, least = 1.0;

    for (std::size_t ch = 0; ch < used; ++ch)
    {
        least = std::min(least, static_cast<double>(*std::min_element(gains[ch].begin(), gains[ch].begin() + numSamples)));
        gainNeedle[ch].follow(gains[ch].data(), numSamples);
        outputNeedle[ch].process(channels[ch], numSamples);
        gainNeedle[ch].flushDenormals();
        outputNeedle[ch].flushDenormals();
        mostReduced = std::min(mostReduced, gainNeedle[ch].getLevel());
        loudest = std::max(loudest, outputNeedle[ch].getLevel());
    }

    const auto inDb = [](double level) { return static_cast<float>(dsp::VUMeterBallistics::toDbfs(level)); };
    gainReductionDb.store(std::max(gainReductionDb.load(std::memory_order_relaxed), -inDb(least)),
                          std::memory_order_release);
    gainReading.store(bypassed ? 0.0f : std::min(0.0f, inDb(mostReduced)), std::memory_order_release);
    outputReading.store(inDb(loudest), std::memory_order_release);
}

//==============================================================================
juce::AudioProcessorEditor* EburklangLevelerProcessor::createEditor()
{
    return new EburklangLevelerEditor(*this);
}

void EburklangLevelerProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    if (const auto xml = state.copyState().createXml())
    {
        const auto pair = getUnits();
        xml->setAttribute(unitAttributes[0], pair.first + 1); // 1 to 25, as the front shows them
        xml->setAttribute(unitAttributes[1], pair.second + 1);
        copyXmlToBinary(*xml, destination);
    }
}

bool EburklangLevelerProcessor::restoreState(const void* data, int size)
{
    // JUCE keeps the text's length in the second word, and would read a shorter piece if the data ends early.
    constexpr int headerSize = 8;

    if (data == nullptr || size <= headerSize ||
        juce::ByteOrder::littleEndianInt(static_cast<const char*>(data) + 4) >
            static_cast<juce::uint32>(size - headerSize))
        return false;

    const auto xml = getXmlFromBinary(data, size);

    if (xml == nullptr || !xml->hasTagName(stateType))
        return false;

    if (const dsp::UnitPair saved{xml->getIntAttribute(unitAttributes[0]) - 1, xml->getIntAttribute(unitAttributes[1]) - 1};
        saved.isValid())
    {
        const auto old = getUnits();
        UnitPool::get().hold(saved);
        setUnits(saved);
        UnitPool::get().release(old);
    }

    // Made before there were units: as it sounded then.
    if (xml->getChildByAttribute("id", params::tolerance) == nullptr)
    {
        auto* const none = xml->createNewChildElement("PARAM");
        none->setAttribute("id", params::tolerance);
        none->setAttribute("value", 0.0);
    }

    state.replaceState(juce::ValueTree::fromXml(*xml));
    updateHostDisplay(ChangeDetails().withProgramChanged(true)); // CLAP hosts then read the values again

    // CLAP hosts prepare the plugin first and load the project's state then. Before the first block nothing
    // can be interrupted, so its oversampling needn't wait, and a render that follows has it from the start.
    if (const auto calls = processCalls.load(); calls == callsAtPrepare.load() && isOversamplingPending())
    {
        idleChange.store(idleNote(calls, engineFor(preparedRate.load(), choiceOf(oversamplingValue, oversamplingChoiceCount))));
        tellLatency(latencies[static_cast<std::size_t>(getActiveEngine())].load());
    }

    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EburklangLevelerProcessor();
}
