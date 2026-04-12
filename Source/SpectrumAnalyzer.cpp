/*
  ==============================================================================
    SpectrumAnalyzer.cpp  —  FFT-based spectrum analyzer
  ==============================================================================
*/

#include "SpectrumAnalyzer.h"
#include <juce_dsp/juce_dsp.h>

//==============================================================================
// FFT implementation wrapper (only used if not using FFTW3)
#ifndef USE_GPL_FFTW3
struct SpectrumAnalyzer::FFTPimpl {
  juce::dsp::FFT fft;
  FFTPimpl(int order) : fft(order) {}
};
#endif

//==============================================================================
SpectrumAnalyzer::SpectrumAnalyzer() {
#ifdef USE_GPL_FFTW3
  fftwPlanInput = nullptr;
  fftwPlanOutput = nullptr;
  fftwInputOutput = nullptr;
  fftwOutputOutput = nullptr;
#endif

  // Initialize double buffers (max FFT size = 4096)
  bufferA_input.resize(4096, 0.0f);
  bufferA_output.resize(4096, 0.0f);
  bufferB_input.resize(4096, 0.0f);
  bufferB_output.resize(4096, 0.0f);
  bufferPosition = 0;
  bufferSwapReady = false;

  inputFFTData.resize(4096 * 2, 0.0f);
  outputFFTData.resize(4096 * 2, 0.0f);
  inputWindowed.resize(4096, 0.0f);
  outputWindowed.resize(4096, 0.0f);
  inputSpectrum.resize(4096 / 2, -100.0f);
  outputSpectrum.resize(4096 / 2, -100.0f);
  window.resize(4096, 0.0f);

  setFFTSize(FFTSize::Size2048);
}

SpectrumAnalyzer::~SpectrumAnalyzer() {
#ifdef USE_GPL_FFTW3
  // Cleanup FFTW3 plans and buffers
  if (fftwPlanInput) {
    fftwf_destroy_plan(fftwPlanInput);
    fftwPlanInput = nullptr;
  }
  if (fftwPlanOutput) {
    fftwf_destroy_plan(fftwPlanOutput);
    fftwPlanOutput = nullptr;
  }
  if (fftwInputOutput) {
    fftwf_free(fftwInputOutput);
    fftwInputOutput = nullptr;
  }
  if (fftwOutputOutput) {
    fftwf_free(fftwOutputOutput);
    fftwOutputOutput = nullptr;
  }
#endif
}

//==============================================================================
void SpectrumAnalyzer::prepare(double sampleRate, int numChannels) {
  juce::ScopedLock sl(lock);
  this->sampleRate = sampleRate;
  this->numChannels = numChannels;
  reset();
}

void SpectrumAnalyzer::reset() {
  juce::ScopedLock sl(lock);
  std::fill(bufferA_input.begin(), bufferA_input.end(), 0.0f);
  std::fill(bufferA_output.begin(), bufferA_output.end(), 0.0f);
  std::fill(bufferB_input.begin(), bufferB_input.end(), 0.0f);
  std::fill(bufferB_output.begin(), bufferB_output.end(), 0.0f);
  std::fill(inputSpectrum.begin(), inputSpectrum.end(), -100.0f);
  std::fill(outputSpectrum.begin(), outputSpectrum.end(), -100.0f);
  bufferPosition = 0;
  bufferSwapReady = false;
}

//==============================================================================
void SpectrumAnalyzer::setFFTSize(FFTSize size) {
  juce::ScopedLock sl(lock);
  fftSize = size;

  switch (size) {
  case FFTSize::Size512:
    fftOrder = 9;
    fftSizeValue = 512;
    break;
  case FFTSize::Size1024:
    fftOrder = 10;
    fftSizeValue = 1024;
    break;
  case FFTSize::Size2048:
    fftOrder = 11;
    fftSizeValue = 2048;
    break;
  case FFTSize::Size4096:
    fftOrder = 12;
    fftSizeValue = 4096;
    break;
  }

  // Re-initialize Hann window for current FFT size (IMPORTANT: use fftSizeValue, not bufferSize)
  // MUST clear entire window first to avoid stale data!
  std::fill(window.begin(), window.end(), 0.0f);

  for (int i = 0; i < fftSizeValue; ++i) {
    window[i] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi *
                                         i / (fftSizeValue - 1)));
  }

