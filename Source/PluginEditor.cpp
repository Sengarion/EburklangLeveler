// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "PluginEditor.h"

#include "Parameters.h"

#include <algorithm>
#include <cmath>

namespace params = lustreleveler::params;

const juce::Colour LevelerLook::panel{0xff20352f}, LevelerLook::panelEdge{0xff16251f},
    LevelerLook::ink{0xfff1ead8}, LevelerLook::faintInk{0xffa9b5a6}, LevelerLook::brass{0xffd9a441},
    LevelerLook::face{0xfff4ecd6}, LevelerLook::faceInk{0xff2a2620}, LevelerLook::warning{0xffb23a2a};

namespace
{
juce::Font font(float height, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

constexpr float meterSweep = 0.80f; ///< radians to either side of upright
} // namespace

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

void LevelerLook::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                   float startAngle, float endAngle, juce::Slider& slider)
{
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto centre = area.getCentre();
    const float radius = 0.5f * std::min(area.getWidth(), area.getHeight()) - 2.0f;
    const auto at = [&](float distance, float angle)
    { return centre.getPointOnCircumference(distance, angle); };
    const float angle = startAngle + position * (endAngle - startAngle);

    // Scale: eleven strokes, the ones already passed lit.
    for (int i = 0; i <= 10; ++i)
    {
        const float part = static_cast<float>(i) / 10.0f, a = startAngle + part * (endAngle - startAngle);
        g.setColour(part <= position + 0.001f && position > 0.0f ? brass : faintInk.withAlpha(0.7f));
        g.drawLine({at(radius * 0.87f, a), at(radius * (i % 5 == 0 ? 1.0f : 0.95f), a)}, i % 5 == 0 ? 2.2f : 1.4f);
    }

    const float knob = radius * 0.76f;
    const auto disc = juce::Rectangle<float>(2.0f * knob, 2.0f * knob).withCentre(centre);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillEllipse(disc.translated(0.0f, 3.0f));
    g.setGradientFill({juce::Colour(0xff3a3732), disc.getX(), disc.getY(), juce::Colour(0xff15130f), disc.getRight(),
                       disc.getBottom(), false});
    g.fillEllipse(disc);
    g.setColour(slider.hasKeyboardFocus(false) ? brass : juce::Colours::white.withAlpha(0.14f));
    g.drawEllipse(disc.reduced(0.7f), 1.4f);
    g.setGradientFill({juce::Colour(0xff26231f), centre.x, disc.getBottom(), juce::Colour(0xff3c3933), centre.x,
                       disc.getY(), false});
    g.fillEllipse(disc.reduced(knob * 0.22f));

    g.setColour(ink);
    g.drawLine({at(knob * 0.42f, angle), at(knob * 0.93f, angle)}, 3.4f);
}

void LevelerLook::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down)
{
    const auto area = button.getLocalBounds().toFloat().reduced(1.0f);
    const bool lit = button.getToggleState();
    g.setColour((lit ? brass : panelEdge.brighter(over || down ? 0.15f : 0.0f)).withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.35f));
    g.fillRoundedRectangle(area, 4.0f);

    if (button.hasKeyboardFocus(false))
    {
        g.setColour(ink);
        g.drawRoundedRectangle(area, 4.0f, 1.5f);
    }
}

void LevelerLook::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setFont(font(13.0f, true));
    g.setColour(button.getToggleState() ? faceInk : ink);
    g.drawText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
}

//==============================================================================
VuMeter::VuMeter(LustreLevelerProcessor& p)
    : processor(p), which(*p.getValueTreeState().getRawParameterValue(params::meter))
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
    const auto area = getLocalBounds().toFloat();
    g.setColour(LevelerLook::panelEdge);
    g.fillRoundedRectangle(area, 8.0f);
    const auto face = area.reduced(7.0f);
    g.setGradientFill({LevelerLook::face.brighter(0.2f), face.getCentreX(), face.getY(),
                       LevelerLook::face.darker(0.10f), face.getCentreX(), face.getBottom(), false});
    g.fillRoundedRectangle(face, 5.0f);
    g.reduceClipRegion(face.toNearestInt());

    const juce::Point<float> pivot{face.getCentreX(), face.getBottom() + face.getHeight() * 0.22f};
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

    g.setColour(LevelerLook::faceInk);
    g.drawLine({at(radius * 0.2f, angleOf(vu)), at(radius + 5.0f, angleOf(vu))}, 1.8f);
}

