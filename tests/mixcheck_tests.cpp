// AED MixCheck offline test suite.
// Links the exact DSP code used by the plugin (mixcheck_dsp).
//
//   mixcheck_tests              run all tests, write CSVs to tests/results, exit 1 on failure
//   mixcheck_tests --calibrate  print level-match offsets to paste into Profiles.h
//
#include "MixCheckEngine.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace mixcheck;

namespace
{
constexpr double pi = 3.14159265358979323846;
std::string resultsDir = "tests/results";
int failures = 0, checks = 0;
std::ostringstream summary;

void logLine (const std::string& s)
{
    std::printf ("%s\n", s.c_str());
    summary << s << "\n";
}

std::string fmt (const char* f, ...)
{
    char buf[1024];
    va_list ap;
    va_start (ap, f);
    std::vsnprintf (buf, sizeof (buf), f, ap);
    va_end (ap);
    return buf;
}

bool check (bool ok, const std::string& what)
{
    ++checks;
    if (! ok) ++failures;
    logLine (std::string (ok ? "  PASS  " : "  FAIL  ") + what);
    return ok;
}

double toDb (double g) { return 20.0 * std::log10 (std::max (g, 1e-20)); }
double powToDb (double p) { return 10.0 * std::log10 (std::max (p, 1e-30)); }

// ISO 1/3-octave centre frequencies, 20 Hz .. 20 kHz
std::vector<double> thirdOctaveBands()
{
    std::vector<double> f;
    for (int k = -17; k <= 13; ++k)
        f.push_back (1000.0 * std::pow (2.0, k / 3.0));
    return f;
}

// --------------------------------------------------------------- FFT
void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * pi / (double) len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// --------------------------------------------------------------- engine helpers
struct EngineSettings
{
    int profile = kOff;
    bool levelMatch = false;
    bool hd25 = false;
    bool driverSeat = false;
    bool roadNoise = false;
    double roadNoiseDb = kRoadNoiseDefaultDb;
};

void configure (MixCheckEngine& e, double fs, const EngineSettings& s)
{
    e.prepare (fs, 512);
    e.setProfile (s.profile);
    e.setLevelMatch (s.levelMatch);
    e.setHD25 (s.hd25);
    e.setDriverSeat (s.driverSeat);
    e.setRoadNoise (s.roadNoise, s.roadNoiseDb);
    e.snapParameters();
}

void render (MixCheckEngine& e, std::vector<float>& L, std::vector<float>& R, int block = 512)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, L.size() - i);
        e.process (L.data() + i, R.data() + i, n);
    }
}

// Analytic profile response (filters only, + level match if enabled)
double analyticProfileDb (int p, double f, double fs, bool includeLevelMatch)
{
    const auto& prof = kProfiles[p];
    double db = 0.0;
    if (prof.simulate)
        for (int k = 0; k < prof.numFilters; ++k)
            db += biquadMagnitudeDb (designBiquad (prof.filters[k], fs), f, fs);
    if (includeLevelMatch) db += prof.levelMatchDb;
    return db;
}

double analyticHD25Db (double f, double fs)
{
    double db = kHD25PreampDb;
    for (int k = 0; k < kHD25NumFilters; ++k)
        db += biquadMagnitudeDb (designBiquad (kHD25Filters[k], fs), f, fs);
    return db;
}

// Stepped-sine gain measurement through the engine (L = R = sine).
double steppedSineGainDb (const EngineSettings& s, double fs, double f, double amp)
{
    MixCheckEngine e;
    configure (e, fs, s);
    const double settle = std::max (0.5, 60.0 / f);
    const int cycles = std::max (20, (int) std::ceil (0.25 * f));
    const int nSettle = (int) (settle * fs);
    const int nMeas = (int) std::lround (cycles * fs / f);
    std::vector<float> L ((size_t) (nSettle + nMeas)), R;
    for (size_t i = 0; i < L.size(); ++i)
        L[i] = (float) (amp * std::sin (2.0 * pi * f * (double) i / fs));
    R = L;
    render (e, L, R);
    double accIn = 0.0, accOut = 0.0;
    for (int i = nSettle; i < nSettle + nMeas; ++i)
    {
        const double x = amp * std::sin (2.0 * pi * f * (double) i / fs);
        accIn += x * x;
        accOut += 0.5 * ((double) L[(size_t) i] * L[(size_t) i] + (double) R[(size_t) i] * R[(size_t) i]);
    }
    return powToDb (accOut / accIn);
}

