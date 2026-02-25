/*
  ==============================================================================
    Notch Filter – PluginProcessor.cpp

    All audio DSP is pure C++ (NotchBiquad, OnePoleSmoother, dbToLinear).
    No juce::dsp usage.
  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
// Parameter IDs
namespace Params {
static constexpr const char *freq = "freq";
static constexpr const char *q = "q";
static constexpr const char *depth = "depth";
static constexpr const char *gain = "gain";
static constexpr const char *mix = "mix";
static constexpr const char *bypass = "bypass";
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

  // Depth: 0 = no notch, 1 = full cut
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::depth, "Depth",
      juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f,
      juce::AudioParameterFloatAttributes().withLabel("%")));

  // Output gain in dB
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::gain, "Gain", juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f),
      0.0f, juce::AudioParameterFloatAttributes().withLabel("dB")));

  // Wet/dry mix: 0 = dry, 1 = wet
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      Params::mix, "Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
      1.0f, juce::AudioParameterFloatAttributes().withLabel("%")));

  // Bypass
  layout.add(std::make_unique<juce::AudioParameterBool>(Params::bypass,
                                                        "Bypass", false));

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
}

NotchFilterAudioProcessor::~NotchFilterAudioProcessor() {}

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
  mixSmoother.prepare(sampleRate, smoothTime);

  // Initialise to current parameter values
  freqSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::freq));
  qSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::q));
  depthSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::depth));
  gainSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::gain));
  mixSmoother.setCurrentAndTarget(*apvts.getRawParameterValue(Params::mix));
}

void NotchFilterAudioProcessor::releaseResources() { notch.reset(); }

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

  const bool bypassed =
      apvts.getRawParameterValue(Params::bypass)->load() > 0.5f;
  const int numSamples = buffer.getNumSamples();
  const int totalChannels = getTotalNumInputChannels();
  const int numCh =
      std::min(totalChannels, std::min(getTotalNumOutputChannels(), NotchBiquad::kMaxChannels));

  // ---- update smoother targets from current parameter values ----
  freqSmoother.setTarget(*apvts.getRawParameterValue(Params::freq));
  qSmoother.setTarget(*apvts.getRawParameterValue(Params::q));
  depthSmoother.setTarget(*apvts.getRawParameterValue(Params::depth));
  gainSmoother.setTarget(*apvts.getRawParameterValue(Params::gain));
  mixSmoother.setTarget(*apvts.getRawParameterValue(Params::mix));

  if (bypassed) {
    // Bypass: apply gain only, skip all smoothers
    const float gainLin = dbToLinear(gainSmoother.getCurrentValue());
    for (int ch = 0; ch < numCh; ++ch)
      buffer.applyGain(ch, 0, numSamples, gainLin);

    // Advance smoothers so they don't jump on un-bypass
    freqSmoother.skip(numSamples);
    qSmoother.skip(numSamples);
    depthSmoother.skip(numSamples);
    gainSmoother.skip(numSamples);
    mixSmoother.skip(numSamples);

    notch.reset(); // clear biquad state while bypassed
    return;
  }

  // ---- Per-sample processing ----
  float lastFreq = freqSmoother.getCurrentValue();
  float lastQ = qSmoother.getCurrentValue();
  notch.updateCoefficients(static_cast<double>(lastFreq), static_cast<double>(lastQ));
  
  for (int s = 0; s < numSamples; ++s) {
    // Get smoothed parameters for this sample
    const float freq = freqSmoother.getNextValue();
    const float q = qSmoother.getNextValue();
    const float depth = depthSmoother.getNextValue();
    const float gain = dbToLinear(gainSmoother.getNextValue());
    const float mix = mixSmoother.getNextValue();
    
    // Update biquad coefficients if freq/Q changed (avoid unnecessary updates)
    if (std::abs(freq - lastFreq) > 0.1f || std::abs(q - lastQ) > 0.01f) {
      notch.updateCoefficients(static_cast<double>(freq), static_cast<double>(q));
      lastFreq = freq;
      lastQ = q;
    }

    // Process each channel
    for (int ch = 0; ch < numCh; ++ch) {
      if (ch >= buffer.getNumChannels()) break;
      
      float *data = buffer.getWritePointer(ch);
      if (data == nullptr) continue;

      const float dry = data[s];
      const float wet = notch.processSample(ch, dry);

      // depth: blends between flat (0) and full notch (1)
      const float notched = wet * depth + dry * (1.0f - depth);

      // mix: blends between dry and depth-controlled notch
      data[s] = (notched * mix + dry * (1.0f - mix)) * gain;
    }
  }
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
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new NotchFilterAudioProcessor();
}
