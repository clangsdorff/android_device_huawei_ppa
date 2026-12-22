// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#include "SpeakerChain.h"

#include <algorithm>
#include <cmath>

namespace speakerfx {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kButterworthQ = 0.70710678f;
constexpr float kDbPerLog2 = 6.02059991f;

// Both compressors run in parallel with the dry signal
constexpr float kDryMix = 0.2f;
constexpr float kWetMix = 0.8f;

constexpr float kShelfHz = 170.f;
constexpr float kShelfTau = 0.0949f;
constexpr float kShelfMaxCutDb = -10.f;
constexpr float kShelfMinCutDb = -5.f;
constexpr float kBassRatioLow = 0.15f;
constexpr float kBassRatioHigh = 0.85f;

constexpr float kLimiterCeiling = 0.98855f;  // -0.1 dBFS
constexpr float kLimiterRelease = 0.04f;     // per block

enum class Type { kLowPass, kHighPass, kAllPass, kPeak, kLowShelf, kLowShelf1, kHighShelf1 };

struct Filter {
    Type type;
    float hz;
    float q;
    float db;
};

// First four stand in for the sws 6.1 bass stage, the rest is the speaker eq
// of sws_PPA_normal.xml
constexpr std::array<Filter, 16> kEq = {{
        {Type::kHighPass, 173.f, 0.634f, 0.f},
        {Type::kHighPass, 173.f, 0.707f, 0.f},
        {Type::kPeak, 224.f, 2.f, 8.f},
        {Type::kPeak, 430.f, 3.f, 2.f},
        {Type::kLowShelf1, 130.f, 0.f, -3.f},
        {Type::kPeak, 830.f, 3.f, -3.5f},
        {Type::kPeak, 600.f, 2.f, 0.5f},
        {Type::kPeak, 300.f, 1.f, 1.f},
        {Type::kPeak, 4000.f, 3.f, -2.5f},
        {Type::kPeak, 6000.f, 3.f, 2.f},
        {Type::kPeak, 480.f, 3.f, 2.f},
        {Type::kPeak, 750.f, 2.f, 0.5f},
        {Type::kPeak, 7500.f, 3.f, 0.5f},
        {Type::kPeak, 2900.f, 3.f, 2.f},
        {Type::kPeak, 1370.f, 4.f, -1.f},
        {Type::kHighShelf1, 16000.f, 0.f, -3.f},
}};

struct Band {
    float makeupDb;
    float attack;
    float release;
    float ratio;
    float kneeDb;
};

constexpr float kCrossoverLowHz = 900.f;
constexpr float kCrossoverHighHz = 4000.f;
constexpr float kBandThresholdDb = -15.f;
constexpr std::array<Band, 3> kBands = {{
        {5.f, 0.020f, 0.200f, 3.f, 5.f},
        {2.f, 0.010f, 0.100f, 2.5f, 10.f},
        {3.f, 0.005f, 0.020f, 2.5f, 7.f},
}};

float dbToLinear(float db) {
    return std::exp2(db / kDbPerLog2);
}

float smoothing(float seconds, float rate) {
    return std::exp(-1.f / (seconds * rate));
}

Biquad normalize(float b0, float b1, float b2, float a0, float a1, float a2) {
    Biquad f;
    f.b0 = b0 / a0;
    f.b1 = b1 / a0;
    f.b2 = b2 / a0;
    f.a1 = a1 / a0;
    f.a2 = a2 / a0;
    return f;
}

Biquad design(const Filter& f, float rate) {
    const float w = 2.f * kPi * f.hz / rate;
    const float c = std::cos(w);
    const float alpha = f.q > 0.f ? std::sin(w) / (2.f * f.q) : 0.f;
    const float a = std::pow(10.f, f.db / 40.f);
    const float k = std::tan(w / 2.f);

    switch (f.type) {
        case Type::kLowPass:
            return normalize((1.f - c) / 2.f, 1.f - c, (1.f - c) / 2.f, 1.f + alpha, -2.f * c,
                             1.f - alpha);
        case Type::kHighPass:
            return normalize((1.f + c) / 2.f, -1.f - c, (1.f + c) / 2.f, 1.f + alpha, -2.f * c,
                             1.f - alpha);
        case Type::kAllPass:
            return normalize(1.f - alpha, -2.f * c, 1.f + alpha, 1.f + alpha, -2.f * c,
                             1.f - alpha);
        case Type::kPeak:
            return normalize(1.f + alpha * a, -2.f * c, 1.f - alpha * a, 1.f + alpha / a, -2.f * c,
                             1.f - alpha / a);
        case Type::kLowShelf: {
            const float s = 2.f * std::sqrt(a) * alpha;
            return normalize(a * ((a + 1.f) - (a - 1.f) * c + s),
                             2.f * a * ((a - 1.f) - (a + 1.f) * c),
                             a * ((a + 1.f) - (a - 1.f) * c - s), (a + 1.f) + (a - 1.f) * c + s,
                             -2.f * ((a - 1.f) + (a + 1.f) * c), (a + 1.f) + (a - 1.f) * c - s);
        }
        case Type::kLowShelf1:
            return normalize(1.f + k * a, k * a - 1.f, 0.f, 1.f + k / a, k / a - 1.f, 0.f);
        case Type::kHighShelf1:
            return normalize(k + a, k - a, 0.f, k + 1.f / a, k - 1.f / a, 0.f);
    }
    return {};
}

template <size_t N>
float run(std::array<Biquad, N>& filters, float x) {
    for (auto& f : filters) x = f.process(x);
    return x;
}

template <size_t N>
void flush(std::array<Biquad, N>& filters) {
    for (auto& f : filters) f.flushDenormals();
}

}  // namespace

