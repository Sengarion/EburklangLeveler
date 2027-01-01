// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "AnalysisDrawer.h"

#include "Parameters.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

namespace eburklangleveler::ui
{
namespace
{
const juce::Colour legend{0xfff0eee8};
const juce::Colour legendDim{0xffb4b3ae};
const juce::Colour amber{0xffffa21f};
const juce::Colour secondChannel{0xff8cc4f0};
const juce::Colour greyLine{0xffaeb2b9};
constexpr double lowHz = 20.0, highHz = 20000.0;

juce::Font legendFont(float size, bool bold = true)
{
    juce::Font f(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
    f.setExtraKerningFactor(0.12f);
    return f;
}

/** Legend keys from the right edge leftwards: a short bar in the colour, then the text. */
struct LegendWriter
{
    juce::Graphics& g;
    float x;

    void key(const juce::String& text, juce::Colour colour, bool filled = false)
    {
        const float width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 4.0f;
        x -= width;
        g.setColour(legendDim);
        g.drawText(text, juce::Rectangle<float>(x, 6.0f, width, 16.0f),
                   juce::Justification::centredRight, false);
        x -= 20.0f;
        g.setColour(colour);

        if (filled)
            g.fillRect(x, 9.5f, 14.0f, 8.0f);
        else
            g.fillRect(x, 13.0f, 14.0f, 2.0f);

        x -= 16.0f;
    }

    /** Text without a colour of its own. */
    void note(const juce::String& text)
    {
        const float width = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text) + 4.0f;
        x -= width;
        g.setColour(legendDim);
        g.drawText(text, juce::Rectangle<float>(x, 6.0f, width, 16.0f), juce::Justification::centredRight, false);
        x -= 16.0f;
    }
};

juce::String hzLabel(double hz)
{
    return hz >= 1000.0 ? juce::String(juce::roundToInt(hz / 1000.0)) + "k"
                        : juce::String(juce::roundToInt(hz));
}
} // namespace

//==============================================================================
HarmonicsView::HarmonicsView(EburklangLevelerProcessor& owner) : processor(owner)
{
    setInterceptsMouseClicks(false, false);
    cleanDb.fill(minDb);
    addedDb.fill(minDb);
}

double HarmonicsView::pointHz(int index) noexcept
{
    return lowHz * std::pow(highHz / lowHz, static_cast<double>(index) / (numPoints - 1));
}

void HarmonicsView::prepareFft(double sampleRate)
{
    rate = sampleRate;
    // About 170 ms at any rate: 8192 points up to 48 kHz, 16384 up to 96 kHz, 32768 above.
    int order = 13;

    while (order < 15 && sampleRate / static_cast<double>(1 << order) > 6.0)
        ++order;

    size = 1 << order;
    fft = std::make_unique<juce::dsp::FFT>(order);
    window.resize(static_cast<std::size_t>(size));

    for (int i = 0; i < size; ++i) // periodic Hann
        window[static_cast<std::size_t>(i)] =
            0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) /
                                   static_cast<float>(size));

    const auto n = static_cast<std::size_t>(size);
    clean.assign(n, 0.0f);
    added.assign(n, 0.0f);
    fftData.assign(2 * n, 0.0f);

    for (auto* v : {&cleanPower, &addedPower})
        v->assign(n / 2 + 1, 0.0f);

    for (auto* v : {&cleanSum, &addedSum})
        v->assign(n / 2 + 2, 0.0f);
}

void HarmonicsView::setRunning(bool running)
{
    if (running)
    {
        cleanDb.fill(minDb);
        addedDb.fill(minDb);
        startTimerHz(30);
    }
    else
    {
        stopTimer();
    }

    repaint();
}

void HarmonicsView::updateNow()
{
    analyse(false);
    repaint();
}

void HarmonicsView::timerCallback()
{
    analyse(true);
    repaint(plotArea().toNearestInt().expanded(2));
}

