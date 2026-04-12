/*
  ==============================================================================
    SpectrumDisplayComponent.cpp  —  Spectrum analyzer display component
  ==============================================================================
*/

#include "SpectrumDisplayComponent.h"
#include "PluginProcessor.h"
#include <fstream>
#include <sstream>
#include <iomanip>

//==============================================================================
// Colour palette (matching editor)
namespace Col {
static const juce::Colour background{0xff1a1a2e};
static const juce::Colour surface{0xff16213e};
static const juce::Colour accent{0xff0f3460};
static const juce::Colour highlight{0xffe94560};
static const juce::Colour text{0xfff0f0f0};
static const juce::Colour subtext{0xffa0a0b0};
} // namespace Col

// --- Debug options ---
// true  = X axis shows frequency in Hz/kHz
// false = X axis shows FFT bin index
static constexpr bool kShowFrequencyAxis = true;

//==============================================================================
SpectrumDisplayComponent::SpectrumDisplayComponent() {
  // Setup enable toggle button
  enableButton.setToggleState(true, juce::dontSendNotification);
  enableButton.onClick = [this] {
    spectrumEnabled = enableButton.getToggleState();
    if (!spectrumEnabled) {
      analyzer.reset();
    }
    repaint();
  };
  enableButton.setColour(juce::ToggleButton::textColourId, Col::text);
  enableButton.setColour(juce::ToggleButton::tickColourId, Col::highlight);
  addAndMakeVisible(enableButton);

  // Goertzel toggle
  goertzelButton.setToggleState(true, juce::dontSendNotification);
  goertzelButton.onClick = [this] {
    showGoertzel = goertzelButton.getToggleState();
    repaint();
  };
  goertzelButton.setColour(juce::ToggleButton::textColourId, Col::text);
  goertzelButton.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffaa55ff));
  addAndMakeVisible(goertzelButton);

  // Envelope toggle
  envelopeButton.setToggleState(true, juce::dontSendNotification);
  envelopeButton.onClick = [this] {
    showEnvelope = envelopeButton.getToggleState();
    repaint();
  };
  envelopeButton.setColour(juce::ToggleButton::textColourId, Col::text);
  envelopeButton.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xffff8800));
  addAndMakeVisible(envelopeButton);

  // Setup FFT size combo
  fftSizeCombo.addItem("512", 1);
  fftSizeCombo.addItem("1024", 2);
  fftSizeCombo.addItem("2048", 3);
  fftSizeCombo.addItem("4096", 4);
  fftSizeCombo.setSelectedId(3, juce::dontSendNotification); // Default 2048
  fftSizeCombo.onChange = [this] {
    int id = fftSizeCombo.getSelectedId();
    if (id == 1)
      analyzer.setFFTSize(SpectrumAnalyzer::FFTSize::Size512);
    else if (id == 2)
      analyzer.setFFTSize(SpectrumAnalyzer::FFTSize::Size1024);
    else if (id == 3)
      analyzer.setFFTSize(SpectrumAnalyzer::FFTSize::Size2048);
    else if (id == 4)
      analyzer.setFFTSize(SpectrumAnalyzer::FFTSize::Size4096);
  };
  addAndMakeVisible(fftSizeCombo);

  fftSizeLabel.setText("FFT Size", juce::dontSendNotification);
  fftSizeLabel.setFont(juce::Font(11.0f));
  fftSizeLabel.setColour(juce::Label::textColourId, Col::subtext);
  fftSizeLabel.setJustificationType(juce::Justification::centredRight);
  addAndMakeVisible(fftSizeLabel);

  // Setup floor dB combo
  floorDbCombo.addItem("-40 dB", 1);
  floorDbCombo.addItem("-60 dB", 2);
  floorDbCombo.addItem("-80 dB", 3);
  floorDbCombo.addItem("-100 dB", 4);
  floorDbCombo.addItem("-150 dB", 5);
  floorDbCombo.addItem("-200 dB", 6);
  floorDbCombo.setSelectedId(5, juce::dontSendNotification); // Default -150 dB
  floorDbCombo.onChange = [this] {
    int id = floorDbCombo.getSelectedId();
    if (id == 1)
      setFloorDb(-40.0f);
    else if (id == 2)
      setFloorDb(-60.0f);
    else if (id == 3)
      setFloorDb(-80.0f);
    else if (id == 4)
      setFloorDb(-100.0f);
    else if (id == 5)
      setFloorDb(-150.0f);
    else if (id == 6)
      setFloorDb(-200.0f);
  };
  addAndMakeVisible(floorDbCombo);

  floorDbLabel.setText("Floor", juce::dontSendNotification);
  floorDbLabel.setFont(juce::Font(11.0f));
  floorDbLabel.setColour(juce::Label::textColourId, Col::subtext);
  floorDbLabel.setJustificationType(juce::Justification::centredRight);
  addAndMakeVisible(floorDbLabel);

  // Start timer for processing
  startTimer(30); // ~30 FPS
}

SpectrumDisplayComponent::~SpectrumDisplayComponent() { stopTimer(); }

//==============================================================================
void SpectrumDisplayComponent::prepare(double sampleRate, int numChannels) {
  // Only update if sample rate actually changed
  if (currentSampleRate != sampleRate || currentNumChannels != numChannels) {
    currentSampleRate = sampleRate;
    currentNumChannels = numChannels;
    analyzer.prepare(sampleRate, numChannels);
    
    reset();
  }
}

void SpectrumDisplayComponent::reset() {
  analyzer.reset();
  cachedGoertzelPower.clear();
  cachedGoertzelFreqsHz.clear();
  cachedGoertzelAvgPower   = 1e-9f;
  cachedGoertzelNumSamples = 0;
}

//==============================================================================
void SpectrumDisplayComponent::pushAudioSamples(const float *inputSamples,
                                                 const float *outputSamples,
                                                 int numSamples) {
  // Push each sample to the analyzer (double buffering handled internally)
  for (int i = 0; i < numSamples; ++i) {
    analyzer.pushSample(inputSamples[i], outputSamples[i]);
  }
}

//==============================================================================
void SpectrumDisplayComponent::setFFTSize(SpectrumAnalyzer::FFTSize size) {
  analyzer.setFFTSize(size);
}


