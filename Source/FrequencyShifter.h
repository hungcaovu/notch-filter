/*
  ==============================================================================
    FrequencyShifter.h  —  Single-Sideband frequency shifter (pure C++, no JUCE)

    Dùng kỹ thuật Hilbert Transform xấp xỉ bằng hai chuỗi IIR allpass song song.
    Hệ số từ thiết kế Csound hilbert opcode (Julius O. Smith).

    Công thức (upper sideband — shift lên):
        I[n]   = allpass_I(x[n])   ← tín hiệu gốc qua IIR phase reference
        Q[n]   = allpass_Q(x[n])   ← I[n] được delay thêm ~90°
        y[n]   = I[n]·cos(φ) − Q[n]·sin(φ)
        φ[n+1] = φ[n] + 2π·shiftHz/fs

    Tại sao dùng frequency shifting để chống feedback:
        Feedback xảy ra khi loop gain ≥ 1 tại tần số f₀. Sau khi shift,
        tần số output là f₀ + Δf, vòng lặp không còn tự cộng hưởng nữa.
        Shift nhỏ 5–10 Hz: tai người không nhận ra, nhưng đủ để phá vòng feedback.

    Phạm vi chính xác 90°: ~150 Hz đến fs/2 (mọi sample rate).
    Latency: group delay của allpass network (~vài ms), là hằng số.

    Cách dùng:
        FrequencyShifter shifter;
        shifter.prepare(44100.0, 2);
        shifter.setShiftHz(7.0f);   // shift lên 7 Hz

        // trong processBlock:
        float* ptrs[2] = { buffer.getWritePointer(0), buffer.getWritePointer(1) };
        shifter.processBlock(ptrs, numChannels, numSamples);
  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

//==============================================================================
class FrequencyShifter {
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kNumSections = 4;   // số tầng allpass mỗi path

    //==========================================================================
    void prepare(double sampleRate, int numChannels)
    {
        sr    = (sampleRate > 0.0) ? sampleRate : 44100.0;
        numCh = std::clamp(numChannels, 0, kMaxChannels);
        reset();
        prepared = true;
        setShiftHz(shiftHz);   // recompute oscillator deltas
    }

    /** Đặt lượng shift (Hz). Âm = shift xuống. Gọi bất kỳ lúc nào sau prepare(). */
    void setShiftHz(float hz)
    {
        shiftHz = hz;
        if (!prepared) return;
        const double angle = 2.0 * M_PI * static_cast<double>(hz) / sr;
        deltaCos = std::cos(angle);
        deltaSin = std::sin(angle);
    }

    void reset()
    {
        for (int ch = 0; ch < kMaxChannels; ++ch)
            for (int k = 0; k < kNumSections; ++k)
                iX[ch][k] = iY[ch][k] = qX[ch][k] = qY[ch][k] = 0.0;

        oscCos      = 1.0;
        oscSin      = 0.0;
        normCounter = 0;
    }

    //==========================================================================
    /**
     * Xử lý block audio tại chỗ (in-place).
     * channelData[ch] trỏ vào mảng numSamples float của channel ch.
     */
    void processBlock(float* const* channelData, int numChannels, int numSamples)
    {
        if (!prepared || numCh == 0) return;
        const int nCh = std::min(numChannels, numCh);

        for (int s = 0; s < numSamples; ++s)
        {
            // ── Advance oscillator một lần mỗi sample (dùng chung cho mọi channel) ──
            const double c  = oscCos;
            const double si = oscSin;
            oscCos = c  * deltaCos - si * deltaSin;
            oscSin = si * deltaCos + c  * deltaSin;

            // Chuẩn hoá mỗi 1000 sample để tránh drift magnitude
            if (++normCounter >= 1000) {
                const double inv = 1.0 / std::sqrt(oscCos * oscCos + oscSin * oscSin);
                oscCos *= inv;
                oscSin *= inv;
                normCounter = 0;
            }

            for (int ch = 0; ch < nCh; ++ch)
            {
                if (!channelData[ch]) continue;
                const double x = static_cast<double>(channelData[ch][s]);

                // ── I-path: 4 tầng allpass nối tiếp ──
                double iOut = x;
                for (int k = 0; k < kNumSections; ++k)
                    iOut = allpass(kICoef[k], iOut, iX[ch][k], iY[ch][k]);

                // ── Q-path: 4 tầng allpass (phase ~90° sau I) ──
                double qOut = x;
                for (int k = 0; k < kNumSections; ++k)
                    qOut = allpass(kQCoef[k], qOut, qX[ch][k], qY[ch][k]);

                // ── SSB modulation (upper sideband = shift lên) ──
                channelData[ch][s] = static_cast<float>(iOut * oscCos - qOut * oscSin);
            }
        }
    }

    //==========================================================================
    bool  isPrepared() const { return prepared; }
    float getShiftHz() const { return shiftHz; }

private:
    //==========================================================================
    /*
     * Hệ số allpass cho Hilbert pair — từ Csound hilbert opcode (J. O. Smith).
     *
     * I-path (in-phase / reference): mỗi stage có hệ số thấp hơn
     * Q-path (quadrature / ~90° lag): mỗi stage có hệ số cao hơn
     *
     * Hai chuỗi được thiết kế để hiệu pha của chúng ≈ 90° trên toàn dải audio.
     * Hệ số digital → hoạt động ở mọi sample rate (coverage mở rộng theo fs).
     */
    static constexpr double kICoef[kNumSections] = {
        0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278
    };
    static constexpr double kQCoef[kNumSections] = {
        0.6923878,       0.9360654322959, 0.9882295226860, 0.9987488452737
    };

    //==========================================================================
    /*
     * First-order allpass:  H(z) = (−a + z⁻¹) / (1 − a·z⁻¹)
     * Difference equation:  y[n] = −a·x[n] + x[n−1] + a·y[n−1]
     * Magnitude: |H(e^jω)| = 1 (allpass).
     * Phase: tăng đều từ 0 → π khi ω đi từ 0 → π.
     */
    static double allpass(double a, double x,
                          double& xPrev, double& yPrev) noexcept
    {
        const double y = -a * x + xPrev + a * yPrev;
        xPrev = x;
        yPrev = y;
        return y;
    }

    //==========================================================================
    // State allpass — per channel, per section
    double iX[kMaxChannels][kNumSections] = {};   // I-path: x[n-1]
    double iY[kMaxChannels][kNumSections] = {};   // I-path: y[n-1]
    double qX[kMaxChannels][kNumSections] = {};   // Q-path: x[n-1]
    double qY[kMaxChannels][kNumSections] = {};   // Q-path: y[n-1]

    // Quadrature oscillator (dùng chung mọi channel)
    double oscCos    = 1.0;
    double oscSin    = 0.0;
    double deltaCos  = 1.0;   // cos(2π·shift/fs)
    double deltaSin  = 0.0;   // sin(2π·shift/fs)
    int    normCounter = 0;

    double sr       = 44100.0;
    int    numCh    = 0;
    float  shiftHz  = 5.0f;
    bool   prepared = false;
};
