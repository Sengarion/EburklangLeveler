// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "PluginProcessor.h"

#include "Parameters.h"
#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace
{
namespace params = lustreleveler::params;
namespace dsp = lustreleveler::dsp;

int choiceOf(const std::atomic<float>* value, int count) noexcept
{
    return std::clamp(juce::roundToInt(value->load(std::memory_order_relaxed)), 0, count - 1);
}

float zeroIfNotFinite(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

constexpr int oversamplingChoiceCount = 3;
} // namespace

LustreLevelerProcessor::LustreLevelerProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, stateType, params::createParameterLayout())
{
    peakReductionValue = state.getRawParameterValue(params::peakReduction);
    gainValue = state.getRawParameterValue(params::gain);
    modeValue = state.getRawParameterValue(params::mode);
    stereoValue = state.getRawParameterValue(params::stereo);
    oversamplingValue = state.getRawParameterValue(params::oversampling);
    startTimerHz(ticksPerSecond);
}

LustreLevelerProcessor::~LustreLevelerProcessor()
{
    stopTimer();
}

int LustreLevelerProcessor::engineFor(double sampleRate, int choice) noexcept
{
    int index = std::clamp(choice, 0, oversamplingChoiceCount - 1) + 1;

    while (index > 0 && sampleRate * (1 << index) > maxProcessingRate * (1.0 + 1.0e-9))
        --index;

    return index;
}

bool LustreLevelerProcessor::isOversamplingPending() const noexcept
{
    const double rate = preparedRate.load();
    return rate > 0.0 && engineFor(rate, choiceOf(oversamplingValue, oversamplingChoiceCount)) != getActiveEngine();
}

bool LustreLevelerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) &&
           layouts.getMainInputChannelSet() == out;
}

//==============================================================================
void LustreLevelerProcessor::prepareToPlay(double sampleRate, int maximumBlockSize)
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
            one.reset();

            if (index < least || index > most)
                continue;

            dsp::ReferenceSettings settings;
            settings.oversampling = 1 << index;
            one.emplace(settings, sampleRate);
            longest = std::max(longest, one->latency());
        }

        current = engineFor(sampleRate, choiceOf(oversamplingValue, oversamplingChoiceCount));
        latency = engine().latency();

        for (auto& delay : dryDelay)
        {
            delay.prepare(longest, maxChunkSize);
            delay.setDelay(latency);
        }

        for (auto* ramp : {&sidechainGain, &audioGain, &limitOhms, &link})
            ramp->reset(sampleRate, rampSeconds);

        bypassAmount.reset(sampleRate, rampSeconds);

        for (auto* needles : {&gainNeedle, &outputNeedle})
            for (auto& needle : *needles)
                needle.prepare(sampleRate);

        resetEverything();
        activeEngine.store(current);
        latencyToReport.store(latency);
    }

    setLatencySamples(latency); // outside the lock: the host may call back from here
    preparedRate.store(sampleRate);
}

void LustreLevelerProcessor::releaseResources()
{
    preparedRate.store(0.0);
}

void LustreLevelerProcessor::reset()
{
    // CLAP hosts call this on the audio thread, so it never waits: if the message thread is busy with the
    // engines, the next block resets before it does anything else.
    const juce::SpinLock::ScopedTryLockType lock(engineLock);

    if (lock.isLocked())
        resetEverything();
    else
        resetPending.store(true);
}

void LustreLevelerProcessor::resetEverything() noexcept
{
    resetPending.store(false);

    if (!engines[static_cast<std::size_t>(current)].has_value())
        return;

    setTargets();

    for (auto* ramp : {&sidechainGain, &audioGain, &limitOhms, &link})
        ramp->setCurrentAndTargetValue(ramp->getTargetValue());

    engine().reset();
    applyControls();
    firstBlock = true;

    for (auto& delay : dryDelay)
        delay.reset();

    for (std::size_t ch = 0; ch < 2; ++ch)
    {
        gainNeedle[ch].reset(1.0);
        outputNeedle[ch].reset();
    }

    gainReductionDb.store(0.0f, std::memory_order_release);
    gainReading.store(0.0f, std::memory_order_release);
    outputReading.store(static_cast<float>(dsp::VUConstants::floorDbfs), std::memory_order_release);
}