//==============================================================================
void SpectrumDisplayComponent::setFloorDb(float floorDbValue) {
  floorDb = floorDbValue;
  repaint();
}

void SpectrumDisplayComponent::restoreState(bool enabled, bool input, bool output,
                                            bool goertzel, int fftSizeId, int floorDbId) {
  spectrumEnabled = enabled;
  enableButton.setToggleState(enabled, juce::dontSendNotification);

  showInput    = input;
  showOutput   = output;
  showGoertzel = goertzel;

  // sendNotification so onChange fires → updates analyzer + floorDb member
  fftSizeCombo.setSelectedId(fftSizeId, juce::sendNotification);
  floorDbCombo.setSelectedId(floorDbId, juce::sendNotification);

  repaint();
}

//==============================================================================
void SpectrumDisplayComponent::paint(juce::Graphics &g) {
  // Background
  g.fillAll(Col::background);

  // Draw spectrum
  drawSpectrum(g);
}

void SpectrumDisplayComponent::resized() {
  // Controls bar at the bottom: [Enable] [FFT Size lbl] [FFT combo] [Floor lbl] [Floor combo]
  const int ctrlH = 22;
  const int ctrlY = getHeight() - ctrlH - 4;
  const int lblW  = 52;
  const int comboW = 76;
  const int gap   = 8;

  int x = 10;
  enableButton.setBounds(x, ctrlY, 130, ctrlH);
  x += 130 + gap * 2;

  goertzelButton.setBounds(x, ctrlY, 75, ctrlH);
  x += 75 + gap;

  envelopeButton.setBounds(x, ctrlY, 75, ctrlH);
  x += 75 + gap * 2;

  fftSizeLabel.setBounds(x, ctrlY, lblW, ctrlH);
  x += lblW + 2;
  fftSizeCombo.setBounds(x, ctrlY, comboW, ctrlH);
  x += comboW + gap * 2;

  floorDbLabel.setBounds(x, ctrlY, lblW, ctrlH);
  x += lblW + 2;
  floorDbCombo.setBounds(x, ctrlY, comboW, ctrlH);
}

//==============================================================================
void SpectrumDisplayComponent::timerCallback() {
  // Skip processing if disabled
  if (!spectrumEnabled) {
    repaint(); // Still repaint to show disabled message
    return;
  }

  // Process FFT if buffer is ready (double buffering)
  analyzer.processIfBufferReady();

  // Repaint to display updated spectrum
  repaint();
}

//==============================================================================
void SpectrumDisplayComponent::updateFromProcessor(
    NotchFilterAudioProcessor &processor) {
  if (!spectrumEnabled) return;

  // Sync Goertzel noise floor with GUI floor setting
  processor.setGoertzelFloorDb(floorDb);

  std::vector<float> inputSamples, outputSamples;
  processor.getAudioForAnalysis(inputSamples, outputSamples, analyzer.getFFTSizeValue());

  if (!inputSamples.empty() && !outputSamples.empty()) {
    const int numSamples = static_cast<int>(inputSamples.size());
    pushAudioSamples(inputSamples.data(), outputSamples.data(), numSamples);
  }

  // Read Goertzel data directly from detector's analyzer — no extra computation,
  // no vector copying on the audio thread. GUI caches locally for paint().
  {
    juce::ScopedLock sl(processor.getDataLock());
    const auto& detector = processor.getHowlingDetector();
    const auto& ga = detector.getAnalyzer();
    cachedGoertzelPower         = ga.getPower();
    cachedGoertzelFreqsHz       = ga.getFrequenciesHz();
    cachedGoertzelEnvelope      = detector.getEnvelope();
    cachedGoertzelSmoothEnvelope = detector.getSmoothEnvelope();
    cachedGoertzelAvgPower      = ga.getAveragePower();
    cachedGoertzelNumSamples    = ga.getLastNumSamples();

    // Cache valid peaks for red-dot display
    cachedGoertzelPeaks.clear();
    {
      juce::ScopedLock sl(processor.getDataLock());
      const auto peaksInfo = processor.getLatestDetectorPeaks();
      for (const auto& p : peaksInfo.peaks)
        if (p.valid)
          cachedGoertzelPeaks.push_back({ p.fHz, p.P });
    }
  }
}

