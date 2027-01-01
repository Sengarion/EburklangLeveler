// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The analysis drawer beneath the front: the harmonics the circuit adds, and the gain reduction over time. It works as in the
// sister projects Eburklang TX and Opto, where it covers the lower part of the front; the two views come from Opto.

#include "Pictures.h"
#include "dsp/Analysis.h"

#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

class EburklangLevelerProcessor;

namespace eburklangleveler::ui
{
/** Harmonics: live spectra of the clean signal (grey: the same, reduced as much, through a circuit that adds nothing) and of
    what the circuit adds to it (amber: the real output minus that), dsp::CleanTwin. Both are the mean of left and right,
    so what is opposite in the two cancels. Before the bypass, but fully bypassed: the input, and nothing added.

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

/** Gain Reduction: the last 10 seconds of gain reduction (from the top; left amber, right blue, one
    line in Mono) over the input's peak level (from the bottom, grey), scrolling. The GR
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
    int getChannelsShown() const noexcept { return channelsShown; }

    /** The readout: the newest and the largest reduction shown, of the channel that has more. */
    float getLatestDb() const noexcept { return latestDb; }
    float getLargestDb() const noexcept { return largestDb; }

private:
    void timerCallback() override;
    void read();
    juce::Rectangle<float> plotArea() const;

    EburklangLevelerProcessor& processor;
    std::vector<eburklangleveler::dsp::GainReductionHistory::Entry> entries;
    float rangeDb = 12.0f;
    float rangeShown = -1.0f; ///< the range the grid image was drawn for
    int channelsShown = 1;    ///< 2 in stereo, 1 in Mono and on a mono track
    float latestDb = 0.0f, largestDb = 0.0f;
    juce::Image grid;
};

/** The space beneath the front, and the drawer that slides down into it from under the front's edge. Its title line chooses
    the view: HARMONICS or GAIN REDUCTION. Open and view are kept in the processor while the plugin is loaded. */
class AnalysisDrawer final : public juce::Component, private juce::Timer
{
public:
    AnalysisDrawer(EburklangLevelerProcessor&, Pictures&);
    ~AnalysisDrawer() override;

    void setOpen(bool open, bool animate);
    bool isOpen() const noexcept { return target > 0.5f; }

    /** 0 harmonics, 1 gain reduction. Kept while closed. */
    void setPage(int page);
    int getPage() const noexcept { return page; }

    /** Whether the window has to be taller: from the start of opening to the end of closing. onRoom: this has changed. */
    bool needsRoom() const noexcept { return isOpen() || amount > 0.0f; }
    std::function<void()> onRoom;

    /** How far it is out, 0 to 1. */
    float getAmount() const noexcept { return amount; }

    juce::Button& getPageButton(int index) noexcept { return index == 0 ? harmonicsName : gainReductionName; }
    HarmonicsView& getHarmonics() noexcept { return harmonics; }
    GainReductionView& getGainReduction() noexcept { return gainReduction; }

    static constexpr double slideMilliseconds = 180.0;

    void resized() override;
    void paintOverChildren(juce::Graphics&) override;

private:
    /** A view's name in the title line; the shown one is bright and underlined. */
    struct Name final : juce::Button
    {
        explicit Name(const juce::String& text) : juce::Button(text) {}
        void paintButton(juce::Graphics&, bool over, bool down) override;
    };

    /** What slides. */
    struct Body final : juce::Component
    {
        explicit Body(Pictures& rendered) : pictures(rendered) {}
        void paint(juce::Graphics&) override;
        Pictures& pictures;
    };

    void timerCallback() override;
    void moveTo(float newAmount);
    void updateViews();

    EburklangLevelerProcessor& processor;
    Body body;
    HarmonicsView harmonics;
    GainReductionView gainReduction;
    Name harmonicsName{"HARMONICS"}, gainReductionName{"GAIN REDUCTION"};
    int page = 0;
    float amount = 0.0f, from = 0.0f, target = 0.0f; ///< 0 closed ... 1 open
    double slideStart = 0.0;
};

/** The tab on the front's lower edge (rendered), with a chevron that points where the drawer will go. */
class DrawerTab final : public juce::Button
{
public:
    explicit DrawerTab(AnalysisDrawer&);

    void paintButton(juce::Graphics&, bool over, bool down) override;
    juce::String getTooltip() override;

private:
    AnalysisDrawer& drawer;
};
} // namespace eburklangleveler::ui
