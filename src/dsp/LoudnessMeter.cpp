#include "LoudnessMeter.h"
#include <algorithm>
#include <cmath>

namespace mixcheck
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    inline double energyToLufs (double meanSquare) noexcept
    {
        return meanSquare > 0.0 ? -0.691 + 10.0 * std::log10 (meanSquare) : (double) LoudnessMeter::kSilence;
    }

    // Modified Bessel function of the first kind, order 0 (Kaiser window).
    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }
}

// BS.1770-4 K-weighting, re-derived for any sample rate from the analogue
// prototype parameters (same approach as libebur128). At 48 kHz this gives
// the coefficients printed in the recommendation.
BiquadCoeffs LoudnessMeter::kWeightStage1 (double rate)
{
    const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    const double K = std::tan (pi * f0 / rate);
    const double Vh = std::pow (10.0, G / 20.0);
    const double Vb = std::pow (Vh, 0.4996667741545416);
    const double a0 = 1.0 + K / Q + K * K;
    BiquadCoeffs c;
    c.b0 = (Vh + Vb * K / Q + K * K) / a0;
    c.b1 = 2.0 * (K * K - Vh) / a0;
    c.b2 = (Vh - Vb * K / Q + K * K) / a0;
    c.a1 = 2.0 * (K * K - 1.0) / a0;
    c.a2 = (1.0 - K / Q + K * K) / a0;
    return c;
}

BiquadCoeffs LoudnessMeter::kWeightStage2 (double rate)
{
    const double f0 = 38.13547087602444, Q = 0.5003270373238773;
    const double K = std::tan (pi * f0 / rate);
    const double a0 = 1.0 + K / Q + K * K;
    BiquadCoeffs c;
    c.b0 = 1.0; c.b1 = -2.0; c.b2 = 1.0;
    c.a1 = 2.0 * (K * K - 1.0) / a0;
    c.a2 = (1.0 - K / Q + K * K) / a0;
    return c;
}

void LoudnessMeter::prepare (double sampleRate)
{
    fs = sampleRate;
    subBlockLen = std::max (1, (int) std::lround (0.1 * fs));
    for (int ch = 0; ch < 2; ++ch)
    {
        kw[ch][0].setCoeffs (kWeightStage1 (fs));
        kw[ch][1].setCoeffs (kWeightStage2 (fs));
    }
    histCount.assign (kHistBins, 0u);
    histEnergy.assign (kHistBins, 0.0);

    // True-peak interpolator: 4x, 64-tap Kaiser-windowed sinc (beta 6).
    // Above 96 kHz the signal is already oversampled enough; use sample peak.
    tpEnabled = fs < 96000.0;
    const int N = kTpPhases * kTpTapsPerPhase;
    const double centre = (N - 1) / 2.0, beta = 6.0;
    for (int p = 0; p < kTpPhases; ++p)
    {
        double sum = 0.0;
        for (int j = 0; j < kTpTapsPerPhase; ++j)
        {
            const int n = j * kTpPhases + p;
            const double t = (n - centre) / kTpPhases;
            const double sinc = std::abs (t) < 1e-12 ? 1.0 : std::sin (pi * t) / (pi * t);
            const double r = (n - centre) / centre;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
            tpCoeffs[(size_t) p][(size_t) j] = (float) (sinc * w);
            sum += sinc * w;
        }
        for (auto& c : tpCoeffs[(size_t) p])
            c = (float) (c / sum); // unity DC gain per phase
    }
    reset();
}

void LoudnessMeter::reset()
{
    for (auto& ch : kw)
        for (auto& f : ch)
            f.reset();
    subBlockPos = 0;
    subBlockEnergy = 0.0;
    ring.fill (0.0);
    ringPos = ringFilled = 0;
    std::fill (histCount.begin(), histCount.end(), 0u);
    std::fill (histEnergy.begin(), histEnergy.end(), 0.0);
    blocksAboveAbsGate = 0;
    for (auto& h : tpHist)
        h.fill (0.0f);
    tpPos = 0;
    tpMax = 0.0f;
    momentary = shortTerm = integrated = truePeakDb = kSilence;
    resetRequested = false;
}