//==============================================================================
void SpectrumDisplayComponent::drawSpectrum(juce::Graphics &g) {
  const int controlHeight = 50;
  const int labelHeight = 20; // Space for frequency labels below
  const int labelLeftWidth = 50; // Space for dB labels on left
  const int spectrumHeight = getHeight() - controlHeight - labelHeight - 10;
  const int spectrumY = 5;
  const int spectrumWidth = getWidth() - labelLeftWidth - 20;
  const int spectrumX = 10 + labelLeftWidth; // Leave space for dB labels

  if (spectrumHeight <= 0 || spectrumWidth <= 0) {
    // Draw debug message if size is invalid
    g.setColour(Col::text);
    g.setFont(juce::Font(12.0f));
    g.drawText("Invalid spectrum size: " + juce::String(spectrumWidth) + "x" + juce::String(spectrumHeight),
               10, 10, 300, 20, juce::Justification::left);
    return;
  }

  // Background for spectrum
  g.setColour(Col::surface.withAlpha(0.5f));
  g.fillRect(spectrumX, spectrumY, spectrumWidth, spectrumHeight);

  // Draw horizontal grid lines (dB) - inside grid area
  const float dbMin = floorDb;
  const float dbMax = 20.0f; // +20 dB headroom to show positive values
  const float dbRange = dbMax - dbMin;
  const float majorStep = (dbRange <= 40.0f) ? 10.0f : 20.0f;
  const float minorStep = majorStep / 2.0f;
  
  // Draw minor horizontal grid lines (lighter)
  g.setColour(Col::accent.withAlpha(0.12f));
  for (float db = dbMax; db >= dbMin; db -= majorStep) {
    const float minorDb = db - minorStep;
    if (minorDb >= dbMin) {
      const float y = spectrumY + spectrumHeight * (1.0f - (minorDb - dbMin) / dbRange);
      g.drawHorizontalLine(static_cast<int>(y), spectrumX, spectrumX + spectrumWidth);
    }
  }
  
  // Draw major horizontal grid lines (darker)
  g.setColour(Col::accent.withAlpha(0.25f));
  for (float db = dbMax; db >= dbMin; db -= majorStep) {
    const float y = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);
    g.drawHorizontalLine(static_cast<int>(y), spectrumX, spectrumX + spectrumWidth);
  }
  
  // Draw dB labels on the left side (outside grid)
  g.setFont(juce::Font(9.0f));
  g.setColour(Col::subtext);
  for (float db = dbMax; db >= dbMin; db -= majorStep) {
    const float y = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);
    // Draw label on the left, outside the grid
    g.drawText(juce::String(static_cast<int>(db)) + " dB", 
               10, static_cast<int>(y) - 8, labelLeftWidth - 5, 16, 
               juce::Justification::right);
  }

  // Frequency labels - always use linear scale
  // Get sample rate from analyzer for consistency
  const double analyzerSampleRate = analyzer.getSampleRate();
  const float usedSampleRate = (analyzerSampleRate > 0) ? static_cast<float>(analyzerSampleRate) : currentSampleRate;
  const float nyquist = usedSampleRate * 0.5f;
  
  // Map frequency labels to match FFT bins: bin i = (i * sampleRate) / fftSize
  // Since we draw all bins from 0Hz to nyquist, labels should also map from 0Hz to nyquist
  std::vector<float> freqLabels;
  
  // Generate frequency labels: evenly spaced from 0Hz to nyquist
  // Use nice round numbers for labels
  const int numLabels = 10; // Number of labels to show
  
  // Generate evenly spaced frequencies, rounded to nice values
  for (int i = 0; i <= numLabels; ++i) {
    float freq = (nyquist * i) / numLabels;
    
    // Round to nice values for display
    if (freq >= 1000.0f) {
      // Round to nearest 100 Hz for kHz range
      freq = std::round(freq / 100.0f) * 100.0f;
    } else if (freq >= 100.0f) {
      // Round to nearest 10 Hz for hundreds range
      freq = std::round(freq / 10.0f) * 10.0f;
    } else if (freq >= 10.0f) {
      // Round to nearest 5 Hz for tens range
      freq = std::round(freq / 5.0f) * 5.0f;
    } else {
      // Round to nearest 1 Hz for single digits
      freq = std::round(freq);
    }
    
    // Clamp to valid range (0Hz to nyquist)
    freq = juce::jlimit(0.0f, nyquist, freq);
    freqLabels.push_back(freq);
  }

  // Remove duplicates and sort
  std::sort(freqLabels.begin(), freqLabels.end());
  freqLabels.erase(std::unique(freqLabels.begin(), freqLabels.end()), freqLabels.end());

  // Helper function to map frequency to x position (always linear)
  // Map directly: frequency / nyquist = normalized position (0 to 1)
  auto freqToX = [&](float freq) -> float {
    if (freq <= 0.0f) return spectrumX;
    if (freq >= nyquist) return spectrumX + spectrumWidth;
    
    // Direct mapping: freq / nyquist = position ratio
    const float normalized = freq / nyquist;
    const float x = spectrumX + spectrumWidth * normalized;
    
    // #region agent log - Hypothesis E: Frequency to X mapping (sample frequencies)
//    static int freqLogCounter = 0;
//    if (freqLogCounter++ % 50 == 0 && freq >= 100.0f && freq <= 20000.0f) {
//      std::ofstream logFile("/Users/jimmy/Working/NgheRo/nghero.vn/.cursor/debug.log", std::ios::app);
//      if (logFile.is_open()) {
//        logFile << R"({"id":"log_freq_to_x","timestamp":)" << juce::Time::getMillisecondCounterHiRes()
//                << R"(,"location":"SpectrumDisplayComponent.cpp:334","message":"Frequency to X mapping","data":{"freq":)" << freq
//                << R"(,"nyquist":)" << nyquist << R"(,"normalized":)" << normalized
//                << R"(,"x":)" << x << R"(,"spectrumX":)" << spectrumX << R"(,"spectrumWidth":)" << spectrumWidth
//                << R"(},"runId":"run1","hypothesisId":"E"})" << "\n";
//      }
//    }
    // #endregion
    
    return x;
  };

  // Draw X axis labels (frequency Hz or FFT bin index, controlled by kShowFrequencyAxis)
  const int numBinsForLabels = analyzer.getFFTSizeValue() / 2;

  int binLabelStep = 1;
  if (numBinsForLabels > 500) binLabelStep = 100;
  else if (numBinsForLabels > 200) binLabelStep = 50;
  else if (numBinsForLabels > 100) binLabelStep = 20;
  else if (numBinsForLabels > 50) binLabelStep = 10;

  float lastLabelX = -1000.0f;
  const float minLabelSpacing = 40.0f;

  for (int binIdx = 0; binIdx <= numBinsForLabels; binIdx += binLabelStep) {
    const float normalized = static_cast<float>(binIdx) / static_cast<float>(numBinsForLabels);
    const float x = spectrumX + spectrumWidth * normalized;

    if (x < spectrumX || x > spectrumX + spectrumWidth) continue;
    if (std::abs(x - lastLabelX) < minLabelSpacing && lastLabelX > 0) continue;

    g.setColour(Col::accent.withAlpha(0.25f));
    g.drawVerticalLine(static_cast<int>(x), spectrumY, spectrumY + spectrumHeight);

    g.setColour(Col::subtext);
    juce::String label;
    if (kShowFrequencyAxis) {
      const float freqHz = normalized * nyquist;
      if (freqHz >= 1000.0f)
        label = juce::String(freqHz / 1000.0f, 1) + "k";
      else
        label = juce::String(static_cast<int>(freqHz));
    } else {
      label = juce::String(binIdx);
    }

    g.drawText(label, static_cast<int>(x) - 25,
               spectrumY + spectrumHeight + 5, 50, 14,
               juce::Justification::centred);
    lastLabelX = x;
  }
  
  // Draw border around spectrum area
  g.setColour(Col::accent.withAlpha(0.4f));
  g.drawRect(spectrumX, spectrumY, spectrumWidth, spectrumHeight, 1);

  // Helper function to map frequency to x position (always linear)
  auto frequencyToX = [&](float frequency) -> float {
    if (frequency <= 0.0f) return spectrumX;
    if (frequency >= nyquist) return spectrumX + spectrumWidth;
    
    // Direct mapping: frequency / nyquist = normalized position
    const float normalized = frequency / nyquist;
    return spectrumX + spectrumWidth * normalized;
  };

  // Only draw spectrum if enabled
  if (!spectrumEnabled) {
    // Draw disabled message
    g.setColour(Col::subtext.withAlpha(0.5f));
    g.setFont(juce::Font(14.0f));
    g.drawText("Spectrum Analyzer Disabled", spectrumX, spectrumY, 
               spectrumWidth, spectrumHeight, juce::Justification::centred);
    return;
  }

  // Get raw spectrum data (FFT bins, not resampled)
  // FFT size / 2 = number of bins (e.g., FFT 2048 → 1024 bins)
  const int numBins = analyzer.getFFTSizeValue() / 2;
  if (numBins <= 0) return;

  std::vector<float> inputSpectrum, outputSpectrum;
  analyzer.getRawSpectrumData(inputSpectrum, outputSpectrum);

  if (inputSpectrum.size() != numBins || outputSpectrum.size() != numBins)
    return;

  if (showOutput)
    drawOutputSpectrum(g, outputSpectrum, numBins, spectrumX, spectrumY,
                       spectrumWidth, spectrumHeight, dbMin, dbMax, dbRange);

  if (showInput)
    drawInputSpectrum(g, inputSpectrum, numBins, spectrumX, spectrumY,
                      spectrumWidth, spectrumHeight, dbMin, dbMax, dbRange);

  if (showGoertzel)
    drawGoertzelSpectrum(g, spectrumX, spectrumY, spectrumWidth, spectrumHeight,
                         dbMin, dbMax, dbRange, nyquist);

  // Legend — click để bật/tắt từng layer
  g.setFont(juce::Font(10.0f, juce::Font::bold));
  const auto legendRects = getLegendRects();

  // Input
  g.setColour(juce::Colour(0xffff8800).withAlpha(showInput ? 0.9f : 0.3f));
  if (!showInput) {
    g.drawRect(legendRects[0].reduced(1), 1);
  }
  g.drawText("Input", legendRects[0], juce::Justification::centredLeft);

  // Output
  g.setColour(juce::Colour(0xff00ccff).withAlpha(showOutput ? 0.85f : 0.3f));
  if (!showOutput) {
    g.drawRect(legendRects[1].reduced(1), 1);
  }
  g.drawText("Output", legendRects[1], juce::Justification::centredLeft);

  // Goertzel
  g.setColour(juce::Colour(0xffaa55ff).withAlpha(showGoertzel ? 0.85f : 0.3f));
  if (!showGoertzel) {
    g.drawRect(legendRects[2].reduced(1), 1);
  }
  g.drawText("Goertzel", legendRects[2], juce::Justification::centredLeft);
  
  // Draw tooltip if mouse is over spectrum
  if (showTooltip) {
    drawTooltip(g);
  }
}

