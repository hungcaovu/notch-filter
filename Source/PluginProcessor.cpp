/*
  ==============================================================================
    Notch Filter – PluginProcessor.cpp

    All audio DSP is pure C++ (NotchBiquad, OnePoleSmoother, dbToLinear).
    No juce::dsp usage.
  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <vector>
#include <utility>

//==============================================================================
// Parameter IDs
namespace Params {
static constexpr const char *freq = "freq";
static constexpr const char *q = "q";
static constexpr const char *depth = "depth";
static constexpr const char *gain = "gain";
static constexpr const char *enable = "enable"; // Enable/disable filter
static constexpr const char *sineFreq = "sineFreq"; // Sine wave generator frequency
static constexpr const char *sineAmplitude = "sineAmplitude"; // Sine wave generator amplitude (0.0 to 1.0)
static constexpr const char *sineEnable = "sineEnable"; // Enable/disable sine wave generator
static constexpr const char *filterMode = "filterMode"; // 0=Notch, 1=Peaking EQ
static constexpr const char *hpfFreq   = "hpfFreq";    // HPF cutoff Hz
static constexpr const char *hpfEnable      = "hpfEnable";      // Enable/disable HPF
static constexpr const char *howlSuppress   = "howlSuppress";   // Enable/disable howling suppression
static constexpr const char *webrtcDenoise  = "webrtcDenoise";  // Enable/disable WebRTC NS
static constexpr const char *rnnoiseEnable  = "rnnoiseEnable";  // Enable/disable RNNoise
static constexpr const char *freqShiftEnable = "freqShiftEnable";
static constexpr const char *freqShiftHz     = "freqShiftHz";
static constexpr const char *afcEnable       = "afcEnable";
static constexpr const char *afcStepSize     = "afcStepSize";
static constexpr const char *agcEnable       = "agcEnable";
static constexpr const char *agcThreshDb     = "agcThreshDb";
static constexpr const char *agcTargetDb     = "agcTargetDb";
static constexpr const char *autoFeedback    = "autoFeedback";  // master auto mode
} // namespace Params

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
NotchFilterAudioProcessor::createParameterLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;

  // Frequency — logarithmic skew (skew = 0.25 ≈ log feel)
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::freq, "Frequency",
      juce::NormalisableRange<float>(20.0f, 20000.0f, 0.1f, 0.25f), 1000.0f,
      juce::AudioParameterFloatAttributes().withLabel("Hz")));

  // Q — logarithmic skew
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::q, "Q", juce::NormalisableRange<float>(0.1f, 30.0f, 0.01f, 0.4f),
      1.0f));

  // Depth: 0 = no cut, 20 = full cut (dB)
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::depth, "Depth",
      juce::NormalisableRange<float>(0.0f, 20.0f, 0.1f), 20.0f,
      juce::AudioParameterFloatAttributes().withLabel("dB")));

  // Output gain in dB
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::gain, "Gain", juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f),
      0.0f, juce::AudioParameterFloatAttributes().withLabel("dB")));

  // Enable/disable filter
  layout.add(std::make_unique<juce::AudioParameterBool>(Params::enable,
                                                        "Enable", true));

  // Sine wave generator frequency (for testing)
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::sineFreq, "Sine Frequency",
      juce::NormalisableRange<float>(20.0f, 24000.0f, 1.0f, 1.0f), 1000.0f,
      juce::AudioParameterFloatAttributes().withLabel("Hz")));

  // Sine wave generator amplitude in dBFS (-150 to 0 dB)
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::sineAmplitude, "Sine Amplitude",
      juce::NormalisableRange<float>(-150.0f, 0.0f, 0.1f), -12.0f,
      juce::AudioParameterFloatAttributes().withLabel("dB")));

  // Enable/disable sine wave generator
  layout.add(std::make_unique<juce::AudioParameterBool>(Params::sineEnable,
                                                        "Sine Enable", false));

  // Filter mode: 0 = Notch, 1 = Peaking EQ
  layout.add(std::make_unique<juce::AudioParameterChoice>(
      Params::filterMode, "Filter Mode",
      juce::StringArray{"Notch", "Peaking EQ"}, 0));

  // High-pass filter cutoff frequency
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::hpfFreq, "HPF Frequency",
      juce::NormalisableRange<float>(20.0f, 2000.0f, 1.0f, 0.3f), 80.0f,
      juce::AudioParameterFloatAttributes().withLabel("Hz")));

  // Enable/disable HPF
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::hpfEnable, "HPF Enable", false));

  // Enable/disable howling suppression (detection still runs)
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::howlSuppress, "Howl Suppress", true));

  // Enable/disable WebRTC noise suppression
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::webrtcDenoise, "WebRTC Denoise", false));

  // Enable/disable RNNoise
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::rnnoiseEnable, "RNNoise Enable", false));

  // Frequency Shifter
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::freqShiftEnable, "Freq Shift Enable", false));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::freqShiftHz, "Freq Shift Hz",
      juce::NormalisableRange<float>(0.5f, 25.0f, 0.1f, 0.5f), 7.0f,
      juce::AudioParameterFloatAttributes().withLabel("Hz")));

  // Adaptive Feedback Canceller
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::afcEnable, "AFC Enable", false));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::afcStepSize, "AFC Step Size",
      juce::NormalisableRange<float>(0.005f, 0.5f, 0.001f, 0.4f), 0.05f));

  // Auto feedback suppression master toggle
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::autoFeedback, "Auto Feedback", false));

  // Feedback AGC
  layout.add(std::make_unique<juce::AudioParameterBool>(
      Params::agcEnable, "AGC Enable", false));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::agcThreshDb, "AGC Rise Threshold",
      juce::NormalisableRange<float>(2.0f, 20.0f, 0.5f), 6.0f,
      juce::AudioParameterFloatAttributes().withLabel("dB/100ms")));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::agcTargetDb, "AGC Target Gain",
      juce::NormalisableRange<float>(-30.0f, -3.0f, 0.5f), -12.0f,
      juce::AudioParameterFloatAttributes().withLabel("dB")));

  return layout;
}

//==============================================================================
NotchFilterAudioProcessor::NotchFilterAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
    : AudioProcessor(
          BusesProperties()
#if !JucePlugin_IsMidiEffect
#if !JucePlugin_IsSynth
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
#endif
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)
#endif
      )
#endif
{
  m_rnnoise = std::make_unique<RnNoiseCommonPlugin>(1, 2);
}

NotchFilterAudioProcessor::~NotchFilterAudioProcessor()
{
  if (m_rnnoise)
  {
    m_rnnoise->deinit();
    m_rnnoise.reset();
  }
}

//==============================================================================
const juce::String NotchFilterAudioProcessor::getName() const {
  return JucePlugin_Name;
}

bool NotchFilterAudioProcessor::acceptsMidi() const {
#if JucePlugin_WantsMidiInput
  return true;
#else
  return false;
#endif
}

bool NotchFilterAudioProcessor::producesMidi() const {
#if JucePlugin_ProducesMidiOutput
  return true;
#else
  return false;
#endif
}

bool NotchFilterAudioProcessor::isMidiEffect() const {
#if JucePlugin_IsMidiEffect
  return true;
#else
  return false;
#endif
}

double NotchFilterAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int NotchFilterAudioProcessor::getNumPrograms() { return 1; }
int NotchFilterAudioProcessor::getCurrentProgram() { return 0; }
void NotchFilterAudioProcessor::setCurrentProgram(int) {}
const juce::String NotchFilterAudioProcessor::getProgramName(int) { return {}; }
void NotchFilterAudioProcessor::changeProgramName(int, const juce::String &) {}

//==============================================================================
void NotchFilterAudioProcessor::prepareToPlay(double sampleRate,
                                              int samplesPerBlock) {
  juce::ignoreUnused(samplesPerBlock);

  // Safety check
  if (sampleRate <= 0.0 || sampleRate > 192000.0)
    return;
    
  currentSampleRate = sampleRate;

  // Prepare biquad - use max of input/output channels, clamped to kMaxChannels
  const int numCh = std::min(
      std::max(getTotalNumInputChannels(), getTotalNumOutputChannels()),
      NotchBiquad::kMaxChannels);
  notch.prepare(sampleRate, numCh);

  // Update coefficients immediately
  const float freq = *apvts.getRawParameterValue(Params::freq);
  const float q = *apvts.getRawParameterValue(Params::q);
  notch.updateCoefficients(static_cast<double>(freq), static_cast<double>(q));

  // Prepare one-pole smoothers (20 ms ramp)
  const double smoothTime = 0.02;
  freqSmoother.prepare(sampleRate, smoothTime);
  qSmoother.prepare(sampleRate, smoothTime);
  depthSmoother.prepare(sampleRate, smoothTime);
  gainSmoother.prepare(sampleRate, smoothTime);

  // Initialise to current parameter values
  freqSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::freq));
  qSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::q));
  depthSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::depth));
  gainSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::gain));

  // Prepare high-pass filter
  hpf.prepare(sampleRate, numCh);
  hpf.updateCoefficients(*apvts.getRawParameterValue(Params::hpfFreq));
  hpfFreqSmoother.prepare(sampleRate, smoothTime);
  hpfFreqSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::hpfFreq));

  // EBU R128 — use output channel count (buffer in processBlock has max(in,out) channels)
  const int numEbuCh = std::max(1, std::max(getTotalNumInputChannels(), getTotalNumOutputChannels()));
  ebu128Input.prepareToPlay(sampleRate, numEbuCh, samplesPerBlock, /*expectedRequestRate=*/20);
  ebu128Output.prepareToPlay(sampleRate, numEbuCh, samplesPerBlock, /*expectedRequestRate=*/20);

  // RNNoise denoiser
  m_rnnoise->init(samplesPerBlock, static_cast<float>(sampleRate));

  // Reset ring buffers for spectrum analyzer
  ringInput.reset(8192);
  ringOutput.reset(8192);
  
  // Reset sine wave phase
  sinePhase = 0.0;
  
  // Prepare howling detector (owns GoertzelPowerAnalyzer + HowlingNotchBank)
  howlingDetector.prepare(sampleRate, detectorAnalysisLength);
  howlingDetector.setBandHz(120.0f, 12000.0f);
  howlingDetector.setPeakToAvgGate(5.0f);
  howlingDetector.setGrowthGate(1.05f);
  howlingDetector.setSharpGate(2.0f);
  howlingDetector.setNumFreqs(300);            // ~40 Hz/bin over 120-12000 Hz
  howlingDetector.setMinFreqHz(120.0f);        // detect down to 120 Hz
  howlingDetector.setBankMaxDepthDb(20.0f);    // depth at severity = 1.0
  howlingDetector.setBankMinDepthDb(6.0f);     // depth at severity = 0.0
  howlingDetector.setBankReleaseFrames(100);   // ~2 s fade-out
  howlingDetector.setBankFreqSmooth(0.3f);     // 30%/frame ≈ 80 ms freq convergence
  // Explicit bank prepare with known channel count — no lazy init in processBlock
  howlingDetector.prepareBank(sampleRate, numCh);

  // WebRTC NS denoiser
  webrtcDenoiser.prepare(sampleRate, numCh);

  // Feedback suppressors
  freqShifter.prepare(sampleRate, numCh);
  freqShifter.setShiftHz(*apvts.getRawParameterValue(Params::freqShiftHz));

  afc.prepare(sampleRate, numCh, 512);
  afc.setStepSize(*apvts.getRawParameterValue(Params::afcStepSize));

  prevSpeakerL.assign(static_cast<size_t>(samplesPerBlock), 0.0f);
  prevSpeakerR.assign(static_cast<size_t>(samplesPerBlock), 0.0f);
  prevSpeakerSize = samplesPerBlock;

  // Feedback AGC
  feedbackAGC.prepare(sampleRate, numCh);
  feedbackAGC.setRiseThreshDb(*apvts.getRawParameterValue(Params::agcThreshDb));
  feedbackAGC.setTargetGainDb(*apvts.getRawParameterValue(Params::agcTargetDb));
}

