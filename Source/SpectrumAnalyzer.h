/*
  ==============================================================================
    SpectrumAnalyzer.h  —  FFT-based spectrum analyzer
  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

#ifdef USE_GPL_FFTW3
#include <fftw3.h>
#endif

// Forward declaration
namespace juce {
namespace dsp {
class FFT;
}
}

//==============================================================================
class SpectrumAnalyzer {
public:
  enum class FFTSize {
    Size512 = 512,
    Size1024 = 1024,
    Size2048 = 2048,
    Size4096 = 4096
  };

  //==============================================================================
  SpectrumAnalyzer();
  ~SpectrumAnalyzer();

  void prepare(double sampleRate, int numChannels);
  void reset();

  // Push a single sample (thread-safe with lock)
  void pushSample(float inputSample, float outputSample);

  // Get spectrum data for drawing
  void getSpectrumData(std::vector<float> &inputSpectrum,
                       std::vector<float> &outputSpectrum, int numBins);
  
  // Get raw spectrum data (for log scale resampling)
  void getRawSpectrumData(std::vector<float> &inputSpectrum,
                          std::vector<float> &outputSpectrum);
  
  // Get FFT info
  int getFFTSizeValue() const { return fftSizeValue; }
  double getSampleRate() const { return sampleRate; }

  // Settings
  void setFFTSize(FFTSize size);
  FFTSize getFFTSize() const { return fftSize; }

  // Process pending FFT if buffer swap occurred
  bool processIfBufferReady();

private:
  //==============================================================================
  void processFFT();
  float magnitudeToDb(float magnitude) const;

  //==============================================================================
  double sampleRate{44100.0};
  int numChannels{2};

  FFTSize fftSize{FFTSize::Size2048};

  // FFT - using FFTW3 if available, otherwise JUCE FFT
#ifdef USE_GPL_FFTW3
  fftwf_plan fftwPlanInput{nullptr};
  fftwf_plan fftwPlanOutput{nullptr};
  fftwf_complex* fftwInputOutput{nullptr};
  fftwf_complex* fftwOutputOutput{nullptr};
#else
  struct FFTPimpl;
  std::unique_ptr<FFTPimpl> fft;
#endif
  int fftOrder{11}; // 2^11 = 2048
  int fftSizeValue{2048};

  // Double buffering (bufferA being written, bufferB being read)
  std::vector<float> bufferA_input, bufferB_input;
  std::vector<float> bufferA_output, bufferB_output;
  int bufferPosition{0};  // Current write position in bufferA
  bool bufferSwapReady{false};  // Does bufferB have new data?

  // FFT working buffers
  std::vector<float> inputFFTData;
  std::vector<float> outputFFTData;
  std::vector<float> inputWindowed;
  std::vector<float> outputWindowed;

  // Spectrum data (magnitude in dB) - raw FFT output
  std::vector<float> inputSpectrum;
  std::vector<float> outputSpectrum;

  // Window function (Hann)
  std::vector<float> window;

  juce::CriticalSection lock;
};