#ifdef USE_GPL_FFTW3
  // Cleanup old plans if they exist
  if (fftwPlanInput) {
    fftwf_destroy_plan(fftwPlanInput);
    fftwPlanInput = nullptr;
  }
  if (fftwPlanOutput) {
    fftwf_destroy_plan(fftwPlanOutput);
    fftwPlanOutput = nullptr;
  }
  if (fftwInputOutput) {
    fftwf_free(fftwInputOutput);
    fftwInputOutput = nullptr;
  }
  if (fftwOutputOutput) {
    fftwf_free(fftwOutputOutput);
    fftwOutputOutput = nullptr;
  }
  
  // Allocate FFTW3 buffers (real input, complex output)
  // For real-to-complex FFT: input size = fftSizeValue, output size = fftSizeValue/2 + 1
  const int complexSize = (fftSizeValue / 2) + 1;
  fftwInputOutput = (fftwf_complex*)fftwf_malloc(sizeof(fftwf_complex) * complexSize);
  fftwOutputOutput = (fftwf_complex*)fftwf_malloc(sizeof(fftwf_complex) * complexSize);
  
  // Create FFTW3 plans for real-to-complex FFT
  // FFTW3 real-to-complex: input is real array of size N, output is complex array of size N/2+1
  fftwPlanInput = fftwf_plan_dft_r2c_1d(fftSizeValue, inputWindowed.data(), fftwInputOutput, FFTW_ESTIMATE);
  fftwPlanOutput = fftwf_plan_dft_r2c_1d(fftSizeValue, outputWindowed.data(), fftwOutputOutput, FFTW_ESTIMATE);
#else
  fft = std::make_unique<FFTPimpl>(fftOrder);
#endif
}


//==============================================================================
void SpectrumAnalyzer::pushSample(float inputSample, float outputSample) {
  juce::ScopedLock sl(lock);

  // Write to bufferA (being filled)
  bufferA_input[bufferPosition] = inputSample;
  bufferA_output[bufferPosition] = outputSample;
  bufferPosition++;

  // When bufferA is full, swap to bufferB for processing
  if (bufferPosition >= fftSizeValue) {
    // Swap buffers
    std::swap(bufferA_input, bufferB_input);
    std::swap(bufferA_output, bufferB_output);
    bufferSwapReady = true;
    bufferPosition = 0;  // Reset for next frame
  }
}

//==============================================================================
bool SpectrumAnalyzer::processIfBufferReady() {
  juce::ScopedLock sl(lock);

  if (!bufferSwapReady)
    return false;

  // Process FFT on bufferB (lock already held)
  // Call the internal FFT processing without re-locking

#ifdef USE_GPL_FFTW3
  if (!fftwPlanInput || !fftwPlanOutput || !fftwInputOutput || !fftwOutputOutput)
    return false;
#else
  if (!fft)
    return false;
#endif

  const int numBins = fftSizeValue / 2;

  // Copy and window input data from bufferB
  for (int i = 0; i < fftSizeValue; ++i) {
    inputWindowed[i] = bufferB_input[i] * window[i];
    outputWindowed[i] = bufferB_output[i] * window[i];
  }

#ifdef USE_GPL_FFTW3
  // Execute FFTW3 real-to-complex FFT
  fftwf_execute(fftwPlanInput);
  fftwf_execute(fftwPlanOutput);

  const float scale = 2.0f / static_cast<float>(fftSizeValue);

  for (int i = 0; i < numBins; ++i) {
    float inputReal = fftwInputOutput[i][0];
    float inputImag = fftwInputOutput[i][1];
    float outputReal = fftwOutputOutput[i][0];
    float outputImag = fftwOutputOutput[i][1];

    float inputMag = std::sqrt(inputReal * inputReal + inputImag * inputImag);
    float outputMag = std::sqrt(outputReal * outputReal + outputImag * outputImag);

    if (i == 0) {
      inputMag /= static_cast<float>(fftSizeValue);
      outputMag /= static_cast<float>(fftSizeValue);
    } else if (i == numBins - 1) {
      inputMag /= static_cast<float>(fftSizeValue);
      outputMag /= static_cast<float>(fftSizeValue);
    } else {
      inputMag *= scale;
      outputMag *= scale;
    }

    inputSpectrum[i] = magnitudeToDb(inputMag);
    outputSpectrum[i] = magnitudeToDb(outputMag);
  }
#else
  std::fill(inputFFTData.begin(), inputFFTData.end(), 0.0f);
  std::fill(outputFFTData.begin(), outputFFTData.end(), 0.0f);
  for (int i = 0; i < fftSizeValue; ++i) {
    inputFFTData[2*i] = inputWindowed[i];
    inputFFTData[2*i + 1] = 0.0f;
    outputFFTData[2*i] = outputWindowed[i];
    outputFFTData[2*i + 1] = 0.0f;
  }

  fft->fft.performFrequencyOnlyForwardTransform(inputFFTData.data());
  fft->fft.performFrequencyOnlyForwardTransform(outputFFTData.data());

  const float scale = 2.0f / static_cast<float>(fftSizeValue);
  for (int i = 0; i < numBins; ++i) {
    float inputMag = inputFFTData[i] * scale;
    float outputMag = outputFFTData[i] * scale;

    if (i == 0 || i == numBins - 1) {
      inputMag *= 0.5f;
      outputMag *= 0.5f;
    }

    inputSpectrum[i] = magnitudeToDb(inputMag);
    outputSpectrum[i] = magnitudeToDb(outputMag);
  }
#endif

  bufferSwapReady = false;
  return true;
}