void HarmonicsView::analyse(bool smooth)
{
    const double sampleRate = processor.getPreparedRate();

    if (sampleRate <= 0.0)
        return;

    if (fft == nullptr || std::abs(sampleRate - rate) > 1.0e-6)
        prepareFft(sampleRate);

    if (processor.getScope().readLatest(clean.data(), added.data(), size) != size)
        return;

    const double binHz = rate / static_cast<double>(size);
    // A full-scale sine peaks at N/4 with a Hann window.
    const float norm = 1.0f / (static_cast<float>(size) * 0.25f);

    const auto spectrum =
        [&](const std::vector<float>& x, std::vector<float>& power, std::vector<double>& sum)
    {
        for (std::size_t i = 0; i < static_cast<std::size_t>(size); ++i)
            fftData[i] = x[i] * window[i];

        std::fill(fftData.begin() + size, fftData.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform(fftData.data(), true);

        for (std::size_t k = 0; k <= static_cast<std::size_t>(size / 2); ++k)
        {
            const float m = fftData[k] * norm;
            power[k] = m * m;
            sum[k + 1] = sum[k] + static_cast<double>(power[k]);
        }
    };

    spectrum(clean, cleanPower, cleanSum);
    spectrum(added, addedPower, addedSum);

    const int last = size / 2;

    // Each bin is a unit-wide rectangle centred on it; integral(x) = power from bin -0.5 to x.
    const auto integral = [last](const std::vector<float>& power, const std::vector<double>& sum,
                                 double x)
    {
        x = std::clamp(x, -0.5, static_cast<double>(last) + 0.5);
        const int k = std::clamp(static_cast<int>(std::floor(x + 0.5)), 0, last);
        return sum[static_cast<std::size_t>(k)] +
               (x + 0.5 - k) * static_cast<double>(power[static_cast<std::size_t>(k)]);
    };
    const auto interpolate = [last](const std::vector<float>& power, double bin)
    {
        const int k = std::clamp(static_cast<int>(std::floor(bin)), 0, last - 1);
        const double t = std::clamp(bin - k, 0.0, 1.0);
        return static_cast<double>(power[static_cast<std::size_t>(k)]) * (1.0 - t) +
               static_cast<double>(power[static_cast<std::size_t>(k) + 1]) * t;
    };
    const double half = std::pow(2.0, 1.0 / 24.0); // 1/12-octave bands
    const auto band = [&](const std::vector<float>& power, const std::vector<double>& sum,
                          double hz)
    {
        const double centre = hz / binHz, lo = centre / half, hi = centre * half, width = hi - lo;

        if (width < 1.0)
            return interpolate(power, centre);

        // 1.5 bins: the Hann window's noise bandwidth.
        return (integral(power, sum, hi) - integral(power, sum, lo)) / std::min(width, 1.5);
    };

    // Quick rise, about 0.2 s fall at 30 frames a second.
    const auto glide = [](float& v, float target)
    { v += (target > v ? 0.6f : 0.15f) * (target - v); };

    for (std::size_t i = 0; i < static_cast<std::size_t>(numPoints); ++i)
    {
        const double hz = pointHz(static_cast<int>(i));
        const bool above = hz > 0.5 * rate * 0.999;
        const auto toDb = [&](double power)
        {
            return above ? minDb
                         : std::max(minDb - 20.0f,
                                    static_cast<float>(10.0 * std::log10(power + 1.0e-14)));
        };
        const float o = toDb(band(cleanPower, cleanSum, hz));
        const float a = toDb(band(addedPower, addedSum, hz));

        if (smooth)
        {
            glide(cleanDb[i], o);
            glide(addedDb[i], a);
        }
        else
        {
            cleanDb[i] = o;
            addedDb[i] = a;
        }
    }
}

juce::Rectangle<float> HarmonicsView::plotArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(40.0f).withTrimmedRight(16.0f)
        .withTrimmedTop(30.0f).withTrimmedBottom(22.0f);
}