void Biquad::setCoefs(const Biquad& c) {
    b0 = c.b0;
    b1 = c.b1;
    b2 = c.b2;
    a1 = c.a1;
    a2 = c.a2;
}

void Biquad::flushDenormals() {
    if (std::fabs(z1) < 1e-15f) z1 = 0.f;
    if (std::fabs(z2) < 1e-15f) z2 = 0.f;
}

Curve::Curve(float thresholdDb, float slope, float kneeDb)
    : threshold(thresholdDb),
      slope(slope),
      knee(kneeDb),
      kneeStart(dbToLinear(thresholdDb - kneeDb / 2.f)) {}

float Curve::reduction(float absLevel) const {
    if (absLevel <= kneeStart) return 0.f;
    const float over = std::log2(absLevel) * kDbPerLog2 - threshold;
    if (over >= knee / 2.f) return slope * over;
    const float d = over + knee / 2.f;
    return slope * d * d / (2.f * knee);
}

float BandCompressor::process(float x) {
    const float r = curve.reduction(std::fabs(x));
    peak = std::max(r, release * peak + (1.f - release) * r);
    smooth = attack * smooth + (1.f - attack) * peak;
    const float g = smooth > 1e-4f ? dbToLinear(-smooth) : 1.f;
    return x * (kDryMix + kWetMix * makeup * g);
}

float WideCompressor::process(float x) {
    float r = curve.reduction(std::fabs(x));
    float c = r > gain ? attack : release;
    gain = c * gain + (1.f - c) * r;
    float y = x * makeup;
    if (gain > 1e-4f) y *= dbToLinear(-gain);

    r = limit.reduction(std::fabs(y));
    c = r > limitGain ? limitAttack : limitRelease;
    limitGain = c * limitGain + (1.f - c) * r;
    if (limitGain > 1e-4f) y *= dbToLinear(-limitGain);

    return kDryMix * x + kWetMix * y;
}

SpeakerChain::SpeakerChain(uint32_t sampleRate) : mRate(static_cast<float>(sampleRate)) {
    reset();
}