//==============================================================================
void SpectrumDisplayComponent::mouseMove(const juce::MouseEvent &e) {
  // Skip if disabled
  if (!spectrumEnabled) {
    showTooltip = false;
    return;
  }
  
  const int controlHeight = 50;
  const int labelHeight = 20;
  const int labelLeftWidth = 50;
  const int spectrumHeight = getHeight() - controlHeight - labelHeight - 10;
  const int spectrumY = 5;
  const int spectrumWidth = getWidth() - labelLeftWidth - 20;
  const int spectrumX = 10 + labelLeftWidth;
  
  // Check if mouse is over spectrum area
  if (e.x >= spectrumX && e.x <= spectrumX + spectrumWidth &&
      e.y >= spectrumY && e.y <= spectrumY + spectrumHeight) {
    mousePosition = e.getPosition();
    showTooltip = true;
    
    // Calculate bin number at mouse position
    const int labelLeftWidth = 50;
    const int spectrumWidth = getWidth() - labelLeftWidth - 20;
    const int spectrumX = 10 + labelLeftWidth;
    const int fftSizeValue = analyzer.getFFTSizeValue();
    const int numBins = fftSizeValue / 2;

    if (spectrumWidth > 0 && numBins > 0) {
      // Map mouse X to bin number
      const float normalizedX = (e.x - spectrumX) / static_cast<float>(spectrumWidth);
      const float binIdxFloat = normalizedX * numBins;
      hoverFrequency = binIdxFloat; // Store bin number
      
      // Calculate frequency from bin number: frequency = (bin * sampleRate) / fftSizeValue
      const double sampleRate = analyzer.getSampleRate();
      const float freqHz = (binIdxFloat * sampleRate) / fftSizeValue;
      hoverFrequencyHz = freqHz; // Store frequency in Hz

      // Get raw spectrum data
      std::vector<float> inputSpectrum, outputSpectrum;
      analyzer.getRawSpectrumData(inputSpectrum, outputSpectrum);

      if (!inputSpectrum.empty() && !outputSpectrum.empty()) {
        const int binIdx0 = juce::jlimit(0, numBins - 1, static_cast<int>(binIdxFloat));
        const int binIdx1 = juce::jmin(binIdx0 + 1, numBins - 1);
        const float frac = juce::jlimit(0.0f, 1.0f, binIdxFloat - binIdx0);

        // Linear interpolation between FFT bins
        hoverInputDb = inputSpectrum[binIdx0] * (1.0f - frac) + inputSpectrum[binIdx1] * frac;
        hoverOutputDb = outputSpectrum[binIdx0] * (1.0f - frac) + outputSpectrum[binIdx1] * frac;
      }
    }
    
    // Calculate Goertzel dB at hover frequency
    const auto& goertzelFreqs = cachedGoertzelFreqsHz;
    const auto& goertzelPower = cachedGoertzelPower;
    const float goertzelAvgP  = cachedGoertzelAvgPower;
    
    hoverGoertzelDb = -100.0f; // Default to invalid
    
    if (!goertzelFreqs.empty() && !goertzelPower.empty()) {
      // Find closest frequency or interpolate
      if (hoverFrequency >= goertzelFreqs.front() && hoverFrequency <= goertzelFreqs.back()) {
        // Find the two closest frequencies for interpolation
        size_t closestIdx = 0;
        float minDiff = std::abs(goertzelFreqs[0] - hoverFrequency);
        
        for (size_t i = 1; i < goertzelFreqs.size(); ++i) {
          const float diff = std::abs(goertzelFreqs[i] - hoverFrequency);
          if (diff < minDiff) {
            minDiff = diff;
            closestIdx = i;
          }
        }
        
        // Use closest point or interpolate between two points
        float power = goertzelPower[closestIdx];
        
        // Optional: Linear interpolation if we have adjacent points
        if (closestIdx > 0 && closestIdx < goertzelFreqs.size() - 1) {
          const float freq1 = goertzelFreqs[closestIdx - 1];
          const float freq2 = goertzelFreqs[closestIdx];
          const float freq3 = goertzelFreqs[closestIdx + 1];
          
          if (hoverFrequency < freq2 && hoverFrequency >= freq1) {
            // Interpolate between freq1 and freq2
            const float t = (hoverFrequency - freq1) / (freq2 - freq1);
            power = goertzelPower[closestIdx - 1] * (1.0f - t) + goertzelPower[closestIdx] * t;
          } else if (hoverFrequency > freq2 && hoverFrequency <= freq3) {
            // Interpolate between freq2 and freq3
            const float t = (hoverFrequency - freq2) / (freq3 - freq2);
            power = goertzelPower[closestIdx] * (1.0f - t) + goertzelPower[closestIdx + 1] * t;
          }
        }
        
        // power is already in dB (from GoertzelPowerAnalyzer::computePower)
        hoverGoertzelDb = power;
      }
    }
    
    repaint();
  } else {
    showTooltip = false;
    repaint();
  }
}

