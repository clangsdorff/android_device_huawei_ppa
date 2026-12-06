// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace speakerfx {

struct Biquad {
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
    float z1 = 0.f, z2 = 0.f;

    float process(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void setCoefs(const Biquad& c);
    void flushDenormals();
};

// Soft knee gain computer, levels in dB
struct Curve {
    float threshold = 0.f;
    float slope = 0.f;
    float knee = 1.f;
    float kneeStart = 1.f;  // linear level below which there is no reduction

    Curve() = default;
    Curve(float thresholdDb, float slope, float kneeDb);
    float reduction(float absLevel) const;
};

struct BandCompressor {
    Curve curve;
    float makeup = 1.f;
    float attack = 0.f, release = 0.f;
    float peak = 0.f, smooth = 0.f;

    float process(float x);
};

struct WideCompressor {
    Curve curve, limit;
    float makeup = 1.f;
    float attack = 0.f, release = 0.f;
    float limitAttack = 0.f, limitRelease = 0.f;
    float gain = 0.f, limitGain = 0.f;

    float process(float x);
};

// Mono speaker chain: low cut, eq, 3 band compressor, wide band compressor,
// dynamic low shelf, look-ahead limiter. Latency is two blocks (5 ms).
class SpeakerChain {
  public:
    explicit SpeakerChain(uint32_t sampleRate);

    void reset();
    float process(float x) {
        const float y = mOut[mPos];
        mIn[mPos] = x;
        if (++mPos == mIn.size()) {
            processBlock();
            mPos = 0;
        }
        return y;
    }

  private:
    void processBlock();
    void processShelf();
    void processLimiter();

    const float mRate;
    std::vector<float> mIn, mOut, mPrev;
    size_t mPos = 0;

    std::array<Biquad, 16> mEq;
    std::array<Biquad, 2> mLow, mLowMidHigh, mMid, mHigh;
    Biquad mLowAlign;
    std::array<BandCompressor, 3> mBands;
    WideCompressor mWide;

    std::array<Biquad, 2> mBassDetect;
    Biquad mShelf;
    float mShelfDb = 0.f;
    float mShelfSmooth = 0.f;

    float mLimiterGain = 1.f;
    float mLimiterPending = 1.f;
};

}  // namespace speakerfx
