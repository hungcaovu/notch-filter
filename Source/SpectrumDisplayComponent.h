/*
  ==============================================================================
    SpectrumDisplayComponent.h  —  Spectrum analyzer display component
  ==============================================================================
*/

#pragma once

#include "SpectrumAnalyzer.h"
#include <JuceHeader.h>
#include <vector>

//==============================================================================
class SpectrumDisplayComponent : public juce::Component, public juce::Timer {
public:
  SpectrumDisplayComponent();
  ~SpectrumDisplayComponent() override;

  void prepare(double sampleRate, int numChannels);
  void reset();

  // Push audio samples for analysis (called from processor)
  void pushAudioSamples(const float *inputSamples, const float *outputSamples,
                        int numSamples);
  
  // Get audio data from processor (called in timer callback)
  void updateFromProcessor(class NotchFilterAudioProcessor &processor);

  // Settings
  void setFFTSize(SpectrumAnalyzer::FFTSize size);
  void setFloorDb(float floorDb);
  float getFloorDb() const { return floorDb; }

  // State save / restore (for host preset persistence)
  bool getSpectrumEnabled() const { return spectrumEnabled; }
  bool getShowInput()       const { return showInput; }
  bool getShowOutput()      const { return showOutput; }
  bool getShowGoertzel()    const { return showGoertzel; }
  int  getFftSizeComboId()  const { return fftSizeCombo.getSelectedId(); }
  int  getFloorDbComboId()  const { return floorDbCombo.getSelectedId(); }
  void restoreState(bool enabled, bool input, bool output, bool goertzel,
                    int fftSizeId, int floorDbId);

  // For checking if prepared
  bool isPrepared() const { return currentSampleRate > 0; }

  //==============================================================================
  void paint(juce::Graphics &g) override;
  void resized() override;
  void timerCallback() override;
  
  // Mouse tracking for hover tooltip and legend toggle
  void mouseMove(const juce::MouseEvent &e) override;
  void mouseDown(const juce::MouseEvent &e) override;
  void mouseExit(const juce::MouseEvent &e) override;

  // Public access to sample rate for comparison
  double currentSampleRate{44100.0};

private:
  //==============================================================================
  void drawSpectrum(juce::Graphics &g);
  void drawInputSpectrum(juce::Graphics &g, const std::vector<float> &inputSpectrum, 
                         int numBins, float spectrumX, float spectrumY, 
                         float spectrumWidth, float spectrumHeight, 
                         float dbMin, float dbMax, float dbRange);
  void drawOutputSpectrum(juce::Graphics &g, const std::vector<float> &outputSpectrum, 
                          int numBins, float spectrumX, float spectrumY, 
                          float spectrumWidth, float spectrumHeight, 
                          float dbMin, float dbMax, float dbRange);
  void drawGoertzelSpectrum(juce::Graphics &g, float spectrumX, float spectrumY, 
                            float spectrumWidth, float spectrumHeight, 
                            float dbMin, float dbMax, float dbRange, float nyquist);
  void drawTooltip(juce::Graphics &g);
  float mouseXToFrequency(float mouseX) const;
  float mouseYToDb(float mouseY) const;
  int frequencyToBinIndex(float frequency, int numBins) const;

  //==============================================================================
  SpectrumAnalyzer analyzer;

  // Goertzel spectrum cache — populated from processor snapshot each timer tick
  // (no separate computation; reuses the howling detector's Goertzel data)
  std::vector<float> cachedGoertzelPower;
  std::vector<float> cachedGoertzelFreqsHz;
  std::vector<float> cachedGoertzelEnvelope;  // Signal envelope for visualization
  float cachedGoertzelAvgPower  = 1e-9f;
  int   cachedGoertzelNumSamples = 0;

  int currentNumChannels{2};
  
  // Floor dB setting
  float floorDb{-60.0f};
  
  // Enable/disable spectrum analyzer
  bool spectrumEnabled{true};

  // Toggle visibility of each spectrum layer (click legend to toggle)
  bool showInput{true};
  bool showOutput{true};
  bool showGoertzel{true};
  bool showEnvelope{true};  // Toggle envelope overlay

  // Returns clickable rects for [Input, Output, Goertzel] legend items
  std::array<juce::Rectangle<int>, 3> getLegendRects() const;

  // Mouse hover tracking
  juce::Point<int> mousePosition{-1, -1};
  bool showTooltip{false};
  float hoverFrequency{0.0f}; // Bin number
  float hoverFrequencyHz{0.0f}; // Frequency in Hz
  float hoverInputDb{-100.0f};
  float hoverOutputDb{-100.0f};
  float hoverGoertzelDb{-100.0f};

  // UI controls
  juce::ToggleButton enableButton{"Enable Spectrum"};
  juce::ComboBox fftSizeCombo;
  juce::ComboBox floorDbCombo;
  juce::Label fftSizeLabel;
  juce::Label floorDbLabel;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayComponent)
};
