# DECISIONS

Every judgment call made while building AED MixCheck, in the order it came up.

## Toolchain

1. **CMake from Homebrew.** `cmake` was missing. Homebrew was installed, so I ran `brew install cmake` (no sudo needed).
2. **JUCE 8.0.15** via `FetchContent`. It was the newest plain release tag. Newer tags had a `-security` suffix (`8.0.16-security`, `8.0.17-security`), and I couldn't check what those builds are, so I didn't use them. To bump JUCE, change `GIT_TAG` in `CMakeLists.txt`. A shallow clone sits in `tools/JUCE` so rebuilds don't download it again. CMake points `FETCHCONTENT_SOURCE_DIR_JUCE` at it when it exists. Without it, FetchContent clones from GitHub as normal.
3. **Universal binary (arm64 + x86_64)** with deployment target macOS 11.0. It built with no extra work, so I kept it. Build time is about 50 s.
4. **The DSP is plain C++ with no JUCE** (`src/dsp/`). It compiles into a static library that both the plugin and the test app link. The tests therefore run the exact code the plugin runs, not a copy.
5. **No Steinberg VST3 validator.** pluginval skips its "vst3 validator" step unless you give it the path to Steinberg's validator binary. Building that from the VST3 SDK was blocked in this session's sandbox, and it wasn't part of the brief, so I skipped it. All other pluginval tests ran at strictness 10.

## HD 25 correction

6. **No oratory1990 HD 25 measurement exists in AutoEq.** I checked commit `7ae0f56d53074872b028649617a22bbb4232feb7` (2025-07-20) and searched every path containing "HD 25". The candidates were:
   - `results/Rtings/Bruel & Kjaer 5128 over-ear/Sennheiser HD 25/`
   - `results/crinacle/GRAS 43AG-7 over-ear/Sennheiser HD 25 Plus/`
   - `results/crinacle/GRAS 43AG-7 over-ear/Sennheiser HD 25 Aluminium/`
   - older Innerfidelity and Headphone.com measurements of the HD 25-1 / 25-1 II / 25-SP

   **Chosen file:** `tools/AutoEq/results/crinacle/GRAS 43AG-7 over-ear/Sennheiser HD 25 Plus/Sennheiser HD 25 Plus ParametricEQ.txt`.

   Why this one:
   - oratory1990 measures on a GRAS 45CA, and AutoEq's Harman over-ear target is built for GRAS-type rigs. crinacle's GRAS 43AG-7 is the closest methodology available in the repo.
   - The HD 25 Plus is the current HD 25 with extra accessories (velour pads, a second cable). It ships with the stock pleather pads fitted.
   - The Rtings result is the exact model name, but it was measured on a B&K 5128 against a different target variant, so it was the second choice.
   - The Aluminium is an older special edition.
7. **Preamp is −5.8 dB,** the value in the `ParametricEQ.txt` file the plugin uses. The README in the same folder rounds it to −5.9. With this preamp the peak of the EQ curve sits at −0.02 dB, so the correction never boosts.
8. **All 10 filters are used**, not the 5-filter subset. It costs very little CPU.
9. **Shelf filters use RBJ formulas with Q, the same convention AutoEq uses.** I confirmed this in `autoeq/peq.py`. The reference curve for the test is computed by AutoEq's own `autoeq.peq` code (`tests/autoeq_reference.py`). That script reads the `.txt` file directly, so the test doesn't depend on the C++ table being right.
10. **HD 25 correction is not level-matched.** The AutoEq preamp is applied as published, so switching HD-25 on lowers the level by roughly 5–6 dB. It's meant to stay on all the time, so a level jump when you toggle it is fine.

## Device profiles (all values live in `src/dsp/Profiles.h`)

