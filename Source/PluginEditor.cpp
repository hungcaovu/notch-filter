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
  setSize(700, 870); // Extra row for HPF controls + spectrum display + peaks text box

  lnf = std::make_unique<NotchLookAndFeel>();
  setLookAndFeel(lnf.get());

  // Setup spectrum display component
  addAndMakeVisible(spectrumDisplay);
  
  // Setup peaks display text box
  peaksLabel.setText("Detected Peaks:", juce::dontSendNotification);
  peaksLabel.setFont(juce::Font(12.0f, juce::Font::bold));
  peaksLabel.setColour(juce::Label::textColourId, Col::text);
  addAndMakeVisible(peaksLabel);
  
  peaksDisplay.setMultiLine(true);
  peaksDisplay.setReadOnly(true);
  peaksDisplay.setScrollbarsShown(true);
  peaksDisplay.setCaretVisible(false);
  peaksDisplay.setColour(juce::TextEditor::backgroundColourId, Col::surface);
  peaksDisplay.setColour(juce::TextEditor::textColourId, Col::text);
  peaksDisplay.setColour(juce::TextEditor::outlineColourId, Col::accent);
  peaksDisplay.setFont(juce::Font(11.0f));
  peaksDisplay.setText("No peaks detected yet...");
  addAndMakeVisible(peaksDisplay);

  // Setup howling log text box
  howlingLogLabel.setText("Howling Log:", juce::dontSendNotification);
  howlingLogLabel.setFont(juce::Font(12.0f, juce::Font::bold));
  howlingLogLabel.setColour(juce::Label::textColourId, Col::text);
  addAndMakeVisible(howlingLogLabel);
  howlingLogLabel.setVisible(false); // Hidden by default

  howlingLog.setMultiLine(true);
  howlingLog.setReadOnly(true);
  howlingLog.setScrollbarsShown(true);
  howlingLog.setCaretVisible(false);
  howlingLog.setColour(juce::TextEditor::backgroundColourId, Col::surface);
  howlingLog.setColour(juce::TextEditor::textColourId, Col::text);
  howlingLog.setColour(juce::TextEditor::outlineColourId, Col::accent);
  howlingLog.setFont(juce::Font(11.0f));
  howlingLog.setText("-- log will appear here --");
  addAndMakeVisible(howlingLog);
  howlingLog.setVisible(false); // Hidden by default

  clearLogButton.setColour(juce::TextButton::buttonColourId, Col::accent);
  clearLogButton.setColour(juce::TextButton::textColourOffId, Col::text);
  clearLogButton.onClick = [this] {
    howlingLog.clear();
    startTimeMs = juce::Time::currentTimeMillis();
  };
  addAndMakeVisible(clearLogButton);

  // Setup log toggle button
  logEnabledButton.setToggleState(isLogEnabled, juce::dontSendNotification);
  logEnabledButton.setColour(juce::ToggleButton::textColourId, Col::highlight);
  logEnabledButton.onClick = [this] {
    isLogEnabled = logEnabledButton.getToggleState();
    howlingLog.setVisible(isLogEnabled);
    howlingLogLabel.setVisible(isLogEnabled);
  };
  addAndMakeVisible(logEnabledButton);

  // Setup peaks log toggle button
  peaksLogEnabledButton.setToggleState(isPeaksLogEnabled, juce::dontSendNotification);
  peaksLogEnabledButton.setColour(juce::ToggleButton::textColourId, Col::highlight);
  peaksLogEnabledButton.onClick = [this] {
    isPeaksLogEnabled = peaksLogEnabledButton.getToggleState();
  };
  addAndMakeVisible(peaksLogEnabledButton);

  // Start background log writer threads
  logWriterThread.startThread();
  peaksLogWriterThread.startThread();

  // Start timer to update spectrum from processor
  startTimer(30); // ~30 FPS

  // Setup knobs
  setupKnob(freqKnob, "Centre frequency of the notch in Hz");
  setupKnob(qKnob, "Q factor: higher values produce a narrower notch");
  setupKnob(depthKnob, "Notch depth: 0 = flat, 1 = maximum cut");
  setupKnob(gainKnob, "Output gain in dB");

  // Setup labels
  setupLabel(freqLabel, "FREQ", freqKnob);
  setupLabel(qLabel, "Q", qKnob);
  setupLabel(depthLabel, "CUT dB", depthKnob);
  setupLabel(gainLabel, "GAIN", gainKnob);

  // Filter mode combo
  filterModeLabel.setVisible(false); // label not needed; combo sits in title bar

  filterModeCombo.addItem("Notch",      1);
  filterModeCombo.addItem("Peaking EQ", 2);
  filterModeCombo.setSelectedId(1, juce::dontSendNotification);
  filterModeCombo.setColour(juce::ComboBox::backgroundColourId, Col::surface);
  filterModeCombo.setColour(juce::ComboBox::textColourId,       Col::text);
  filterModeCombo.setColour(juce::ComboBox::outlineColourId,    Col::accent);
  addAndMakeVisible(filterModeCombo);

  filterModeAttach = std::make_unique<ComboAttachment>(
      audioProcessor.apvts, "filterMode", filterModeCombo);

  // Enable/Disable filter button
  addAndMakeVisible(enableButton);
  enableButton.setButtonText("Enable");
  enableButton.setColour(juce::ToggleButton::textColourId, Col::highlight);

  // Setup sine wave generator controls
  setupKnob(sineFreqKnob, "Sine wave generator frequency in Hz");
  setupLabel(sineFreqLabel, "FREQ", sineFreqKnob);
  
  setupKnob(sineAmplitudeKnob, "Sine wave generator amplitude (0.0 to 1.0)");
  setupLabel(sineAmplitudeLabel, "AMP", sineAmplitudeKnob);
  
  addAndMakeVisible(sineEnableButton);
  sineEnableButton.setButtonText("Sine");
  sineEnableButton.setColour(juce::ToggleButton::textColourId, Col::highlight);

  // APVTS attachments
  freqAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "freq",
                                                  freqKnob);
  qAttach =
      std::make_unique<SliderAttachment>(audioProcessor.apvts, "q", qKnob);
  depthAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts,
                                                   "depth", depthKnob);
  gainAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "gain",
                                                  gainKnob);
  enableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts,
                                                    "enable", enableButton);
  sineFreqAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts,
                                                       "sineFreq", sineFreqKnob);
  sineAmplitudeAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts,
                                                           "sineAmplitude", sineAmplitudeKnob);
  sineEnableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts,
                                                        "sineEnable", sineEnableButton);

  // HPF controls
  setupKnob(hpfFreqKnob, "High-pass filter cutoff frequency in Hz");
  setupLabel(hpfFreqLabel, "HPF Hz", hpfFreqKnob);

  addAndMakeVisible(hpfEnableButton);
  hpfEnableButton.setButtonText("HPF");
  hpfEnableButton.setColour(juce::ToggleButton::textColourId, Col::highlight);

  hpfFreqAttach   = std::make_unique<SliderAttachment>(audioProcessor.apvts, "hpfFreq",   hpfFreqKnob);
  hpfEnableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "hpfEnable", hpfEnableButton);

  restoreSpectrumGuiState();
}

