/*
  ==============================================================================
    Notch Filter – PluginEditor.cpp
  ==============================================================================
*/

#include "PluginEditor.h"
#include "PluginProcessor.h"

//==============================================================================
// Colour palette
namespace Col {
static const juce::Colour background{0xff1a1a2e};
static const juce::Colour surface{0xff16213e};
static const juce::Colour accent{0xff0f3460};
static const juce::Colour highlight{0xffe94560};
static const juce::Colour text{0xfff0f0f0};
static const juce::Colour subtext{0xffa0a0b0};
static const juce::Colour knobFill{0xff0f3460};
static const juce::Colour knobThumb{0xffe94560};
} // namespace Col

//==============================================================================
// Custom LookAndFeel for rotary knobs
class NotchLookAndFeel : public juce::LookAndFeel_V4 {
public:
  NotchLookAndFeel() {
    setColour(juce::Slider::rotarySliderFillColourId, Col::highlight);
    setColour(juce::Slider::rotarySliderOutlineColourId, Col::accent);
    setColour(juce::Slider::thumbColourId, Col::knobThumb);
    setColour(juce::Label::textColourId, Col::text);
    setColour(juce::ToggleButton::textColourId, Col::text);
    setColour(juce::ToggleButton::tickColourId, Col::highlight);
    setColour(juce::ToggleButton::tickDisabledColourId, Col::subtext);
  }

  void drawRotarySlider(juce::Graphics &g, int x, int y, int width, int height,
                        float sliderPosProportional, float rotaryStartAngle,
                        float rotaryEndAngle,
                        juce::Slider & /*slider*/) override {
    const float radius = (float)juce::jmin(width / 2, height / 2) - 6.0f;
    const float centreX = (float)x + (float)width * 0.5f;
    const float centreY = (float)y + (float)height * 0.5f;
    const float rx = centreX - radius;
    const float ry = centreY - radius;
    const float rw = radius * 2.0f;
    const float angle =
        rotaryStartAngle +
        sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Track circle background
    g.setColour(Col::accent);
    g.fillEllipse(rx, ry, rw, rw);

    // Arc fill
    juce::Path arc;
    arc.addCentredArc(centreX, centreY, radius - 3.0f, radius - 3.0f, 0.0f,
                      rotaryStartAngle, angle, true);
    g.setColour(Col::highlight);
    g.strokePath(arc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                                           juce::PathStrokeType::rounded));

    // Thumb line
    juce::Path thumb;
    const float thumbY = -(radius - 6.0f);
    thumb.startNewSubPath(0.0f, -radius + 2.0f);
    thumb.lineTo(0.0f, thumbY * 0.5f);
    g.setColour(Col::knobThumb);
    g.strokePath(
        thumb,
        juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                             juce::PathStrokeType::rounded),
        juce::AffineTransform::rotation(angle).translated(centreX, centreY));

    // Centre dot
    g.setColour(Col::text);
    g.fillEllipse(centreX - 3.0f, centreY - 3.0f, 6.0f, 6.0f);
  }
};

//==============================================================================
NotchFilterAudioProcessorEditor::NotchFilterAudioProcessorEditor(
    NotchFilterAudioProcessor &p)
    : AudioProcessorEditor(&p), audioProcessor(p) {
  setSize(540, 320);

  lnf = std::make_unique<NotchLookAndFeel>();
  setLookAndFeel(lnf.get());

  // Setup knobs
  setupKnob(freqKnob, "Centre frequency of the notch in Hz");
  setupKnob(qKnob, "Q factor: higher values produce a narrower notch");
  setupKnob(depthKnob, "Notch depth: 0 = flat, 1 = maximum cut");
  setupKnob(gainKnob, "Output gain in dB");
  setupKnob(mixKnob, "Wet/Dry mix: 0 = dry only, 1 = wet only");

  // Setup labels
  setupLabel(freqLabel, "FREQ", freqKnob);
  setupLabel(qLabel, "Q", qKnob);
  setupLabel(depthLabel, "DEPTH", depthKnob);
  setupLabel(gainLabel, "GAIN", gainKnob);
  setupLabel(mixLabel, "MIX", mixKnob);

  // Bypass button
  addAndMakeVisible(bypassButton);
  bypassButton.setColour(juce::ToggleButton::textColourId, Col::highlight);

  // APVTS attachments
  freqAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "freq",
                                                  freqKnob);
  qAttach =
      std::make_unique<SliderAttachment>(audioProcessor.apvts, "q", qKnob);
  depthAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts,
                                                   "depth", depthKnob);
  gainAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "gain",
                                                  gainKnob);
  mixAttach =
      std::make_unique<SliderAttachment>(audioProcessor.apvts, "mix", mixKnob);
  bypassAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts,
                                                    "bypass", bypassButton);
}

