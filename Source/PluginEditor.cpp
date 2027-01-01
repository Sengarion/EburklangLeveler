// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "PluginEditor.h"

#include "EburklangLevelerPictures.h"
#include "Parameters.h"

#include <algorithm>
#include <cmath>

namespace params = eburklangleveler::params;
namespace layout = eburklangleveler::layout;

const juce::Colour LevelerLook::panel{0xff20352f}, LevelerLook::panelEdge{0xff16251f},
    LevelerLook::ink{0xfff1ead8}, LevelerLook::brass{0xffd9a441},
    LevelerLook::face{0xfff4ecd6}, LevelerLook::faceInk{0xff2a2620}, LevelerLook::warning{0xffb23a2a};

namespace
{
juce::Font font(float height, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

constexpr float meterSweep = 0.80f; ///< radians to either side of upright
constexpr float buttonRise = 1.2f;  ///< how much higher than its foot a button's cap is drawn

/** Letters cut into metal: dark, with light on the lower edge. */
void engrave(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area)
{
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.drawText(text, area.translated(0.0f, 0.8f), juce::Justification::centred, false);
    g.setColour(juce::Colour(0xff2b1e0c));
    g.drawText(text, area, juce::Justification::centred, false);
}
} // namespace

//==============================================================================
Pictures::Pictures()
{
    const auto load = [this](int name, const juce::String& resource)
    {
        int size = 0;
        const char* const data = EburklangLevelerPictures::getNamedResource(resource.toRawUTF8(), size);
        jassert(data != nullptr);
        pictures[static_cast<std::size_t>(name)].original = juce::ImageCache::getFromMemory(data, size); // one for all instances
    };
    load(front, "panel_jpg");
    load(frontLit, "panel_lit_jpg");
    load(drawer, "drawer_jpg");
    load(glass, "glass_png");

    for (int step = 0; step < layout::knobSteps; ++step)
    {
        load(gainKnob + step, "knob_" + juce::String(step) + "_jpg");
        load(peakKnob + step, "peak_" + juce::String(step) + "_jpg");
    }
}

void Pictures::draw(juce::Graphics& g, int name, juce::Rectangle<float> target, juce::Rectangle<float> source, float alpha)
{
    auto& [original, fitted] = pictures[static_cast<std::size_t>(name)];

    if (original.isNull() || target.isEmpty() || source.isEmpty())
        return;

    constexpr float rendered = 3.0f; // pixels per unit: SCALE in tools/ui/render_ui.py
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor() * target.getWidth() / source.getWidth();
    const int width = std::max(1, juce::roundToInt(static_cast<float>(original.getWidth()) * scale / rendered)),
              height = std::max(1, juce::roundToInt(static_cast<float>(original.getHeight()) * scale / rendered));

    if (fitted.getWidth() != width || fitted.getHeight() != height)
    {
        fitted = original;

        while (fitted.getWidth() > 2 * width) // by halves, so that no pixel is skipped
            fitted = fitted.rescaled(fitted.getWidth() / 2, fitted.getHeight() / 2, juce::Graphics::highResamplingQuality);

        if (fitted.getWidth() != width || fitted.getHeight() != height)
            fitted = fitted.rescaled(width, height, juce::Graphics::highResamplingQuality);
    }

    const float across = static_cast<float>(width) * rendered / static_cast<float>(original.getWidth()),
                down = static_cast<float>(height) * rendered / static_cast<float>(original.getHeight());
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(target.getSmallestIntegerContainer());
    g.setOpacity(alpha);
    g.drawImageTransformed(fitted, juce::AffineTransform::translation(-source.getX() * across, -source.getY() * down)
                                       .scaled(target.getWidth() / (source.getWidth() * across), target.getHeight() / (source.getHeight() * down))
                                       .translated(target.getX(), target.getY()));
}

//==============================================================================
LevelerLook::LevelerLook()
{
    setColour(juce::Label::textColourId, ink);
    setColour(juce::Slider::textBoxTextColourId, ink);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxHighlightColourId, brass.withAlpha(0.4f));
    setColour(juce::TextEditor::textColourId, ink);
    setColour(juce::TextEditor::backgroundColourId, panelEdge);
    setColour(juce::TextEditor::focusedOutlineColourId, brass);
    setColour(juce::CaretComponent::caretColourId, ink);
    setColour(juce::TooltipWindow::backgroundColourId, face);
    setColour(juce::TooltipWindow::textColourId, faceInk);
    setColour(juce::TooltipWindow::outlineColourId, faceInk.withAlpha(0.3f));
}

