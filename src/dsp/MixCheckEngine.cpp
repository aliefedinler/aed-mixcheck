#include "MixCheckEngine.h"

#include <algorithm>
#include <cmath>

namespace mixcheck
{

namespace
{
    constexpr double kLn10Over20 = 0.11512925464970229; // ln(10)/20
    inline double dbToGain (double db) noexcept { return std::exp (db * kLn10Over20); }

    // S-curve applied to 0..1 fade positions: continuous slope at both ends,
    // so crossfades have no slope "kink" either. S(t) + S(1 - t) == 1.
    inline double sCurve (double t) noexcept { return t * t * (3.0 - 2.0 * t); }
}

// =============================================================================
// DeviceBranch
// =============================================================================
void DeviceBranch::prepare (const DeviceProfile& p, int profileIndex, double sampleRate)
{
    prof = p;
    fs = sampleRate;
    isCar = (profileIndex == kCar);

    for (auto& ch : filt)
        for (int k = 0; k < kMaxFilters; ++k)
            ch[(size_t) k].setCoeffs (k < prof.numFilters ? designBiquad (prof.filters[k], fs) : BiquadCoeffs {});

    limThr = prof.limitThresholdDb < 0.0 ? dbToGain (prof.limitThresholdDb) : 1.0;
    limAtt = std::exp (-1.0 / (0.001 * fs));  // 1 ms attack
    limRel = std::exp (-1.0 / (0.080 * fs));  // 80 ms release

    // Car extras
    delayLen = std::max (1, (int) std::lround (kDriverSeatDelayMs * 0.001 * fs));
    delayBuf.assign ((size_t) delayLen, 0.0f);
    dsGainL = dbToGain (kDriverSeatLeftGainDb);
    dsGainR = dbToGain (kDriverSeatRightGainDb);
    for (int ch = 0; ch < 2; ++ch)
    {
        noiseLp[(size_t) ch].setCoeffs (designBiquad ({ FilterType::LowPass, kRoadNoiseLowPassHz, 0.7071, 0.0 }, fs));
        noisePk[(size_t) ch].setCoeffs (designBiquad ({ FilterType::Peak, kRoadNoiseRumbleHz, 1.0, kRoadNoiseRumbleGainDb }, fs));
    }

    // Calibrate the road-noise generator to unit RMS (so the UI level is dBFS RMS).
    if (isCar)
    {
        PinkNoise n { 999u };
        Biquad lp = noiseLp[0], pk = noisePk[0];
        double acc = 0.0;
        const int len = (int) (10.0 * fs), skip = (int) fs;
        for (int i = 0; i < len; ++i)
        {
            const double y = pk.process (lp.process (n.next()));
            if (i >= skip) acc += y * y;
        }
        const double rms = std::sqrt (acc / (len - skip));
        noiseNorm = rms > 0.0 ? 1.0 / rms : 1.0;
    }
    reset();
}

void DeviceBranch::reset()
{
    for (auto& ch : filt)
        for (auto& f : ch)
            f.reset();
    for (auto& f : noiseLp) f.reset();
    for (auto& f : noisePk) f.reset();
    std::fill (delayBuf.begin(), delayBuf.end(), 0.0f);
    delayPos = 0;
    limEnv = 0.0;
}

void DeviceBranch::process (const float* inL, const float* inR, float* outL, float* outR, int n,
                            const float* lmAmount, const float* driverAmt, const float* noiseGain) noexcept
{
    if (! prof.simulate)
    {
        std::copy (inL, inL + n, outL);
        std::copy (inR, inR + n, outR);
        return;
    }

    const int nf = prof.numFilters;
    const double drive = prof.drive;
    const bool useLimiter = prof.limitThresholdDb < 0.0;

    for (int i = 0; i < n; ++i)
    {
        double l = inL[i], r = inR[i];

        // 1. stereo
        const double m = 0.5 * (l + r);
        if (prof.monoSum)
        {
            l = r = m;
        }
        else
        {
            const double s = 0.5 * (l - r) * prof.width;
            l = m + s;
            r = m - s;
        }

        // 2. filters
        for (int k = 0; k < nf; ++k)
        {
            l = filt[0][(size_t) k].process (l);
            r = filt[1][(size_t) k].process (r);
        }

        // 3. saturation (unity small-signal gain)
        if (drive > 0.0)
        {
            l = std::tanh (drive * l) / drive;
            r = std::tanh (drive * r) / drive;
        }

        // 4. device limiter
        if (useLimiter)
        {
            const double peak = std::max (std::abs (l), std::abs (r));
            const double c = peak > limEnv ? limAtt : limRel;
            limEnv = c * limEnv + (1.0 - c) * peak;
            if (limEnv > limThr)
            {
                const double g = limThr / limEnv;
                l *= g;
                r *= g;
            }
        }

        // Car: driver seat (R later + quieter, L louder) and road noise
        if (isCar)
        {
            const double ds = driverAmt[i];
            const double rDelayed = delayBuf[(size_t) delayPos];
            delayBuf[(size_t) delayPos] = (float) r;
            delayPos = (delayPos + 1) % delayLen;
            r = r + ds * (rDelayed - r);
            l *= 1.0 + ds * (dsGainL - 1.0);
            r *= 1.0 + ds * (dsGainR - 1.0);
        }

        // 5. level match
        if (prof.levelMatchDb != 0.0)
        {
            const double g = dbToGain (lmAmount[i] * prof.levelMatchDb);
            l *= g;
            r *= g;
        }

        if (isCar)
        {
            // Always run the generator so its filters stay warm; mostly mono.
            const double c = noiseCommon.next();
            const double nl = 0.85 * c + 0.527 * noiseL.next();
            const double nr = 0.85 * c + 0.527 * noiseR.next();
            const double ng = noiseGain[i] * noiseNorm;
            l += ng * noisePk[0].process (noiseLp[0].process (nl));
            r += ng * noisePk[1].process (noiseLp[1].process (nr));
        }

        outL[i] = (float) l;
        outR[i] = (float) r;
    }
}

// =============================================================================
// SafetyLimiter
// =============================================================================
void SafetyLimiter::prepare (double fs)
{
    window = std::max (1, (int) std::lround (0.001 * fs)); // 1 ms look-ahead
    ceiling = dbToGain (kSafetyCeilingDb);
    relCoef = 1.0 - std::exp (-1.0 / (0.100 * fs));          // 100 ms release
    reqRing.assign ((size_t) window, 1.0);
    minRing.assign ((size_t) window, 1.0);
    delayL.assign ((size_t) window, 0.0f);
    delayR.assign ((size_t) window, 0.0f);
    reset();
}

void SafetyLimiter::reset()
{
    std::fill (reqRing.begin(), reqRing.end(), 1.0);
    std::fill (minRing.begin(), minRing.end(), 1.0);
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    pos = 0;
    boxSum = (double) window;
    rPrev = 1.0;
    grDb = 0.0f;
}

void SafetyLimiter::process (float* L, float* R, int n) noexcept
{
    double minGain = 1.0;
    const float ceil = (float) ceiling;
    for (int i = 0; i < n; ++i)
    {
        const double peak = std::max (std::abs ((double) L[i]), std::abs ((double) R[i]));
        const double req = peak > ceiling ? ceiling / peak : 1.0;
        const double r = std::min (req, rPrev + (1.0 - rPrev) * relCoef); // instant attack, smooth release
        rPrev = r;

        reqRing[(size_t) pos] = r;
        double h = 1.0;
        for (double v : reqRing)
            h = std::min (h, v);                    // min-hold over the look-ahead window

        boxSum += h - minRing[(size_t) pos];
        minRing[(size_t) pos] = h;
        const double g = boxSum / window;           // box smoothing -> no overshoot

        delayL[(size_t) pos] = L[i];
        delayR[(size_t) pos] = R[i];
        const int rd = (pos + 1) % window;          // sample written window-1 steps ago
        L[i] = std::clamp ((float) (delayL[(size_t) rd] * g), -ceil, ceil);
        R[i] = std::clamp ((float) (delayR[(size_t) rd] * g), -ceil, ceil);
        minGain = std::min (minGain, g);

        pos = rd;
        if (pos == 0)
        {
            boxSum = 0.0; // re-sum periodically to stop floating-point drift
            for (double v : minRing) boxSum += v;
        }
    }
    grDb = (float) (20.0 * std::log10 (minGain));
}

// =============================================================================
// MixCheckEngine
// =============================================================================
void MixCheckEngine::prepare (double sampleRate, int /*maxBlockSize*/)
{
    fs = sampleRate;
    maxChunk = 256; // internal chunk size; host blocks of any size are split

    for (int p = 0; p < kNumProfiles; ++p)
        branches[(size_t) p].prepare (kProfiles[p], p, fs);

    const int ramp = std::max (1, (int) std::lround (kSwitchFadeMs * 0.001 * fs));
    for (auto& s : profileGain) s.setRampLength (ramp);
    lmSmooth.setRampLength (ramp);
    hdSmooth.setRampLength (ramp);
    dsSmooth.setRampLength (ramp);
    noiseSmooth.setRampLength (ramp);

    for (auto& ch : hd25)
        for (int k = 0; k < kHD25NumFilters; ++k)
            ch[(size_t) k].setCoeffs (designBiquad (kHD25Filters[k], fs));
    hd25Preamp = dbToGain (kHD25PreampDb);

    for (auto* v : { &inL, &inR, &brL, &brR, &sumL, &sumR, &lmBuf, &dsBuf, &noiseBuf, &totalBuf })
        v->assign ((size_t) maxChunk, 0.0f);
    gainBuf.assign ((size_t) (kNumProfiles * maxChunk), 0.0f);

    meter.prepare (fs);
    limiter.prepare (fs);

    for (int p = 0; p < kNumProfiles; ++p)
        profileGain[(size_t) p].setImmediate (p == currentProfile ? 1.0 : 0.0);
    reset();
}

void MixCheckEngine::reset()
{
    for (auto& b : branches) b.reset();
    for (auto& ch : hd25)
        for (auto& f : ch) f.reset();
    meter.reset();
    limiter.reset();
}

void MixCheckEngine::setProfile (int index) noexcept
{
    index = std::clamp (index, 0, kNumProfiles - 1);
    if (index == currentProfile)
        return;
    profileGain[(size_t) currentProfile].setTarget (0.0);
    profileGain[(size_t) index].setTarget (1.0);
    currentProfile = index;
}

void MixCheckEngine::setRoadNoise (bool on, double levelDb) noexcept
{
    levelDb = std::clamp (levelDb, kRoadNoiseMinDb, kRoadNoiseMaxDb);
    noiseSmooth.setTarget (on ? dbToGain (levelDb) : 0.0);
}

void MixCheckEngine::snapParameters() noexcept
{
    for (auto& s : profileGain) s.setImmediate (s.target);
    for (auto* s : { &lmSmooth, &hdSmooth, &dsSmooth, &noiseSmooth })
        s->setImmediate (s->target);
}

void MixCheckEngine::process (float* L, float* R, int numSamples) noexcept
{
    int done = 0;
    while (done < numSamples)
    {
        const int n = std::min (maxChunk, numSamples - done);
        processChunk (L + done, R + done, n);
        done += n;
    }
}

void MixCheckEngine::processChunk (float* L, float* R, int n) noexcept
{
    std::copy (L, L + n, inL.begin());
    std::copy (R, R + n, inR.begin());

    // 0. Loudness meter on the real (unprocessed) mix.
    if (meterEnabled)
        meter.process (inL.data(), inR.data(), n);

    // Per-sample smoothed controls shared by all branches.
    for (int i = 0; i < n; ++i)
    {
        lmBuf[(size_t) i] = (float) sCurve (lmSmooth.next());
        dsBuf[(size_t) i] = (float) sCurve (dsSmooth.next());
        noiseBuf[(size_t) i] = (float) noiseSmooth.next();
    }

    // 1+2. Device simulation + level match. All branches run every block so
    // their filter states stay warm; the output is a crossfade normalised by
    // the total gain (total != 1 only when a switch interrupts another one).
    for (int i = 0; i < n; ++i)
    {
        double total = 0.0;
        for (int p = 0; p < kNumProfiles; ++p)
        {
            const double g = sCurve (profileGain[(size_t) p].next());
            gainBuf[(size_t) (p * maxChunk + i)] = (float) g;
            total += g;
        }
        totalBuf[(size_t) i] = total > 1e-9 ? (float) (1.0 / total) : 0.0f;
    }

    std::fill (sumL.begin(), sumL.begin() + n, 0.0f);
    std::fill (sumR.begin(), sumR.begin() + n, 0.0f);
    for (int p = 0; p < kNumProfiles; ++p)
    {
        branches[(size_t) p].process (inL.data(), inR.data(), brL.data(), brR.data(), n,
                                      lmBuf.data(), dsBuf.data(), noiseBuf.data());
        const float* g = gainBuf.data() + p * maxChunk;
        if (g[0] == 0.0f && g[n - 1] == 0.0f)
            continue; // inactive (still processed above to stay warm)
        for (int i = 0; i < n; ++i)
        {
            sumL[(size_t) i] += g[i] * brL[(size_t) i];
            sumR[(size_t) i] += g[i] * brR[(size_t) i];
        }
    }
    for (int i = 0; i < n; ++i)
    {
        sumL[(size_t) i] *= totalBuf[(size_t) i];
        sumR[(size_t) i] *= totalBuf[(size_t) i];
    }

    // 3. HD-25 correction, crossfaded with the uncorrected signal.
    for (int i = 0; i < n; ++i)
    {
        const double h = sCurve (hdSmooth.next());
        double xl = sumL[(size_t) i], xr = sumR[(size_t) i];
        double yl = xl * hd25Preamp, yr = xr * hd25Preamp;
        for (int k = 0; k < kHD25NumFilters; ++k)
        {
            yl = hd25[0][(size_t) k].process (yl);
            yr = hd25[1][(size_t) k].process (yr);
        }
        L[i] = (float) (xl + h * (yl - xl));
        R[i] = (float) (xr + h * (yr - xr));
    }

    // 4. Safety limiter.
    limiter.process (L, R, n);
}

} // namespace mixcheck
