/*
  ==============================================================================
    Notch Filter – PluginEditor.cpp
  ==============================================================================
*/

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <chrono>
#include <ctime>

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
  setSize(1500, 970);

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

  // Capture button
  addAndMakeVisible(captureButton);
  captureButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff2a6e3f));
  captureButton.setColour(juce::TextButton::textColourOffId, Col::text);
  captureButton.onClick = [this] { captureSpectrum(); };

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

  addAndMakeVisible(howlSuppressButton);
  howlSuppressButton.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffffaa00));
  howlSuppressAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "howlSuppress", howlSuppressButton);

  addAndMakeVisible(webrtcDenoiseButton);
  webrtcDenoiseButton.setColour(juce::ToggleButton::textColourId, juce::Colour(0xff44ccff));
  webrtcDenoiseAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "webrtcDenoise", webrtcDenoiseButton);

  addAndMakeVisible(rnnoiseButton);
  rnnoiseButton.setColour(juce::ToggleButton::textColourId, juce::Colour(0xff88ff44));
  rnnoiseAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "rnnoiseEnable", rnnoiseButton);

  // ── Feedback Suppressor ───────────────────────────────────────
  addAndMakeVisible(freqShiftEnableButton);
  freqShiftEnableButton.setColour(juce::ToggleButton::textColourId, Col::highlight);
  setupKnob(freqShiftKnob, "Frequency shift (Hz)");
  setupLabel(freqShiftLabel, "SHIFT Hz", freqShiftKnob);
  freqShiftEnableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "freqShiftEnable", freqShiftEnableButton);
  freqShiftAttach       = std::make_unique<SliderAttachment>(audioProcessor.apvts, "freqShiftHz",     freqShiftKnob);

  addAndMakeVisible(afcEnableButton);
  afcEnableButton.setColour(juce::ToggleButton::textColourId, Col::highlight);
  setupKnob(afcStepKnob, "AFC step size");
  setupLabel(afcStepLabel, "AFC mu", afcStepKnob);
  afcEnableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "afcEnable",   afcEnableButton);
  afcStepAttach   = std::make_unique<SliderAttachment>(audioProcessor.apvts, "afcStepSize", afcStepKnob);

  // AGC
  addAndMakeVisible(agcEnableButton);
  agcEnableButton.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffffcc00));
  setupKnob(agcThreshKnob, "Rise threshold dB/100ms");
  setupLabel(agcThreshLabel, "AGC Thr", agcThreshKnob);
  setupKnob(agcTargetKnob, "Target gain (dB)");
  setupLabel(agcTargetLabel, "AGC Tgt", agcTargetKnob);
  agcEnableAttach = std::make_unique<ButtonAttachment>(audioProcessor.apvts, "agcEnable",    agcEnableButton);
  agcThreshAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "agcThreshDb",  agcThreshKnob);
  agcTargetAttach = std::make_unique<SliderAttachment>(audioProcessor.apvts, "agcTargetDb",  agcTargetKnob);

  feedbackStatusLabel.setColour(juce::Label::textColourId, Col::subtext);
  feedbackStatusLabel.setJustificationType(juce::Justification::centredLeft);
  feedbackStatusLabel.setText("", juce::dontSendNotification);
  addAndMakeVisible(feedbackStatusLabel);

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
  // Feedback suppressor status
  {
    const auto info = audioProcessor.getFeedbackSuppressorInfo();
    juce::String s;
    if (info.freqShiftEnabled)
      s += "FS:" + juce::String(info.freqShiftHz, 1) + "Hz  ";
    if (info.afcEnabled)
      s += "AFC W:" + juce::String((float)info.afcMisalignL, 1) + "dB  ";
    if (info.agcEnabled)
      s += juce::String(info.agcActive ? "AGC ACTIVE " : "AGC ready ")
        + juce::String(info.agcGainDb, 1) + "dB";
    feedbackStatusLabel.setText(s, juce::dontSendNotification);
  }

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
  // [HU!] 1234.5Hz  Coarse:1.2dB  Smooth:11.5dB  BW:80Hz  Q:15.0  Frames:5/4
  // [---]  567.8Hz  Coarse:0.9dB  Smooth:6.2dB   BW:120Hz Q:8.0   Frames:2/4
  auto formatPeakLine = [](const char* tag, float fHz, float smoothProm, float coarseProm, float bwHz,
                            float reqP2A, float reqGrow, float reqSharp,
                            bool passP, bool passG, bool passS, float sev,
                            int envGrow, int histSize, float envDb) -> juce::String {
    // smoothProm = peak.peakToAvg = power - smoothEnvelope (howling depth signal)
    // coarseProm = power - coarseEnvelope (local sharpness)
    // bwHz       = peak.sharpRatio = estimated peak bandwidth in Hz
    // envDb      = coarse envelope at this bin (dB)
    const float powerDb = envDb + coarseProm;  // power = coarseEnv + coarseProm
    const float binRes = 32.6f;  // Hz/bin (300-12000Hz, 360 bins)
    const float sigmaB = (bwHz > 0.0f) ? std::max(0.0f, (bwHz / binRes - 1.0f) / 2.0f) : 0.0f;
    const float Q = (bwHz > 0.0f) ? std::max(2.0f, std::min(20.0f, fHz / bwHz)) : 0.0f;

    juce::String line = juce::String(tag) + "  " + juce::String(fHz, 1).paddedRight(' ', 8) + "Hz"
        + "  Env:" + juce::String(envDb, 1) + "dB"
        + "  Power:" + juce::String(powerDb, 1) + "dB"
        + "  Coarse:" + juce::String(coarseProm, 2) + "dB"
        + "  Smooth:" + juce::String(smoothProm, 2) + "dB"
        + "  σ:" + juce::String(sigmaB, 2) + "bin"
        + "  BW:" + juce::String(bwHz, 0) + "Hz"
        + "  Q:" + juce::String(Q, 1);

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
  peaksText += "[TAG]  Freq      Env(dB)  Power(dB)  Coarse(dB)  Smooth(dB)  BW(Hz)  Q   Frames\n";
  peaksText += "----------------------------------------------------------------------------------\n";
  const auto& envVec       = detector.getEnvelope();
  const auto& smoothEnvVec = detector.getSmoothEnvelope();
  for (const auto& peak : peaksInfo.peaks) {
    if (!peak.valid) continue;
    validCount++;
    const float reqP = detector.getAdaptivePeakToAvgGate(peak.fHz);
    const float reqG = detector.getAdaptiveGrowthGate(peak.fHz);
    const float reqS = detector.getAdaptiveSharpGate(peak.fHz);
    const float peakEnvDb    = (peak.idx >= 0 && peak.idx < (int)envVec.size())       ? envVec[(size_t)peak.idx]       : detector.getAnalyzer().getNoiseFloorDb();
    const float smoothEnvDb  = (peak.idx >= 0 && peak.idx < (int)smoothEnvVec.size()) ? smoothEnvVec[(size_t)peak.idx] : peakEnvDb;
    const float coarseProm   = std::max(0.0f, peak.P - peakEnvDb);
    const float smoothProm   = std::max(0.0f, peak.P - smoothEnvDb);
    peaksText += formatPeakLine("[HU!]", peak.fHz, smoothProm, coarseProm, peak.sharpRatio,
                                reqP, reqG, reqS, true, true, true, peak.severity,
                                peak.envelopeGrowthCount, histSz, peakEnvDb);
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

    const float candEnvDb      = (idx >= 0 && idx < (int)envVec.size())       ? envVec[(size_t)idx]       : detector.getAnalyzer().getNoiseFloorDb();
    const float candSmoothEnvDb = (idx >= 0 && idx < (int)smoothEnvVec.size()) ? smoothEnvVec[(size_t)idx] : candEnvDb;
    const float coarseCandProm  = std::max(0.0f, a.power - candEnvDb);
    const float smoothCandProm  = std::max(0.0f, a.power - candSmoothEnvDb);
    peaksText += formatPeakLine("[---]", a.freqHz, smoothCandProm, coarseCandProm, a.sharpRatio,
                                a.reqPeakGate, a.reqGrowthGate, a.reqSharpGate,
                                a.passesPeakGate, a.passesGrowthGate, a.passesSharpGate, -1.0f,
                                frameCountForBin, 5, candEnvDb);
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

    const auto& logEnvVec       = detector.getEnvelope();
    const auto& logSmoothEnvVec = detector.getSmoothEnvelope();
    juce::String entry = "[" + ts + "] avg=" + juce::String(avgDb, 1) + "dB\n";
    for (const auto& peak : peaksInfo.peaks) {
      if (!peak.valid) continue;
      const float logEnvDb    = (peak.idx >= 0 && peak.idx < (int)logEnvVec.size())       ? logEnvVec[(size_t)peak.idx]       : -90.0f;
      const float logSmEnvDb  = (peak.idx >= 0 && peak.idx < (int)logSmoothEnvVec.size()) ? logSmoothEnvVec[(size_t)peak.idx] : logEnvDb;
      const float logCoarse   = std::max(0.0f, peak.P - logEnvDb);
      const float logSmooth   = std::max(0.0f, peak.P - logSmEnvDb);
      const float bwHz        = peak.sharpRatio;
      const float Q           = (bwHz > 0.0f) ? std::max(2.0f, std::min(30.0f, peak.fHz / bwHz)) : 0.0f;
      entry += "  " + juce::String(peak.fHz, 1) + "Hz"
             + "  P:"      + juce::String(peak.P, 1) + "dB"
             + "  Env:"    + juce::String(logEnvDb, 1) + "dB"
             + "  Coarse:" + juce::String(logCoarse, 2) + "dB"
             + "  Smooth:" + juce::String(logSmooth, 2) + "dB"
             + "  BW:"     + juce::String(bwHz, 0) + "Hz"
             + "  Q:"      + juce::String(Q, 1)
             + "  Frames:" + juce::String(peak.envelopeGrowthCount) + "/" + juce::String(histSz)
             + "  Sv:"     + juce::String(peak.severity, 2)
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
  // Layout (1500 x 870):
  //  [title bar 40px]
  //  [FREQ][Q][DEPTH][GAIN] | [SineFreq][SineAmp] | [HPFFreq] | [CAPTURE]  ← 1 row ~183px
  //  [=========== Spectrum Display (full width, 300px) ===========]
  //  [=== Peaks display (halfW) ===][=== Howling log (halfW) ===]  ← remaining
  // =============================================

  const int titleH = 40;
  const int labelH = 18;
  const int knobW  = 120;
  const int knobH  = 110;
  const int gap    = 20;

  const int knobY = titleH + labelH;         // 58 — knobs start here (label sits above)
  const int btnY  = knobY + knobH + 8;       // 176 — toggle/enable buttons

  // Row 2: feedback suppressor controls (below existing button row)
  const int row2LabelY = btnY + 32 + 8;      // 216
  const int row2KnobY  = row2LabelY + labelH; // 234
  const int row2BtnY   = row2KnobY + knobH + 8; // 352

  const int spectrumY = row2BtnY + 32 + 8;   // 392 — spectrum below row 2

  // Filter mode combo — centered in title bar
  const int comboW = 120, comboH = 24;
  filterModeLabel.setBounds((getWidth()-comboW)/2, 2, comboW, 14);
  filterModeCombo.setBounds((getWidth()-comboW)/2, (titleH-comboH)/2, comboW, comboH);

  // ── Filter group: FREQ · Q · DEPTH · GAIN ────────────────────────
  const int lx = 20;
  freqKnob .setBounds(lx,                knobY, knobW, knobH);
  qKnob    .setBounds(lx+  (knobW+gap),  knobY, knobW, knobH);
  depthKnob.setBounds(lx+2*(knobW+gap),  knobY, knobW, knobH);
  gainKnob .setBounds(lx+3*(knobW+gap),  knobY, knobW, knobH);
  enableButton.setBounds(lx+3*(knobW+gap), btnY, knobW, 28);

  // ── Sine group: SineFreq · SineAmp ───────────────────────────────
  const int sx = lx + 4*(knobW+gap) + 30;   // ~610
  sineFreqKnob     .setBounds(sx,           knobY, knobW, knobH);
  sineAmplitudeKnob.setBounds(sx+(knobW+gap),knobY, knobW, knobH);
  sineEnableButton .setBounds(sx+(knobW+gap), btnY, knobW, 28);

  // ── HPF group: HPFFreq · HPF enable ──────────────────────────────
  const int hx = sx + 2*(knobW+gap) + 30;   // ~890
  hpfFreqKnob    .setBounds(hx,             knobY, knobW, knobH);
  hpfEnableButton.setBounds(hx+(knobW+gap), btnY,  80,    28);

  // ── CAPTURE button — right of HPF, vertically centred in knob row ─
  const int cx = hx + 2*(knobW+gap) + 20;   // ~1170
  captureButton.setBounds(cx, knobY + (knobH - 40) / 2, 140, 40);
  howlSuppressButton.setBounds(cx, btnY, 100, 28);
  webrtcDenoiseButton.setBounds(cx + 105, btnY, 100, 28);
  rnnoiseButton.setBounds(cx + 210, btnY, 90, 28);

  // ── Feedback Suppressor: hàng 2 ─────────────────────────────
  // [Freq Shift] [AFC mu] [AGC Thresh] [AGC Target]  [status label...]
  freqShiftKnob        .setBounds(lx,                 row2KnobY, knobW, knobH);
  freqShiftEnableButton.setBounds(lx,                 row2BtnY,  knobW, 28);

  afcStepKnob    .setBounds(lx +   (knobW+gap),       row2KnobY, knobW, knobH);
  afcEnableButton.setBounds(lx +   (knobW+gap),       row2BtnY,  knobW, 28);

  agcThreshKnob  .setBounds(lx + 2*(knobW+gap),       row2KnobY, knobW, knobH);
  agcTargetKnob  .setBounds(lx + 3*(knobW+gap),       row2KnobY, knobW, knobH);
  agcEnableButton.setBounds(lx + 2*(knobW+gap),       row2BtnY,  knobW * 2 + gap, 28);

  feedbackStatusLabel.setBounds(lx + 4*(knobW+gap),   row2BtnY, 300, 28);

  // ── Spectrum display — full width ────────────────────────────────
  const int spectrumHeight = 320;
  spectrumDisplay.setBounds(0, spectrumY, getWidth(), spectrumHeight);

  // ── Peaks + Howling Log — side by side below chart ───────────────
  const int peaksBoxY = spectrumY + spectrumHeight + 8;
  const int peaksBoxH = getHeight() - peaksBoxY - 8;
  const int halfW     = (getWidth() - 20 - 6) / 2;

  const int peaksBtnW = 85;
  peaksLabel           .setBounds(10, peaksBoxY, halfW - peaksBtnW - 4, 20);
  peaksLogEnabledButton.setBounds(10 + halfW - peaksBtnW, peaksBoxY, peaksBtnW, 20);
  peaksDisplay         .setBounds(10, peaksBoxY + 20, halfW, peaksBoxH - 20);

  const int logX = 10 + halfW + 6;
  const int btnW = 52, toggleW = 70;
  howlingLogLabel .setBounds(logX, peaksBoxY, halfW - btnW - toggleW - 8, 20);
  clearLogButton  .setBounds(logX + halfW - btnW - toggleW - 4, peaksBoxY, btnW, 20);
  logEnabledButton.setBounds(logX + halfW - toggleW, peaksBoxY, toggleW, 20);
  howlingLog      .setBounds(logX, peaksBoxY + 20, halfW, peaksBoxH - 20);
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

//==============================================================================
void NotchFilterAudioProcessorEditor::captureSpectrum() {
  // Timestamp với milliseconds
  auto now       = std::chrono::system_clock::now();
  auto time_t_now = std::chrono::system_clock::to_time_t(now);
  auto ms        = std::chrono::duration_cast<std::chrono::milliseconds>(
                       now.time_since_epoch()) % 1000;
  char buf[64];
  std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", std::localtime(&time_t_now));
  const juce::String timestamp = juce::String(buf) + "_" +
                                 juce::String((int)ms.count()).paddedLeft('0', 3);

  // Thư mục lưu
  auto folder = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
                    .getChildFile("Howling_Capture");
  folder.createDirectory();

  // ===== Lấy data từ DISPLAY (đúng frame đang hiện trên chart) =====
  auto power    = spectrumDisplay.getGoertzelPowerSnapshot();
  auto envelope = spectrumDisplay.getGoertzelEnvelopeSnapshot();
  auto freqsHz  = spectrumDisplay.getGoertzelFreqsSnapshot();

  // CSV log
  auto logFile = folder.getChildFile(timestamp + "_log.csv");
  juce::String csv = "Bin,Frequency(Hz),Power(dB),Envelope(dB),Prominence(dB)\n";
  const int N = (int)power.size();
  for (int i = 0; i < N; ++i) {
    const float freq = (i < (int)freqsHz.size()) ? freqsHz[i]
                       : (300.0f + (float)i / std::max(N-1,1) * (12000.0f - 300.0f));
    const float env  = (i < (int)envelope.size()) ? envelope[i] : -100.0f;
    const float prom = power[i] - env;
    csv += juce::String(i) + "," + juce::String(freq,1) + ","
        + juce::String(power[i],2) + "," + juce::String(env,2) + ","
        + juce::String(prom,2) + "\n";
  }
  logFile.replaceWithText(csv);

  // PNG screenshot — đúng frame đang hiện
  auto pngFile = folder.getChildFile(timestamp + "_chart.png");
  juce::Image img = spectrumDisplay.createComponentSnapshot(spectrumDisplay.getLocalBounds());
  juce::FileOutputStream out(pngFile);
  juce::PNGImageFormat{}.writeImageToStream(img, out);

  juce::AlertWindow::showMessageBoxAsync(
      juce::AlertWindow::InfoIcon, "Capture OK",
      "Saved to Desktop/Howling_Capture/\n" + timestamp);
}