NotchFilterAudioProcessorEditor::~NotchFilterAudioProcessorEditor() {
  saveSpectrumGuiState();
  stopTimer();
  logWriterThread.stopThread(1000); // Wait up to 1 second for thread to finish
  peaksLogWriterThread.stopThread(1000);
  setLookAndFeel(nullptr);
}

//==============================================================================
void NotchFilterAudioProcessorEditor::timerCallback() {
  // Depth label is always dB now
  if (depthLabel.getText() != "CUT dB")
    depthLabel.setText("CUT dB", juce::dontSendNotification);

  // Update spectrum display with data from processor
  if (audioProcessor.getSampleRate() > 0) {
    // Prepare if not already done
    if (!spectrumDisplay.isPrepared() || 
        spectrumDisplay.currentSampleRate != audioProcessor.getSampleRate()) {
      spectrumDisplay.prepare(audioProcessor.getSampleRate(), 2);
    }
    
    // Update spectrum display with audio data
    spectrumDisplay.updateFromProcessor(audioProcessor);
  }
  
  // Update peaks display - one line per peak
  auto peaksInfo = audioProcessor.getLatestDetectorPeaks();
  juce::String peaksText;
  int validCount = 0;

  // Helper: format one peak as a single line
  // [HU!] 1234.5Hz  P2A:8.5✓  Gr:1.23✓  Sh:3.4✓  Sv:0.75
  // [---]  567.8Hz  P2A:3.2✗(5.0)  Gr:1.15✓  Sh:1.8✗(2.0)
  auto formatPeakLine = [](const char* tag, float fHz, float p2a, float grow, float sharp,
                            float reqP2A, float reqGrow, float reqSharp,
                            bool passP, bool passG, bool passS, float sev,
                            int envGrow, int histSize) -> juce::String {
    // p2a = Power in dB
    // grow = Prominence dB (power - envelope)
    // sharp = Prominence dB (reused)
    juce::String line = juce::String(tag) + "  " + juce::String(fHz, 1).paddedRight(' ', 8) + "Hz"
        + "  P2A:" + juce::String(p2a, 1) + "dB"
        + "  Prom:" + juce::String(grow, 2) + "dB"
        + "  Power:" + juce::String(sharp, 1) + "dB";

    // Frame confirm count
    if (envGrow > 0)
        line += "  Frames:" + juce::String(envGrow) + "/4";

    return line + "\n";
  };

  // --- Howling peaks (valid) ---
  const auto& detector = audioProcessor.getHowlingDetector();
  const auto& analyzer = detector.getAnalyzer();
  const float avgPowerDb = analyzer.getAveragePower();  // Already in dB
  const int histSz = detector.getHistorySize();

  // Header with avgP info
  peaksText += "AvgP: " + juce::String(avgPowerDb, 1) + " dB\n";
  peaksText += "[TAG]  Freq        P2A         Prom(dB)    Power(dB)   Frames  Stability\n";
  peaksText += "-----------------------------------------------------------------------\n";
  for (const auto& peak : peaksInfo.peaks) {
    if (!peak.valid) continue;
    validCount++;
    const float reqP = detector.getAdaptivePeakToAvgGate(peak.fHz);
    const float reqG = detector.getAdaptiveGrowthGate(peak.fHz);
    const float reqS = detector.getAdaptiveSharpGate(peak.fHz);
    peaksText += formatPeakLine("[HU!]", peak.fHz, peak.peakToAvg, peak.growth, peak.sharpRatio,
                                reqP, reqG, reqS, true, true, true, peak.severity,
                                peak.envelopeGrowthCount, histSz);
  }

  // --- Candidate peaks from analyzer (filtered) ---
  const auto& freqsHz  = analyzer.getFrequenciesHz();
  const auto& power    = analyzer.getPower();
  const int M = (int)freqsHz.size();

  std::vector<std::pair<int, float>> candidates;
  if (M >= 5 && freqsHz.size() == power.size()) {
    for (int i = 2; i < M - 2; ++i)
      if (power[(size_t)i] > power[(size_t)(i-1)] && power[(size_t)i] > power[(size_t)(i+1)])
        candidates.push_back({i, power[(size_t)i]});
    std::sort(candidates.begin(), candidates.end(),
              [](const auto& a, const auto& b){ return a.second > b.second; });
  }

  int shown = 0;
  for (const auto& cand : candidates) {
    if (shown >= 15) break;
    const int idx = cand.first;

    // Skip if already shown as valid peak
    bool isValid = false;
    for (const auto& pk : peaksInfo.peaks)
      if (pk.idx == idx && pk.valid) { isValid = true; break; }
    if (isValid) continue;

    const auto a = detector.analyzeCandidate(idx);
    if (a.passesPeakGate && a.passesGrowthGate && a.passesSharpGate) continue; // fully valid, already above
    shown++;

    // Get frame confirmation count for this bin from detector
    int frameCountForBin = detector.getFrameConfirmCount(idx);

    peaksText += formatPeakLine("[---]", a.freqHz, a.peakToAvg, a.growth, a.sharpRatio,
                                a.reqPeakGate, a.reqGrowthGate, a.reqSharpGate,
                                a.passesPeakGate, a.passesGrowthGate, a.passesSharpGate, -1.0f,
                                frameCountForBin, 5);  // Show actual frame count out of 5 max
  }

  if (validCount == 0 && shown == 0)
    peaksText = "No peaks detected - waiting for audio...";
  else
    peaksText += "---------------------------------------------------------------\n"
              + juce::String(validCount) + " howling  |  " + juce::String(shown) + " filtered";

  peaksDisplay.setText(peaksText);

  // Log peaks to file if enabled
  if (isPeaksLogEnabled && (validCount > 0 || shown > 0)) {
    const juce::int64 elapsedMs = juce::Time::currentTimeMillis() - startTimeMs;
    const int sec  = (int)(elapsedMs / 1000) % 60;
    const int min  = (int)(elapsedMs / 60000);
    const int ms   = (int)(elapsedMs % 1000);
    const juce::String ts = juce::String::formatted("%02d:%02d.%03d", min, sec, ms);

    juce::String peaksLogEntry = "[" + ts + "] Peak Analysis:\n";
    peaksLogEntry += peaksText + "\n\n";
    peaksLogWriterThread.queueLogEntry(peaksLogEntry);

    // Debug: Log to system console
    DBG("Peaks logged: " << ts << " - validCount: " << validCount << " shown: " << shown);
  }

  // Append to howling log whenever valid peaks are detected
  if (peaksInfo.hasNewData && validCount > 0) {
    const juce::int64 elapsedMs = juce::Time::currentTimeMillis() - startTimeMs;
    const int sec  = (int)(elapsedMs / 1000) % 60;
    const int min  = (int)(elapsedMs / 60000);
    const int ms   = (int)(elapsedMs % 1000);
    const juce::String ts = juce::String::formatted("%02d:%02d.%03d", min, sec, ms);

    const float avgP  = detector.getAnalyzer().getAveragePower();
    const float avgDb = 10.0f * std::log10(avgP + 1e-12f);
    const int   histSz = detector.getHistorySize();

    juce::String entry = "[" + ts + "] avg=" + juce::String(avgDb, 1) + "dB\n";
    for (const auto& peak : peaksInfo.peaks) {
      if (!peak.valid) continue;
      const float peakDb = 10.0f * std::log10(peak.P + 1e-12f);
      entry += "  " + juce::String(peak.fHz, 1) + "Hz"
             + "  P:"   + juce::String(peakDb, 1) + "dB"
             + "  P2A:" + juce::String(peak.peakToAvg, 1)
             + "  Gr:"  + juce::String(peak.growth, 2)
             + "  Sh:"  + juce::String(peak.sharpRatio, 1)
             + "  Env:" + juce::String(peak.envelopeGrowthCount) + "/" + juce::String(histSz - 1)
             + "  Sv:"  + juce::String(peak.severity, 2)
             + "\n";
    }
    entry += "\n";

    // Queue to background thread for non-blocking file write
    logWriterThread.queueLogEntry(entry);

    // Append to UI log only if enabled (keep scroll at bottom)
    if (isLogEnabled) {
      howlingLog.moveCaretToEnd();
      howlingLog.insertTextAtCaret(entry);
    }
  }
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

  // Divider between filter params and sine section — only spans knob area
  // left group ends at 10+4*(100+8)-8=434, sineStart=454, mid=444
  const float divX    = 444.0f;
  const float divTop  = 50.0f;
  const float divBot  = 55.0f + 18.0f + 100.0f + 10.0f; // top+labelH+knobH+margin
  g.setColour(Col::accent);
  g.drawLine(divX, divTop, divX, divBot, 1.5f);
}