float HarmonicsView::xFor(double hz) const
{
    const auto r = plotArea();
    return r.getX() +
           r.getWidth() * static_cast<float>(std::log(hz / lowHz) / std::log(highHz / lowHz));
}

float HarmonicsView::yFor(float db) const
{
    const auto r = plotArea();
    return r.getY() + r.getHeight() * (maxDb - std::clamp(db, minDb, maxDb)) / (maxDb - minDb);
}

void HarmonicsView::paint(juce::Graphics& g)
{
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int pw = juce::roundToInt(static_cast<float>(getWidth()) * scale);
    const int ph = juce::roundToInt(static_cast<float>(getHeight()) * scale);

    if (grid.isNull() || grid.getWidth() != pw || grid.getHeight() != ph)
    {
        grid = juce::Image(juce::Image::ARGB, std::max(1, pw), std::max(1, ph), true);
        juce::Graphics gg(grid);
        gg.addTransform(juce::AffineTransform::scale(scale));
        const auto r = plotArea();

        // The title line's left part is the drawer's (the views' names).
        gg.setFont(legendFont(9.5f, false));
        LegendWriter keys{gg, r.getRight()};
        keys.key("added by the circuit", amber);
        keys.key("clean", greyLine);

        if (processor.getMainBusNumInputChannels() > 1)
            keys.note("MID (L+R)/2");

        // Grid: every 20 dB; decades and their 2 and 5 steps.
        gg.setFont(legendFont(8.5f, false));

        for (int db = 0; db >= static_cast<int>(minDb); db -= 20)
        {
            const float y = yFor(static_cast<float>(db));
            gg.setColour(legend.withAlpha(db == 0 ? 0.16f : 0.09f));
            gg.fillRect(r.getX(), y - 0.5f, r.getWidth(), 1.0f);
            gg.setColour(legendDim.withAlpha(0.8f));
            gg.drawText(juce::String(db), juce::Rectangle<float>(0.0f, y - 7.0f, r.getX() - 8.0f, 14.0f),
                        juce::Justification::centredRight, false);
        }

        for (double decade = 10.0; decade <= 10000.0; decade *= 10.0)
            for (int m = 1; m <= 9; ++m)
            {
                const double hz = decade * m;

                if (hz < lowHz || hz > highHz)
                    continue;

                const bool labelled = m == 1 || m == 2 || m == 5;
                gg.setColour(legend.withAlpha(labelled ? 0.09f : 0.035f));
                gg.fillRect(xFor(hz) - 0.5f, r.getY(), 1.0f, r.getHeight());

                if (labelled)
                {
                    gg.setColour(legendDim.withAlpha(0.8f));
                    gg.drawText(hzLabel(hz),
                                juce::Rectangle<float>(xFor(hz) - 20.0f, r.getBottom() + 4.0f,
                                                       40.0f, 14.0f),
                                juce::Justification::centred, false);
                }
            }

        gg.setColour(legendDim.withAlpha(0.8f));
        gg.drawText("20k",
                    juce::Rectangle<float>(xFor(highHz) - 20.0f, r.getBottom() + 4.0f, 40.0f, 14.0f),
                    juce::Justification::centred, false);
    }

    g.drawImage(grid, getLocalBounds().toFloat());

    const auto r = plotArea();
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(r.toNearestInt().expanded(1, 0));

    const auto curve = [&](const std::array<float, numPoints>& db)
    {
        juce::Path p;

        for (int i = 0; i < numPoints; ++i)
        {
            const float x = xFor(pointHz(i)), y = yFor(db[static_cast<std::size_t>(i)]);

            if (i == 0)
                p.startNewSubPath(x, y);
            else
                p.lineTo(x, y);
        }

        return p;
    };

    const juce::Path addedPath = curve(addedDb), cleanPath = curve(cleanDb);
    juce::Path fill(addedPath);
    fill.lineTo(r.getRight(), r.getBottom() + 1.0f);
    fill.lineTo(r.getX(), r.getBottom() + 1.0f);
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(amber.withAlpha(0.20f), 0.0f, r.getY(),
                                           amber.withAlpha(0.02f), 0.0f, r.getBottom(), false));
    g.fillPath(fill);
    g.setColour(greyLine.withAlpha(0.85f));
    g.strokePath(cleanPath, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    g.setColour(amber);
    g.strokePath(addedPath, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
}

//==============================================================================
GainReductionView::GainReductionView(EburklangLevelerProcessor& owner)
    : processor(owner), entries(static_cast<std::size_t>(dsp::GainReductionHistory::size))
{
    setInterceptsMouseClicks(false, false);
}

float GainReductionView::rangeFor(float maxGrDb, float currentRange) noexcept
{
    float range = std::clamp(currentRange, 12.0f, 48.0f);

    while (range < 48.0f && maxGrDb > 0.98f * range)
        range *= 2.0f;

    while (range > 12.0f && maxGrDb < 0.25f * range)
        range *= 0.5f;

    return range;
}

void GainReductionView::setRunning(bool running)
{
    if (running)
    {
        read();
        startTimerHz(30);
    }
    else
    {
        stopTimer();
    }

    repaint();
}

void GainReductionView::updateNow()
{
    read();
    repaint();
}

void GainReductionView::timerCallback()
{
    read();
    repaint(plotArea().toNearestInt().expanded(2).withTop(0));
}

void GainReductionView::read()
{
    const auto& history = processor.getHistory();
    const int n = std::clamp(
        static_cast<int>(std::lround(windowSeconds / history.getSegmentSeconds())), 2,
        dsp::GainReductionHistory::size);
    entries.resize(static_cast<std::size_t>(n));
    history.readLatest(entries.data(), n);

    const auto* const mono = processor.getValueTreeState().getRawParameterValue(params::mono);
    // Linked channels differ too: each has its own unit, and the photocell's bend follows its own voltage. In Mono they
    // are one, as soon as what came before has left the window.
    const auto apart = [](const auto& entry) { return std::abs(entry.grDb[0] - entry.grDb[1]) > 0.05f; };
    const int channels = processor.getMainBusNumInputChannels() > 1 &&
                                 (mono->load(std::memory_order_relaxed) < 0.5f || std::any_of(entries.begin(), entries.end(), apart))
                             ? 2
                             : 1;

    if (channels != channelsShown)
        grid = {};

    channelsShown = channels;
    const auto most = [this](const auto& entry) { return channelsShown > 1 ? std::max(entry.grDb[0], entry.grDb[1]) : entry.grDb[0]; };
    latestDb = most(entries.back());
    largestDb = 0.0f;

    for (const auto& entry : entries)
        largestDb = std::max(largestDb, most(entry));

    rangeDb = rangeFor(largestDb, rangeDb);
}

juce::Rectangle<float> GainReductionView::plotArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(40.0f).withTrimmedRight(16.0f)
        .withTrimmedTop(30.0f).withTrimmedBottom(22.0f);
}

