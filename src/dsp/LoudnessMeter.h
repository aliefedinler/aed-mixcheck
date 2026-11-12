// ITU-R BS.1770-4 / EBU R128 loudness meter: momentary, short-term,
// gated integrated loudness and 4x-oversampled true peak.
// Real-time safe after prepare(): no allocation in process().
#pragma once

#include "Biquad.h"
#include <array>
#include <atomic>
#include <vector>

namespace mixcheck
{

class LoudnessMeter
{
public:
    void prepare (double sampleRate);
    void reset();                       // call from the audio thread (or when not processing)
    void requestReset() noexcept { resetRequested.store (true); } // any thread

    // Stereo input (pass the same pointer twice for mono).
    void process (const float* left, const float* right, int numSamples) noexcept;

    // Values in LUFS / dBTP. -inf (as -200) when nothing measured yet.
    float getMomentary()  const noexcept { return momentary.load(); }
    float getShortTerm()  const noexcept { return shortTerm.load(); }
    float getIntegrated() const noexcept { return integrated.load(); }
    float getTruePeakDb() const noexcept { return truePeakDb.load(); }

    static constexpr float kSilence = -200.0f;

    // K-weighting filter coefficients for a given sample rate (exposed for tests).
    static BiquadCoeffs kWeightStage1 (double fs);
    static BiquadCoeffs kWeightStage2 (double fs);

private:
    void finishSubBlock() noexcept;
    void updateIntegrated() noexcept;
    float truePeakSample (int ch, float x) noexcept;

    double fs = 48000.0;
    int subBlockLen = 4800;  // 100 ms
    int subBlockPos = 0;
    double subBlockEnergy = 0.0; // sum over channels of squared K-weighted samples

    Biquad kw[2][2]; // [channel][stage]

    static constexpr int kShortTermSubBlocks = 30; // 3 s
    std::array<double, kShortTermSubBlocks> ring {}; // mean-square per sub-block
    int ringPos = 0;
    int ringFilled = 0;

    // Integrated: histogram of gated 400 ms blocks, 0.01 LU bins in [-70, +10).
    static constexpr double kHistMin = -70.0, kHistStep = 0.01;
    static constexpr int kHistBins = 8000;
    std::vector<unsigned> histCount;
    std::vector<double> histEnergy;
    unsigned long long blocksAboveAbsGate = 0;

    // True peak, 4x polyphase FIR.
    static constexpr int kTpPhases = 4, kTpTapsPerPhase = 16;
    std::array<std::array<float, kTpTapsPerPhase>, kTpPhases> tpCoeffs {};
    std::array<std::array<float, kTpTapsPerPhase>, 2> tpHist {};
    int tpPos = 0;
    float tpMax = 0.0f;
    bool tpEnabled = true;

    std::atomic<float> momentary { kSilence }, shortTerm { kSilence },
                       integrated { kSilence }, truePeakDb { kSilence };
    std::atomic<bool> resetRequested { false };
};

} // namespace mixcheck