juce::Label* LevelerLook::createSliderTextBox(juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox(slider);
    label->setFont(font(17.0f, true));
    return label;
}

int LevelerLook::knobStep(float angle) noexcept
{
    const float flute = juce::MathConstants<float>::twoPi / static_cast<float>(layout::flutes);
    const float part = angle / flute - std::floor(angle / flute);
    return juce::roundToInt(part * static_cast<float>(layout::knobSteps)) % layout::knobSteps;
}

void LevelerLook::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                   float startAngle, float endAngle, juce::Slider& slider)
{
    const auto centre = juce::Rectangle<int>(x, y, width, height).toFloat().getCentre();
    const auto at = [&](float distance, float angle)
    { return centre.getPointOnCircumference(distance, angle); };
    const float angle = startAngle + position * (endAngle - startAngle);

    // The knob with its surroundings, its flutes turned.
    constexpr auto crop = static_cast<float>(layout::knobCrop);
    const bool isGain = slider.getX() < layout::width / 2;
    pictures.draw(g, (isGain ? Pictures::gainKnob : Pictures::peakKnob) + knobStep(angle),
                  juce::Rectangle<float>(crop, crop).withCentre(centre), {crop, crop});

    // The scale printed on the front: a number every ten, a stroke every five.
    const auto lowest = juce::roundToInt(slider.getMinimum()), highest = juce::roundToInt(slider.getMaximum());

    for (int value = lowest; value <= highest; value += 5)
    {
        const float a = startAngle + static_cast<float>(slider.valueToProportionOfLength(value)) * (endAngle - startAngle);
        const bool numbered = value % 10 == 0;
        g.setColour(ink.withAlpha(numbered ? 0.92f : 0.65f));
        g.drawLine({at(70.0f, a), at(numbered ? 77.0f : 74.5f, a)}, numbered ? 1.7f : 1.1f);

        if (numbered)
        {
            g.setFont(font(12.0f, true));
            g.drawText(juce::String(value), juce::Rectangle<float>(30.0f, 13.0f).withCentre(at(88.0f, a)),
                       juce::Justification::centred, false);
        }
    }

    // The pointer: a groove across the cap's rim, filled with white paint.
    const auto groove = [&](float from, float to, float thick, juce::Colour colour, float shift)
    {
        juce::Path path;
        path.startNewSubPath(at(from, angle).translated(0.0f, shift));
        path.lineTo(at(to, angle).translated(0.0f, shift));
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(thick, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    };
    groove(21.0f, 38.5f, 4.4f, juce::Colours::black.withAlpha(0.55f), -0.5f);
    groove(21.0f, 38.5f, 3.0f, ink, 0.0f);

    if (slider.hasKeyboardFocus(false))
    {
        g.setColour(brass);
        g.drawEllipse(juce::Rectangle<float>(119.0f, 119.0f).withCentre(centre.translated(0.0f, 6.2f)), 1.4f);
    }
}

void LevelerLook::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down)
{
    const auto area = button.getLocalBounds().toFloat();
    const auto cap = area.reduced(4.8f, 3.8f).translated(0.0f, -buttonRise);

    if (button.getToggleState()) // the unlit ones are in the front's picture
    {
        const auto* const content = button.findParentComponentOfClass<juce::AudioProcessorEditor>()->getChildComponent(0);
        pictures.draw(g, Pictures::frontLit, area, content->getLocalArea(&button, button.getLocalBounds()).toFloat(),
                      button.isEnabled() ? 1.0f : 0.35f);
    }

    if (down || over)
    {
        g.setColour(down ? juce::Colours::black.withAlpha(0.28f) : juce::Colours::white.withAlpha(0.07f));
        g.fillRoundedRectangle(cap, 2.2f);
    }

    if (button.hasKeyboardFocus(false))
    {
        g.setColour(ink);
        g.drawRoundedRectangle(cap.expanded(1.0f), 3.0f, 1.4f);
    }
}