void GainReductionView::paint(juce::Graphics& g)
{
    const auto r = plotArea();
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int pw = juce::roundToInt(static_cast<float>(getWidth()) * scale);
    const int ph = juce::roundToInt(static_cast<float>(getHeight()) * scale);
    const float step = rangeDb <= 12.0f ? 3.0f : (rangeDb <= 24.0f ? 6.0f : 12.0f);
    const bool split = channelsShown > 1;

    if (grid.isNull() || grid.getWidth() != pw || grid.getHeight() != ph ||
        std::abs(rangeShown - rangeDb) > 1.0e-3f)
    {
        rangeShown = rangeDb;
        grid = juce::Image(juce::Image::ARGB, std::max(1, pw), std::max(1, ph), true);
        juce::Graphics gg(grid);
        gg.addTransform(juce::AffineTransform::scale(scale));

        // The title line's left part is the drawer's (the views' names).
        gg.setFont(legendFont(9.5f, false));
        LegendWriter keys{gg, r.getRight()};

        if (split)
        {
            keys.key("right", secondChannel);
            keys.key("left", amber);
        }
        else
        {
            keys.key("gain reduction", amber);
        }

        keys.key("input", greyLine.withAlpha(0.35f), true);

        // dB of GR, down from the top; seconds, now at the right.
        gg.setFont(legendFont(8.5f, false));

        for (float db = 0.0f; db <= rangeDb + 1.0e-3f; db += step)
        {
            const float y = r.getY() + r.getHeight() * db / rangeDb;
            gg.setColour(legend.withAlpha(db == 0.0f ? 0.16f : 0.09f));
            gg.fillRect(r.getX(), y - 0.5f, r.getWidth(), 1.0f);
            gg.setColour(legendDim.withAlpha(0.8f));
            gg.drawText(db == 0.0f ? juce::String("0") : "-" + juce::String(juce::roundToInt(db)),
                        juce::Rectangle<float>(0.0f, y - 7.0f, r.getX() - 8.0f, 14.0f),
                        juce::Justification::centredRight, false);
        }

        for (int s = 0; s <= static_cast<int>(windowSeconds); ++s)
        {
            const float x = r.getRight() - r.getWidth() * static_cast<float>(s / windowSeconds);
            gg.setColour(legend.withAlpha(s % 2 == 0 ? 0.09f : 0.04f));
            gg.fillRect(x - 0.5f, r.getY(), 1.0f, r.getHeight());

            if (s % 2 == 0)
            {
                gg.setColour(legendDim.withAlpha(0.8f));
                gg.drawText(s == 0 ? juce::String("now")
                                   : "-" + juce::String(s) + (s == 10 ? " s" : ""),
                            juce::Rectangle<float>(x - 22.0f, r.getBottom() + 4.0f, 44.0f, 14.0f),
                            juce::Justification::centred, false);
            }
        }
    }

    g.drawImage(grid, getLocalBounds().toFloat());

    // The readout: the latest GR and the largest in the window, of the channel that has more.
    {
        g.setFont(legendFont(9.5f, false));
        g.setColour(legendDim);
        const auto text = "now " + juce::String(-latestDb, 1) + " dB   max " +
                          juce::String(-largestDb, 1) + " dB";
        g.drawText(text.replace("-0.0", "0.0"),
                   juce::Rectangle<float>(r.getX() + 262.0f, 6.0f, 220.0f, 16.0f),
                   juce::Justification::centredLeft, false);
    }

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(r.toNearestInt().expanded(1, 0));

    const int count = static_cast<int>(entries.size());
    const int columns = std::max(2, juce::roundToInt(r.getWidth()));
    const auto columnX = [&](int c)
    { return r.getX() + r.getWidth() * static_cast<float>(c) / static_cast<float>(columns - 1); };

    // Each column takes the largest value of the segments that fall in it.
    const auto columnMax = [&](int c, auto&& value)
    {
        const int first = c * count / columns;
        const int last = std::max(first + 1, (c + 1) * count / columns);
        float v = 0.0f;

        for (int i = first; i < last && i < count; ++i)
            v = std::max(v, value(entries[static_cast<std::size_t>(i)]));

        return v;
    };

    // The input's peak level, up from the bottom (-60 dBFS ... 0 dBFS).
    {
        juce::Path level;
        level.startNewSubPath(r.getX(), r.getBottom() + 1.0f);

        for (int c = 0; c < columns; ++c)
        {
            const float peak = columnMax(c, [](const auto& e) { return e.inputPeak; });
            const float db = peak > 0.0f ? 20.0f * std::log10(peak) : inputFloorDb;
            const float t = std::clamp((db - inputFloorDb) / -inputFloorDb, 0.0f, 1.0f);
            level.lineTo(columnX(c), r.getBottom() - r.getHeight() * t);
        }

        level.lineTo(r.getRight(), r.getBottom() + 1.0f);
        level.closeSubPath();
        g.setColour(greyLine.withAlpha(0.16f));
        g.fillPath(level);
    }

    // Gain reduction, down from the top.
    for (int ch = channelsShown - 1; ch >= 0; --ch)
    {
        juce::Path line;

        for (int c = 0; c < columns; ++c)
        {
            const float gr = columnMax(c, [ch](const auto& e) { return e.grDb[ch]; });
            const float y = r.getY() + r.getHeight() * std::min(gr, rangeDb) / rangeDb;

            if (c == 0)
                line.startNewSubPath(columnX(c), y);
            else
                line.lineTo(columnX(c), y);
        }

        const auto colour = ch == 0 ? amber : secondChannel;

        if (ch == 0)
        {
            juce::Path fill(line);
            fill.lineTo(r.getRight(), r.getY() - 1.0f);
            fill.lineTo(r.getX(), r.getY() - 1.0f);
            fill.closeSubPath();
            g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.14f), 0.0f, r.getY(),
                                                   colour.withAlpha(0.03f), 0.0f, r.getBottom(),
                                                   false));
            g.fillPath(fill);
        }

        g.setColour(colour);
        g.strokePath(line, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
    }
}