std::array<juce::Rectangle<int>, 3> SpectrumDisplayComponent::getLegendRects() const {
  const int spectrumX = 10 + 50; // labelLeftWidth = 50
  const int spectrumY = 5;
  return {
    juce::Rectangle<int>(spectrumX + 5,   spectrumY + 2, 52, 16), // Input
    juce::Rectangle<int>(spectrumX + 60,  spectrumY + 2, 52, 16), // Output
    juce::Rectangle<int>(spectrumX + 115, spectrumY + 2, 62, 16), // Goertzel
  };
}

void SpectrumDisplayComponent::mouseDown(const juce::MouseEvent &e) {
  if (!spectrumEnabled) return;

  const auto rects = getLegendRects();
  if (rects[0].contains(e.getPosition())) {
    showInput = !showInput;
    repaint();
  } else if (rects[1].contains(e.getPosition())) {
    showOutput = !showOutput;
    repaint();
  } else if (rects[2].contains(e.getPosition())) {
    showGoertzel = !showGoertzel;
    repaint();
  }
}

void SpectrumDisplayComponent::mouseExit(const juce::MouseEvent &) {
  showTooltip = false;
  mousePosition = juce::Point<int>(-1, -1);
  repaint();
}

//==============================================================================
float SpectrumDisplayComponent::mouseXToFrequency(float mouseX) const {
  const int labelLeftWidth = 50;
  const int spectrumWidth = getWidth() - labelLeftWidth - 20;
  const int spectrumX = 10 + labelLeftWidth;
  const float nyquist = static_cast<float>(currentSampleRate * 0.5f);
  
  if (mouseX < spectrumX) return 0.0f;
  if (mouseX > spectrumX + spectrumWidth) return nyquist;
  
  // Convert mouse X to frequency (always linear scale)
  // Map directly: normalizedX = frequency / nyquist
  const float normalizedX = (mouseX - spectrumX) / spectrumWidth;
  return normalizedX * nyquist;
}

float SpectrumDisplayComponent::mouseYToDb(float mouseY) const {
  const int controlHeight = 50;
  const int labelHeight = 20;
  const int spectrumHeight = getHeight() - controlHeight - labelHeight - 10;
  const int spectrumY = 5;

  if (mouseY < spectrumY) return 0.0f;
  if (mouseY > spectrumY + spectrumHeight) return floorDb;

  const float dbMin = floorDb;
  const float dbMax = 0.0f; // Match dbMax in drawSpectrum
  const float dbRange = dbMax - dbMin;
  const float normalizedY = 1.0f - (mouseY - spectrumY) / spectrumHeight;

  return dbMin + normalizedY * dbRange;
}

int SpectrumDisplayComponent::frequencyToBinIndex(float frequency, int numBins) const {
  const float nyquist = static_cast<float>(currentSampleRate * 0.5f);

  if (frequency < 0.0f) return 0;
  if (frequency > nyquist) return numBins - 1;

  // For Goertzel: use actual frequency array to find closest match
  // NOT linear assumption!
  if (!cachedGoertzelFreqsHz.empty() && cachedGoertzelFreqsHz.size() == (size_t)numBins) {
    int closestIdx = 0;
    float minDist = std::abs(cachedGoertzelFreqsHz[0] - frequency);

    for (int i = 1; i < numBins; ++i) {
      float dist = std::abs(cachedGoertzelFreqsHz[i] - frequency);
      if (dist < minDist) {
        minDist = dist;
        closestIdx = i;
      }
    }
    return closestIdx;
  }

  // Fallback: linear scale (for FFT or if Goertzel not available)
  const float normalized = frequency / nyquist;
  const float binIdxFloat = normalized * numBins;
  return juce::jlimit(0, numBins - 1, static_cast<int>(std::round(binIdxFloat)));
}

