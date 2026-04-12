/*
  ==============================================================================
    AdaptiveFeedbackCanceller.h  —  NLMS adaptive feedback canceller (pure C++)

    Model hoá acoustic path từ speaker → mic bằng adaptive FIR filter,
    rồi subtract phần feedback ước lượng ra khỏi tín hiệu mic.

    ── Signal flow ──────────────────────────────────────────────────
        mic_in[n] ──────────────────────────────────────→ out[n]  (tiếng sạch)
                                            ↑ –
                              estimate = Wᵀ·x_buf[n]
                                            ↑
        speaker_out[n] ──→ [reference delay line x_buf]

    ── NLMS update (mỗi sample) ──────────────────────────────────
        y[n]    = Wᵀ·x_buf[n]                     ← filter output (feedback estimate)
        e[n]    = mic_in[n] − y[n]                ← error = cleaned signal
        P[n]    = α·P[n−1] + (1−α)·x[n]²         ← power estimate (one-pole IIR)
        W[n+1]  = (1 − leak)·W[n] + μ·e[n]·x_buf[n] / (N·P[n] + δ)

    ── Convergence ───────────────────────────────────────────────
        μ = 0.01–0.1  :  thận trọng, ổn định, converge chậm (~vài giây)
        μ = 0.3–0.5   :  nhanh hơn nhưng có thể noisy
        leakage ~1e-5 :  ngăn coefficient blow-up theo thời gian
        filterLen     :  phải đủ dài để cover acoustic delay + room response
                         ví dụ: delay 5 ms @ 48 kHz = 240 samples → filterLen ≥ 256

    ── Quan trọng về timing ──────────────────────────────────────
        Reference signal (speakerOutput) phải là tín hiệu đã gửi ra loa.
        Trong plugin, đây thường là OUTPUT của block TRƯỚC (1 block delay).
        Nếu dùng output của block HIỆN TẠI → causality violation → filter không converge.

        Recommended pattern trong processBlock:
            // Bước 1: lưu output của block trước vào speakerRefBuffer
            // Bước 2: gọi processSample(ch, micIn, speakerRefBuffer[s])
            // Bước 3: output block hiện tại → speakerRefBuffer cho block sau

    Cách dùng:
        AdaptiveFeedbackCanceller afc;
        afc.prepare(48000.0, 2, 512);
        afc.setStepSize(0.05f);

        // trong processBlock:
        for (int s = 0; s < numSamples; ++s)
            out[s] = afc.processSample(0, micIn[s], prevSpeakerOut[s]);
  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

//==============================================================================
class AdaptiveFeedbackCanceller {
public:
    static constexpr int kMaxChannels        = 2;
    static constexpr int kDefaultFilterLen   = 256;
    static constexpr int kMinFilterLen       = 16;

    //==========================================================================
    /**
     * Khởi tạo bộ lọc.
     * filterLength : số tap FIR (dài hơn = triệt feedback tốt hơn, converge chậm hơn)
     *                Quy tắc chọn: filterLength > acoustic_delay_samples + room_tail_samples
     */
    void prepare(double sampleRate, int numChannels,
                 int filterLength = kDefaultFilterLen)
    {
        sr    = (sampleRate > 0.0) ? sampleRate : 44100.0;
        numCh = std::clamp(numChannels, 0, kMaxChannels);
        N     = std::max(filterLength, kMinFilterLen);

        for (int ch = 0; ch < kMaxChannels; ++ch) {
            auto& c = ch_[ch];
            c.w.assign(N, 0.0);
            c.xBuf.assign(N, 0.0);
            c.bufPos      = 0;
            c.normSquared = delta * static_cast<double>(N);
        }
        prepared = true;
    }

    void reset()
    {
        for (int ch = 0; ch < kMaxChannels; ++ch) {
            auto& c = ch_[ch];
            std::fill(c.w.begin(),    c.w.end(),    0.0);
            std::fill(c.xBuf.begin(), c.xBuf.end(), 0.0);
            c.bufPos      = 0;
            c.normSquared = delta * static_cast<double>(N);
        }
    }

    //==========================================================================
    /** Step size μ — 0 < mu < 2 để đảm bảo converge. Default 0.05. */
    void setStepSize(float mu_)
    {
        mu = static_cast<double>(std::clamp(mu_, 1e-6f, 1.99f));
    }

    /**
     * Leakage (rò rỉ) — ngăn hệ số tăng vô hạn theo thời gian.
     * Giá trị nhỏ ~1e-5 là đủ. 0 = không leakage.
     */
    void setLeakage(float leakage_)
    {
        leakage = static_cast<double>(std::clamp(leakage_, 0.0f, 1e-3f));
    }

    /**
     * Freeze adaptation: khi true, hệ số W không được cập nhật.
     * Dùng khi phát hiện input quá lớn đột ngột (để tránh diverge).
     */
    void setFrozen(bool frozen_) { frozen = frozen_; }

    //==========================================================================
    /**
     * Xử lý một sample.
     *
     * channel       : index channel (0 = L, 1 = R)
     * micInput      : tín hiệu từ mic (speech + feedback)
     * speakerOutput : tín hiệu đã gửi ra loa (reference — xem note về timing ở trên)
     *
     * Returns: micInput đã loại bỏ thành phần feedback ước lượng.
     */
    float processSample(int channel, float micInput, float speakerOutput)
    {
        if (!prepared || channel < 0 || channel >= numCh)
            return micInput;

        auto& c = ch_[channel];

        const double xNew = static_cast<double>(speakerOutput);
        const double d    = static_cast<double>(micInput);

        // ── Cập nhật circular buffer ──────────────────────────────
        const double xOld = c.xBuf[c.bufPos];
        c.xBuf[c.bufPos]  = xNew;

        // Cập nhật ||x||² incremental: O(1)
        c.normSquared += xNew * xNew - xOld * xOld;
        if (c.normSquared < delta) c.normSquared = delta;  // ngăn âm do float rounding

        // ── Filter output: y = Wᵀ·x ──────────────────────────────
        double y   = 0.0;
        int    idx = c.bufPos;
        for (int k = 0; k < N; ++k) {
            y   += c.w[k] * c.xBuf[idx];
            idx  = (idx == 0) ? N - 1 : idx - 1;
        }

        // ── Error signal ──────────────────────────────────────────
        const double e = d - y;

        // ── NLMS coefficient update ───────────────────────────────
        if (!frozen) {
            const double gain       = mu / (c.normSquared + delta);
            const double oneMleak   = 1.0 - leakage;
            idx = c.bufPos;
            for (int k = 0; k < N; ++k) {
                c.w[k] = oneMleak * c.w[k] + gain * e * c.xBuf[idx];
                idx     = (idx == 0) ? N - 1 : idx - 1;
            }
        }

        // ── Advance buffer position ───────────────────────────────
        c.bufPos = (c.bufPos + 1) % N;

        return static_cast<float>(e);
    }

    //==========================================================================
    bool isPrepared()     const { return prepared; }
    int  getFilterLength() const { return N; }
    bool isFrozen()       const { return frozen; }

    /** Trả về con trỏ đến mảng hệ số hiện tại (read-only, để vẽ đồ thị). */
    const std::vector<double>& getCoefficients(int channel) const {
        return ch_[std::clamp(channel, 0, kMaxChannels - 1)].w;
    }

    /**
     * Trả về mức misalignment (năng lượng hệ số) — thấp dần khi đã converge.
     * Có thể dùng để biết filter đã học được acoustic path chưa.
     */
    double getMisalignmentDb(int channel) const
    {
        const auto& w = ch_[std::clamp(channel, 0, kMaxChannels - 1)].w;
        double sum = 0.0;
        for (double v : w) sum += v * v;
        return 10.0 * std::log10(sum + 1e-12);
    }

private:
    //==========================================================================
    struct ChannelState {
        std::vector<double> w;        // adaptive filter coefficients (length N)
        std::vector<double> xBuf;     // reference circular buffer (length N)
        int    bufPos      = 0;
        double normSquared = 1e-6;    // running ||x_buf||² (incremental update)
    };

    ChannelState ch_[kMaxChannels];

    double sr    = 44100.0;
    int    numCh = 0;
    int    N     = kDefaultFilterLen;
    bool   prepared = false;
    bool   frozen   = false;

    // NLMS parameters
    double mu      = 0.05;   // step size
    double leakage = 1e-5;   // leaky LMS — ngăn coefficient drift
    double delta   = 1e-6;   // regularisation (tránh chia cho 0)
};