void LevelerLook::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    const bool lit = button.getToggleState() && button.isEnabled();
    g.setFont(font(12.5f, true));
    g.setColour(lit ? juce::Colour(0xff2b1805) : ink.withAlpha(button.isEnabled() ? 0.88f : 0.35f));
    g.drawText(button.getButtonText(), button.getLocalBounds().toFloat().translated(0.0f, down ? -0.4f : -buttonRise),
               juce::Justification::centred, false);
}

//==============================================================================
VuMeter::VuMeter(EburklangLevelerProcessor& p, Pictures& rendered)
    : processor(p), pictures(rendered), which(*p.getValueTreeState().getRawParameterValue(params::meter))
{
    setTitle("Meter");
    setInterceptsMouseClicks(true, false);
    setTooltip("Gain Reduction: the needle rests on 0 and falls by the reduction in dB. Output: 0 is -18 dBFS.");
    update();
}

float VuMeter::place(float vu) noexcept
{
    const auto volts = [](float db) { return std::pow(10.0f, db / 20.0f); };
    const float least = volts(-20.0f), most = volts(3.0f);
    return std::clamp((volts(vu) - least) / (most - least), -0.04f, 1.03f);
}

void VuMeter::update()
{
    const bool output = juce::roundToInt(which.load()) == static_cast<int>(params::Meter::Output);
    const float now = output ? processor.getOutputReading() + 18.0f : processor.getGainReductionReading();

    if (output != showsOutput || std::abs(place(now) - place(vu)) > 0.0008f)
        repaint();

    showsOutput = output;
    vu = now;
}

void VuMeter::paint(juce::Graphics& g)
{
    // The body and the lit card are in the front's picture; the card lies a little lower than the frame's top.
    const auto opening = getLocalBounds().toFloat().reduced(static_cast<float>(layout::meterFrame)).translated(0.0f, -2.6f).withTrimmedBottom(-0.5f);
    const auto face = opening.withTrimmedTop(3.6f);
    const juce::Graphics::ScopedSaveState state(g);
    juce::Path window;
    window.addRoundedRectangle(opening, 5.0f);
    g.reduceClipRegion(window);

    const juce::Point<float> pivot{face.getCentreX(), face.getBottom() + face.getHeight() * 0.20f};
    const float radius = face.getHeight() * 0.88f;
    const auto angleOf = [](float vuValue) { return meterSweep * (2.0f * place(vuValue) - 1.0f); };
    const auto at = [&](float distance, float angle) { return pivot.getPointOnCircumference(distance, angle); };

    const auto arc = [&](float from, float to, float distance, juce::Colour colour, float thickness)
    {
        juce::Path path;
        path.addCentredArc(pivot.x, pivot.y, distance, distance, 0.0f, angleOf(from), angleOf(to), true);
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(thickness));
    };
    arc(-20.0f, 0.0f, radius, LevelerLook::faceInk, 1.3f);
    arc(0.0f, 3.0f, radius + 1.5f, LevelerLook::warning, 4.0f);

    for (const int mark : {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3})
    {
        const float a = angleOf(static_cast<float>(mark));
        g.setColour(mark > 0 ? LevelerLook::warning : LevelerLook::faceInk);
        g.drawLine({at(radius, a), at(radius + 9.0f, a)}, mark == 0 ? 2.4f : 1.4f);
        g.setFont(font(13.0f, mark == 0));
        g.drawText(juce::String(std::abs(mark)), juce::Rectangle<float>(30.0f, 14.0f).withCentre(at(radius + 18.0f, a)),
                   juce::Justification::centred, false);
    }

    g.setColour(LevelerLook::faceInk);
    g.setFont(font(12.5f, true));
    g.drawText(showsOutput ? "OUTPUT  VU" : "GAIN REDUCTION  dB",
               juce::Rectangle<float>(200.0f, 16.0f).withCentre({face.getCentreX(), face.getY() + face.getHeight() * 0.66f}),
               juce::Justification::centred, false);

    // Unnumbered strokes in between.
    g.setColour(LevelerLook::faceInk.withAlpha(0.75f));

    for (const float mark : {-15.0f, -8.5f, -6.0f, -4.0f, -2.5f, -1.5f, -0.5f})
        g.drawLine({at(radius, angleOf(mark)), at(radius + 5.0f, angleOf(mark))}, 1.0f);

    // The needle, its blurred shadow on the card, and the cover over its pivot.
    const juce::Line<float> needle{at(radius * 0.2f, angleOf(vu)), at(radius + 5.0f, angleOf(vu))};

    for (const float spread : {4.2f, 2.8f, 1.5f})
    {
        g.setColour(juce::Colours::black.withAlpha(0.07f));
        g.drawLine(juce::Line<float>(needle.getStart().translated(3.2f, 3.4f), needle.getEnd().translated(3.2f, 3.4f)), spread);
    }

    g.setColour(juce::Colour(0xff15120f));
    g.drawLine(needle, 1.6f);
    const auto cover = juce::Rectangle<float>(84.0f, 84.0f).withCentre({pivot.x, face.getBottom() + 27.0f});

    for (const float spread : {7.0f, 4.5f, 2.0f})
    {
        g.setColour(juce::Colours::black.withAlpha(0.09f));
        g.fillEllipse(cover.expanded(0.5f * spread).translated(1.5f, 0.0f));
    }

    g.setGradientFill({juce::Colour(0xff3b3937), pivot.x - 20.0f, cover.getY(), juce::Colour(0xff141312), pivot.x + 12.0f, face.getBottom(), false});
    g.fillEllipse(cover);
    g.setColour(juce::Colours::white.withAlpha(0.16f));
    g.drawEllipse(cover.reduced(0.6f), 0.8f);

    pictures.draw(g, Pictures::glass, opening, opening.withZeroOrigin());
}