void NotchFilterAudioProcessorEditor::resized() {
  // =============================================
  // Layout: [FREQ] [Q] [DEPTH] | [GAIN] [MIX]
  //                            | [BYPASS]
  //         [Spectrum Display Component]
  // =============================================

  const int top = 55; // leave room for label above knob
  const int knobW = 100;
  const int knobH = 100;
  const int labelH = 18;
  const int padding = 8;

  // Filter mode combo — centered in title bar between "NgheRo Audio" and "NOTCH FILTER"
  const int leftStart = 10;
  const int comboW = 120;
  const int comboH = 24;
  const int comboX = (getWidth() - comboW) / 2;
  const int comboY = (40 - comboH) / 2;   // vertically centred in 40px title bar
  filterModeLabel.setBounds(comboX, comboY - 2, comboW, 14); // hidden/unused but keep valid
  filterModeCombo.setBounds(comboX, comboY, comboW, comboH);

  // Left section – filter params: FREQ, Q, DEPTH, GAIN
  // step = knobW + padding = 108
  freqKnob.setBounds  (leftStart,                          top + labelH, knobW, knobH);
  qKnob.setBounds     (leftStart +     (knobW + padding),  top + labelH, knobW, knobH);
  depthKnob.setBounds (leftStart + 2 * (knobW + padding),  top + labelH, knobW, knobH);
  gainKnob.setBounds  (leftStart + 3 * (knobW + padding),  top + labelH, knobW, knobH);
  // Enable button below GAIN
  enableButton.setBounds(leftStart + 3 * (knobW + padding), top + labelH + knobH + 12, knobW, 28);

  // Right section – sine generator: SINE FREQ, SINE AMP
  // left group ends at leftStart + 4*(knobW+padding) - padding = 10+432-8=434, gap=20 → sineStart=454
  const int sineStart = leftStart + 4 * (knobW + padding) + 20;
  sineFreqKnob.setBounds     (sineStart,                   top + labelH, knobW, knobH);
  sineAmplitudeKnob.setBounds(sineStart + (knobW+padding), top + labelH, knobW, knobH);
  // Sine enable below SINE AMP
  sineEnableButton.setBounds (sineStart + (knobW+padding), top + labelH + knobH + 12, knobW, 28);

  // HPF row — below the main notch section (enable button ends at top+labelH+knobH+12+28 = 213)
  const int hpfRowTop = top + labelH + knobH + 48; // 48 = 12(gap) + 28(enableBtn) + 8(sep)
  hpfFreqKnob.setBounds  (leftStart, hpfRowTop + labelH, knobW, knobH);
  hpfEnableButton.setBounds(leftStart + knobW + padding, hpfRowTop + labelH + (knobH - 28) / 2, 80, 28);

  // Spectrum display component - place below HPF row
  const int spectrumY = hpfRowTop + labelH + knobH + 16;
  const int spectrumHeight = 300; // Fixed height for chart
  spectrumDisplay.setBounds(0, spectrumY, getWidth(), spectrumHeight);
  
  // Peaks display + howling log — side by side below chart
  const int peaksBoxY = spectrumY + spectrumHeight + 10;
  const int peaksBoxHeight = getHeight() - peaksBoxY - 10;
  const int gap = 6;
  const int halfW = (getWidth() - 20 - gap) / 2;

  const int peaksBtnW = 85;
  peaksLabel.setBounds(10, peaksBoxY, halfW - peaksBtnW - 4, 20);
  peaksLogEnabledButton.setBounds(10 + halfW - peaksBtnW, peaksBoxY, peaksBtnW, 20);
  peaksDisplay.setBounds(10, peaksBoxY + 20, halfW, peaksBoxHeight - 20);

  const int logX = 10 + halfW + gap;
  const int btnW = 52;
  const int toggleW = 70;
  howlingLogLabel.setBounds(logX, peaksBoxY, halfW - btnW - toggleW - 8, 20);
  clearLogButton.setBounds(logX + halfW - btnW - toggleW - 4, peaksBoxY, btnW, 20);
  logEnabledButton.setBounds(logX + halfW - toggleW, peaksBoxY, toggleW, 20);
  howlingLog.setBounds(logX, peaksBoxY + 20, halfW, peaksBoxHeight - 20);
}

