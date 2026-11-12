# REPORT: AED MixCheck v1.0.0

**Status: done.** The plugin builds as a universal binary (arm64 + x86_64), passes all 52 offline tests and passes pluginval at strictness 10. It is ad-hoc signed and installed at `~/Library/Audio/Plug-Ins/VST3/AED MixCheck.vst3`.

## What was built

- **VST3 plugin** "AED MixCheck" (JUCE 8.0.15, CMake). Signal flow: input → BS.1770 meter → device simulation (Off, Phone, Laptop, Earbuds, Car, BT Speaker, Mono) → level-match gain → HD 25 correction → −0.3 dBFS look-ahead safety limiter → output.
- **One profile table:** `src/dsp/Profiles.h`, commented, holding every simulation parameter and the baked level-match offsets.
- **HD 25 correction:** 10 biquads plus a −5.8 dB preamp, copied from AutoEq `results/crinacle/GRAS 43AG-7 over-ear/Sennheiser HD 25 Plus/Sennheiser HD 25 Plus ParametricEQ.txt` (commit `7ae0f56`). AutoEq has no oratory1990 HD 25 measurement; see DECISIONS.md §6.
- **LUFS meter:** integrated (gated, resettable), short-term, momentary and 4×-oversampled true peak, all measured on the input.
- **Car extras:** driver-seat toggle (L louder and 1 ms earlier) and synthesized road noise (off by default, −60 to −20 dBFS).
- **Click-free switching:** 40 ms S-curve crossfades between profile branches that are always running.
- **UI:** dark theme; always-visible "MONITOR ONLY — bypass before export" banner; profile row; option toggles; meter panel. Resizable. A screenshot is in `tests/results/ui_snapshot.png`.
- **Offline test app** `mixcheck_tests`, which links the same DSP library as the plugin.
- **Tooling:**
  - `build.sh`: build, test, plot, sign, install.
  - `tests/autoeq_reference.py`: computes the HD 25 reference curve with AutoEq's own code.
  - `tests/plot_results.py`: makes the PNG plots.
  - `mixcheck_snapshot`: renders the UI to a PNG without a DAW.

Git history: one commit per milestone (DSP and tests, plugin and pluginval, plots and UI, docs).

## Test results (`tests/results/summary.txt`, 52/52 pass)

### Frequency response vs the profile table, 1/3-octave bands, ±1 dB tolerance

Three methods per profile: stepped sine, pink noise and log sweep. Worst deviation over all three methods, judged in bands where the table is above −40 dB:

| Profile | 48 kHz | 44.1 kHz | 96 kHz (stepped) |
|---|---|---|---|
| OFF | 0.001 dB | 0.000 dB | n/a |
| Phone | 0.008 dB | 0.008 dB | 0.003 dB |
| Laptop | 0.017 dB | 0.015 dB | 0.001 dB |
| Earbuds | 0.010 dB | 0.009 dB | 0.000 dB |
| Car | 0.214 dB (sweep, 25 Hz) | 0.197 dB | 0.000 dB |
| BT Speaker | 0.067 dB | 0.061 dB | 0.001 dB |
| Mono | 0.001 dB | 0.000 dB | 0.000 dB |

Plot: `tests/results/profile_responses_48k.png`. CSVs: `tests/results/response_<profile>_<fs>.csv`.

### HD 25 correction vs AutoEq, ±0.5 dB tolerance, 120 points at 1/12 octave

- C++ coefficient table vs AutoEq's `autoeq.peq` curve: **0.0000 dB** maximum deviation.
- Measured plugin output vs AutoEq: **0.0004 dB** at 48 kHz and **0.0014 dB** at 44.1 kHz.
- Plot: `tests/results/hd25_response_48k.png`.

### LUFS / true-peak meter