float LoudnessMeter::truePeakSample (int ch, float x) noexcept
{
    auto& h = tpHist[(size_t) ch];
    h[(size_t) tpPos] = x;
    float peak = std::abs (x);
    if (tpEnabled)
    {
        for (int p = 0; p < kTpPhases; ++p)
        {
            float acc = 0.0f;
            int idx = tpPos;
            for (int j = 0; j < kTpTapsPerPhase; ++j)
            {
                acc += tpCoeffs[(size_t) p][(size_t) j] * h[(size_t) idx];
                idx = idx == 0 ? kTpTapsPerPhase - 1 : idx - 1;
            }
            peak = std::max (peak, std::abs (acc));
        }
    }
    return peak;
}

void LoudnessMeter::process (const float* left, const float* right, int numSamples) noexcept
{
    if (resetRequested.load())
        reset();

    const float* in[2] = { left, right };
    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const float x = in[ch][i];
            const double y = kw[ch][1].process (kw[ch][0].process (x));
            subBlockEnergy += y * y;   // channel weights G_L = G_R = 1.0
            tpMax = std::max (tpMax, truePeakSample (ch, x));
        }
        tpPos = (tpPos + 1) % kTpTapsPerPhase;

        if (++subBlockPos >= subBlockLen)
            finishSubBlock();
    }
    truePeakDb = tpMax > 0.0f ? (float) (20.0 * std::log10 (tpMax)) : kSilence;
}

void LoudnessMeter::finishSubBlock() noexcept
{
    ring[(size_t) ringPos] = subBlockEnergy / subBlockLen;
    ringPos = (ringPos + 1) % kShortTermSubBlocks;
    ringFilled = std::min (ringFilled + 1, kShortTermSubBlocks);
    subBlockEnergy = 0.0;
    subBlockPos = 0;

    auto meanOfLast = [this] (int n)
    {
        double s = 0.0;
        for (int k = 1; k <= n; ++k)
            s += ring[(size_t) ((ringPos - k + kShortTermSubBlocks) % kShortTermSubBlocks)];
        return s / n;
    };

    if (ringFilled >= 4)
    {
        // 400 ms gating block, 75 % overlap (one block per 100 ms hop).
        const double e = meanOfLast (4);
        const double l = energyToLufs (e);
        momentary = (float) l;
        if (l > -70.0)
        {
            const int bin = std::clamp ((int) ((l - kHistMin) / kHistStep), 0, kHistBins - 1);
            histCount[(size_t) bin]++;
            histEnergy[(size_t) bin] += e;
            blocksAboveAbsGate++;
        }
        updateIntegrated();
    }
    // Short-term shows the available history until 3 s have accumulated.
    shortTerm = (float) energyToLufs (meanOfLast (std::max (1, ringFilled)));
}

void LoudnessMeter::updateIntegrated() noexcept
{
    if (blocksAboveAbsGate == 0)
    {
        integrated = kSilence;
        return;
    }
    double sum = 0.0;
    for (int b = 0; b < kHistBins; ++b)
        sum += histEnergy[(size_t) b];
    const double relGate = energyToLufs (sum / (double) blocksAboveAbsGate) - 10.0;

    double gatedSum = 0.0;
    unsigned long long gatedCount = 0;
    // A bin's lower edge is kHistMin + b*step; include bins whose blocks are > relGate.
    const int firstBin = std::clamp ((int) std::floor ((relGate - kHistMin) / kHistStep), 0, kHistBins);
    for (int b = firstBin; b < kHistBins; ++b)
    {
        gatedSum += histEnergy[(size_t) b];
        gatedCount += histCount[(size_t) b];
    }
    integrated = gatedCount > 0 ? (float) energyToLufs (gatedSum / (double) gatedCount) : kSilence;
}

} // namespace mixcheck