//==============================================================================
void SpectrumAnalyzer::processFFT() {
  juce::ScopedLock sl(lock);
  
#ifdef USE_GPL_FFTW3
  if (!fftwPlanInput || !fftwPlanOutput || !fftwInputOutput || !fftwOutputOutput)
    return;
#else
  if (!fft)
    return;
#endif

  // For real signals, FFT output is symmetric. We only need N/2 bins
  // to represent frequencies from 0 Hz to Nyquist (sampleRate/2)
  // Example: FFT size 2048 → 1024 bins for 0 Hz to sampleRate/2
  const int numBins = fftSizeValue / 2;

  // Copy and window input data from bufferB
  for (int i = 0; i < fftSizeValue; ++i) {
    inputWindowed[i] = bufferB_input[i] * window[i];
    outputWindowed[i] = bufferB_output[i] * window[i];
  }

#ifdef USE_GPL_FFTW3
  // Execute FFTW3 real-to-complex FFT
  fftwf_execute(fftwPlanInput);
  fftwf_execute(fftwPlanOutput);

  // FFTW3 real-to-complex output: complex array of size (N/2 + 1)
  // Bin i represents frequency: (i * sampleRate) / fftSizeValue
  // Bin 0 = 0 Hz (DC), Bin (numBins) = Nyquist (sampleRate/2)
  const float scale = 2.0f / static_cast<float>(fftSizeValue);
  const int complexSize = numBins + 1; // FFTW3 output size
  
  for (int i = 0; i < numBins; ++i) {
    // Calculate magnitude from complex FFTW3 output
    // FFTW3 complex format: [real, imag] pairs
    float inputReal = fftwInputOutput[i][0];
    float inputImag = fftwInputOutput[i][1];
    float outputReal = fftwOutputOutput[i][0];
    float outputImag = fftwOutputOutput[i][1];
    
    // Calculate magnitude: sqrt(real^2 + imag^2)
    float inputMag = std::sqrt(inputReal * inputReal + inputImag * inputImag);
    float outputMag = std::sqrt(outputReal * outputReal + outputImag * outputImag);
    
    // Scale magnitude (DC and Nyquist bins need different scaling)
    if (i == 0) {
      // DC bin: scale by 1/N
      inputMag /= static_cast<float>(fftSizeValue);
      outputMag /= static_cast<float>(fftSizeValue);
    } else if (i == numBins - 1) {
      // Nyquist bin: scale by 1/N (only if it exists, i.e., if fftSizeValue is even)
      inputMag /= static_cast<float>(fftSizeValue);
      outputMag /= static_cast<float>(fftSizeValue);
    } else {
      // Other bins: scale by 2/N (because we're using only positive frequencies)
      inputMag *= scale;
      outputMag *= scale;
    }
    
    // Convert to dB
    inputSpectrum[i] = magnitudeToDb(inputMag);
    outputSpectrum[i] = magnitudeToDb(outputMag);
  }
    
    // DEBUG: Find peak bin from raw FFT output BEFORE scaling
//    static int debugCount = 0;
//    if (debugCount++ % 100 == 0) {
//      int maxBinInput = 0, maxBinOutput = 0;
//      float maxMagInput = -100.f, maxMagOutput = 100.0f;
//
//      for (int i = 0; i < numBins; ++i) {
//        if (inputFFTData[i] > maxMagInput) {
//          maxMagInput = inputSpectrum[i];
//          maxBinInput = i;
//        }
//        if (outputFFTData[i] > maxMagOutput) {
//          maxMagOutput = outputSpectrum[i];
//          maxBinOutput = i;
//        }
//      }
//
//      DBG("FFT RAW OUTPUT - Input peak: bin=" << maxBinInput << ", mag=" << maxMagInput);
//      DBG("FFT RAW OUTPUT - Output peak: bin=" << maxBinOutput << ", mag=" << maxMagOutput);
//      DBG("Expected peak bin for 100Hz: " << (100.0f * fftSizeValue / sampleRate));
//    }
  
  // DEBUG: Log FFT info to check sample rate and bin calculation
  // Uncomment to debug:
  // static int debugCounter = 0;
  // if (debugCounter++ % 100 == 0) {
  //   juce::Logger::writeToLog("FFT Debug: sampleRate=" + juce::String(sampleRate) + 
  //                            ", fftSizeValue=" + juce::String(fftSizeValue) + 
  //                            ", numBins=" + juce::String(numBins));
  // }
  
  // DEBUG: Hard code output spectrum increasing from bin 0 to 1024, from 0dB to 20dB
  // COMMENTED OUT FOR TESTING REAL FFT
  // const int maxBin = juce::jmin(1024, numBins);
  // if (maxBin > 1) {
  //   for (int i = 0; i < maxBin; ++i) {
  //     const float dbValue = (20.0f * static_cast<float>(i)) / static_cast<float>(maxBin - 1);
  //     outputSpectrum[i] = dbValue;
  //   }
  // } else if (maxBin == 1) {
  //   outputSpectrum[0] = 0.0f;
  // }
#else
  // Prepare FFT input (interleaved complex format) - match HowlingFrequencyDetector_FFT
  // JUCE FFT expects: [real0, imag0, real1, imag1, ...]
  std::fill(inputFFTData.begin(), inputFFTData.end(), 0.0f);
  std::fill(outputFFTData.begin(), outputFFTData.end(), 0.0f);
  for (int i = 0; i < fftSizeValue; ++i) {
    inputFFTData[2*i] = inputWindowed[i];      // Real part
    inputFFTData[2*i + 1] = 0.0f;              // Imaginary part
    outputFFTData[2*i] = outputWindowed[i];    // Real part
    outputFFTData[2*i + 1] = 0.0f;             // Imaginary part
  }

  // Perform FFT using JUCE FFT
  fft->fft.performFrequencyOnlyForwardTransform(inputFFTData.data());
  fft->fft.performFrequencyOnlyForwardTransform(outputFFTData.data());

  // Convert to magnitude spectrum (dB)
  // performFrequencyOnlyForwardTransform overwrites input buffer with magnitude spectrum
  // Output format: magnitude values for bins 0 to N/2-1
  const float scale = 2.0f / static_cast<float>(fftSizeValue);
  for (int i = 0; i < numBins; ++i) {
    // Scale magnitude (DC and Nyquist bins need different scaling, but JUCE handles this)
    float inputMag = inputFFTData[i] * scale;
    float outputMag = outputFFTData[i] * scale;
    
    // Special handling for DC (bin 0) and Nyquist (bin numBins-1)
    if (i == 0 || i == numBins - 1) {
      inputMag *= 0.5f; // DC and Nyquist should be scaled by 1/N, not 2/N
      outputMag *= 0.5f;
    }
    
    // Convert to dB
    inputSpectrum[i] = magnitudeToDb(inputMag);
    outputSpectrum[i] = magnitudeToDb(outputMag);
  }
  
  // DEBUG: Hard code output spectrum increasing from bin 0 to 1024, from 0dB to 20dB
  // COMMENTED OUT FOR TESTING REAL FFT
  // const int maxBin = juce::jmin(1024, numBins);
  // if (maxBin > 1) {
  //   for (int i = 0; i < maxBin; ++i) {
  //     const float dbValue = (20.0f * static_cast<float>(i)) / static_cast<float>(maxBin - 1);
  //     outputSpectrum[i] = dbValue;
  //   }
  // } else if (maxBin == 1) {
  //   outputSpectrum[0] = 0.0f;
  // }
#endif
}

