// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The analysis panel below the front: the harmonics the circuit adds, and the gain reduction over time. The two views come
// from Eburklang Opto.

#include "dsp/Analysis.h"

#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <vector>

class EburklangLevelerProcessor;

namespace eburklangleveler::ui
{
/** Harmonics: live spectra of the clean signal (grey: the same, reduced as much, through a circuit that adds nothing) and of
    what the circuit adds to it (amber: the real output minus that), dsp::CleanTwin. Before the bypass.

    Level: 0 dB = a full-scale sine. Each point is the power in a 1/12-octave band around it (divided by the Hann window's
    noise bandwidth, so a sine reads its own level); where the band is narrower than an FFT bin, the bin power is
    interpolated instead. */
class HarmonicsView final : public juce::Component, private juce::Timer
{
public:
    explicit HarmonicsView(EburklangLevelerProcessor& owner);

    void paint(juce::Graphics& g) override;
    void resized() override { grid = {}; }
    void setRunning(bool running);

    /** Fills the curves from the ring as it is now (no smoothing); for snapshots and tests. */
    void updateNow();

    static constexpr int numPoints = 320;
    static constexpr float minDb = -100.0f, maxDb = 6.0f;

    /** The curves (dB per point, 20 Hz...20 kHz, log-spaced). */
    const std::array<float, numPoints>& getCleanDb() const noexcept { return cleanDb; }
    const std::array<float, numPoints>& getAddedDb() const noexcept { return addedDb; }
    static double pointHz(int index) noexcept;

private:
    void timerCallback() override;
    void analyse(bool smooth);
    void prepareFft(double sampleRate);
    juce::Rectangle<float> plotArea() const;
    float xFor(double hz) const;
    float yFor(float db) const;

    EburklangLevelerProcessor& processor;
    double rate = 0.0;
    int size = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, clean, added, fftData, cleanPower, addedPower;
    /** Running sums of the bin powers (double: a band is the difference of two sums, and in
        float the quiet bands above loud ones were lost to rounding). */
    std::vector<double> cleanSum, addedSum;
    std::array<float, numPoints> cleanDb{}, addedDb{};
    juce::Image grid; ///< background, legends and grid, drawn once per size
};

/** Gain Reduction: the last 10 seconds of gain reduction (from the top, amber; per channel when
    they are separate) over the input's peak level (from the bottom, grey), scrolling. The GR
    scale grows to 12, 24 or 48 dB when the window holds more. */
class GainReductionView final : public juce::Component, private juce::Timer
{
public:
    explicit GainReductionView(EburklangLevelerProcessor& owner);

    void paint(juce::Graphics& g) override;
    void resized() override { grid = {}; }
    void setRunning(bool running);
    void updateNow();

    static constexpr double windowSeconds = 10.0;
    static constexpr float inputFloorDb = -60.0f;

    /** The GR scale's full height in dB for a window whose largest GR is maxGrDb, given the scale
        shown now (it grows at once and shrinks once the window fits in half the next one down). */
    static float rangeFor(float maxGrDb, float currentRange) noexcept;

    float getRangeDb() const noexcept { return rangeDb; }

private:
    void timerCallback() override;
    void read();
    juce::Rectangle<float> plotArea() const;

    EburklangLevelerProcessor& processor;
    std::vector<eburklangleveler::dsp::GainReductionHistory::Entry> entries;
    float rangeDb = 12.0f;
    float rangeShown = -1.0f; ///< the range the grid image was drawn for
    int channelsShown = 1;    ///< 1, or 2 when they are separate
    juce::Image grid;
};

/** The screen: one of the two views under its name. The buttons on the front choose (PluginEditor.cpp). */
class AnalysisPanel final : public juce::Component
{
public:
    enum class Page
    {
        Closed = -1,
        Harmonics,
        GainReduction
    };

    explicit AnalysisPanel(EburklangLevelerProcessor&);
    ~AnalysisPanel() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** Also tells the processor whether the harmonics are wanted. */
    void show(Page);
    Page getPage() const noexcept { return page; }

    HarmonicsView& getHarmonics() noexcept { return harmonics; }
    GainReductionView& getGainReduction() noexcept { return gainReduction; }

private:
    EburklangLevelerProcessor& processor;
    HarmonicsView harmonics;
    GainReductionView gainReduction;
    Page page = Page::Closed;
};
} // namespace eburklangleveler::ui