//==============================================================================
ChoiceButtons::ChoiceButtons(juce::RangedAudioParameter& parameter, const juce::StringArray& captions)
{
    setTitle(parameter.getName(64));

    for (int i = 0; i < captions.size(); ++i)
    {
        auto* button = buttons.add(new juce::TextButton(captions[i]));
        button->setTitle(parameter.getName(64) + ": " + parameter.getText(parameter.convertTo0to1(static_cast<float>(i)), 64));
        button->onClick = [this, i] { attachment->setValueAsCompleteGesture(static_cast<float>(i)); };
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
LustreLevelerEditor::LustreLevelerEditor(LustreLevelerProcessor& p)
    : AudioProcessorEditor(p), meter(p),
      mode(*p.getValueTreeState().getParameter(params::mode), {"COMPRESS", "LIMIT"}),
      stereo(*p.getValueTreeState().getParameter(params::stereo), {"LINKED", "SEPARATE"}),
      meterChoice(*p.getValueTreeState().getParameter(params::meter), {"REDUCTION", "OUTPUT"}),
      oversampling(*p.getValueTreeState().getParameter(params::oversampling), params::oversamplingChoices()),
      peakReductionAttachment(p.getValueTreeState(), params::peakReduction, peakReduction),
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
    title(gainTitle, "GAIN", 16.0f);
    title(peakReductionTitle, "PEAK REDUCTION", 16.0f);
    title(modeTitle, "MODE", 12.0f);
    title(stereoTitle, "STEREO", 12.0f);
    title(meterTitle, "METER", 12.0f);
    title(oversamplingTitle, "OVERSAMPLING", 12.0f);

    for (auto* one : std::initializer_list<juce::Component*>{&meter, &mode, &stereo, &meterChoice, &oversampling})
        content.addAndMakeVisible(one);

    stereo.setEnabled(p.getMainBusNumInputChannels() > 1); // nothing to link on a mono track

    setResizable(true, true);
    setResizeLimits(baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 5 / 2, baseHeight * 5 / 2);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(baseWidth) / baseHeight);
    setSize(baseWidth, baseHeight);
    startTimerHz(30);
}

LustreLevelerEditor::~LustreLevelerEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void LustreLevelerEditor::paint(juce::Graphics& g)
{
    const float scale = static_cast<float>(getWidth()) / baseWidth;
    g.fillAll(LevelerLook::panel);
    g.addTransform(juce::AffineTransform::scale(scale));
    g.setColour(LevelerLook::panelEdge);
    g.fillRect(0, 0, baseWidth, 40);
    g.setColour(LevelerLook::ink);
    g.setFont(font(19.0f, true).withExtraKerningFactor(0.06f));
    g.drawText("LUSTRE LEVELER", 20, 0, 320, 40, juce::Justification::centredLeft, false);
}

void LustreLevelerEditor::resized()
{
    content.setBounds(0, 0, baseWidth, baseHeight);
    content.setTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / baseWidth));

    oversamplingTitle.setBounds(428, 8, 120, 24);
    oversampling.setBounds(550, 8, 150, 24);

    gainTitle.setBounds(20, 58, 180, 22);
    gain.setBounds(20, 92, 180, 228);
    peakReductionTitle.setBounds(520, 58, 180, 22);
    peakReduction.setBounds(520, 92, 180, 228);

    meter.setBounds(220, 58, 280, 164);
    modeTitle.setBounds(220, 236, 60, 28);
    mode.setBounds(284, 236, 216, 28);
    stereoTitle.setBounds(220, 272, 60, 28);
    stereo.setBounds(284, 272, 216, 28);
    meterTitle.setBounds(220, 308, 60, 28);
    meterChoice.setBounds(284, 308, 216, 28);
}
