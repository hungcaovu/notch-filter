/*
  ==============================================================================
    Notch Filter – PluginProcessor.h
  ==============================================================================
*/

#pragma once

#include "NotchBiquad.h" // pure C++ biquad + smoother
#include <JuceHeader.h>


//==============================================================================
class NotchFilterAudioProcessor : public juce::AudioProcessor {
public:
  //==============================================================================
  NotchFilterAudioProcessor();
  ~NotchFilterAudioProcessor() override;

  //==============================================================================
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;

#ifndef JucePlugin_PreferredChannelConfigurations
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
#endif

  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

  //==============================================================================
  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override;

  //==============================================================================
  const juce::String getName() const override;

  bool acceptsMidi() const override;
  bool producesMidi() const override;
  bool isMidiEffect() const override;
  double getTailLengthSeconds() const override;

  //==============================================================================
  int getNumPrograms() override;
  int getCurrentProgram() override;
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int index, const juce::String &newName) override;

  //==============================================================================
  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  //==============================================================================
  // APVTS (plugin API — must stay JUCE)
  static juce::AudioProcessorValueTreeState::ParameterLayout
  createParameterLayout();
  juce::AudioProcessorValueTreeState apvts{*this, nullptr, "Parameters",
                                           createParameterLayout()};

private:
  //==============================================================================
  // Pure C++ DSP — no juce::dsp dependency
  NotchBiquad notch; // biquad notch filter (all channels)

  OnePoleSmoother freqSmoother;
  OnePoleSmoother qSmoother;
  OnePoleSmoother depthSmoother;
  OnePoleSmoother gainSmoother;
  OnePoleSmoother mixSmoother;

  double currentSampleRate{44100.0};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NotchFilterAudioProcessor)
};