//==============================================================================
void SpectrumDisplayComponent::drawOutputSpectrum(juce::Graphics &g, 
                                                  const std::vector<float> &outputSpectrum, 
                                                  int numBins, 
                                                  float spectrumX, float spectrumY, 
                                                  float spectrumWidth, float spectrumHeight, 
                                                  float dbMin, float dbMax, float dbRange) {
  // Helper function to map bin number directly to x position (linear)
  auto binToX = [&](int binIdx) -> float {
    if (numBins <= 0) return spectrumX;
    const float normalized = static_cast<float>(binIdx) / static_cast<float>(numBins);
    return spectrumX + spectrumWidth * normalized;
  };

  juce::Path outputPath;
  juce::Path outputFillPath;
  bool started = false;
  float lastX = 0.0f;
  
  // Debug: Check if we have any valid data
  bool hasValidData = false;
  for (int i = 0; i < numBins; ++i) {
    if (outputSpectrum[i] > dbMin) { // Not completely silent
      hasValidData = true;
      break;
    }
  }
  
  // Iterate through bins directly - ensures x position increases monotonically
  for (int binIdx = 0; binIdx < numBins; ++binIdx) {
    // Map bin number directly to x position (linear mapping)
    const float x = binToX(binIdx);
    
    // Get dB value for this bin
    const float db = outputSpectrum[binIdx];
    const float dbClamped = juce::jlimit(dbMin, dbMax, db);
    const float y = spectrumY + spectrumHeight * (1.0f - (dbClamped - dbMin) / dbRange);

    if (!started) {
      outputPath.startNewSubPath(x, y);
      outputFillPath.startNewSubPath(x, spectrumY + spectrumHeight);
      outputFillPath.lineTo(x, y);
      lastX = x;
      started = true;
    } else {
      // Only draw if x increases (strictly greater) to ensure monotonic increase
      // Skip points with same x to avoid drawing backwards or creating duplicate points
      // This ensures the path always moves from left to right
      if (x > lastX) {
        outputPath.lineTo(x, y);
        outputFillPath.lineTo(x, y);
        lastX = x;
      }
      // Skip if x == lastX or x < lastX (shouldn't happen with linear mapping, but be safe)
    }
  }
  
  // Debug: Draw a message if no valid data
  if (!hasValidData && numBins > 0) {
    g.setColour(Col::text.withAlpha(0.7f));
    g.setFont(juce::Font(11.0f));
    g.drawText("No audio data - play audio to see spectrum", 
                spectrumX + 10, spectrumY + spectrumHeight / 2 - 10, 
                spectrumWidth - 20, 20, juce::Justification::centred);
  }
  
  // Close fill path
  if (started) {
    outputFillPath.lineTo(lastX, spectrumY + spectrumHeight);
    outputFillPath.closeSubPath();
  }
  
  // Draw output fill (cyan with low alpha)
  if (started && outputFillPath.getBounds().getHeight() > 0) {
    g.setColour(juce::Colour(0xff00aaff).withAlpha(0.15f)); // Cyan fill
    g.fillPath(outputFillPath);
  }

  // Draw output line (cyan, more visible)
  if (started && outputPath.getBounds().getWidth() > 0) {
    g.setColour(juce::Colour(0xff00ccff).withAlpha(0.85f)); // Bright cyan
    g.strokePath(outputPath, juce::PathStrokeType(2.0f));
  }

  // Draw average dB line (dashed, cyan)
  if (started && numBins > 0) {
    float sumDb = 0.0f; int count = 0;
    for (int i = 0; i < numBins; ++i) {
      const float db = outputSpectrum[i];
      if (db > dbMin) { sumDb += db; ++count; }
    }
    if (count > 0) {
      const float avgDb = juce::jlimit(dbMin, dbMax, sumDb / count);
      const float avgY = spectrumY + spectrumHeight * (1.0f - (avgDb - dbMin) / dbRange);
      g.setColour(juce::Colour(0xff00ccff).withAlpha(0.5f));
      const float dash = 7.0f, gap = 4.0f;
      for (float x = spectrumX; x < spectrumX + spectrumWidth; x += dash + gap)
        g.drawLine(x, avgY, std::min(x + dash, spectrumX + spectrumWidth), avgY, 1.0f);
      g.setFont(juce::Font(9.0f));
      g.drawText("~" + juce::String(avgDb, 1) + "dB",
                 (int)(spectrumX + spectrumWidth * 0.33f), (int)avgY - 11, 60, 11,
                 juce::Justification::left);
    }
  }
}

//==============================================================================
void SpectrumDisplayComponent::drawInputSpectrum(juce::Graphics &g, 
                                                 const std::vector<float> &inputSpectrum, 
                                                 int numBins, 
                                                 float spectrumX, float spectrumY, 
                                                 float spectrumWidth, float spectrumHeight, 
                                                 float dbMin, float dbMax, float dbRange) {
  // Helper function to map bin number directly to x position (linear)
  auto binToX = [&](int binIdx) -> float {
    if (numBins <= 0) return spectrumX;
    const float normalized = static_cast<float>(binIdx) / static_cast<float>(numBins);
    return spectrumX + spectrumWidth * normalized;
  };

  juce::Path inputPath;
  juce::Path inputFillPath;
  bool started = false;
  float lastX = 0.0f;
  
  // Iterate through bins directly - ensures x position increases monotonically
  for (int binIdx = 0; binIdx < numBins; ++binIdx) {
    // Map bin number directly to x position (linear mapping)
    const float x = binToX(binIdx);
    
    // Get dB value for this bin
    const float db = inputSpectrum[binIdx];
    const float dbClamped = juce::jlimit(dbMin, dbMax, db);
    const float y = spectrumY + spectrumHeight * (1.0f - (dbClamped - dbMin) / dbRange);

    if (!started) {
      inputPath.startNewSubPath(x, y);
      inputFillPath.startNewSubPath(x, spectrumY + spectrumHeight);
      inputFillPath.lineTo(x, y);
      lastX = x;
      started = true;
    } else {
      // Only draw if x increases (strictly greater) to ensure monotonic increase
      // Skip points with same x to avoid drawing backwards or creating duplicate points
      // This ensures the path always moves from left to right
      if (x > lastX) {
        inputPath.lineTo(x, y);
        inputFillPath.lineTo(x, y);
        lastX = x;
      }
      // Skip if x == lastX or x < lastX (shouldn't happen with linear mapping, but be safe)
    }
  }
  
  // Close fill path
  if (started) {
    inputFillPath.lineTo(lastX, spectrumY + spectrumHeight);
    inputFillPath.closeSubPath();
  }
  
  // Draw input fill (orange with low alpha)
  if (started && inputFillPath.getBounds().getHeight() > 0) {
    g.setColour(juce::Colour(0xffff6600).withAlpha(0.15f)); // Orange fill
    g.fillPath(inputFillPath);
  }

  // Draw input line (orange/red, more visible)
  if (started && inputPath.getBounds().getWidth() > 0) {
    g.setColour(juce::Colour(0xffff8800).withAlpha(0.9f)); // Bright orange
    g.strokePath(inputPath, juce::PathStrokeType(2.0f));
  }

  // Draw average dB line (dashed, orange)
  if (started && numBins > 0) {
    float sumDb = 0.0f; int count = 0;
    for (int i = 0; i < numBins; ++i) {
      const float db = inputSpectrum[i];
      if (db > dbMin) { sumDb += db; ++count; }
    }
    if (count > 0) {
      const float avgDb = juce::jlimit(dbMin, dbMax, sumDb / count);
      const float avgY = spectrumY + spectrumHeight * (1.0f - (avgDb - dbMin) / dbRange);
      g.setColour(juce::Colour(0xffff8800).withAlpha(0.5f));
      const float dash = 7.0f, gap = 4.0f;
      for (float x = spectrumX; x < spectrumX + spectrumWidth; x += dash + gap)
        g.drawLine(x, avgY, std::min(x + dash, spectrumX + spectrumWidth), avgY, 1.0f);
      g.setFont(juce::Font(9.0f));
      g.drawText("~" + juce::String(avgDb, 1) + "dB",
                 (int)(spectrumX + spectrumWidth * 0.05f), (int)avgY - 11, 60, 11,
                 juce::Justification::left);
    }
  }
}

