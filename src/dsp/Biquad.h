// Biquad filters (RBJ Audio EQ Cookbook) in double precision.
// Shared by the device profiles, the HD-25 correction and the test app.
#pragma once

#include <cmath>
#include <complex>

namespace mixcheck
{

enum class FilterType
{
    HighPass,   // 2nd-order high-pass, q = resonance (0.7071 = Butterworth)
    LowPass,    // 2nd-order low-pass
    Peak,       // peaking EQ (bell), gainDb at freqHz
    LowShelf,   // RBJ low shelf, q = shelf Q (AutoEq convention)
    HighShelf   // RBJ high shelf, q = shelf Q (AutoEq convention)
};

struct FilterSpec
{
    FilterType type;
    double freqHz;
    double q;
    double gainDb; // ignored for HighPass / LowPass
};

struct BiquadCoeffs
{
    // Normalised so that a0 == 1:  y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

inline BiquadCoeffs designBiquad (const FilterSpec& s, double fs)
{
    constexpr double pi = 3.14159265358979323846;
    const double w0 = 2.0 * pi * s.freqHz / fs;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * s.q);
    const double A = std::pow (10.0, s.gainDb / 40.0);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

    switch (s.type)
    {
        case FilterType::HighPass:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
            a0 = 1 + alpha;    a1 = -2 * cw;   a2 = 1 - alpha;
            break;
        case FilterType::LowPass:
            b0 = (1 - cw) / 2; b1 = 1 - cw;    b2 = (1 - cw) / 2;
            a0 = 1 + alpha;    a1 = -2 * cw;   a2 = 1 - alpha;
            break;
        case FilterType::Peak:
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
            break;
        case FilterType::LowShelf:
        {
            const double sa = 2 * std::sqrt (A) * alpha;
            b0 = A * ((A + 1) - (A - 1) * cw + sa);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - sa;
            break;
        }
        case FilterType::HighShelf:
        {
            const double sa = 2 * std::sqrt (A) * alpha;
            b0 = A * ((A + 1) + (A - 1) * cw + sa);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - sa;
            break;
        }
    }

    BiquadCoeffs c;
    c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0;
    c.a1 = a1 / a0; c.a2 = a2 / a0;
    return c;
}

// Analytic magnitude response in dB of one biquad at freqHz.
inline double biquadMagnitudeDb (const BiquadCoeffs& c, double freqHz, double fs)
{
    constexpr double pi = 3.14159265358979323846;
    const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * freqHz / fs);
    const std::complex<double> z2 = z1 * z1;
    const auto num = c.b0 + c.b1 * z1 + c.b2 * z2;
    const auto den = 1.0 + c.a1 * z1 + c.a2 * z2;
    return 20.0 * std::log10 (std::abs (num / den));
}

// Transposed direct form II, double state.
struct Biquad
{
    BiquadCoeffs c;
    double z1 = 0.0, z2 = 0.0;

    void setCoeffs (const BiquadCoeffs& nc) noexcept { c = nc; }
    void reset() noexcept { z1 = z2 = 0.0; }

    inline double process (double x) noexcept
    {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

} // namespace mixcheck