// Band power ratio from long-signal FFTs (input x, output y, mean of L/R).
struct BandResult { double measuredDb, expectedDb; };

std::vector<BandResult> bandTransfer (const std::vector<float>& x, const std::vector<float>& yL,
                                      const std::vector<float>& yR, int latency, double fs,
                                      const std::function<double (double)>& expectedDbAt)
{
    size_t N = 1;
    while (N * 2 <= x.size() - (size_t) latency) N *= 2;
    // Hann window on both signals: suppresses edge effects (filter tails at the
    // block boundaries) that would otherwise pollute deep stop-band bands.
    std::vector<std::complex<double>> X (N), YL (N), YR (N);
    for (size_t i = 0; i < N; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) N);
        X[i] = w * x[i];
        YL[i] = w * yL[i + (size_t) latency];
        YR[i] = w * yR[i + (size_t) latency];
    }
    fft (X); fft (YL); fft (YR);

    std::vector<BandResult> out;
    for (double fc : thirdOctaveBands())
    {
        const double lo = fc / std::pow (2.0, 1.0 / 6.0), hi = fc * std::pow (2.0, 1.0 / 6.0);
        double px = 0, py = 0, pe = 0;
        for (size_t k = 1; k < N / 2; ++k)
        {
            const double f = (double) k * fs / (double) N;
            if (f < lo || f >= hi) continue;
            const double xx = std::norm (X[k]);
            px += xx;
            py += 0.5 * (std::norm (YL[k]) + std::norm (YR[k]));
            pe += xx * std::pow (10.0, expectedDbAt (f) / 10.0);
        }
        out.push_back ({ powToDb (py / px), powToDb (pe / px) });
    }
    return out;
}

std::vector<float> makePink (size_t n, double rmsDb, uint32_t seed)
{
    PinkNoise pn (seed);
    std::vector<float> v (n);
    double acc = 0.0;
    for (auto& s : v) { s = (float) pn.next(); acc += (double) s * s; }
    const double g = std::pow (10.0, rmsDb / 20.0) / std::sqrt (acc / (double) n);
    for (auto& s : v) s = (float) (s * g);
    return v;
}

std::vector<float> makeLogSweep (size_t n, double fs, double f1, double f2, double amp)
{
    std::vector<float> v (n);
    const double T = (double) n / fs, K = std::log (f2 / f1);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / fs;
        v[i] = (float) (amp * std::sin (2.0 * pi * f1 * T / K * (std::exp (t * K / T) - 1.0)));
    }
    // short fades to avoid spectral splatter
    const size_t fade = (size_t) (0.01 * fs);
    for (size_t i = 0; i < fade; ++i)
    {
        const float w = (float) (0.5 - 0.5 * std::cos (pi * (double) i / (double) fade));
        v[i] *= w;
        v[n - 1 - i] *= w;
    }
    return v;
}

// Integrated LUFS of a stereo signal with a fresh meter.
double measureLufs (const std::vector<float>& L, const std::vector<float>& R, double fs)
{
    LoudnessMeter m;
    m.prepare (fs);
    for (size_t i = 0; i < L.size(); i += 1024)
    {
        const int n = (int) std::min ((size_t) 1024, L.size() - i);
        m.process (L.data() + i, R.data() + i, n);
    }
    return m.getIntegrated();
}

// Calibration test signal: pink noise, partly correlated L/R (corr ~0.64),
// scaled to targetLufs.
void makeCalibrationNoise (std::vector<float>& L, std::vector<float>& R, size_t n, double fs, double targetLufs)
{
    const auto m = makePink (n, -20.0, 101u), a = makePink (n, -20.0, 202u), b = makePink (n, -20.0, 303u);
    L.resize (n); R.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        L[i] = 0.8f * m[i] + 0.6f * a[i];
        R[i] = 0.8f * m[i] + 0.6f * b[i];
    }
    const double g = std::pow (10.0, (targetLufs - measureLufs (L, R, fs)) / 20.0);
    for (size_t i = 0; i < n; ++i) { L[i] = (float) (L[i] * g); R[i] = (float) (R[i] * g); }
}