//==============================================================================
AnalysisDrawer::AnalysisDrawer(EburklangLevelerProcessor& owner, Pictures& pictures)
    : processor(owner), body(pictures), harmonics(owner), gainReduction(owner), page(std::clamp(owner.drawerPage.load(), 0, 1))
{
    setInterceptsMouseClicks(false, true);
    addAndMakeVisible(body);
    body.addChildComponent(harmonics);
    body.addChildComponent(gainReduction);
    harmonicsName.setTooltip("What the photocell and the valves add (amber), next to the same signal, reduced as much, without it (grey). In stereo both are the "
                             "mean of left and right, where opposite parts cancel.");
    gainReductionName.setTooltip("The last 10 seconds of gain reduction, over the input's level; left and right apart, except in Mono.");

    for (int i = 0; i < 2; ++i)
    {
        auto& name = getPageButton(i);
        body.addAndMakeVisible(name);
        name.setMouseClickGrabsKeyboardFocus(false);
        name.onClick = [this, i] { setPage(i); };
    }

    amount = target = owner.drawerOpen.load() ? 1.0f : 0.0f;
    setVisible(needsRoom());
    updateViews();
}

AnalysisDrawer::~AnalysisDrawer()
{
    processor.setHarmonicsWanted(false);
}

void AnalysisDrawer::setOpen(bool open, bool animate)
{
    if (open == isOpen() && (animate || !isTimerRunning()))
        return;

    const bool hadRoom = needsRoom();
    target = open ? 1.0f : 0.0f;
    from = amount;
    slideStart = juce::Time::getMillisecondCounterHiRes();
    updateViews();

    if (needsRoom() && !hadRoom)
    {
        setVisible(true);

        if (onRoom)
            onRoom();
    }

    if (animate)
        startTimerHz(60);
    else
        moveTo(target);
}