//==============================================================================
void SpectrumDisplayComponent::drawGoertzelSpectrum(juce::Graphics &g, 
                                                     float spectrumX, float spectrumY, 
                                                     float spectrumWidth, float spectrumHeight, 
                                                     float dbMin, float dbMax, float dbRange, 
                                                     float nyquist) {
  // Helper function to map frequency to x position (always linear)
  auto freqToX = [&](float frequency) -> float {
    if (frequency <= 0.0f) return spectrumX;
    if (frequency >= nyquist) return spectrumX + spectrumWidth;
    
    // Direct mapping: frequency / nyquist = normalized position
    const float normalized = frequency / nyquist;
    return spectrumX + spectrumWidth * normalized;
  };
  
  const auto& goertzelFreqs = cachedGoertzelFreqsHz;
  const auto& goertzelPower = cachedGoertzelPower;
  const float goertzelAvgP  = cachedGoertzelAvgPower;

  if (!goertzelFreqs.empty() && !goertzelPower.empty()) {
    const float goertzelFreqMin = goertzelFreqs.front();
    const float goertzelFreqMax = goertzelFreqs.back();

    juce::Path goertzelPath;
    juce::Path goertzelFillPath;
    bool goertzelStarted = false;
    float lastGoertzelX = 0.0f;

    const auto& goertzelEnv = cachedGoertzelEnvelope;

    // Helper for envelope line and avgP line (raw dB → clamped display dB)
    auto powerToDb = [&](float p) -> float {
      return juce::jlimit(dbMin, dbMax, p);
    };

    for (size_t i = 0; i < goertzelFreqs.size(); ++i) {
      const float freq = goertzelFreqs[i];
      if (freq < goertzelFreqMin || freq > goertzelFreqMax || freq > nyquist) continue;

      const float x = freqToX(freq);

      // Chỉ hiện phần nhú ra khỏi envelope (prominence >= 0)
      // Nếu power <= envelope thì clamp về envelope (không hiện dưới đường envelope)
      const float env = (i < goertzelEnv.size()) ? goertzelEnv[i] : dbMin;
      const float raw = goertzelPower[i];
      const float db  = juce::jlimit(dbMin, dbMax, std::max(raw, env));
      const float y = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);

      if (!goertzelStarted) {
        goertzelPath.startNewSubPath(x, y);
        goertzelFillPath.startNewSubPath(x, spectrumY + spectrumHeight);
        goertzelFillPath.lineTo(x, y);
        goertzelStarted = true;
      } else {
        goertzelPath.lineTo(x, y);
        goertzelFillPath.lineTo(x, y);
      }
      lastGoertzelX = x;
    }

    if (goertzelStarted) {
      goertzelFillPath.lineTo(lastGoertzelX, spectrumY + spectrumHeight);
      goertzelFillPath.closeSubPath();
    }

    // Purple mờ nhè nhè
    if (goertzelStarted && goertzelFillPath.getBounds().getHeight() > 0) {
      g.setColour(juce::Colour(0xffaa55ff).withAlpha(0.18f));
      g.fillPath(goertzelFillPath);
    }
    if (goertzelStarted && goertzelPath.getBounds().getWidth() > 0) {
      g.setColour(juce::Colour(0xffaa55ff).withAlpha(0.6f));
      g.strokePath(goertzelPath, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
    }

    // Draw envelope curve (if enabled and available)
    const auto& envelopePower = cachedGoertzelEnvelope;
    if (showEnvelope && !envelopePower.empty() && envelopePower.size() == goertzelPower.size()) {
      juce::Path envelopePath;
      bool envelopeStarted = false;
      float lastEnvelopeX = 0.0f;

      for (size_t i = 0; i < goertzelFreqs.size(); ++i) {
        const float freq = goertzelFreqs[i];
        if (freq < goertzelFreqMin || freq > goertzelFreqMax || freq > nyquist) continue;

        const float x = freqToX(freq);
        const float db = powerToDb(envelopePower[i]);
        const float y = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);

        if (!envelopeStarted) {
          envelopePath.startNewSubPath(x, y);
          envelopeStarted = true;
        } else {
          envelopePath.lineTo(x, y);
        }
        lastEnvelopeX = x;
      }

      // Draw envelope curve (orange/red, thicker)
      if (envelopeStarted && envelopePath.getBounds().getWidth() > 0) {
        g.setColour(juce::Colour(0xffff8800).withAlpha(0.7f));  // Orange
        g.strokePath(envelopePath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                                         juce::PathStrokeType::rounded));
      }
    }

    // Draw smooth envelope curve (cyan, thinner — spectral average)
    const auto& smoothEnv = cachedGoertzelSmoothEnvelope;
    if (showEnvelope && !smoothEnv.empty() && smoothEnv.size() == goertzelPower.size()) {
      juce::Path smoothPath;
      bool smoothStarted = false;
      for (size_t i = 0; i < goertzelFreqs.size(); ++i) {
        const float freq = goertzelFreqs[i];
        if (freq < goertzelFreqMin || freq > goertzelFreqMax || freq > nyquist) continue;
        const float x  = freqToX(freq);
        const float db = powerToDb(smoothEnv[i]);
        const float y  = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);
        if (!smoothStarted) { smoothPath.startNewSubPath(x, y); smoothStarted = true; }
        else                  smoothPath.lineTo(x, y);
      }
      if (smoothStarted && smoothPath.getBounds().getWidth() > 0) {
        g.setColour(juce::Colour(0xff00ccff).withAlpha(0.6f));  // Cyan
        g.strokePath(smoothPath, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
      }
    }

    // Draw detected peaks as red dots
    if (!cachedGoertzelPeaks.empty()) {
      g.setColour(juce::Colour(0xffff2222));
      for (const auto& pk : cachedGoertzelPeaks) {
        if (pk.freqHz < goertzelFreqMin || pk.freqHz > goertzelFreqMax || pk.freqHz > nyquist) continue;
        const float x  = freqToX(pk.freqHz);
        const float db = juce::jlimit(dbMin, dbMax, pk.powerDb);
        const float y  = spectrumY + spectrumHeight * (1.0f - (db - dbMin) / dbRange);
        g.fillEllipse(x - 4.0f, y - 4.0f, 8.0f, 8.0f);
        // Frequency label above dot
        g.setFont(juce::Font(9.0f));
        g.drawText(juce::String((int)pk.freqHz) + "Hz",
                   (int)(x - 20), (int)(y - 15), 40, 11,
                   juce::Justification::centred);
      }
    }

    // Draw average power line (dashed, purple)
    if (goertzelStarted) {
      const float avgDb = juce::jlimit(dbMin, dbMax, powerToDb(goertzelAvgP));
      const float avgY = spectrumY + spectrumHeight * (1.0f - (avgDb - dbMin) / dbRange);
      g.setColour(juce::Colour(0xffaa55ff).withAlpha(0.5f));
      const float dash = 7.0f, gap = 4.0f;
      for (float x = spectrumX; x < spectrumX + spectrumWidth; x += dash + gap)
        g.drawLine(x, avgY, std::min(x + dash, spectrumX + spectrumWidth), avgY, 1.0f);
      g.setFont(juce::Font(9.0f));
      g.drawText("~" + juce::String(avgDb, 1) + "dB",
                 (int)(spectrumX + spectrumWidth * 0.66f), (int)avgY - 11, 60, 11,
                 juce::Justification::left);
    }
  }
}