NotchFilterAudioProcessorEditor::~NotchFilterAudioProcessorEditor() {
  setLookAndFeel(nullptr);
}

//==============================================================================
void NotchFilterAudioProcessorEditor::setupKnob(juce::Slider &knob,
                                                const juce::String &tooltip) {
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 20);
  knob.setTooltip(tooltip);
  knob.setColour(juce::Slider::textBoxTextColourId, Col::subtext);
  knob.setColour(juce::Slider::textBoxOutlineColourId,
                 juce::Colours::transparentBlack);
  knob.setColour(juce::Slider::textBoxBackgroundColourId,
                 juce::Colours::transparentBlack);
  addAndMakeVisible(knob);
}

void NotchFilterAudioProcessorEditor::setupLabel(juce::Label &label,
                                                 const juce::String &text,
                                                 juce::Slider &target) {
  label.setText(text, juce::dontSendNotification);
  label.setFont(juce::FontOptions(12.0f, juce::Font::bold));
  label.setJustificationType(juce::Justification::centredTop);
  label.setColour(juce::Label::textColourId, Col::subtext);
  label.attachToComponent(&target, false);
  addAndMakeVisible(label);
}

//==============================================================================
void NotchFilterAudioProcessorEditor::paint(juce::Graphics &g) {
  // Background
  g.fillAll(Col::background);

  // Title bar
  g.setColour(Col::surface);
  g.fillRect(0, 0, getWidth(), 40);

  // Accent strip
  g.setColour(Col::highlight);
  g.fillRect(0, 38, getWidth(), 3);

  // Title text
  g.setColour(Col::text);
  g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
  g.drawFittedText("NOTCH FILTER", 0, 0, getWidth() - 10, 40,
                   juce::Justification::centredRight, 1);

  // Subtitle
  g.setColour(Col::subtext);
  g.setFont(juce::FontOptions(11.0f));
  g.drawFittedText("NgheRo Audio", 10, 0, 120, 40,
                   juce::Justification::centredLeft, 1);

  // Divider between main knobs and mix/gain section
  g.setColour(Col::accent);
  g.drawLine((float)getWidth() * 0.62f, 50.0f, (float)getWidth() * 0.62f,
             (float)getHeight() - 20.0f, 1.5f);
}

void NotchFilterAudioProcessorEditor::resized() {
  // =============================================
  // Layout: [FREQ] [Q] [DEPTH] | [GAIN] [MIX]
  //                            | [BYPASS]
  // =============================================

  const int top = 55; // leave room for label above knob
  const int knobW = 100;
  const int knobH = 100;
  const int labelH = 18;
  const int padding = 8;

  // Left section – 3 main knobs
  const int leftStart = 10;
  freqKnob.setBounds(leftStart, top + labelH, knobW, knobH);
  qKnob.setBounds(leftStart + knobW + padding, top + labelH, knobW, knobH);
  depthKnob.setBounds(leftStart + 2 * (knobW + padding), top + labelH, knobW,
                      knobH);

  // Right section – gain + mix + bypass
  const int rightStart = leftStart + 3 * (knobW + padding) + 20;
  gainKnob.setBounds(rightStart, top + labelH, knobW, knobH);
  mixKnob.setBounds(rightStart + knobW + padding, top + labelH, knobW, knobH);

  bypassButton.setBounds(rightStart, top + labelH + knobH + 12,
                         knobW * 2 + padding, 28);
}