void AnalysisDrawer::setPage(int newPage)
{
    page = std::clamp(newPage, 0, 1);
    updateViews();
}

void AnalysisDrawer::updateViews()
{
    processor.drawerPage.store(page);
    processor.drawerOpen.store(isOpen());
    processor.setHarmonicsWanted(isOpen() && page == 0);
    harmonics.setVisible(page == 0);
    gainReduction.setVisible(page == 1);
    harmonics.setRunning(isOpen() && page == 0);
    gainReduction.setRunning(isOpen() && page == 1);
    harmonicsName.setToggleState(page == 0, juce::dontSendNotification);
    gainReductionName.setToggleState(page == 1, juce::dontSendNotification);
}

void AnalysisDrawer::timerCallback()
{
    const double t = std::clamp((juce::Time::getMillisecondCounterHiRes() - slideStart) / slideMilliseconds, 0.0, 1.0);

    if (t >= 1.0)
        moveTo(target);
    else
    {
        amount = from + (target - from) * (1.0f - static_cast<float>(std::pow(1.0 - t, 3.0))); // ease out
        resized();
    }
}

void AnalysisDrawer::moveTo(float newAmount)
{
    stopTimer();
    amount = newAmount;
    resized();

    if (!needsRoom())
    {
        setVisible(false);

        if (onRoom)
            onRoom();
    }
}