//==============================================================================
ChoiceButtons::ChoiceButtons(juce::RangedAudioParameter& parameter, const juce::StringArray& captions, const juce::StringArray& help)
{
    setTitle(parameter.getName(64));

    for (int i = 0; i < captions.size(); ++i)
    {
        auto* button = buttons.add(new PanelButton(captions[i]));
        button->setTitle(parameter.getName(64) + ": " + parameter.getText(parameter.convertTo0to1(static_cast<float>(i)), 64));
        button->onClick = [this, i] { attachment->setValueAsCompleteGesture(static_cast<float>(i)); };
        button->setTooltip(help[i]);
        addAndMakeVisible(button);
    }

    attachment = std::make_unique<juce::ParameterAttachment>(
        parameter,
        [this](float value)
        {
            for (int i = 0; i < buttons.size(); ++i)
                buttons[i]->setToggleState(i == juce::roundToInt(value), juce::dontSendNotification);
        });
    attachment->sendInitialUpdate();
}

void ChoiceButtons::resized()
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds(getWidth() * i / buttons.size(), 0,
                              getWidth() * (i + 1) / buttons.size() - getWidth() * i / buttons.size(), getHeight());
}

//==============================================================================
EburklangLevelerEditor::EburklangLevelerEditor(EburklangLevelerProcessor& p)
    : AudioProcessorEditor(p), plugin(p), meter(p, look.getPictures()),
      mode(*p.getValueTreeState().getParameter(params::mode), {"COMPRESS", "LIMIT"},
           {"The gentler curve.", "Flattens the curve at heavy settings: up to a few dB more reduction."}),
      stereo(*p.getValueTreeState().getParameter(params::stereo), {"LINKED", "SEPARATE"},
             {"As two original units joined by their stereo link: both channels are reduced alike, by the mean of left and right. "
              "A sound on one side only counts half, and sounds of opposite polarity cancel, so very wide material is reduced less.",
              "Each channel is reduced by its own sound only. The stereo image can shift."}),
      meterChoice(*p.getValueTreeState().getParameter(params::meter), {"REDUCTION", "OUTPUT"},
                  {"The needle rests on 0 and falls by the reduction in dB.", "Output level: 0 is -18 dBFS."}),
      oversampling(*p.getValueTreeState().getParameter(params::oversampling), params::oversamplingChoices(),
                   {"Least processor load. Loud treble at heavy settings is a little less exact.",
                    "Recommended: distortion that folds back stays far below hearing.", "For the most demanding cases, at twice the load of 4x."}),
      analysis(p), peakReductionAttachment(p.getValueTreeState(), params::peakReduction, peakReduction),
      gainAttachment(p.getValueTreeState(), params::gain, gain)
{
    setLookAndFeel(&look);
    addAndMakeVisible(content);

    const auto knob = [this, &p](juce::Slider& slider, const char* id, const juce::String& help)
    {
        auto& parameter = *p.getValueTreeState().getParameter(id);
        content.addAndMakeVisible(slider); // first: the text box takes its colours from the look it then has
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 26);
        slider.setRotaryParameters(juce::degreesToRadians(-140.0f), juce::degreesToRadians(140.0f), true);
        slider.setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
        slider.setTitle(parameter.getName(64));
        slider.setTooltip(help);
        slider.setWantsKeyboardFocus(true);
    };
    knob(gain, params::gain, "Level after the gain reduction. It doesn't change the reduction itself.");
    knob(peakReduction, params::peakReduction,
         "How much the light sees of the signal: more gives more reduction. At 0 nothing is reduced.");

    const auto title = [this](juce::Label& label, const juce::String& text, float size)
    {
        label.setText(text, juce::dontSendNotification);
        label.setFont(font(size, true));
        label.setJustificationType(juce::Justification::centred);
        label.setInterceptsMouseClicks(false, false);
        content.addAndMakeVisible(label);
    };
    title(gainTitle, "GAIN", 15.0f);
    title(peakReductionTitle, "PEAK REDUCTION", 15.0f);
    title(modeTitle, "MODE", 12.0f);
    title(stereoTitle, "STEREO", 12.0f);
    title(meterTitle, "METER", 12.0f);
    title(analysisTitle, "ANALYSIS", 12.0f);
    title(oversamplingTitle, "OVERSAMPLING", 12.0f);
    title(oversamplingStatus, {}, 11.5f);

    for (auto* label : {&modeTitle, &stereoTitle, &meterTitle, &analysisTitle})
        label->setJustificationType(juce::Justification::centredLeft);

    oversamplingTitle.setJustificationType(juce::Justification::centredRight);
    oversamplingStatus.setTitle("Oversampling status");
    oversamplingStatus.setFont(font(11.5f));
    oversamplingStatus.setColour(juce::Label::textColourId, LevelerLook::brass);
    oversamplingStatus.setJustificationType(juce::Justification::centredRight);
    oversamplingStatus.setMinimumHorizontalScale(1.0f);

    for (auto* one : std::initializer_list<juce::Component*>{&meter, &mode, &stereo, &meterChoice, &harmonicsButton, &historyButton, &oversampling, &analysis})
        content.addAndMakeVisible(one);

    stereo.setEnabled(p.getMainBusNumInputChannels() > 1); // nothing to link on a mono track

    const auto opens = [this](PanelButton& button, Page page, const juce::String& name, const juce::String& help)
    {
        button.setTitle(name);
        button.setTooltip(help + " Press again to close.");
        button.onClick = [this, page] { showPage(analysis.getPage() == page ? Page::Closed : page); };
    };
    opens(harmonicsButton, Page::Harmonics, "Analysis: Harmonics",
          "What the photocell and the valves add to the sound (amber), next to the same signal without it (grey).");
    opens(historyButton, Page::GainReduction, "Analysis: Gain reduction over time",
          "The last 10 seconds of gain reduction, over the input's level.");

    setResizable(true, true);
    setSize(baseWidth, baseHeight);
    setResizeLimits(baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 5 / 2, baseHeight * 5 / 2);
    showPage(static_cast<Page>(std::clamp(p.panelPage.load(), -1, 1)));
    update();
    startTimerHz(30);
}