constexpr double kCalibrationLufs = -14.0;

// Returns per-profile output-minus-input loudness (LU) for the given settings.
std::vector<double> profileLoudnessDelta (double fs, bool levelMatch)
{
    std::vector<float> L0, R0;
    makeCalibrationNoise (L0, R0, (size_t) (30.0 * fs), fs, kCalibrationLufs);
    const double inLufs = measureLufs (L0, R0, fs);
    std::vector<double> d;
    for (int p = 0; p < kNumProfiles; ++p)
    {
        MixCheckEngine e;
        EngineSettings s; s.profile = p; s.levelMatch = levelMatch;
        configure (e, fs, s);
        auto L = L0, R = R0;
        render (e, L, R);
        // skip first second (filter settle)
        const size_t skip = (size_t) fs;
        std::vector<float> l2 (L.begin() + (long) skip, L.end()), r2 (R.begin() + (long) skip, R.end());
        d.push_back (measureLufs (l2, r2, fs) - inLufs);
    }
    return d;
}

std::string safeName (const char* n)
{
    std::string s (n);
    for (auto& c : s) if (c == ' ') c = '_';
    return s;
}

// =============================================================== TESTS
void testProfileResponses (double fs, bool writeCsv)
{
    logLine (fmt ("\n=== Profile frequency response vs profile table (fs = %.0f Hz, tolerance +-1 dB) ===", fs));
    const auto bands = thirdOctaveBands();
    const double kIgnoreBelowDb = -40.0; // deep stop-band bands are reported but not judged

    for (int p = 0; p < kNumProfiles; ++p)
    {
        EngineSettings s; s.profile = p; // level match off, HD-25 off
        const auto& prof = kProfiles[p];

        // 1) stepped sine at -40 dBFS
        std::vector<double> stepped;
        for (double f : bands)
            stepped.push_back (f < 0.45 * fs ? steppedSineGainDb (s, fs, f, std::pow (10.0, -40.0 / 20.0)) : NAN);

        // 2) pink noise, 2^20 samples at -35 dBFS RMS, identical L/R
        MixCheckEngine e;
        configure (e, fs, s);
        const int lat = e.getLatencySamples();
        auto x = makePink ((size_t) (1 << 20) + (size_t) fs, -35.0, 555u);
        // pre-roll: first second discarded so filters settle
        std::vector<float> L = x, R = x;
        render (e, L, R);
        std::vector<float> xs (x.begin() + (long) fs, x.end()), Ls (L.begin() + (long) fs, L.end()), Rs (R.begin() + (long) fs, R.end());
        auto expected = [&] (double f) { return analyticProfileDb (p, f, fs, false); };
        const auto pink = bandTransfer (xs, Ls, Rs, lat, fs, expected);

        // 3) exponential sine sweep 20 Hz - 20 kHz, -40 dBFS
        MixCheckEngine e2;
        configure (e2, fs, s);
        const size_t nSweep = (size_t) 1 << 19;
        auto sw = makeLogSweep (nSweep, fs, 15.0, std::min (22000.0, 0.48 * fs), 0.01);
        sw.resize (nSweep + (size_t) fs, 0.0f); // tail for filter decay
        std::vector<float> SL = sw, SR = sw;
        render (e2, SL, SR);
        const auto sweep = bandTransfer (sw, SL, SR, lat, fs, expected);

        double worst = 0.0;
        std::string worstBand;
        std::ofstream csv;
        if (writeCsv)
        {
            csv.open (resultsDir + "/response_" + safeName (prof.name) + "_" + std::to_string ((int) fs) + ".csv");
            csv << "band_hz,table_db,stepped_sine_db,pink_noise_db,pink_expected_db,sweep_db,sweep_expected_db\n";
        }
        for (size_t b = 0; b < bands.size(); ++b)
        {
            const double f = bands[b];
            const double table = analyticProfileDb (p, f, fs, false);
            if (csv) csv << fmt ("%.1f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", f, table, stepped[b], pink[b].measuredDb,
                                 pink[b].expectedDb, sweep[b].measuredDb, sweep[b].expectedDb);
            if (f >= 0.45 * fs) continue;
            auto consider = [&] (double meas, double exp, const char* kind)
            {
                if (exp < kIgnoreBelowDb || std::isnan (meas)) return;
                const double d = std::abs (meas - exp);
                if (d > worst) { worst = d; worstBand = fmt ("%s @ %.0f Hz", kind, f); }
            };
            consider (stepped[b], table, "stepped sine");
            if (f >= 20.0 && f <= 20000.0)
            {
                consider (pink[b].measuredDb, pink[b].expectedDb, "pink noise");
                consider (sweep[b].measuredDb, sweep[b].expectedDb, "sweep");
            }
        }
        check (worst <= 1.0, fmt ("%-10s max deviation %.3f dB (%s)", prof.name, worst, worstBand.empty() ? "-" : worstBand.c_str()));
    }
}