void AnalysisDrawer::resized()
{
    body.setBounds(getLocalBounds().translated(0, juce::roundToInt((amount - 1.0f) * static_cast<float>(getHeight()))));
    harmonics.setBounds(layout::screen);
    gainReduction.setBounds(layout::screen);
    const auto title = layout::screen.getPosition().translated(40, 3); // over the plots' left edge
    harmonicsName.setBounds(title.x, title.y, 96, 22);
    gainReductionName.setBounds(title.x + 112, title.y, 128, 22);
}

void AnalysisDrawer::paintOverChildren(juce::Graphics& g)
{
    // The front lies on top of the drawer: its edge's shadow.
    g.setGradientFill({juce::Colours::black.withAlpha(0.55f), 0.0f, 0.0f, juce::Colours::transparentBlack, 0.0f, 7.0f, false});
    g.fillRect(body.getBounds().getIntersection(getLocalBounds().withHeight(7)));
}

void AnalysisDrawer::Body::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    pictures.draw(g, Pictures::drawer, area, area);
}

void AnalysisDrawer::Name::paintButton(juce::Graphics& g, bool over, bool)
{
    const bool shown = getToggleState(), focused = hasKeyboardFocus(false);
    g.setFont(legendFont(11.0f));
    g.setColour(legend.withAlpha(shown ? 1.0f : over || focused ? 0.75f : 0.45f));
    g.drawText(getName(), getLocalBounds(), juce::Justification::centredLeft, false);

    if (shown || focused)
    {
        g.setColour(shown ? amber : legend.withAlpha(0.75f));
        g.fillRect(0.0f, static_cast<float>(getHeight()) - 2.0f,
                   juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), getName()) - 1.5f, 1.5f);
    }
}

//==============================================================================
DrawerTab::DrawerTab(AnalysisDrawer& theDrawer) : juce::Button("Analysis"), drawer(theDrawer)
{
    setTitle("Analysis");
    setMouseClickGrabsKeyboardFocus(false);
    onClick = [this]
    {
        drawer.setOpen(!drawer.isOpen(), true);
        repaint();
    };
}

juce::String DrawerTab::getTooltip()
{
    return drawer.isOpen() ? juce::String() : "ANALYSIS - the harmonics the circuit adds, and the gain reduction of the last 10 seconds";
}

void DrawerTab::paintButton(juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat();
    const bool bright = over || hasKeyboardFocus(false);

    if (bright)
    {
        juce::Path shape;
        shape.addRoundedRectangle(area.getX() + 0.5f, area.getY(), area.getWidth() - 1.0f, area.getHeight(), 5.0f, 5.0f, true, true, false, false);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillPath(shape);
    }

    // Down when closed, up when open.
    const float x = area.getCentreX(), y = area.getCentreY(), w = 9.0f, h = drawer.isOpen() ? -3.5f : 3.5f;
    juce::Path chevron;
    chevron.startNewSubPath(x - w, y - h);
    chevron.lineTo(x, y + h);
    chevron.lineTo(x + w, y - h);
    g.setColour(legend.withAlpha(bright ? 1.0f : 0.8f));
    g.strokePath(chevron, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace eburklangleveler::ui