//==============================================================================
void NotchFilterAudioProcessorEditor::saveSpectrumGuiState() {
  auto child = audioProcessor.apvts.state
                   .getOrCreateChildWithName("SpectrumGui", nullptr);
  child.setProperty("enabled",      spectrumDisplay.getSpectrumEnabled(), nullptr);
  child.setProperty("showInput",    spectrumDisplay.getShowInput(),        nullptr);
  child.setProperty("showOutput",   spectrumDisplay.getShowOutput(),       nullptr);
  child.setProperty("showGoertzel", spectrumDisplay.getShowGoertzel(),     nullptr);
  child.setProperty("fftSizeId",    spectrumDisplay.getFftSizeComboId(),   nullptr);
  child.setProperty("floorDbId",    spectrumDisplay.getFloorDbComboId(),   nullptr);
}

void NotchFilterAudioProcessorEditor::restoreSpectrumGuiState() {
  const auto child = audioProcessor.apvts.state.getChildWithName("SpectrumGui");
  if (!child.isValid()) return; // first launch — use defaults

  spectrumDisplay.restoreState(
      (bool) child.getProperty("enabled",      true),
      (bool) child.getProperty("showInput",    true),
      (bool) child.getProperty("showOutput",   true),
      (bool) child.getProperty("showGoertzel", true),
      (int)  child.getProperty("fftSizeId",    3),
      (int)  child.getProperty("floorDbId",    2));
}