void NotchFilterAudioProcessor::releaseResources()
{
  notch.reset();
  if (m_rnnoise)
    m_rnnoise->deinit();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool NotchFilterAudioProcessor::isBusesLayoutSupported(
    const BusesLayout &layouts) const {
#if JucePlugin_IsMidiEffect
  juce::ignoreUnused(layouts);
  return true;
#else
  if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono() &&
      layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
    return false;

#if !JucePlugin_IsSynth
  if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
    return false;
#endif

  return true;
#endif
}
#endif

//==============================================================================
void NotchFilterAudioProcessor::processBlock(
    juce::AudioBuffer<float> &buffer, juce::MidiBuffer & /*midiMessages*/) {
  juce::ScopedNoDenormals noDenormals;

  // Guard: if not properly prepared, clear and return
  if (currentSampleRate <= 0.0 || buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
  {
    buffer.clear();
    return;
  }

  const bool filterEnabled =
      apvts.getRawParameterValue(Params::enable)->load() > 0.5f;
  const int numSamples = buffer.getNumSamples();
  const int totalChannels = getTotalNumInputChannels();
  const int numCh =
      std::min(totalChannels, std::min(getTotalNumOutputChannels(), NotchBiquad::kMaxChannels));

  // Copy input for spectrum analysis — taken before any processing
  juce::AudioBuffer<float> inputCopy;
  inputCopy.makeCopyOf(buffer);

  // EBU R128 input normalization → target -27 LUFS
  ebu128Input.processBlock(buffer);
  currentGainEbu128Input = ebu128Input.getMomentaryLoudness();
//  if (currentGainEbu128Input > -60.0f)
//  {
//    const float gain = dbToLinear(-27.0f - currentGainEbu128Input);
//    buffer.applyGain(gain);
//  }

  // ── Auto / manual feedback suppression flags ─────────────────
  const bool autoMode = apvts.getRawParameterValue(Params::autoFeedback)->load() > 0.5f;
  // In auto mode: use fixed good-defaults; manual knobs still visible but overridden
  const bool agcEnabled = autoMode || apvts.getRawParameterValue(Params::agcEnable)->load() > 0.5f;
  const bool fsEnabled  = autoMode || apvts.getRawParameterValue(Params::freqShiftEnable)->load() > 0.5f;
  const bool afcEnabled2= autoMode || apvts.getRawParameterValue(Params::afcEnable)->load() > 0.5f;

  // ── Feedback AGC — chạy đầu tiên, trước mọi thứ khác ────────
  if (agcEnabled) {
    if (autoMode) {
      feedbackAGC.setRiseThreshDb(5.0f);
      feedbackAGC.setTargetGainDb(-18.0f);  // -18dB mạnh hơn
      feedbackAGC.setHoldMs(4000.0f);       // giữ 4 giây
      feedbackAGC.setReleaseMs(8000.0f);    // release rất chậm 8 giây
    } else {
      feedbackAGC.setRiseThreshDb(*apvts.getRawParameterValue(Params::agcThreshDb));
      feedbackAGC.setTargetGainDb(*apvts.getRawParameterValue(Params::agcTargetDb));
    }
    float* ptrs[2] = {
      (numCh > 0) ? buffer.getWritePointer(0) : nullptr,
      (numCh > 1) ? buffer.getWritePointer(1) : nullptr
    };
    feedbackAGC.processBlock(ptrs, numCh, numSamples);
  }

  // RNNoise denoiser
  const bool rnnoiseEnabled = apvts.getRawParameterValue(Params::rnnoiseEnable)->load() > 0.5f;
  if (rnnoiseEnabled && m_rnnoise)
  {
    juce::AudioSourceChannelInfo info(&buffer, 0, numSamples);
    m_rnnoise->process(info);
  }

  // WebRTC NS denoiser
  {
    const bool webrtcEnabled = apvts.getRawParameterValue(Params::webrtcDenoise)->load() > 0.5f;
    webrtcDenoiser.setEnabled(webrtcEnabled);
    if (webrtcEnabled) {
      float* chPtrs[2] = {};
      for (int ch = 0; ch < numCh && ch < buffer.getNumChannels(); ++ch)
        chPtrs[ch] = buffer.getWritePointer(ch);
      webrtcDenoiser.process(chPtrs, numCh, numSamples);
    }
  }

  // EBU R128 output measurement (after denoise)
  ebu128Output.processBlock(buffer);
  currentGainEbu128Output = ebu128Output.getMomentaryLoudness();
  DBG("EBU Output (post-denoise): " << currentGainEbu128Output);

  // Generate sine wave if enabled (add sine wave to input, don't replace)
  const bool sineEnabled = apvts.getRawParameterValue(Params::sineEnable)->load() > 0.5f;
  if (sineEnabled) {
    const float sineFreq = *apvts.getRawParameterValue(Params::sineFreq);
    const float sineAmp = dbToLinear(*apvts.getRawParameterValue(Params::sineAmplitude));
    const double phaseIncrement = 2.0 * juce::MathConstants<double>::pi * sineFreq / currentSampleRate;
    
    // Generate sine wave samples with amplitude control
    double phase = sinePhase;
    for (int s = 0; s < numSamples; ++s) {
      const float sample = static_cast<float>(std::sin(phase)) * sineAmp;
      
      // Add sine wave to input (don't replace, so we keep input from other plugins)
      for (int ch = 0; ch < numCh; ++ch) {
        if (ch >= buffer.getNumChannels()) break;
        float *data = buffer.getWritePointer(ch);
        if (data != nullptr) {
          data[s] += sample; // Add instead of replace
        }
      }
      
      phase += phaseIncrement;
      
      // Wrap phase to prevent overflow
      if (phase >= 2.0 * juce::MathConstants<double>::pi) {
        phase -= 2.0 * juce::MathConstants<double>::pi;
      }
    }
    
    // Update global phase for next block
    sinePhase = phase;
  }

  // ---- update smoother targets from current parameter values ----
  freqSmoother.setTarget(*apvts.getRawParameterValue(Params::freq));
  qSmoother.setTarget(*apvts.getRawParameterValue(Params::q));
  depthSmoother.setTarget(*apvts.getRawParameterValue(Params::depth));
  gainSmoother.setTarget(*apvts.getRawParameterValue(Params::gain));

  if (filterEnabled) {
      // ---- Per-sample processing ----
      notch.setMode(static_cast<int>(
          apvts.getRawParameterValue(Params::filterMode)->load()));

      float lastFreq  = freqSmoother.getCurrentValue();
      float lastQ     = qSmoother.getCurrentValue();
      float lastDepth = depthSmoother.getCurrentValue();

      // Init coefficients at block start
      notch.setDepthDb(lastDepth);
      notch.refreshCoefficients(lastFreq, lastQ);

      for (int s = 0; s < numSamples; ++s) {
        const float freq  = freqSmoother.getNextValue();
        const float q     = qSmoother.getNextValue();
        const float depth = depthSmoother.getNextValue();
        const float gain  = dbToLinear(gainSmoother.getNextValue());

        const bool freqQChanged = std::abs(freq - lastFreq) > 0.01f ||
                                  std::abs(q - lastQ) > 0.001f;
        const bool depthChanged = std::abs(depth - lastDepth) > 0.001f;

        notch.setDepthDb(depth);
        if (freqQChanged || depthChanged) {
          notch.refreshCoefficients(freq, q);
          lastFreq  = freq;
          lastQ     = q;
          lastDepth = depth;
        }

        for (int ch = 0; ch < numCh; ++ch) {
          if (ch >= buffer.getNumChannels()) break;
          float* data = buffer.getWritePointer(ch);
          if (data == nullptr) continue;
          data[s] = notch.processAndBlend(ch, data[s]) * gain;
        }
      }
  }


  // High-pass filter
  const bool hpfEnabled = apvts.getRawParameterValue(Params::hpfEnable)->load() > 0.5f;
  if (hpfEnabled) {
    hpfFreqSmoother.setTarget(*apvts.getRawParameterValue(Params::hpfFreq));
    float lastHpfFreq = hpfFreqSmoother.getCurrentValue();
    hpf.updateCoefficients(static_cast<double>(lastHpfFreq));

    for (int s = 0; s < numSamples; ++s) {
      const float hpfFreqVal = hpfFreqSmoother.getNextValue();
      if (std::abs(hpfFreqVal - lastHpfFreq) > 0.5f) {
        hpf.updateCoefficients(static_cast<double>(hpfFreqVal));
        lastHpfFreq = hpfFreqVal;
      }
      for (int ch = 0; ch < numCh; ++ch) {
        if (ch >= buffer.getNumChannels()) break;
        float* data = buffer.getWritePointer(ch);
        if (data == nullptr) continue;
        data[s] = hpf.processSample(ch, data[s]);
      }
    }
  }

  // Howling detection + FBX bank suppression — single call to the detector.
  //   Internally: accumulates mono (pre-bank) → detects → updates bank → applies bank.
  {
    const bool howlSuppressEnabled = apvts.getRawParameterValue(Params::howlSuppress)->load() > 0.5f;
    howlingDetector.setSuppressEnabled(howlSuppressEnabled);

    float* chPtrs[NotchBiquad::kMaxChannels] = {};
    for (int ch = 0; ch < numCh && ch < buffer.getNumChannels(); ++ch)
      chPtrs[ch] = buffer.getWritePointer(ch);
    howlingDetector.processBlock(chPtrs, numCh, numSamples);
  }

  // Signal GUI once per ~20 ms detection frame — no vector copying on audio thread.
  // GUI reads getHowlingDetector().getAnalyzer() directly under getDataLock().
  if (howlingDetector.hasNewPeaks()) {
    howlingDetector.clearNewPeaksFlag();
    juce::ScopedLock sl(peaksLock);
    latestPeaksInfo.peaks      = howlingDetector.getLatestPeaks();
    latestPeaksInfo.hasNewData = true;
  }

  // ── Adaptive Feedback Canceller ───────────────────────────────
  if (afcEnabled2) {
    afc.setStepSize(autoMode ? 0.03f : static_cast<float>(*apvts.getRawParameterValue(Params::afcStepSize)));
    const int prevN = std::min(numSamples, prevSpeakerSize);
    float* pL = (numCh > 0 && buffer.getNumChannels() > 0) ? buffer.getWritePointer(0) : nullptr;
    float* pR = (numCh > 1 && buffer.getNumChannels() > 1) ? buffer.getWritePointer(1) : nullptr;
    for (int s = 0; s < prevN; ++s) {
      if (pL) pL[s] = afc.processSample(0, pL[s], prevSpeakerL[s]);
      if (pR) pR[s] = afc.processSample(1, pR[s], prevSpeakerR[s]);
    }
  }

  // ── Frequency Shifter ─────────────────────────────────────────
  if (fsEnabled) {
    freqShifter.setShiftHz(autoMode ? 7.0f : static_cast<float>(*apvts.getRawParameterValue(Params::freqShiftHz)));
    float* ptrs[2] = {
      (numCh > 0 && buffer.getNumChannels() > 0) ? buffer.getWritePointer(0) : nullptr,
      (numCh > 1 && buffer.getNumChannels() > 1) ? buffer.getWritePointer(1) : nullptr
    };
    freqShifter.processBlock(ptrs, numCh, numSamples);
  }

  // Save current output as AFC reference for next block
  if (afcEnabled2) {
    const int storeN = std::min(numSamples, prevSpeakerSize);
    const float* pL = (numCh > 0 && buffer.getNumChannels() > 0) ? buffer.getReadPointer(0) : nullptr;
    const float* pR = (numCh > 1 && buffer.getNumChannels() > 1) ? buffer.getReadPointer(1) : nullptr;
    for (int s = 0; s < storeN; ++s) {
      prevSpeakerL[s] = pL ? pL[s] : 0.0f;
      prevSpeakerR[s] = pR ? pR[s] : 0.0f;
    }
  }

  // Push to spectrum ring buffers (input = pre-filter, output = post-manual + post-bank)
  pushAudioForAnalysis(inputCopy, buffer);

}

//==============================================================================
void NotchFilterAudioProcessor::pushAudioForAnalysis(
    const juce::AudioBuffer<float> &inputBuffer,
    const juce::AudioBuffer<float> &outputBuffer) {
  const int numSamples = inputBuffer.getNumSamples();
  const int numCh = std::min(inputBuffer.getNumChannels(), 2);

  // Mix channels to mono
  juce::AudioBuffer<float> monoIn(1, numSamples);
  juce::AudioBuffer<float> monoOut(1, numSamples);
  monoIn.clear();
  monoOut.clear();

  const float gain = 1.0f / numCh;
  for (int ch = 0; ch < numCh; ++ch) {
    monoIn.addFrom(0, 0, inputBuffer, ch, 0, numSamples, gain);
    monoOut.addFrom(0, 0, outputBuffer, ch, 0, numSamples, gain);
  }

  // Push vào ring buffer — nếu đầy thì bỏ qua (push trả về 0)
  ringInput.push(monoIn);
  ringOutput.push(monoOut);
}

//==============================================================================
void NotchFilterAudioProcessor::getAudioForAnalysis(
    std::vector<float> &inputSamples, std::vector<float> &outputSamples,
    int maxSamples) {
  inputSamples.clear();
  outputSamples.clear();

  // Chỉ lấy khi ring buffer đủ số lượng cần
  if (ringInput.numReady() < maxSamples)
    return;

  juce::AudioBuffer<float> inBuf(1, maxSamples);
  juce::AudioBuffer<float> outBuf(1, maxSamples);

  ringInput.read(inBuf, maxSamples);
  ringOutput.read(outBuf, maxSamples);

  const float *inPtr = inBuf.getReadPointer(0);
  const float *outPtr = outBuf.getReadPointer(0);
  inputSamples.assign(inPtr, inPtr + maxSamples);
  outputSamples.assign(outPtr, outPtr + maxSamples);
}

//==============================================================================
bool NotchFilterAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor *NotchFilterAudioProcessor::createEditor() {
  return new NotchFilterAudioProcessorEditor(*this);
}

//==============================================================================
void NotchFilterAudioProcessor::getStateInformation(
    juce::MemoryBlock &destData) {
  auto state = apvts.copyState();
  std::unique_ptr<juce::XmlElement> xml(state.createXml());
  copyXmlToBinary(*xml, destData);
}

void NotchFilterAudioProcessor::setStateInformation(const void *data,
                                                    int sizeInBytes) {
  std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
  if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
    apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

//==============================================================================
NotchFilterAudioProcessor::DetectorPeaksInfo NotchFilterAudioProcessor::getLatestDetectorPeaks()
{
  juce::ScopedLock sl(peaksLock);
  DetectorPeaksInfo info = latestPeaksInfo;
  latestPeaksInfo.hasNewData = false;
  return info;
}

//==============================================================================
NotchFilterAudioProcessor::FeedbackSuppressorInfo
NotchFilterAudioProcessor::getFeedbackSuppressorInfo() const {
  FeedbackSuppressorInfo info;
  info.freqShiftEnabled = apvts.getRawParameterValue(Params::freqShiftEnable)->load() > 0.5f;
  info.freqShiftHz      = *apvts.getRawParameterValue(Params::freqShiftHz);
  info.afcEnabled       = apvts.getRawParameterValue(Params::afcEnable)->load() > 0.5f;
  info.afcStepSize      = *apvts.getRawParameterValue(Params::afcStepSize);
  info.afcMisalignL     = afc.getMisalignmentDb(0);
  info.afcMisalignR     = afc.getMisalignmentDb(1);
  info.agcEnabled       = apvts.getRawParameterValue(Params::agcEnable)->load() > 0.5f;
  info.agcActive        = feedbackAGC.isActive();
  info.agcGainDb        = feedbackAGC.getGainDb();
  return info;
}

//==============================================================================
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new NotchFilterAudioProcessor();
}
