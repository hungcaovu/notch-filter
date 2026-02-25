/*
  ==============================================================================
    NotchBiquad.h  —  Pure C++ biquad notch filter (no JUCE DSP dependency)

    Implementation based on Audio EQ Cookbook by Robert Bristow-Johnson.

    Notch (band-reject) filter:
        H(s) = (s^2 + 1) / (s^2 + s/Q + 1)

        b0 =  1
        b1 = -2*cos(w0)
        b2 =  1
        a0 =  1 + alpha
        a1 = -2*cos(w0)
        a2 =  1 - alpha

        where:
            w0    = 2*pi*f0 / Fs
            alpha = sin(w0) / (2*Q)

    Difference equation (Direct Form II transposed):
        y[n] = (b0/a0)*x[n] + (b1/a0)*x[n-1] + (b2/a0)*x[n-2]
                             - (a1/a0)*y[n-1] - (a2/a0)*y[n-2]
  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

//==============================================================================
/** Single-channel biquad state */
struct BiquadState {
  double x1 = 0.0, x2 = 0.0; // input  delay-line
  double y1 = 0.0, y2 = 0.0; // output delay-line

  void reset() { x1 = x2 = y1 = y2 = 0.0; }
};

//==============================================================================
/**
    Multi-channel biquad notch filter.

    Usage:
        filter.prepare(sampleRate, numChannels);
        filter.updateCoefficients(freqHz, Q);
        ...
        float out = filter.processSample(channelIndex, inputSample);
*/
class NotchBiquad {
public:
  static constexpr int kMaxChannels = 2;

  //==========================================================================
  void prepare(double sampleRate, int numChannels) {
    // Safety checks
    if (sampleRate <= 0.0 || sampleRate > 192000.0)
      return;
    if (numChannels <= 0)
      return;
      
    sr = sampleRate;
    numCh = std::min(numChannels, kMaxChannels);
    reset();
  }

  void reset() {
    for (int ch = 0; ch < kMaxChannels; ++ch)
      state[ch].reset();
  }

  /** Recompute biquad coefficients from frequency (Hz) and Q. */
  void updateCoefficients(double freqHz, double Q) {
    // Clamp to safe range
    freqHz = std::max(1.0, std::min(freqHz, sr * 0.499));
    Q = std::max(0.01, Q);

    const double w0 = 2.0 * M_PI * freqHz / sr;
    const double sinW0 = std::sin(w0);
    const double cosW0 = std::cos(w0);
    const double alpha = sinW0 / (2.0 * Q);

    const double a0 = 1.0 + alpha;

    nb0 = 1.0 / a0;
    nb1 = -2.0 * cosW0 / a0;
    nb2 = 1.0 / a0;
    na1 = -2.0 * cosW0 / a0;
    na2 = (1.0 - alpha) / a0;
  }

  /** Process one sample for the given channel. */
  float processSample(int channel, float input) noexcept {
    // Bounds check
    if (channel < 0 || channel >= numCh)
      return input;
    
    BiquadState &s = state[channel];
    const double x = static_cast<double>(input);

    const double y =
        nb0 * x + nb1 * s.x1 + nb2 * s.x2 - na1 * s.y1 - na2 * s.y2;

    s.x2 = s.x1;
    s.x1 = x;
    s.y2 = s.y1;
    s.y1 = y;

    return static_cast<float>(y);
  }

private:
  //==========================================================================
  double sr = 44100.0;
  int numCh = 2;

  // Normalised coefficients (already divided by a0)
  // Initial values: pass-through (nb0=1, others=0 means y = x)
  double nb0 = 1.0, nb1 = 0.0, nb2 = 0.0;
  double na1 = 0.0, na2 = 0.0;

  BiquadState state[kMaxChannels];
};

//==============================================================================
/**
    One-pole parameter smoother (no JUCE dependency).

    Equivalent to a simple RC low-pass with ~20ms time constant.
    Call setTarget() to update the target value, then getNextValue()
    once per sample to get the smoothed result.
*/
class OnePoleSmoother {
public:
  void prepare(double sampleRate, double smoothTimeSeconds = 0.02) {
    coeff = 1.0 - std::exp(-1.0 / (sampleRate * smoothTimeSeconds));
    current = target;
  }

  void setCurrentAndTarget(float v) {
    current = target = static_cast<double>(v);
  }
  void setTarget(float v) { target = static_cast<double>(v); }

  float getNextValue() noexcept {
    current += coeff * (target - current);
    return static_cast<float>(current);
  }

  /** Advance N steps without reading values (e.g. for bypassed params). */
  void skip(int n) noexcept {
    // Fast-forward: apply n steps of exponential approach
    const double factor = std::pow(1.0 - coeff, static_cast<double>(n));
    current = target + (current - target) * factor;
  }

  float getCurrentValue() const noexcept { return static_cast<float>(current); }

private:
  double coeff = 1.0;
  double current = 0.0;
  double target = 0.0;
};

//==============================================================================
/** Converts dB to linear gain (pure C++, no JUCE). */
inline float dbToLinear(float dB) noexcept {
  return static_cast<float>(std::pow(10.0, static_cast<double>(dB) / 20.0));
}