void EburklangLevelerEditor::showPage(Page page)
{
    const float scale = contentScale();
    analysis.show(page);
    plugin.panelPage.store(static_cast<int>(page));
    harmonicsButton.setToggleState(page == Page::Harmonics, juce::dontSendNotification);
    historyButton.setToggleState(page == Page::GainReduction, juce::dontSendNotification);

    // Not by setResizeLimits(), which would also resize: the host is to be asked once.
    const int height = contentHeight();
    getConstrainer()->setFixedAspectRatio(static_cast<double>(baseWidth) / height);
    getConstrainer()->setSizeLimits(baseWidth * 3 / 4, height * 3 / 4, baseWidth * 5 / 2, height * 5 / 2);
    setSize(juce::roundToInt(scale * baseWidth), juce::roundToInt(scale * static_cast<float>(height)));
    resized(); // the size may be the same, and a host may refuse another
    repaint();
}

float EburklangLevelerEditor::contentScale() const noexcept
{
    return std::min(static_cast<float>(getWidth()) / baseWidth, static_cast<float>(getHeight()) / static_cast<float>(contentHeight()));
}

void EburklangLevelerEditor::update()
{
    meter.update();
    oversamplingStatus.setText(describe(plugin.getOversamplingStatus()), juce::dontSendNotification);
}