void testHD25 (double fs)
{
    logLine (fmt ("\n=== HD-25 correction vs AutoEq parametric EQ (fs = %.0f Hz, tolerance +-0.5 dB) ===", fs));
    // Reference produced by AutoEq's own code (tests/autoeq_reference.py).
    std::vector<std::pair<double, double>> ref;
    std::ifstream in (resultsDir + "/hd25_autoeq_reference_" + std::to_string ((int) fs) + ".csv");
    std::string line;
    std::getline (in, line);
    while (std::getline (in, line))
    {
        double f, g;
        if (std::sscanf (line.c_str(), "%lf,%lf", &f, &g) == 2) ref.push_back ({ f, g });
    }
    const bool haveRef = ! ref.empty();
    if (! haveRef)
    {
        logLine ("  WARN  AutoEq reference CSV missing; comparing against the C++ table only");
        for (int k = 0; k <= 119; ++k)
        {
            const double f = 20.0 * std::pow (2.0, k / 12.0);
            ref.push_back ({ f, analyticHD25Db (f, fs) });
        }
    }

    EngineSettings s; s.profile = kOff; s.hd25 = true;
    std::ofstream csv (resultsDir + "/hd25_response_" + std::to_string ((int) fs) + ".csv");
    csv << "freq_hz,autoeq_reference_db,cpp_table_db,measured_db\n";
    double worstMeas = 0.0, worstTable = 0.0, worstF = 0.0;
    for (auto [f, r] : ref)
    {
        if (f >= 0.45 * fs) continue;
        const double meas = steppedSineGainDb (s, fs, f, std::pow (10.0, -30.0 / 20.0));
        const double table = analyticHD25Db (f, fs);
        csv << fmt ("%.3f,%.4f,%.4f,%.4f\n", f, r, table, meas);
        if (std::abs (meas - r) > worstMeas) { worstMeas = std::abs (meas - r); worstF = f; }
        worstTable = std::max (worstTable, std::abs (table - r));
    }
    check (worstTable <= 0.5, fmt ("C++ coefficient table vs AutoEq: max deviation %.4f dB (%zu points, 1/12 oct)", worstTable, ref.size()));
    check (worstMeas <= 0.5, fmt ("measured plugin output vs AutoEq: max deviation %.4f dB (at %.0f Hz)", worstMeas, worstF));
}