//==============================================================================
void SpectrumDisplayComponent::drawTooltip(juce::Graphics &g) {
  if (mousePosition.x < 0 || mousePosition.y < 0 || !spectrumEnabled)
    return;
  
  const int controlHeight = 50;
  const int labelHeight = 20;
  const int labelLeftWidth = 50;
  const int spectrumHeight = getHeight() - controlHeight - labelHeight - 10;
  const int spectrumY = 5;
  const int spectrumWidth = getWidth() - labelLeftWidth - 20;
  const int spectrumX = 10 + labelLeftWidth;
  
  // Format bin number and frequency text
  juce::String binText = juce::String(static_cast<int>(hoverFrequency)) + " (" +
                         juce::String(hoverFrequency, 2) + " bin)";
  juce::String freqText = juce::String(hoverFrequencyHz, 1) + " Hz";

  // Format dB text
  juce::String inputDbText = juce::String(hoverInputDb, 1) + " dB";
  juce::String outputDbText = juce::String(hoverOutputDb, 1) + " dB";
  juce::String goertzelDbText = juce::String(hoverGoertzelDb, 1) + " dB";
  
  // Calculate tooltip position (to the right of mouse, or left if too close to edge)
  const int tooltipWidth = 140; // Increased width for frequency display
  const int tooltipHeight = hoverGoertzelDb > floorDb ? 100 : 80; // Increase height for frequency
  int tooltipX = mousePosition.x + 15;
  int tooltipY = mousePosition.y - tooltipHeight / 2;
  
  // Adjust if too close to right edge
  if (tooltipX + tooltipWidth > getWidth() - 10) {
    tooltipX = mousePosition.x - tooltipWidth - 15;
  }
  
  // Clamp Y position
  tooltipY = juce::jmax(spectrumY + 5, 
                        juce::jmin(tooltipY, spectrumY + spectrumHeight - tooltipHeight - 5));
  
  // Draw tooltip background
  g.setColour(Col::surface.withAlpha(0.95f));
  g.fillRoundedRectangle(tooltipX, tooltipY, tooltipWidth, tooltipHeight, 4.0f);
  
  // Draw tooltip border
  g.setColour(Col::accent.withAlpha(0.8f));
  g.drawRoundedRectangle(tooltipX, tooltipY, tooltipWidth, tooltipHeight, 4.0f, 1.5f);
  
  // Draw text
  g.setFont(juce::Font(10.0f, juce::Font::bold));
  g.setColour(Col::text);
  
  const int padding = 8;
  int yPos = tooltipY + padding + 12;
  
  // Frequency (most important, show first)
  g.drawText("Freq: " + freqText, tooltipX + padding, yPos,
             tooltipWidth - padding * 2, 14, juce::Justification::left);
  yPos += 16;
  
  // Bin number
  g.drawText("Bin: " + binText, tooltipX + padding, yPos,
             tooltipWidth - padding * 2, 14, juce::Justification::left);
  yPos += 16;
  
  // Input dB
  g.setColour(juce::Colour(0xffff8800)); // Orange
  g.drawText("In: " + inputDbText, tooltipX + padding, yPos, 
             tooltipWidth - padding * 2, 14, juce::Justification::left);
  yPos += 16;
  
  // Output dB
  g.setColour(juce::Colour(0xff00ccff)); // Cyan
  g.drawText("Out: " + outputDbText, tooltipX + padding, yPos, 
             tooltipWidth - padding * 2, 14, juce::Justification::left);
  yPos += 16;
  
  // Goertzel dB (only show if within valid frequency range)
    g.setColour(juce::Colour(0xffff00ff)); // Magenta
    g.drawText("Goertzel: " + goertzelDbText, tooltipX + padding, yPos,
               tooltipWidth - padding * 2, 14, juce::Justification::left);

  
  // Draw crosshair at mouse position
  g.setColour(Col::text.withAlpha(0.6f));
  g.drawVerticalLine(mousePosition.x, spectrumY, spectrumY + spectrumHeight);
  g.drawHorizontalLine(mousePosition.y, spectrumX, spectrumX + spectrumWidth);
}