juce::String EburklangLevelerEditor::describe(const EburklangLevelerProcessor::OversamplingStatus& status)
{
    using Waiting = EburklangLevelerProcessor::OversamplingStatus::Waiting;

    if (status.sampleRate <= 0.0 || (status.running == status.requested && status.waiting == Waiting::Nothing))
        return {};

    const auto times = [](int factor) { return juce::String(factor) + "x"; };
    const bool limited = status.allowed != status.requested;
    const juce::String running = "Running at " + times(status.running);
    juce::String later;

    switch (status.waiting)
    {
    case Waiting::Nothing: break;
    case Waiting::Playback: later = times(status.allowed) + " when playback stops"; break;
    case Waiting::Restart: later = times(status.allowed) + " after a restart of the audio"; break;
    case Waiting::Render: later = times(status.allowed) + " after this render"; break;
    case Waiting::Handoff: later = "changing to " + times(status.allowed); break;
    }

    const juce::String rate = juce::String(juce::roundToInt(status.sampleRate / 100.0) / 10.0) + " kHz";

    if (!limited)
        return running + "\n" + later;

    return later.isEmpty() ? running + "\nthe most at " + rate
                           : running + ", " + later + "\n" + times(status.allowed) + " is the most at " + rate;
}

EburklangLevelerEditor::~EburklangLevelerEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void EburklangLevelerEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff141a18));
    g.addTransform(content.getTransform());
    const juce::Rectangle<float> front{baseWidth, baseHeight};
    look.getPictures().draw(g, Pictures::front, front, front);

    if (analysis.getPage() != Page::Closed)
    {
        const juce::Rectangle<float> drawer{baseWidth, layout::drawerHeight};
        look.getPictures().draw(g, Pictures::drawer, drawer.translated(0.0f, baseHeight), drawer);
    }

    g.setFont(font(15.5f, true).withExtraKerningFactor(0.10f));
    engrave(g, "EBURKLANG LEVELER", layout::badge.toFloat().translated(0.0f, -0.6f));
}

void EburklangLevelerEditor::resized()
{
    // Centred, should a host insist on another shape.
    const float scale = contentScale();
    content.setBounds(0, 0, baseWidth, openHeight);
    content.setTransform(juce::AffineTransform::scale(scale).translated(
        0.5f * (static_cast<float>(getWidth()) - scale * baseWidth),
        0.5f * (static_cast<float>(getHeight()) - scale * static_cast<float>(contentHeight()))));

    oversamplingStatus.setBounds(268, 14, 226, 32);
    oversamplingTitle.setBounds(488, 16, 106, 28);
    oversampling.setBounds(layout::oversampling);

    const auto knob = [](juce::Slider& slider, juce::Label& label, juce::Point<int> centre)
    {
        label.setBounds(centre.x - 90, centre.y - 128, 180, 22);
        slider.setBounds(centre.x - 100, centre.y - 104, 200, 234); // the text box takes 26 below
    };
    knob(gain, gainTitle, layout::gainKnob);
    knob(peakReduction, peakReductionTitle, layout::peakKnob);
    meter.setBounds(layout::meter);

    const auto row = [](juce::Label& label, juce::Rectangle<int> buttons)
    { label.setBounds(layout::meter.getX(), buttons.getY() - 1, buttons.getX() - layout::meter.getX(), buttons.getHeight()); };
    row(modeTitle, layout::mode);
    row(stereoTitle, layout::stereo);
    row(meterTitle, layout::meterChoice);
    row(analysisTitle, layout::analysis);
    mode.setBounds(layout::mode);
    stereo.setBounds(layout::stereo);
    meterChoice.setBounds(layout::meterChoice);
    harmonicsButton.setBounds(layout::analysis.withTrimmedRight(layout::analysis.getWidth() / 2));
    historyButton.setBounds(layout::analysis.withTrimmedLeft(layout::analysis.getWidth() / 2));
    analysis.setBounds(layout::screen);
}