void testLoudnessMeter()
{
    const double fs = 48000.0;
    logLine ("\n=== LUFS / true-peak meter (BS.1770-4) ===");

    auto sine = [&] (double f, double dbfs, double secs, double phase = 0.0)
    {
        std::vector<float> v ((size_t) (secs * fs));
        const double a = std::pow (10.0, dbfs / 20.0);
        for (size_t i = 0; i < v.size(); ++i) v[i] = (float) (a * std::sin (2.0 * pi * f * (double) i / fs + phase));
        return v;
    };
    auto run = [&] (const std::vector<float>& L, const std::vector<float>& R, LoudnessMeter& m)
    {
        m.prepare (fs);
        for (size_t i = 0; i < L.size(); i += 480) m.process (L.data() + i, R.data() + i, (int) std::min ((size_t) 480, L.size() - i));
    };
    const double k1k = biquadMagnitudeDb (LoudnessMeter::kWeightStage1 (fs), 1000, fs) + biquadMagnitudeDb (LoudnessMeter::kWeightStage2 (fs), 1000, fs);

    {
        auto s = sine (1000, -20, 20);
        std::vector<float> z (s.size(), 0.0f);
        LoudnessMeter m; run (s, z, m);
        const double expect = -0.691 + 10 * std::log10 (0.5 * 0.01) + k1k;
        check (std::abs (m.getIntegrated() - expect) < 0.1,
               fmt ("1 kHz sine -20 dBFS, one channel: integrated %.2f LUFS, short-term %.2f (expect %.2f, 'about -23')", m.getIntegrated(), m.getShortTerm(), expect));
        LoudnessMeter m2; run (s, s, m2);
        check (std::abs (m2.getIntegrated() - (expect + 3.0103)) < 0.1,
               fmt ("1 kHz sine -20 dBFS, both channels: integrated %.2f LUFS, short-term %.2f (expect %.2f, 'about -20')", m2.getIntegrated(), m2.getShortTerm(), expect + 3.0103));
    }
    {   // EBU Tech 3341 case 1/2: stereo 1 kHz -23 dBFS / -33 dBFS
        auto s = sine (1000, -23, 20); LoudnessMeter m; run (s, s, m);
        check (std::abs (m.getIntegrated() + 23.0) <= 0.1 && std::abs (m.getMomentary() + 23.0) <= 0.1 && std::abs (m.getShortTerm() + 23.0) <= 0.1,
               fmt ("EBU 3341 #1 stereo 1 kHz -23 dBFS: M %.2f S %.2f I %.2f (expect -23.0 +-0.1)", m.getMomentary(), m.getShortTerm(), m.getIntegrated()));
        auto s2 = sine (1000, -33, 20); LoudnessMeter m2; run (s2, s2, m2);
        check (std::abs (m2.getIntegrated() + 33.0) <= 0.1, fmt ("EBU 3341 #2 stereo 1 kHz -33 dBFS: I %.2f (expect -33.0 +-0.1)", m2.getIntegrated()));
    }
    {   // EBU Tech 3341 case 3 and 4: gating
        auto cat = [] (std::initializer_list<std::vector<float>> parts) { std::vector<float> v; for (auto& p : parts) v.insert (v.end(), p.begin(), p.end()); return v; };
        auto s3 = cat ({ sine (1000, -36, 10), sine (1000, -23, 60), sine (1000, -36, 10) });
        LoudnessMeter m3; run (s3, s3, m3);
        check (std::abs (m3.getIntegrated() + 23.0) <= 0.1, fmt ("EBU 3341 #3 relative gate (-36/-23/-36 dBFS): I %.2f (expect -23.0 +-0.1)", m3.getIntegrated()));
        auto s4 = cat ({ sine (1000, -72, 10), sine (1000, -36, 10), sine (1000, -23, 60), sine (1000, -36, 10), sine (1000, -72, 10) });
        LoudnessMeter m4; run (s4, s4, m4);
        check (std::abs (m4.getIntegrated() + 23.0) <= 0.1, fmt ("EBU 3341 #4 absolute+relative gate (-72/-36/-23/-36/-72): I %.2f (expect -23.0 +-0.1)", m4.getIntegrated()));
    }
    {   // Pink noise vs frequency-domain K-weighting (independent of the time-domain filters)
        const size_t N = (size_t) 1 << 21; // ~43.7 s
        auto L = makePink (N, -20.0, 11u), R = makePink (N, -20.0, 22u);
        LoudnessMeter m; run (L, R, m);
        double ms = 0.0;
        for (auto* ch : { &L, &R })
        {
            std::vector<std::complex<double>> X (N);
            for (size_t i = 0; i < N; ++i) X[i] = (*ch)[i];
            fft (X);
            double acc = 0.0;
            for (size_t k = 1; k < N / 2; ++k)
            {
                const double f = (double) k * fs / (double) N;
                const double kdb = biquadMagnitudeDb (LoudnessMeter::kWeightStage1 (fs), f, fs) + biquadMagnitudeDb (LoudnessMeter::kWeightStage2 (fs), f, fs);
                acc += 2.0 * std::norm (X[k]) * std::pow (10.0, kdb / 10.0);
            }
            ms += acc / ((double) N * (double) N);
        }
        const double expect = -0.691 + 10 * std::log10 (ms);
        check (std::abs (m.getIntegrated() - expect) < 0.2,
               fmt ("stereo pink noise -20 dBFS RMS: integrated %.2f LUFS, short-term %.2f (FFT-domain K-weighted reference %.2f)", m.getIntegrated(), m.getShortTerm(), expect));
    }
    {   // True peak
        auto s = sine (fs / 4.0, 0.0, 2.0, pi / 4.0); // samples land at +-0.707
        LoudnessMeter m; run (s, s, m);
        double sp = 0; for (float v : s) sp = std::max (sp, (double) std::abs (v));
        check (std::abs (m.getTruePeakDb()) < 0.6,
               fmt ("true peak, fs/4 sine at 45 deg (sample peak %.2f dBFS): %.2f dBTP (expect ~0.0)", toDb (sp), m.getTruePeakDb()));
        auto s2 = sine (997, -6.0, 2.0); LoudnessMeter m2; run (s2, s2, m2);
        check (std::abs (m2.getTruePeakDb() + 6.0) < 0.1, fmt ("true peak, 997 Hz sine -6 dBFS: %.2f dBTP (expect -6.0)", m2.getTruePeakDb()));
    }
    {   // Meter is on the input: same reading whatever the profile.
        auto s = sine (1000, -20, 10);
        float readings[kNumProfiles];
        for (int p = 0; p < kNumProfiles; ++p)
        {
            MixCheckEngine e; EngineSettings st; st.profile = p; st.hd25 = true; st.levelMatch = true;
            configure (e, fs, st);
            auto L = s, R = s; render (e, L, R);
            readings[p] = e.getInputMeter().getIntegrated();
        }
        const auto [mn, mx] = std::minmax_element (readings, readings + kNumProfiles);
        check (*mx - *mn < 0.001f, fmt ("meter reads the input (pre-simulation): spread across profiles %.4f LU", *mx - *mn));
    }
}

