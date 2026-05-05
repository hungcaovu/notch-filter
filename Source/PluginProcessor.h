/*
  ==============================================================================
    Notch Filter – PluginProcessor.h
  ==============================================================================
*/

#pragma once

#include "../../../howling/NotchBiquad.h" // NotchBiquad + OnePoleSmoother + dbToLinear
#include <JuceHeader.h>
#include "../../../howling/HowlingFrequencyDetector_Goertzel.h" // owns bank + processBlock
#include "../../../howling/IHowlingFrequencyDetector.h"
#include "../../../utils/RingBuffer.h"


//==============================================================================
class NotchFilterAudioProcessor : public juce::AudioProcessor {
public:
  //============================================================================
  NotchFilterAudioProcessor();
  ~NotchFilterAudioProcessor() override;

  //============================================================================
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;

#ifndef JucePlugin_PreferredChannelConfigurations
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
#endif

  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

  //============================================================================
  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override;

  //============================================================================
  const juce::String getName() const override;
  bool acceptsMidi() const override;
  bool producesMidi() const override;
  bool isMidiEffect() const override;
  double getTailLengthSeconds() const override;

  //============================================================================
  int getNumPrograms() override;
  int getCurrentProgram() override;
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int index, const juce::String &newName) override;

  //============================================================================
  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  //============================================================================
  // APVTS
  static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
  juce::AudioProcessorValueTreeState apvts{*this, nullptr, "Parameters",
                                           createParameterLayout()};

  //============================================================================
  // Spectrum analyzer ring buffer
  void pushAudioForAnalysis(const juce::AudioBuffer<float> &inputBuffer,
                            const juce::AudioBuffer<float> &outputBuffer);
  void getAudioForAnalysis(std::vector<float> &inputSamples,
                           std::vector<float> &outputSamples, int maxSamples);
  double getSampleRate() const { return currentSampleRate; }

  //============================================================================
  // GUI access — call getDataLock() + hold ScopedLock before reading detector data

  /**
   * Lock protecting peaks + analyzer data written on the audio thread.
   * GUI must acquire this before calling getHowlingDetector().getAnalyzer()
   * or getLatestDetectorPeaks().
   */
  juce::CriticalSection& getDataLock() { return peaksLock; }

  struct DetectorPeaksInfo {
    std::array<IHowlingFrequencyDetector::PeakCand, IHowlingFrequencyDetector::kMaxPeaks> peaks;
    bool hasNewData = false;
  };
  DetectorPeaksInfo getLatestDetectorPeaks();

  /**
   * Full howling detector — owns GoertzelPowerAnalyzer + HowlingNotchBank.
   * Read analyzer data only while holding getDataLock().
   */
  const HowlingFrequencyDetector_Goertzel& getHowlingDetector() const { return howlingDetector; }

private:
  //============================================================================
  // Manual notch filter (user-controlled knobs)
  NotchBiquad notch;
  OnePoleSmoother freqSmoother;
  OnePoleSmoother qSmoother;
  OnePoleSmoother depthSmoother;
  OnePoleSmoother gainSmoother;

  // High-pass filter
  HighPassBiquad hpf;
  OnePoleSmoother hpfFreqSmoother;

  double currentSampleRate{44100.0};

  // Spectrum analyzer ring buffers
  RingBuffer ringInput{1, 8192};
  RingBuffer ringOutput{1, 8192};

  // Howling detector — contains GoertzelPowerAnalyzer + HowlingNotchBank
  HowlingFrequencyDetector_Goertzel howlingDetector;
  static constexpr int detectorAnalysisLength = 960; // ~20 ms at 48 kHz

  // Latest peaks for GUI display (protected by peaksLock)
  DetectorPeaksInfo     latestPeaksInfo;
  juce::CriticalSection peaksLock;

  // Sine wave generator state
  double sinePhase{0.0};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NotchFilterAudioProcessor)
};
