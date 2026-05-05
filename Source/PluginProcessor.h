/*
  ==============================================================================
    Notch Filter – PluginProcessor.h
  ==============================================================================
*/

#pragma once

#include "../../../howling/NotchBiquad.h" // NotchBiquad + OnePoleSmoother + dbToLinear
#include "FrequencyShifter.h"
#include "AdaptiveFeedbackCanceller.h"
#include "FeedbackAGC.h"
#include <JuceHeader.h>
#include "../../../howling/HowlingFrequencyDetector_Envelop.h" // owns bank + processBlock
#include "../../../howling/IHowlingFrequencyDetector.h"
#include "../../../utils/RingBuffer.h"
#include "../../../ebu128/Ebu128.h"
#include "../../../common/Denoise.h"
#include "../../../webrtc/WebRTCDenoiser.h"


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
  const HowlingFrequencyDetector_Envelop& getHowlingDetector() const { return howlingDetector; }
  void setGoertzelFloorDb(float db) { howlingDetector.setNoiseFloorDb(db); }

  // Feedback suppressor info for GUI
  struct FeedbackSuppressorInfo {
    bool  freqShiftEnabled = false;
    float freqShiftHz      = 0.0f;
    bool  afcEnabled       = false;
    float afcStepSize      = 0.0f;
    double afcMisalignL    = 0.0;
    double afcMisalignR    = 0.0;
    bool  agcEnabled       = false;
    bool  agcActive        = false;   // true khi đang giảm gain
    float agcGainDb        = 0.0f;
  };
  FeedbackSuppressorInfo getFeedbackSuppressorInfo() const;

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

  // Howling detector — contains EnvelopeGoertzelDetector + HowlingNotchBank
  HowlingFrequencyDetector_Envelop howlingDetector;
  static constexpr int detectorAnalysisLength = 960; // ~20 ms at 48 kHz

  // Latest peaks for GUI display (protected by peaksLock)
  DetectorPeaksInfo     latestPeaksInfo;
  juce::CriticalSection peaksLock;

  // Sine wave generator state
  double sinePhase{0.0};

  // EBU R128 input loudness normalization
  Ebu128LoudnessMeter ebu128Input;
  float currentGainEbu128Input{-70.0f};

  // EBU R128 output measurement (after denoise)
  Ebu128LoudnessMeter ebu128Output;
  float currentGainEbu128Output{-70.0f};

  // RNNoise denoiser
  std::unique_ptr<RnNoiseCommonPlugin> m_rnnoise;

  // WebRTC NS denoiser
  WebRTCDenoiser webrtcDenoiser;

  // Feedback suppressors
  FrequencyShifter freqShifter;
  AdaptiveFeedbackCanceller afc;
  FeedbackAGC feedbackAGC;
  std::vector<float> prevSpeakerL;
  std::vector<float> prevSpeakerR;
  int prevSpeakerSize{0};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NotchFilterAudioProcessor)
};