void runCalibration()
{
    const double fs = 48000.0;
    const auto d = profileLoudnessDelta (fs, false);
    std::printf ("Level-match offsets (pink noise %.1f LUFS, partly correlated, level match OFF):\n", kCalibrationLufs);
    for (int p = 0; p < kNumProfiles; ++p)
        std::printf ("  %-10s  out-in %+7.2f LU  ->  levelMatchDb = %+.2f\n", kProfiles[p].name, d[(size_t) p], -d[(size_t) p]);
}

void testLevelMatch()
{
    const double fs = 48000.0;
    logLine (fmt ("\n=== Level match (pink noise at %.0f LUFS, tolerance +-0.5 LU) ===", kCalibrationLufs));
    const auto off = profileLoudnessDelta (fs, false);
    const auto on = profileLoudnessDelta (fs, true);
    std::ofstream csv (resultsDir + "/level_match.csv");
    csv << "profile,baked_offset_db,delta_lm_off_lu,delta_lm_on_lu\n";
    for (int p = 0; p < kNumProfiles; ++p)
    {
        csv << fmt ("%s,%.2f,%.3f,%.3f\n", kProfiles[p].name, kProfiles[p].levelMatchDb, off[(size_t) p], on[(size_t) p]);
        check (std::abs (on[(size_t) p]) <= 0.5, fmt ("%-10s baked %+6.2f dB | without match %+6.2f LU | with match %+5.2f LU",
                                                     kProfiles[p].name, kProfiles[p].levelMatchDb, off[(size_t) p], on[(size_t) p]));
    }
}