11. **Processing order inside each profile:** stereo stage (mono sum or width), then filters, then `tanh` saturation, then device limiter, then car extras, then level-match gain. The saturation is `tanh(d·x)/d`, so small signals pass at unity gain. That means the frequency response measured at low level equals the table.
12. **Mono sum is `(L + R) / 2`.** Correlated content stays at 0 dB and uncorrelated content drops 3 dB, which is how a real mono device behaves. Level match makes up the average difference.
13. **"Steep" filters are 4th-order Butterworth** (two biquads with Q 0.5412 and 1.3066, 24 dB/oct). This applies to the phone HPF 350 Hz and LPF 11 kHz, the laptop HPF 180 Hz, and the Bluetooth HPF 90 Hz.
14. **Values I picked for each profile**, within the ranges in the brief:
    - **Phone:** mono; HPF 350 Hz; +5 dB peak at 3 kHz (Q 1); +1.5 dB at 800 Hz for small-driver "honk"; LPF 11 kHz; drive 2.0; DSP limiter threshold −12 dBFS.
    - **Laptop:** stereo width 0.40; HPF 180 Hz; +2.5 dB at 1 kHz; −3 dB high shelf at 8 kHz; 2nd-order LPF at 14 kHz; drive 1.2; limiter −6 dBFS.
    - **Earbuds:** width 0.95; +3 dB low shelf at 100 Hz; +2 dB at 3.5 kHz; −1.5 dB shelf at 12 kHz; no saturation or limiting.
    - **Car:** width 0.80 (cars smear the stereo image); 22 Hz subsonic HPF so the cabin shelf doesn't boost DC or rumble forever; +7.5 dB low shelf at 70 Hz; +3 dB at 110 Hz; −2.5 dB at 400 Hz; −2.5 dB high shelf at 8 kHz.
    - **Bluetooth speaker:** mono; HPF 90 Hz; +5 dB port bump at 115 Hz (Q 2); −2 dB shelf at 9 kHz; drive 1.2; limiter −8 dBFS.
    - **Mono:** sum only.
15. **Device limiter:** stereo-linked peak envelope, 1 ms attack, 80 ms release, no look-ahead. Small overshoot is fine because it imitates consumer DSP, not mastering.
16. **Driver seat:** L +0.75 dB, R −0.75 dB (1.5 dB imbalance in total), and R delayed 1.0 ms so the left side arrives first. It only acts in the Car profile.
17. **Road noise:** pink noise through a 2nd-order LPF at 150 Hz plus a +4 dB bump at 45 Hz. It's mostly mono (0.85 shared, 0.53 independent per side). The level slider is RMS dBFS, from −60 to −20, default −40. It's calibrated to unit RMS when the plugin starts, and the test measured −30.22 dBFS for a −30 setting. It's off by default and only plays in the Car profile. Level match doesn't apply to it.

## Level match

18. **Calibration signal:** pink noise at **−14 LUFS**, 30 s, partly correlated stereo (L = 0.8·M + 0.6·Nₗ, R = 0.8·M + 0.6·Nᵣ, correlation about 0.64). A real mix is neither fully mono nor fully wide, and −14 LUFS is a typical level while mixing on the master before mastering. Loudness is BS.1770 integrated LUFS, measured on output minus input. The first second is skipped so the filters settle.
19. **The offsets are small** (phone +0.72, laptop +1.89, earbuds −0.42, car +0.24, BT +1.38, mono +0.87 dB). That's because K-weighting already de-emphasises the lows these profiles remove, and the phone's +5 dB presence peak adds K-weighted loudness back. LUFS is the measure the brief asked for, so I kept these values.
20. **Level-match gain sits inside each profile branch**, after the device limiter. Because it comes after the nonlinear stages, switching it on changes loudness by exactly the baked offset. For phone, laptop and BT (the profiles with saturation and limiting), the right offset still depends on the input level. It's exact only near −14 LUFS.
21. **Recalibrating is manual on purpose.** `./build/mixcheck_tests --calibrate` prints new values to paste in. I didn't automate it so the numbers stay visible in the table. If you change a profile and don't recalibrate, the level-match test fails and `build.sh` stops before installing.

## Switching and smoothing