void SpeakerChain::reset() {
    const size_t block = static_cast<size_t>(mRate) / 400;
    mIn.assign(block, 0.f);
    mOut.assign(block, 0.f);
    mPrev.assign(block, 0.f);
    mPos = 0;

    for (size_t i = 0; i < kEq.size(); i++) mEq[i] = design(kEq[i], mRate);

    mLow.fill(design({Type::kLowPass, kCrossoverLowHz, kButterworthQ, 0.f}, mRate));
    mLowMidHigh.fill(design({Type::kHighPass, kCrossoverLowHz, kButterworthQ, 0.f}, mRate));
    mMid.fill(design({Type::kLowPass, kCrossoverHighHz, kButterworthQ, 0.f}, mRate));
    mHigh.fill(design({Type::kHighPass, kCrossoverHighHz, kButterworthQ, 0.f}, mRate));
    mLowAlign = design({Type::kAllPass, kCrossoverHighHz, kButterworthQ, 0.f}, mRate);

    for (size_t i = 0; i < kBands.size(); i++) {
        BandCompressor b;
        b.curve = Curve(kBandThresholdDb, 1.f - 1.f / kBands[i].ratio, kBands[i].kneeDb);
        b.makeup = dbToLinear(kBands[i].makeupDb);
        b.attack = smoothing(kBands[i].attack, mRate);
        b.release = smoothing(kBands[i].release, mRate);
        mBands[i] = b;
    }

    mWide = WideCompressor();
    mWide.curve = Curve(-14.0625f, 0.75f, 7.03125f);
    mWide.makeup = dbToLinear(9.f);
    mWide.attack = smoothing(0.003f, mRate);
    mWide.release = smoothing(0.4f, mRate);
    mWide.limit = Curve(-1.f, 0.95f, 0.5f);
    mWide.limitAttack = smoothing(0.000184f, mRate);
    mWide.limitRelease = smoothing(0.000919f, mRate);

    mBassDetect.fill(design({Type::kLowPass, kShelfHz, kButterworthQ, 0.f}, mRate));
    mShelf = Biquad();
    mShelfDb = 0.f;
    mShelfSmooth = std::exp(-static_cast<float>(block) / (mRate * kShelfTau));

    mLimiterGain = 1.f;
    mLimiterPending = 1.f;
}

void SpeakerChain::processBlock() {
    for (float& s : mIn) {
        const float x = run(mEq, s);
        const float upper = run(mLowMidHigh, x);
        const float low = mLowAlign.process(run(mLow, x));
        const float mid = run(mMid, upper);
        const float high = run(mHigh, upper);
        s = mWide.process(mBands[0].process(low) + mBands[1].process(mid) +
                          mBands[2].process(high));
    }
    processShelf();
    processLimiter();

    flush(mEq);
    flush(mLow);
    flush(mLowMidHigh);
    flush(mMid);
    flush(mHigh);
    flush(mBassDetect);
    mLowAlign.flushDenormals();
    mShelf.flushDenormals();
}

// Cuts the lows harder when they carry little of the energy
void SpeakerChain::processShelf() {
    float total = 0.f;
    float bass = 0.f;
    for (const float s : mIn) {
        const float b = run(mBassDetect, s);
        total += s * s;
        bass += b * b;
    }
    if (total > 1e-12f) {
        const float ratio = (bass / total - kBassRatioLow) / (kBassRatioHigh - kBassRatioLow);
        const float target = kShelfMaxCutDb +
                             (kShelfMinCutDb - kShelfMaxCutDb) * std::clamp(ratio, 0.f, 1.f);
        mShelfDb = mShelfSmooth * mShelfDb + (1.f - mShelfSmooth) * target;
        mShelf.setCoefs(design({Type::kLowShelf, kShelfHz, kButterworthQ, mShelfDb}, mRate));
    }
    for (float& s : mIn) s = mShelf.process(s);
}

// Emits the previous block while ramping to a gain that is safe for both the
// previous and the current one, so the ceiling is never exceeded
void SpeakerChain::processLimiter() {
    float peak = 0.f;
    for (const float s : mIn) peak = std::max(peak, std::fabs(s));
    const float required = peak > kLimiterCeiling ? kLimiterCeiling / peak : 1.f;
    const float released = mLimiterGain + (1.f - mLimiterGain) * kLimiterRelease;
    const float target = std::min({mLimiterPending, required, released});

    const float step = (target - mLimiterGain) / static_cast<float>(mIn.size());
    float g = mLimiterGain;
    for (size_t i = 0; i < mIn.size(); i++) {
        g += step;
        mOut[i] = mPrev[i] * g;
    }
    mLimiterGain = target;
    mLimiterPending = required;
    mPrev.swap(mIn);
}

}  // namespace speakerfx