// Click detection: max |second difference| of the output.
double maxD2 (const std::vector<float>& v, size_t from, size_t to)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (from, 2); i < std::min (to, v.size()); ++i)
        m = std::max (m, (double) std::abs (v[i] - 2.0f * v[i - 1] + v[i - 2]));
    return m;
}

void testClickFree()
{
    const double fs = 48000.0;
    logLine ("\n=== Click-free switching (220 Hz sine, -18 dBFS) ===");
    const double f = 220.0, amp = std::pow (10.0, -18.0 / 20.0);
    const size_t seg = (size_t) (0.25 * fs);

    // All ordered profile pairs once each.
    std::vector<int> seq { 0 };
    for (int a = 0; a < kNumProfiles; ++a)
        for (int b = 0; b < kNumProfiles; ++b)
            if (a != b) { if (seq.back() != a) seq.push_back (a); seq.push_back (b); }
    const size_t total = seg * (seq.size() + 1);
    std::vector<float> x (total);
    for (size_t i = 0; i < total; ++i) x[i] = (float) (amp * std::sin (2.0 * pi * f * (double) i / fs));

    // Steady-state reference per profile (worst-case natural |d2|), also used for the hard-switch demo.
    std::vector<std::vector<float>> steadyL (kNumProfiles);
    double baseline = 0.0;
    // Baseline covers every toggle combination the switching run visits.
    for (int p = 0; p < kNumProfiles; ++p)
        for (int combo = 0; combo < 8; ++combo)
        {
            MixCheckEngine e; EngineSettings s; s.profile = p;
            s.hd25 = (combo & 1) == 0; s.levelMatch = (combo & 2) == 0; s.driverSeat = (combo & 4) != 0;
            configure (e, fs, s);
            auto L = x, R = x; render (e, L, R, 256);
            if (combo == 0) steadyL[(size_t) p] = L;
            baseline = std::max ({ baseline, maxD2 (L, (size_t) fs / 2, total), maxD2 (R, (size_t) fs / 2, total) });
        }

    // Smoothed switching through every pair, with toggles flipping too.
    MixCheckEngine e; EngineSettings s; s.profile = seq[0]; s.levelMatch = true; s.hd25 = true;
    configure (e, fs, s);
    std::vector<float> L = x, R = x;
    bool lm = true, hd = true, ds = false;
    for (size_t k = 0; k <= seq.size(); ++k)
    {
        if (k > 0 && k < seq.size()) e.setProfile (seq[k]);
        if (k % 5 == 3) e.setHD25 (hd = ! hd);
        if (k % 7 == 4) e.setLevelMatch (lm = ! lm);
        if (k % 3 == 1) e.setDriverSeat (ds = ! ds);
        for (size_t i = k * seg; i < (k + 1) * seg; i += 256)
        {
            const int n = (int) std::min<size_t> (256, (k + 1) * seg - i);
            if (n > 0) e.process (L.data() + i, R.data() + i, n);
        }
    }
    const double smooth = std::max (maxD2 (L, (size_t) fs / 2, total), maxD2 (R, (size_t) fs / 2, total));

    // Hard switch (no crossfade) built from the steady renders: proves the detector sees clicks.
    std::vector<float> hard (total);
    for (size_t k = 0; k <= seq.size(); ++k)
    {
        const int p = seq[std::min (k, seq.size() - 1)];
        for (size_t i = k * seg; i < std::min (total, (k + 1) * seg); ++i) hard[i] = steadyL[(size_t) p][i];
    }
    const double hardD2 = maxD2 (hard, (size_t) fs / 2, total);

    std::ofstream csv (resultsDir + "/click_test.csv");
    csv << "metric,value\nsteady_state_max_d2," << baseline << "\nsmoothed_switching_max_d2," << smooth
        << "\nhard_switch_max_d2," << hardD2 << "\ntransitions," << seq.size() - 1 << "\n";
    logLine (fmt ("  %zu profile transitions + HD-25/level-match/driver-seat toggles", seq.size() - 1));
    logLine (fmt ("  max |2nd difference|: steady %.2e, smoothed switching %.2e, hard switch (no fade) %.2e", baseline, smooth, hardD2));
    check (hardD2 > 3.0 * baseline, fmt ("detector sensitivity: hard switch is %.1fx steady state", hardD2 / baseline));
    check (smooth <= 1.25 * baseline, fmt ("smoothed switching stays within %.2fx of steady state (limit 1.25x)", smooth / baseline));
}

