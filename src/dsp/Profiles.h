// =============================================================================
//  AED MixCheck - DEVICE PROFILE TABLE
// =============================================================================
//  Every device simulation parameter lives in this one file. Edit a number,
//  then run ./build.sh to rebuild, re-test and reinstall the plugin.
//
//  How a profile is processed (per profile, in this order):
//    1. stereo:   monoSum = true  -> L = R = (L + R) / 2
//                 else width      -> side signal scaled by `width` (1 = normal, 0 = mono)
//    2. filters:  up to kMaxFilters biquads, applied in the listed order
//                 HighPass/LowPass: 2nd order each. Stack two with
//                 Q 0.5412 + 1.3066 for a 4th-order Butterworth (24 dB/oct).
//                 Peak / LowShelf / HighShelf: gainDb at freqHz, shaped by q.
//    3. drive:    soft saturation y = tanh(drive*x)/drive (0 = off).
//                 Unity gain for small signals; output never exceeds 1/drive.
//    4. limiter:  "device DSP" limiter, threshold in dBFS (0 = off),
//                 1 ms attack / 80 ms release, stereo-linked.
//    5. levelMatchDb: loudness-matching gain (applied when Level Match is on).
//                 Computed by `mixcheck_tests --calibrate` with pink noise at
//                 -14 LUFS (see DECISIONS.md). Re-run it after editing a
//                 profile and paste the printed numbers here.
//
//  Car-only extras (driver seat, road noise) are at the bottom of this file.
// =============================================================================
#pragma once

#include "Biquad.h"

namespace mixcheck
{

constexpr int kMaxFilters = 8;

struct DeviceProfile
{
    const char* name;        // button label
    bool   simulate;         // false = OFF (pass-through)
    bool   monoSum;
    double width;            // side gain, ignored when monoSum
    int    numFilters;
    FilterSpec filters[kMaxFilters];
    double drive;            // 0 = no saturation
    double limitThresholdDb; // 0 = no device limiter
    double levelMatchDb;     // baked loudness offset
};

using FT = FilterType;

enum ProfileId
{
    kOff = 0,
    kPhone,
    kLaptop,
    kEarbuds,
    kCar,
    kBluetooth,
    kMono,
    kNumProfiles
};

constexpr DeviceProfile kProfiles[kNumProfiles] = {
    // ---------------------------------------------------------------- OFF
    { "OFF", false, false, 1.0, 0, {}, 0.0, 0.0, 0.0 },

    // ---------------------------------------------------------------- PHONE
    // Mono, steep HPF ~350 Hz, presence peak ~3 kHz, roll-off above ~11 kHz,
    // saturation + hard DSP limiting like a small-speaker protection chain.
    { "Phone", true, true, 0.0, 6, {
        { FT::HighPass,   350.0, 0.5412, 0.0 },  // 4th-order Butterworth HPF ...
        { FT::HighPass,   350.0, 1.3066, 0.0 },  // ... (24 dB/oct) at 350 Hz
        { FT::Peak,      3000.0, 1.00,   5.0 },  // presence peak
        { FT::Peak,       800.0, 1.20,   1.5 },  // small-driver mid "honk"
        { FT::LowPass,  11000.0, 0.5412, 0.0 },  // 4th-order Butterworth LPF ...
        { FT::LowPass,  11000.0, 1.3066, 0.0 },  // ... at 11 kHz
      }, 2.0, -12.0, +0.72 },

    // ---------------------------------------------------------------- LAPTOP
    // HPF ~180 Hz, narrowed stereo, mild mid bump, top-end roll-off.
    { "Laptop", true, false, 0.40, 5, {
        { FT::HighPass,   180.0, 0.5412, 0.0 },  // 4th-order Butterworth HPF ...
        { FT::HighPass,   180.0, 1.3066, 0.0 },  // ... at 180 Hz
        { FT::Peak,      1000.0, 0.90,   2.5 },  // mid bump
        { FT::HighShelf,  8000.0, 0.70, -3.0 },  // top-end tilt down
        { FT::LowPass,  14000.0, 0.7071, 0.0 },  // 2nd-order roll-off
      }, 1.2, -6.0, +1.89 },

    // ---------------------------------------------------------------- EARBUDS
    // Generic consumer earbuds: mild bass lift, slight upper-mid emphasis.
    { "Earbuds", true, false, 0.95, 3, {
        { FT::LowShelf,   100.0, 0.70,   3.0 },  // mild bass lift
        { FT::Peak,      3500.0, 1.20,   2.0 },  // upper-mid emphasis
        { FT::HighShelf, 12000.0, 0.70, -1.5 },  // slightly soft extreme top
      }, 0.0, 0.0, -0.42 },

    // ---------------------------------------------------------------- CAR
    // Cabin gain below ~70 Hz, mid-bass bump, lower-mid dip, treble roll-off.
    { "Car", true, false, 0.80, 5, {
        { FT::HighPass,    22.0, 0.7071, 0.0 },  // woofer/subsonic limit
        { FT::LowShelf,    70.0, 0.70,   7.5 },  // cabin gain (+7.5 dB)
        { FT::Peak,       110.0, 1.20,   3.0 },  // mid-bass bump
        { FT::Peak,       400.0, 1.00,  -2.5 },  // lower-mid dip
        { FT::HighShelf,  8000.0, 0.70, -2.5 },  // slight treble roll-off
      }, 0.0, 0.0, +0.24 },

    // ---------------------------------------------------------------- BLUETOOTH
    // Mono, HPF ~90 Hz, port bump ~115 Hz, limiting.
    { "BT Speaker", true, true, 0.0, 4, {
        { FT::HighPass,    90.0, 0.5412, 0.0 },  // 4th-order Butterworth HPF ...
        { FT::HighPass,    90.0, 1.3066, 0.0 },  // ... at 90 Hz
        { FT::Peak,       115.0, 2.00,   5.0 },  // bass-port bump
        { FT::HighShelf,  9000.0, 0.70, -2.0 },  // gentle top roll-off
      }, 1.2, -8.0, +1.38 },

    // ---------------------------------------------------------------- MONO
    { "Mono", true, true, 0.0, 0, {}, 0.0, 0.0, +0.87 },
};

// ---------------------------------------------------------------- CAR EXTRAS
// Driver seat: left channel louder and earlier (you sit near the left door).
constexpr double kDriverSeatLeftGainDb  = +0.75;  // applied to L
constexpr double kDriverSeatRightGainDb = -0.75;  // applied to R
constexpr double kDriverSeatDelayMs     = 1.0;    // R delayed by this much

// Road noise: pink noise, low-pass weighted, mostly mono.
constexpr double kRoadNoiseLowPassHz    = 150.0;  // 2nd-order LPF
constexpr double kRoadNoiseRumbleHz     = 45.0;   // tyre/body rumble peak ...
constexpr double kRoadNoiseRumbleGainDb = 4.0;    // ... and its gain
constexpr double kRoadNoiseDefaultDb    = -40.0;  // RMS dBFS (UI default)
constexpr double kRoadNoiseMinDb        = -60.0;
constexpr double kRoadNoiseMaxDb        = -20.0;

// ---------------------------------------------------------------- GLOBAL
constexpr double kSafetyCeilingDb   = -0.3;  // output safety limiter ceiling
constexpr double kSwitchFadeMs      = 40.0;  // crossfade time for profile / toggle changes

} // namespace mixcheck
