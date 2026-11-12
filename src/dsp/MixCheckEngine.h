// AED MixCheck DSP engine (pure C++, no JUCE).
//
// Signal flow:
//   input -> [input LUFS meter]
//         -> device simulation (all profiles run continuously; switching = crossfade)
//         -> level-match gain (inside each profile branch)
//         -> HD-25 correction (crossfaded on/off)
//         -> safety limiter (-0.3 dBFS, 1 ms look-ahead)
//         -> output
#pragma once

#include "Biquad.h"
#include "HD25Correction.h"
#include "LoudnessMeter.h"
#include "Profiles.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace mixcheck
{

// Linear ramp towards a target over a fixed number of samples.
struct LinearSmoother
{
    double current = 0.0, target = 0.0, step = 0.0;
    int stepsLeft = 0, rampLen = 1;

    void setRampLength (int n) noexcept { rampLen = n < 1 ? 1 : n; }
    void setImmediate (double v) noexcept { current = target = v; stepsLeft = 0; }
    void setTarget (double v) noexcept
    {
        if (v == target) return;
        target = v;
        stepsLeft = rampLen;
        step = (target - current) / rampLen;
    }
    inline double next() noexcept
    {
        if (stepsLeft > 0)
        {
            current += step;
            if (--stepsLeft == 0) current = target;
        }
        return current;
    }
    bool isRamping() const noexcept { return stepsLeft > 0; }
};

// Pink noise (Paul Kellet's refined filter), deterministic seed.
struct PinkNoise
{
    uint32_t state = 22222u;
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;

    explicit PinkNoise (uint32_t seed = 22222u) : state (seed ? seed : 1u) {}
    inline double white() noexcept
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;   // xorshift32
        return (state / 4294967296.0) * 2.0 - 1.0;
    }
    inline double next() noexcept
    {
        const double w = white();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        return p * 0.11; // roughly unit-ish range
    }
};

// One device simulation branch (one profile).
class DeviceBranch
{
public:
    void prepare (const DeviceProfile& p, int profileIndex, double fs);
    void reset();
    // Reads in[], writes out[] (may not alias in). lmAmount = per-sample 0..1
    // level-match amount; carDriver / carNoise = per-sample smoothed 0..1 amounts
    // and noise gain (only used by the car profile).
    void process (const float* inL, const float* inR, float* outL, float* outR, int n,
                  const float* lmAmount, const float* driverAmt, const float* noiseGain) noexcept;

private:
    DeviceProfile prof {};
    bool isCar = false;
    double fs = 48000.0;
    std::array<std::array<Biquad, kMaxFilters>, 2> filt;
    double limEnv = 0.0, limAtt = 0.0, limRel = 0.0, limThr = 1.0;

    // Car extras
    std::vector<float> delayBuf;
    int delayLen = 0, delayPos = 0;
    double dsGainL = 1.0, dsGainR = 1.0;
    PinkNoise noiseCommon { 12345u }, noiseL { 777u }, noiseR { 4242u };
    std::array<Biquad, 2> noiseLp, noisePk; // [channel]
    double noiseNorm = 1.0;
};

// Output safety limiter: look-ahead peak limiter, ceiling kSafetyCeilingDb.
class SafetyLimiter
{
public:
    void prepare (double fs);
    void reset();
    void process (float* L, float* R, int n) noexcept;
    int getLatency() const noexcept { return window - 1; }
    float getGainReductionDb() const noexcept { return grDb.load(); }

private:
    int window = 48;
    double ceiling = 1.0, relCoef = 0.0, rPrev = 1.0;
    std::vector<double> reqRing, minRing;
    std::vector<float> delayL, delayR;
    int pos = 0;
    double boxSum = 0.0;
    std::atomic<float> grDb { 0.0f };
};

class MixCheckEngine
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    // Parameter setters (call from the audio thread before process()).
    void setProfile (int index) noexcept;
    void setLevelMatch (bool on) noexcept     { lmSmooth.setTarget (on ? 1.0 : 0.0); }
    void setHD25 (bool on) noexcept           { hdSmooth.setTarget (on ? 1.0 : 0.0); }
    void setDriverSeat (bool on) noexcept     { dsSmooth.setTarget (on ? 1.0 : 0.0); }
    void setRoadNoise (bool on, double levelDb) noexcept;

    // Jump all smoothers to their targets (use right after prepare / state restore).
    void snapParameters() noexcept;

    // In-place stereo processing. Any block size.
    void process (float* L, float* R, int numSamples) noexcept;

    int getLatencySamples() const noexcept { return limiter.getLatency(); }
    LoudnessMeter& getInputMeter() noexcept { return meter; }
    const SafetyLimiter& getLimiter() const noexcept { return limiter; }
    int getCurrentProfile() const noexcept { return currentProfile; }

    // Test hooks
    void setMeterEnabled (bool on) noexcept { meterEnabled = on; }

private:
    void processChunk (float* L, float* R, int n) noexcept;

    double fs = 48000.0;
    int maxChunk = 512;
    int currentProfile = kOff;

    std::array<DeviceBranch, kNumProfiles> branches;
    std::array<LinearSmoother, kNumProfiles> profileGain;
    LinearSmoother lmSmooth, hdSmooth, dsSmooth, noiseSmooth;

    std::array<std::array<Biquad, kHD25NumFilters>, 2> hd25;
    double hd25Preamp = 1.0;

    // scratch buffers [maxChunk]
    std::vector<float> inL, inR, brL, brR, sumL, sumR, lmBuf, dsBuf, noiseBuf, totalBuf;
    std::vector<float> gainBuf; // [kNumProfiles * maxChunk]

    LoudnessMeter meter;
    bool meterEnabled = true;
    SafetyLimiter limiter;
};

} // namespace mixcheck