| Test | Result | Expected |
|---|---|---|
| 1 kHz sine at −20 dBFS, one channel | −23.00 LUFS (integrated and short-term) | about −23 |
| 1 kHz sine at −20 dBFS, both channels | −19.99 LUFS | about −20 |
| EBU Tech 3341 #1 (stereo, −23 dBFS) | M/S/I −22.99 | −23.0 ±0.1 |
| EBU Tech 3341 #2 (−33 dBFS) | −32.99 | −33.0 ±0.1 |
| EBU Tech 3341 #3 (relative gate) | −23.01 | −23.0 ±0.1 |
| EBU Tech 3341 #4 (absolute + relative gate) | −23.01 | −23.0 ±0.1 |
| Stereo pink noise, −20 dBFS RMS | −17.37 LUFS | −17.37 (reference computed independently with FFT-domain K-weighting) |
| True peak, fs/4 sine at 45° (sample peak −3.01) | −0.05 dBTP | ~0.0 |
| True peak, 997 Hz sine at −6 dBFS | −6.00 dBTP | −6.0 |
| Meter position | identical across all profiles | meter reads the input |

### Level match (pink noise at −14 LUFS, ±0.5 LU tolerance)

| Profile | Baked offset | Δ without match | Δ with match |
|---|---|---|---|
| Phone | +0.72 dB | −0.72 LU | +0.00 LU |
| Laptop | +1.89 dB | −1.89 LU | +0.00 LU |
| Earbuds | −0.42 dB | +0.42 LU | +0.00 LU |
| Car | +0.24 dB | −0.24 LU | +0.00 LU |
| BT Speaker | +1.38 dB | −1.38 LU | +0.00 LU |
| Mono | +0.87 dB | −0.87 LU | +0.00 LU |

### Click test

- 82 transitions: all 42 ordered profile pairs, plus HD-25, level-match and driver-seat toggles.
- Maximum absolute second difference: steady state 1.28e-4, while switching **1.28e-4 (1.00×)**.
- For comparison, the same switches with no fade score 1.29e-1 (about 1000×). That proves the detector would catch a click.
- The first run with linear fades scored 4.8×. Changing to S-curve fades fixed it.

### Safety limiter and other checks

- Hot input with +3.5 dBFS overs through Car and HD-25: output peak **−0.300 dBFS**.
- Latency is 47 samples at 48 kHz and is reported to the host.
- Road-noise level calibration: the −30 dB setting measured −30.22 dBFS RMS.

## pluginval

pluginval 1.0.4 (downloaded to `tools/pluginval`) at **`--strictness-level 10`**, run on both the build output and the installed bundle: **SUCCESS, 0 failures.** Log: `tests/results/pluginval_output.txt`.

It ran every test group: open cold and warm, editor, editor while processing, audio processing at many sample rates and block sizes, state and restoration, automation, parameter thread safety, bus layouts, and parameter fuzzing.

## Known limitations

- **The profiles are educated approximations, not measurements of real devices.** The response tests prove the plugin matches the table. Whether the table matches *your* phone is what `LISTENING_CHECKLIST.md` is for.
- **Level match is exact only near −14 LUFS** for the nonlinear profiles (Phone, Laptop, BT). Their saturation and limiting change loudness depending on the input level. With a hot master at −8 LUFS, the phone profile will come out a little quieter than matched.
- **The level-match offsets are small** (under 2 dB) because LUFS K-weighting already discounts low bass. To your ears the phone may still seem quieter or thinner. That is real, and it's part of what you're checking.
- **The HD 25 correction is based on crinacle's HD 25 Plus (GRAS 43AG-7) measurement**, not oratory1990's, because AutoEq has no oratory1990 HD 25. Headphone units and pad wear also vary.
- **The safety limiter works on sample peaks, not true peaks.** Inter-sample overs of about 0.5 dB are possible. That doesn't matter, because this plugin is never in an export.
- **The banner can't detect Live's device on/off switch.** It shows "BYPASSED" only when the host calls the VST3 bypass process. When Live stops processing the device, the warning just stays up.
- **The plugin is stereo-only** (no mono or surround layouts).
- **It's only ad-hoc signed.** That's fine on this Mac. Another Mac may need the quarantine attribute removed first.

## Skipped

- **Steinberg VST3 validator inside pluginval.** pluginval prints "Skipping vst3 validator as validator path hasn't been set". Building Steinberg's validator from the VST3 SDK was blocked by this session's sandbox, and it wasn't in the brief, so I left it out. All other pluginval tests at strictness 10 pass. To add it later: build `validator` from github.com/steinbergmedia/vst3sdk and pass `--vst3validator <path>` to pluginval.
- **Nothing else was skipped.**
