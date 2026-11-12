// Sennheiser HD 25 correction EQ (to the Harman over-ear target).
//
// Source (see DECISIONS.md): AutoEq, commit 7ae0f56d53074872b028649617a22bbb4232feb7
//   results/crinacle/GRAS 43AG-7 over-ear/Sennheiser HD 25 Plus/Sennheiser HD 25 Plus ParametricEQ.txt
// No oratory1990 HD 25 measurement exists in AutoEq; crinacle's GRAS 43AG-7 rig
// is the closest match to oratory1990's GRAS-based method. HD 25 Plus = same
// headphone as HD 25 with extra accessories; stock pleather pads.
//
// Copied verbatim from that file (10 filters, AutoEq RBJ shelves use Q):
#pragma once

#include "Biquad.h"

namespace mixcheck
{

constexpr double kHD25PreampDb = -5.8;

constexpr int kHD25NumFilters = 10;
constexpr FilterSpec kHD25Filters[kHD25NumFilters] = {
    //  type                   Fc (Hz)   Q      Gain (dB)
    { FilterType::LowShelf,     105.0,  0.70,   6.6 },  // Filter 1
    { FilterType::Peak,          89.0,  0.65,  -6.3 },  // Filter 2
    { FilterType::Peak,        5384.0,  1.87,   4.8 },  // Filter 3
    { FilterType::Peak,         347.0,  0.84,   2.2 },  // Filter 4
    { FilterType::Peak,        2055.0,  0.79,  -1.5 },  // Filter 5
    { FilterType::HighShelf,  10000.0,  0.70,   5.8 },  // Filter 6
    { FilterType::Peak,        8635.0,  1.35,  -2.2 },  // Filter 7
    { FilterType::Peak,          37.0,  3.57,  -0.9 },  // Filter 8
    { FilterType::Peak,          51.0,  5.00,   1.1 },  // Filter 9
    { FilterType::Peak,        6437.0,  6.00,   1.4 },  // Filter 10
};

} // namespace mixcheck