void testSafetyLimiter()
{
    const double fs = 48000.0;
    logLine ("\n=== Safety limiter (-0.3 dBFS) + misc ===");
    MixCheckEngine e; EngineSettings s; s.profile = kCar; s.levelMatch = true; s.hd25 = true;
    configure (e, fs, s);
    auto L = makePink ((size_t) (5 * fs), -3.0, 9u), R = makePink ((size_t) (5 * fs), -3.0, 10u);
    for (size_t i = 0; i < L.size(); i += 4800) { L[i] = 1.5f; R[i] = -1.5f; } // nasty overs
    render (e, L, R, 333);
    double pk = 0; for (size_t i = 0; i < L.size(); ++i) pk = std::max ({ pk, (double) std::abs (L[i]), (double) std::abs (R[i]) });
    check (toDb (pk) <= kSafetyCeilingDb + 1e-4, fmt ("hot input (+3.5 dBFS overs, car + HD-25): output sample peak %.3f dBFS (ceiling %.1f)", toDb (pk), kSafetyCeilingDb));
    check (e.getLatencySamples() == 47, fmt ("latency %d samples at 48 kHz (1 ms look-ahead)", e.getLatencySamples()));

    // NaN/denormal-free on silence after loud input, and road noise level.
    MixCheckEngine e2; EngineSettings s2; s2.profile = kCar; s2.roadNoise = true; s2.roadNoiseDb = -30.0;
    configure (e2, fs, s2);
    std::vector<float> zL ((size_t) (10 * fs), 0.0f), zR = zL;
    render (e2, zL, zR);
    double acc = 0; bool finite = true;
    for (size_t i = (size_t) fs; i < zL.size(); ++i) { acc += 0.5 * ((double) zL[i] * zL[i] + (double) zR[i] * zR[i]); finite &= std::isfinite (zL[i]) && std::isfinite (zR[i]); }
    const double rmsDb = powToDb (acc / (double) (zL.size() - (size_t) fs));
    check (finite && std::abs (rmsDb + 30.0) < 1.0, fmt ("road noise at -30 dBFS setting: measured %.2f dBFS RMS", rmsDb));
}

void testOtherSampleRates()
{
    for (double fs : { 44100.0, 96000.0 })
    {
        logLine (fmt ("\n=== Stepped-sine spot check at fs = %.0f Hz (+-1 dB) ===", fs));
        for (int p = 1; p < kNumProfiles; ++p)
        {
            EngineSettings s; s.profile = p;
            double worst = 0;
            for (double f : thirdOctaveBands())
            {
                if (f > 0.45 * fs) continue;
                const double exp = analyticProfileDb (p, f, fs, false);
                if (exp < -40) continue;
                worst = std::max (worst, std::abs (steppedSineGainDb (s, fs, f, 0.01) - exp));
            }
            check (worst <= 1.0, fmt ("%-10s max deviation %.3f dB", kProfiles[p].name, worst));
        }
    }
}
} // namespace

int main (int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--calibrate") == 0) { runCalibration(); return 0; }
        if (std::strcmp (argv[i], "--results") == 0 && i + 1 < argc) resultsDir = argv[++i];
    }

    logLine ("AED MixCheck offline tests");
    testProfileResponses (48000.0, true);
    testProfileResponses (44100.0, true);
    testOtherSampleRates();
    testHD25 (48000.0);
    testHD25 (44100.0);
    testLoudnessMeter();
    testLevelMatch();
    testClickFree();
    testSafetyLimiter();

    logLine (fmt ("\nRESULT: %d/%d checks passed%s", checks - failures, checks, failures ? "  ** FAILURES **" : ""));
    std::ofstream (resultsDir + "/summary.txt") << summary.str();
    return failures ? 1 : 0;
}
