/*
  ==============================================================================
    Notch Filter – PluginEditor.h
  ==============================================================================
*/

#pragma once

#include "PluginProcessor.h"
#include <JuceHeader.h>


// Forward declaration
class NotchLookAndFeel;

//==============================================================================
class NotchFilterAudioProcessorEditor : public juce::AudioProcessorEditor {
public:
  explicit NotchFilterAudioProcessorEditor(NotchFilterAudioProcessor &);
  ~NotchFilterAudioProcessorEditor() override;

  //==============================================================================
  void paint(juce::Graphics &) override;
  void resized() override;

private:
  //==============================================================================
  NotchFilterAudioProcessor &audioProcessor;

  // Custom LookAndFeel (must outlive all child components)
  std::unique_ptr<NotchLookAndFeel> lnf;

  // ---- Knobs ----
  juce::Slider freqKnob;
  juce::Slider qKnob;
  juce::Slider depthKnob;
  juce::Slider gainKnob;
  juce::Slider mixKnob;

  // ---- Bypass button ----
  juce::ToggleButton bypassButton{"Bypass"};

  // ---- Labels ----
  juce::Label freqLabel;
  juce::Label qLabel;
  juce::Label depthLabel;
  juce::Label gainLabel;
  juce::Label mixLabel;

  // ---- APVTS Attachments ----
  using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
  using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

  std::unique_ptr<SliderAttachment> freqAttach;
  std::unique_ptr<SliderAttachment> qAttach;
  std::unique_ptr<SliderAttachment> depthAttach;
  std::unique_ptr<SliderAttachment> gainAttach;
  std::unique_ptr<SliderAttachment> mixAttach;
  std::unique_ptr<ButtonAttachment> bypassAttach;

  //==============================================================================
  void setupKnob(juce::Slider &knob, const juce::String &tooltip);
  void setupLabel(juce::Label &label, const juce::String &text,
                  juce::Slider &target);

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NotchFilterAudioProcessorEditor)
};
