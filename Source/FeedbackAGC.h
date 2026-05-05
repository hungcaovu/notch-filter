/*
  ==============================================================================
    FeedbackAGC.h  —  Broadband feedback AGC (pure C++, no JUCE)

    Phát hiện broadband feedback bằng cách theo dõi TỐC ĐỘ TĂNG của
    average power (dP/dt). Nếu toàn dải tăng nhanh đồng thời (không có
    narrow peak nổi trội) → đây là broadband feedback → giảm gain ngay.

    ── Signal flow ───────────────────────────────────────────────
        x[n] ──→ [measure power] ──→ [detect rise rate] ──→ [gain smoother]
                                                                    ↓
        x[n] ──────────────────────────────────────────────→ × g[n] ──→ y[n]

    ── Detection logic ───────────────────────────────────────────
        P[n]    = α·P[n-1] + (1-α)·x[n]²          (one-pole power estimator)
        Pdb[n]  = 10·log10(P[n])                   (dB)
        dP[n]   = Pdb[n] - Pdb[n - histLen]        (rise over window)

        Nếu dP[n] > riseThreshDb trong attackFrames frames liên tiếp
            → feedback detected → giảm gain về targetGain
        Khi power ổn định hoặc giảm
            → fade gain trở lại 1.0 với tốc độ releaseRate

    ── Tại sao approach này đúng ─────────────────────────────────
        Narrow-band howling: average power tăng chậm (chỉ 1 tần số)
        Broadband feedback:  average power tăng NHANH trên toàn dải
        → dP/dt là chỉ số phân biệt tốt nhất, không cần FFT

    Cách dùng:
        FeedbackAGC agc;
        agc.prepare(48000.0, 2);

        // trong processBlock:
        float* ptrs[2] = { buf.getWritePointer(0), buf.getWritePointer(1) };
        agc.processBlock(ptrs, numCh, numSamples);
  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

//==============================================================================
class FeedbackAGC {
public:
    static constexpr int kMaxChannels = 2;

    //==========================================================================
    void prepare(double sampleRate, int numChannels)
    {
        sr    = sampleRate > 0.0 ? sampleRate : 44100.0;
        numCh = std::clamp(numChannels, 0, kMaxChannels);

        // One-pole coefficient for power estimator (~50ms window)
        const double powerTimeMs = 50.0;
        powerAlpha = 1.0 - std::exp(-1.0 / (sr * powerTimeMs * 0.001));

        // Gain smoother coefficients
        attackCoeff  = 1.0 - std::exp(-1.0 / (sr * attackMs  * 0.001));
        releaseCoeff = 1.0 - std::exp(-1.0 / (sr * releaseMs * 0.001));
        holdSamples  = static_cast<int>(sr * holdMs * 0.001);

        // History buffer: stores power (dB) for rise-rate calculation
        histLen = static_cast<int>(sr * histWindowMs * 0.001);
        histLen = std::max(histLen, 64);
        powerHist.assign(static_cast<size_t>(histLen), -90.0f);
        histPos = 0;

        reset();
        prepared = true;
    }

    void reset()
    {
        powerEst     = 1e-9;
        currentGain  = 1.0;
        attackCount  = 0;
        holdCounter  = 0;
        std::fill(powerHist.begin(), powerHist.end(), -90.0f);
        histPos = 0;
    }

    // Hold time: sau khi detect, giữ gain thấp tối thiểu X ms trước khi release
    void setHoldMs(float ms)
    {
        holdMs = std::max(ms, 0.0f);
        if (prepared)
            holdSamples = static_cast<int>(sr * holdMs * 0.001);
    }

    //==========================================================================
    // Threshold: nếu power tăng > X dB trong histWindow ms → trigger
    void setRiseThreshDb(float db)  { riseThreshDb  = std::max(db, 1.0f); }

    // Gain sẽ bị giảm xuống mức này khi detect (dB, âm)
    void setTargetGainDb(float db)  { targetGainDb  = std::clamp(db, -40.0f, -3.0f); }

    // Thời gian gain drop (ms) khi detect feedback
    void setAttackMs(float ms)
    {
        attackMs = std::max(ms, 1.0f);
        if (prepared)
            attackCoeff = 1.0 - std::exp(-1.0 / (sr * attackMs * 0.001));
    }

    // Thời gian gain phục hồi về 0dB sau khi feedback dừng (ms)
    void setReleaseMs(float ms)
    {
        releaseMs = std::max(ms, 10.0f);
        if (prepared)
            releaseCoeff = 1.0 - std::exp(-1.0 / (sr * releaseMs * 0.001));
    }

    // Số frames liên tiếp phải detect rise trước khi trigger
    void setAttackFrames(int n)     { attackFramesThresh = std::max(n, 1); }

    bool isActive()    const { return currentGain < 0.95; }
    float getGainDb()  const { return 20.0f * std::log10f((float)currentGain + 1e-12f); }

    //==========================================================================
    void processBlock(float* const* channelData, int numChannels, int numSamples)
    {
        if (!prepared || numCh == 0 || numSamples == 0) return;
        const int nCh = std::min(numChannels, numCh);

        for (int s = 0; s < numSamples; ++s)
        {
            // ── Compute mono power ────────────────────────────
            double power = 0.0;
            for (int ch = 0; ch < nCh; ++ch)
                if (channelData[ch]) {
                    const double v = channelData[ch][s];
                    power += v * v;
                }
            power /= nCh;

            // One-pole power estimator
            powerEst += powerAlpha * (power - powerEst);
            const float pDb = 10.0f * std::log10f((float)powerEst + 1e-12f);

            // ── Rise-rate detection ───────────────────────────
            const float oldPDb = powerHist[static_cast<size_t>(histPos)];
            powerHist[static_cast<size_t>(histPos)] = pDb;
            histPos = (histPos + 1) % histLen;

            const float rise = pDb - oldPDb;   // dB gained over histWindow ms

            if (rise > riseThreshDb) {
                ++attackCount;
            } else {
                attackCount = std::max(0, attackCount - 1);
            }

            const bool feedbackDetected = (attackCount >= attackFramesThresh);

            // ── Hold timer ────────────────────────────────────
            // Khi detect feedback → reset hold counter
            // Chỉ cho phép release sau khi hold hết
            if (feedbackDetected)
                holdCounter = holdSamples;
            else if (holdCounter > 0)
                --holdCounter;

            const bool inHold = (holdCounter > 0);

            // ── Gain computation ──────────────────────────────
            const double targetLin = (feedbackDetected || inHold)
                ? std::pow(10.0, static_cast<double>(targetGainDb) / 20.0)
                : 1.0;

            const double coeff = feedbackDetected ? attackCoeff : releaseCoeff;
            currentGain += coeff * (targetLin - currentGain);
            currentGain  = std::clamp(currentGain, 0.001, 1.0);

            // ── Apply gain ────────────────────────────────────
            for (int ch = 0; ch < nCh; ++ch)
                if (channelData[ch])
                    channelData[ch][s] *= static_cast<float>(currentGain);
        }
    }

    //==========================================================================
    bool  isPrepared()  const { return prepared; }

private:
    double sr    = 44100.0;
    int    numCh = 0;
    bool   prepared = false;

    // Power estimator
    double powerAlpha = 0.001;
    double powerEst   = 1e-9;

    // Rise-rate history
    std::vector<float> powerHist;
    int   histPos    = 0;
    int   histLen    = 2205;   // recalculated in prepare()
    float histWindowMs = 100.0f;  // window over which we measure rise (ms)

    // Detection thresholds
    float riseThreshDb      = 6.0f;   // dB rise in histWindow ms → suspicious
    int   attackFramesThresh = 3;      // consecutive detections before trigger

    // Gain parameters
    float  targetGainDb = -12.0f;     // reduce to -12dB when feedback detected
    float  attackMs     = 5.0f;       // very fast attack
    float  releaseMs    = 2000.0f;    // slow release (2s)
    double attackCoeff  = 0.01;
    double releaseCoeff = 0.0001;

    // Hold
    float holdMs      = 3000.0f;   // giữ gain thấp 3 giây sau khi detect
    int   holdSamples = 0;
    int   holdCounter = 0;

    // State
    double currentGain = 1.0;
    int    attackCount = 0;
};