void LustreLevelerProcessor::commitOversampling() noexcept
{
    const int target = engineFor(baseRate, choiceOf(oversamplingValue, oversamplingChoiceCount));
    auto& next = engines[static_cast<std::size_t>(target)];

    if (target == current || !next.has_value())
        return;

    next->copyEnvelope(engine());
    current = target;
    applyControls();

    for (auto& delay : dryDelay)
        delay.setDelay(next->latency());

    activeEngine.store(target);
    latencyToReport.store(next->latency());
}

//==============================================================================
int LustreLevelerProcessor::idleTicksToCommit() const noexcept
{
    // After a running block the silence may only be a long block, or a host working ahead in bursts.
    return lastBlockRunning.load()
               ? static_cast<int>(std::ceil((1.0 + 2.0 * longestBlockSeconds.load()) * ticksPerSecond))
               : 2;
}

void LustreLevelerProcessor::updateFromMessageThread()
{
    const auto calls = processCalls.load(std::memory_order_relaxed);
    const int needed = idleTicksToCommit();
    idleTicks = calls == lastProcessCalls ? std::min(idleTicks + 1, needed) : 0;
    lastProcessCalls = calls;

    if (idleTicks >= needed && !isNonRealtime() && isOversamplingPending())
    {
        const juce::SpinLock::ScopedTryLockType lock(engineLock);

        if (lock.isLocked())
            commitOversampling();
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

    if (const int latency = latencyToReport.load(); latency != getLatencySamples())
        setLatencySamples(latency);
}

//==============================================================================
void LustreLevelerProcessor::setTargets() noexcept
{
    if (const float dial = peakReductionValue->load(std::memory_order_relaxed);
        !juce::exactlyEqual(dial, lastPeakReduction))
    {
        lastPeakReduction = dial;
        sidechainGain.setTargetValue(dsp::sidechainGain(static_cast<double>(dial) / 10.0));
    }

    // The stored value has been through a float's 0 to 1, so 0 dB can come back as 1e-7 dB.
    const double db = static_cast<double>(gainValue->load(std::memory_order_relaxed));
    audioGain.setTargetValue(std::abs(db) < 1.0e-4 ? 1.0 : std::pow(10.0, db / 20.0));
    limitOhms.setTargetValue(choiceOf(modeValue, 2) == static_cast<int>(params::Mode::Limit)
                                 ? dsp::FittedConstants::limitOhms
                                 : 0.0);
    link.setTargetValue(choiceOf(stereoValue, 2) == static_cast<int>(params::Stereo::Linked) ? 1.0 : 0.0);
}

void LustreLevelerProcessor::applyControls() noexcept
{
    engine().setSidechainGain(sidechainGain.getCurrentValue());
    engine().setGain(audioGain.getCurrentValue());
    engine().setLimitResistance(limitOhms.getCurrentValue());
    engine().setLink(link.getCurrentValue());
}

void LustreLevelerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process(buffer, false);
}

void LustreLevelerProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process(buffer, true);
}