22. **All 7 profile branches run all the time**, so their filter states are always warm. A profile switch is a **40 ms crossfade**, normalised so the total gain stays 1 even when switches overlap. CPU cost is negligible: 7 × ≤8 biquads per channel.
23. **Fades use an S-curve (smoothstep `3t² − 2t³`)** for profile, level-match, HD-25 and driver-seat changes. A plain linear fade left a measurable slope kink at the start and end of each ramp: 4.8× the steady-state second-difference in the first test run. With the S-curve it's 1.00×.
24. **HD-25 on/off is a crossfade** between the corrected and uncorrected signal. Both are computed all the time.

## Safety limiter, latency, bypass

25. **Output safety limiter** with 1 ms look-ahead. It works like this:
    - It computes the gain each sample needs to stay under the ceiling, with instant attack and 100 ms release.
    - It holds the minimum of that gain over the look-ahead window.
    - It smooths the result with a moving average over the same window.

    This guarantees no overshoot, and a hard clamp at −0.3 dBFS catches any float rounding. **It works on sample peaks, not true peaks.** Inter-sample peaks can reach about +0.5 dB above the ceiling. That's acceptable for a monitoring-only plugin.
26. **Latency is 47 samples at 48 kHz.** It's reported to the host, so Live compensates it.
27. **Host bypass (`processBlockBypassed`) delays the dry signal by the same latency**, so toggling the VST3 bypass doesn't shift timing.
28. **Bus layout is stereo in and stereo out only.** The plugin goes on the stereo master.

## Meter

29. **K-weighting coefficients are re-derived for any sample rate** from the BS.1770 analogue prototype (the libebur128 method). They match the published 48 kHz coefficients.
30. **Integrated loudness uses a 0.01 LU histogram** (−70 to +10 LUFS) of the 400 ms gating blocks (75 % overlap). Memory stays fixed and the meter is real-time safe for sessions of any length. Each bin stores the exact block energies, so only where the gate boundary falls is rounded to 0.01 LU.
31. **Short-term shows a partial-window value during the first 3 s** instead of staying blank.
32. **True peak uses 4× oversampling** with a 64-tap Kaiser-windowed sinc (β 6). At 96 kHz and above it uses sample peak. True peak is a running maximum, cleared by **Reset** along with integrated.
33. **The meter reads the input**, before any simulation. A test confirms every profile gives the same reading.

## Testing method

34. **Three independent response measurements per profile at 1/3-octave centres:**
    - stepped sine at −40 dBFS
    - pink noise (2²⁰ samples, Hann window, band power ratio)
    - exponential sine sweep (2¹⁹ samples)

    Each is compared with the table's analytic response. For noise and sweep, the analytic response is band-averaged using the measured input spectrum. The ±1 dB tolerance applies wherever the table response is above −40 dB. Deep stop-band bands are logged but not judged, because there the measurement noise floor dominates.
35. **These response tests prove the plugin does what the table says.** They don't prove the table matches your real phone. That's what `LISTENING_CHECKLIST.md` is for.
36. **Click test:** a 220 Hz sine at −18 dBFS through all 42 ordered profile pairs, plus HD-25, level-match and driver-seat toggles (82 transitions in total). It checks the maximum absolute second difference against a steady-state baseline across every toggle combination. To prove the detector works, the same signal with hard switches (no fade) scores about 1000× the baseline.

## UI

37. **Fixed design at 900×420, resizable from 780×380 to 1600×800.**
    - Profile buttons sit in one row.
    - The option toggles sit below them.
    - The meter is on the right.
    - Driver Seat, Road Noise and the noise slider are greyed out unless Car is selected.
38. **The "MONITOR ONLY — bypass before export" banner is always visible.** It changes to "BYPASSED - safe to export" only when the host is calling the plugin's bypass process. If the host just stops processing, as when you turn the device off in Live, the warning stays up, which is the safer default.
39. **`mixcheck_snapshot`** is a headless tool that renders the editor to `tests/results/ui_snapshot.png`. I used it to check the layout without a DAW.
