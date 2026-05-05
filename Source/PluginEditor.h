/*
  ==============================================================================
    Notch Filter – PluginEditor.h
  ==============================================================================
*/

#pragma once

#include "PluginProcessor.h"
#include "SpectrumDisplayComponent.h"
#include <JuceHeader.h>
#include <queue>
#include <mutex>


// Forward declaration
class NotchLookAndFeel;

//==============================================================================
// Background thread for writing log files (non-blocking)
class LogWriterThread : public juce::Thread {
public:
  LogWriterThread(const juce::String& filename = "howling_log.txt")
    : juce::Thread("LogWriterThread"), logFilename(filename) {}

  void run() override {
    while (!threadShouldExit()) {
      {
        std::lock_guard<std::mutex> lock(queueMutex);
        if (!logQueue.empty()) {
          juce::File logFile = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                                 .getChildFile(logFilename);
          if (logFile.exists() || logFile.create()) {
            logFile.appendText(logQueue.front(), false, false, "UTF-8");
          }
          logQueue.pop();
        }
      }
      juce::Thread::sleep(10); // Check queue every 10ms
    }
  }

  void queueLogEntry(const juce::String& entry) {
    std::lock_guard<std::mutex> lock(queueMutex);
    logQueue.push(entry);
  }

private:
  juce::String logFilename;
  std::queue<juce::String> logQueue;
  std::mutex queueMutex;
};

//==============================================================================
class NotchFilterAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         public juce::Timer {
public:
  explicit NotchFilterAudioProcessorEditor(NotchFilterAudioProcessor &);
  ~NotchFilterAudioProcessorEditor() override;

  //==============================================================================
  void paint(juce::Graphics &) override;
  void resized() override;
  void timerCallback() override;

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

  // ---- Filter mode selector ----
  juce::ComboBox filterModeCombo;
  juce::Label filterModeLabel;

  // ---- Enable/Disable filter button ----
  juce::ToggleButton enableButton{"Enable"};

  // ---- Capture button for debugging ----
  juce::TextButton captureButton{"CAPTURE"};
  void captureSpectrum();

  // ---- Sine wave generator controls ----
  juce::Slider sineFreqKnob;
  juce::Slider sineAmplitudeKnob;
  juce::ToggleButton sineEnableButton{"Sine"};
  juce::Label sineFreqLabel;
  juce::Label sineAmplitudeLabel;

  // ---- High-pass filter controls ----
  juce::Slider hpfFreqKnob;
  juce::Label  hpfFreqLabel;
  juce::ToggleButton hpfEnableButton{"HPF"};

  // ---- Howling suppression toggle ----
  juce::ToggleButton howlSuppressButton{"Suppress"};

  // ---- WebRTC NS toggle ----
  juce::ToggleButton webrtcDenoiseButton{"WebRTC NS"};

  // ---- RNNoise toggle ----
  juce::ToggleButton rnnoiseButton{"RNNoise"};

  // ---- Feedback Suppressor controls ----
  juce::ToggleButton freqShiftEnableButton{"Freq Shift"};
  juce::Slider       freqShiftKnob;
  juce::Label        freqShiftLabel;
  juce::ToggleButton afcEnableButton{"AFC"};
  juce::Slider       afcStepKnob;
  juce::Label        afcStepLabel;
  // AGC
  juce::ToggleButton agcEnableButton{"AGC"};
  juce::Slider       agcThreshKnob;
  juce::Label        agcThreshLabel;
  juce::Slider       agcTargetKnob;
  juce::Label        agcTargetLabel;
  juce::Label        feedbackStatusLabel;

  // ---- Labels ----
  juce::Label freqLabel;
  juce::Label qLabel;
  juce::Label depthLabel;
  juce::Label gainLabel;

  // ---- Spectrum Display Component ----
  SpectrumDisplayComponent spectrumDisplay;
  
  // ---- Peaks Display Text Box ----
  juce::TextEditor peaksDisplay;
  juce::Label peaksLabel;

  // ---- Howling Log Text Box ----
  juce::TextEditor howlingLog;
  juce::Label howlingLogLabel;
  juce::TextButton clearLogButton { "Clear" };
  juce::ToggleButton logEnabledButton { "Show Log" };
  bool isLogEnabled { false };
  juce::int64 startTimeMs { juce::Time::currentTimeMillis() };

  // ---- Background log writer threads ----
  LogWriterThread logWriterThread{"howling_log.txt"};
  LogWriterThread peaksLogWriterThread{"peaks_log.txt"};

  // ---- Peaks logging control ----
  juce::ToggleButton peaksLogEnabledButton{"Log Peaks"};
  bool isPeaksLogEnabled{false};

  // ---- APVTS Attachments ----
  using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
  using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

  std::unique_ptr<SliderAttachment> freqAttach;
  std::unique_ptr<SliderAttachment> qAttach;
  std::unique_ptr<SliderAttachment> depthAttach;
  std::unique_ptr<SliderAttachment> gainAttach;
  std::unique_ptr<ButtonAttachment> enableAttach;
  std::unique_ptr<SliderAttachment> sineFreqAttach;
  std::unique_ptr<SliderAttachment> sineAmplitudeAttach;
  std::unique_ptr<ButtonAttachment> sineEnableAttach;
  using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
  std::unique_ptr<ComboAttachment> filterModeAttach;
  std::unique_ptr<SliderAttachment> hpfFreqAttach;
  std::unique_ptr<ButtonAttachment> hpfEnableAttach;
  std::unique_ptr<ButtonAttachment> howlSuppressAttach;
  std::unique_ptr<ButtonAttachment> webrtcDenoiseAttach;
  std::unique_ptr<ButtonAttachment> rnnoiseAttach;

  // Feedback suppressor attachments
  std::unique_ptr<ButtonAttachment> freqShiftEnableAttach;
  std::unique_ptr<SliderAttachment> freqShiftAttach;
  std::unique_ptr<ButtonAttachment> afcEnableAttach;
  std::unique_ptr<SliderAttachment> afcStepAttach;
  std::unique_ptr<ButtonAttachment> agcEnableAttach;
  std::unique_ptr<SliderAttachment> agcThreshAttach;
  std::unique_ptr<SliderAttachment> agcTargetAttach;

  //==============================================================================
  void setupKnob(juce::Slider &knob, const juce::String &tooltip);
  void setupLabel(juce::Label &label, const juce::String &text,
                  juce::Slider &target);
  void saveSpectrumGuiState();
  void restoreSpectrumGuiState();

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NotchFilterAudioProcessorEditor)
};