//==============================================================================
void SpectrumAnalyzer::getRawSpectrumData(std::vector<float> &inputSpectrumOut,
                                          std::vector<float> &outputSpectrumOut) {
  juce::ScopedLock sl(lock);
//  if (!fft)
//    return;

  const int numBins = fftSizeValue / 2;
  inputSpectrumOut.resize(numBins);
  outputSpectrumOut.resize(numBins);
  
  for (int i = 0; i < numBins; ++i) {
    inputSpectrumOut[i] = inputSpectrum[i];
    outputSpectrumOut[i] = outputSpectrum[i];
  }
}

//==============================================================================
float SpectrumAnalyzer::magnitudeToDb(float magnitude) const {
  if (magnitude <= 0.0f)
    return -100.0f;
  return 20.0f * std::log10(magnitude + 1e-10f);
}

//==============================================================================
void SpectrumAnalyzer::getSpectrumData(std::vector<float> &inputSpectrumOut,
                                       std::vector<float> &outputSpectrumOut,
                                       int numBins) {
  juce::ScopedLock sl(lock);
  
  // Always resize, even if fft is not ready
  inputSpectrumOut.resize(numBins > 0 ? numBins : 0);
  outputSpectrumOut.resize(numBins > 0 ? numBins : 0);
  
  if (numBins <= 0) {
    // Fill with silence if not ready
    std::fill(inputSpectrumOut.begin(), inputSpectrumOut.end(), -100.0f);
    std::fill(outputSpectrumOut.begin(), outputSpectrumOut.end(), -100.0f);
    return;
  }

  const int actualBins = fftSizeValue / 2;
  if (actualBins <= 0) {
    std::fill(inputSpectrumOut.begin(), inputSpectrumOut.end(), -100.0f);
    std::fill(outputSpectrumOut.begin(), outputSpectrumOut.end(), -100.0f);
    return;
  }
  
  const float nyquist = static_cast<float>(sampleRate * 0.5);
  const float freqMin = 20.0f;

  for (int i = 0; i < numBins; ++i) {
    // Linear scale: map display bin index directly to frequency
    // Ensure last bin maps exactly to Nyquist (not beyond)
    const float normalizedPos = (numBins > 1) ? (static_cast<float>(i) / (numBins - 1)) : 0.0f;
    float targetFreq = freqMin + normalizedPos * (nyquist - freqMin);
    
    // Clamp targetFreq to ensure it never exceeds Nyquist
    targetFreq = juce::jmin(targetFreq, nyquist);
    
    // Map frequency to FFT bin index (linear)
    // FFT bin i corresponds to frequency = (i * sampleRate) / fftSizeValue
    // We only use bins 0 to (fftSizeValue/2 - 1) representing 0 Hz to Nyquist
    // Bin 0 = 0 Hz, Bin (actualBins-1) = Nyquist frequency
    const float fftBinIdx = (targetFreq * fftSizeValue) / sampleRate;
    // Clamp to valid range: 0 to (actualBins - 1)
    const int idx0 = juce::jlimit(0, actualBins - 1, static_cast<int>(fftBinIdx));
    const int idx1 = juce::jmin(idx0 + 1, actualBins - 1);
    const float frac = juce::jlimit(0.0f, 1.0f, fftBinIdx - idx0);

    // Linear interpolation between FFT bins
    inputSpectrumOut[i] =
        inputSpectrum[idx0] * (1.0f - frac) + inputSpectrum[idx1] * frac;
    outputSpectrumOut[i] =
        outputSpectrum[idx0] * (1.0f - frac) + outputSpectrum[idx1] * frac;
  }
}