void LustreLevelerProcessor::process(juce::AudioBuffer<float>& buffer, bool bypassed) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    const juce::SpinLock::ScopedTryLockType lock(engineLock);

    // Taken only while the message thread changes the oversampling of a host that had stopped calling.
    if (!lock.isLocked())
    {
        buffer.clear();
        return;
    }

    processCalls.fetch_add(1, std::memory_order_relaxed);
    const int numSamples = buffer.getNumSamples();

    if (numSamples == 0 || !engines[static_cast<std::size_t>(current)].has_value())
        return;

    if (resetPending.load(std::memory_order_relaxed))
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

    if (!running)
        commitOversampling();

    bypassAmount.setTargetValue(bypassed ? 1.0f : 0.0f);

    if (firstBlock)
        bypassAmount.setCurrentAndTargetValue(bypassAmount.getTargetValue());

    firstBlock = false;

    const int numChannels = std::min({getMainBusNumInputChannels(), getMainBusNumOutputChannels(),
                                      buffer.getNumChannels(), 2});

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);

    if (numChannels <= 0)
        return;

    gainReductionDb.store(0.0f, std::memory_order_relaxed);

    for (int start = 0; start < numSamples; start += maxChunkSize)
    {
        std::array<float*, 2> channels{};

        for (int ch = 0; ch < numChannels; ++ch)
            channels[static_cast<std::size_t>(ch)] = buffer.getWritePointer(ch, start);

        processChunk(channels.data(), numChannels, std::min(maxChunkSize, numSamples - start));
    }
}

void LustreLevelerProcessor::processChunk(float* const* channels, int numChannels, int numSamples) noexcept
{
    setTargets();
    const auto count = static_cast<std::size_t>(numSamples);
    const auto used = static_cast<std::size_t>(numChannels);

    // A sample that isn't a number would stay in the delay lines.
    for (std::size_t ch = 0; ch < used; ++ch)
    {
        std::transform(channels[ch], channels[ch] + count, channels[ch], zeroIfNotFinite);
        dryDelay[ch].process(channels[ch], dry[ch].data(), numSamples);
    }

    float* const left = channels[0];
    float* const right = channels[used - 1]; // a mono bus runs on both halves
    auto& model = engine();
    double least = 1.0;

    for (std::size_t i = 0; i < count; ++i)
    {
        if (sidechainGain.isSmoothing())
            model.setSidechainGain(sidechainGain.getNextValue());

        if (audioGain.isSmoothing())
            model.setGain(audioGain.getNextValue());

        if (limitOhms.isSmoothing())
            model.setLimitResistance(limitOhms.getNextValue());

        if (link.isSmoothing())
            model.setLink(link.getNextValue());

        const Pair out = model.process(Pair{static_cast<double>(left[i]), static_cast<double>(right[i])});
        const Pair gain = model.getGain();
        right[i] = static_cast<float>(out[1]);
        left[i] = static_cast<float>(out[0]);
        gains[0][i] = static_cast<float>(gain[0]);
        gains[1][i] = static_cast<float>(gain[1]);
        least = std::min({least, gain[0], gain[1]});
    }

    // The last line of defence; the model itself holds its input to what it can take.
    const auto good = [&](std::size_t ch)
    { return std::all_of(channels[ch], channels[ch] + count, [](float x) { return std::isfinite(x); }); };

    if (!good(0) || !good(used - 1))
    {
        model.reset();

        for (std::size_t ch = 0; ch < used; ++ch)
            std::fill(channels[ch], channels[ch] + count, 0.0f);
    }

    const bool fading = bypassAmount.isSmoothing();
    const bool bypassed = !fading && bypassAmount.getTargetValue() > 0.5f;

    for (std::size_t i = 0; fading && i < count; ++i)
    {
        const float amount = bypassAmount.getNextValue();

        for (std::size_t ch = 0; ch < used; ++ch)
            channels[ch][i] = std::lerp(channels[ch][i], dry[ch][i], amount);
    }

    if (bypassed)
        for (std::size_t ch = 0; ch < used; ++ch)
            std::copy(dry[ch].begin(), dry[ch].begin() + numSamples, channels[ch]);

    double mostReduced = 1.0, loudest = 0.0;

    for (std::size_t ch = 0; ch < used; ++ch)
    {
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
juce::AudioProcessorEditor* LustreLevelerProcessor::createEditor()
{
    return new LustreLevelerEditor(*this);
}

void LustreLevelerProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destination);
}

bool LustreLevelerProcessor::restoreState(const void* data, int size)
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

    state.replaceState(juce::ValueTree::fromXml(*xml));
    updateHostDisplay(ChangeDetails().withProgramChanged(true)); // CLAP hosts then read the values again
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LustreLevelerProcessor();
}
