# AED MixCheck

A VST3 plugin for checking how your mix will translate. It goes last on the master in Ableton Live and lets you hear it as a phone, laptop, earbuds, car, Bluetooth speaker or mono would play it, with loudness matched. It also corrects your Sennheiser HD 25 headphones toward the Harman target and shows an EBU R128 / BS.1770 loudness meter for the real mix.

> **MONITOR ONLY — bypass before export.** The plugin changes what you hear. Turn it off (or bypass it) before you render, or your bounce will have the simulation and HD 25 EQ printed into it.

![UI](tests/results/ui_snapshot.png)

## How it was built

Designed by **Ali Efe Dinler** (producer, releasing as AED) and written by **Claude Code** in a single overnight autonomous run. Ali Efe wrote the spec: which devices to simulate, the signal chain, his own headphones, the rule of original design only (no copying commercial plugins), and the bar for "done". Claude Code then built, tested and documented it without supervision.

The point of the setup is that the AI's work can be checked without trusting it:

- **52 offline DSP tests** (`tests/`) check each profile's frequency response, the loudness matching and the HD 25 correction. The correction is tested against a curve computed by AutoEq's own Python code, independent of the C++ filter table.
- **pluginval at strictness 10**, the strictest level of the standard VST3 plugin validator, passes. Raw output is in `tests/results/`.
- **[DECISIONS.md](DECISIONS.md)** logs every judgment call with its reason, including where the spec couldn't be followed exactly (no oratory1990 measurement of the HD 25 existed, so a crinacle GRAS measurement was used and the choice is explained).
- **[REPORT.md](REPORT.md)** lists what was skipped and why, and **[LISTENING_CHECKLIST.md](LISTENING_CHECKLIST.md)** is the human step: comparing each simulation against the real phone, laptop and earbuds.

Commits written by Claude carry a `Co-Authored-By` line.

## Build from source

macOS with Xcode Command Line Tools and CMake. JUCE is downloaded at configure time.

```bash
./build.sh               # build, run the offline tests, sign ad hoc, install to ~/Library/Audio/Plug-Ins/VST3
./build.sh --pluginval   # also run pluginval at strictness 10 (needs tools/pluginval)
```

## Load it in Ableton Live

1. The plugin is installed at `~/Library/Audio/Plug-Ins/VST3/AED MixCheck.vst3`.
2. In Live, open **Settings → Plug-Ins** and turn on **Use VST3 Plug-in System Folders**. Then click **Rescan**. If Live has already scanned, hold **Option** while clicking Rescan to force a full rescan.
3. Find it under **Plug-ins → VST3 → AED → AED MixCheck**.
4. Drop it on the **Master track as the very last device**, after your limiter and any metering.
5. **Before exporting:** deactivate the device (the power button in its title bar) or delete it. The red banner is your reminder.

The plugin adds 1 ms of latency (47 samples at 48 kHz). Live compensates for it automatically.

## What's on the panel

| Control | What it does |
|---|---|
| **OFF** | No device simulation. Level match does nothing here. HD-25 correction and the safety limiter still apply. |
| **Phone** | Mono; steep 24 dB/oct high-pass at 350 Hz; +5 dB presence peak at 3 kHz; slight 800 Hz honk; low-pass at 11 kHz; saturation plus a hard DSP limiter, like a small-speaker protection chain. |
| **Laptop** | High-pass at 180 Hz (24 dB/oct); stereo narrowed to 40 %; +2.5 dB mid bump at 1 kHz; softened top end; light limiting. |
| **Earbuds** | Generic consumer earbuds: +3 dB bass shelf, +2 dB at 3.5 kHz, near-normal stereo. |
| **Car** | +7.5 dB cabin gain below about 70 Hz; +3 dB mid-bass bump at 110 Hz; −2.5 dB dip at 400 Hz; slight treble roll-off; slightly narrowed stereo. |
| **BT Speaker** | Mono; high-pass at 90 Hz; +5 dB bass-port bump at 115 Hz; gentle top roll-off; saturation and limiting. |
| **Mono** | L+R sum only. Use it to check phase and mono compatibility. |
| **Level Match** | Each profile gets a fixed gain so A/B switching is loudness-neutral. The gains were measured in LUFS with pink noise at −14 LUFS. Default: on. |
| **HD-25 Correction** | AutoEq parametric EQ for the Sennheiser HD 25 (stock pads) to the Harman over-ear target. Includes a −5.8 dB preamp. Default: on. |
| **Driver Seat** | Car only. Left channel louder (+1.5 dB relative) and 1 ms earlier, like sitting in the left-hand driver's seat. |
| **Road Noise** + slider | Car only. Adds low-frequency road and tyre rumble at −60 to −20 dBFS RMS (default −40). Default: off. |
| **Meter** (right) | Integrated, short-term and momentary LUFS, plus maximum true peak, measured on the **input**: the real mix before any simulation. **Reset** clears integrated and true peak. The bar shows short-term from −36 to 0 LUFS. |

Every switch is a click-free 40 ms crossfade, so you can flip profiles while the track plays.

Signal flow: `input → [meter] → device simulation → level-match gain → HD-25 correction → safety limiter (−0.3 dBFS) → output`

## Tune the profiles

Every profile parameter lives in one commented table: **`src/dsp/Profiles.h`**. Each profile has:

- **mono / width:** `monoSum` true or false; `width` is the side gain (1 = normal stereo, 0 = mono).
- **filters:** up to 8 entries of `{ type, freqHz, q, gainDb }`. Types are `HighPass`, `LowPass`, `Peak`, `LowShelf` and `HighShelf`. Two HighPass entries with Q 0.5412 and 1.3066 make a 24 dB/oct Butterworth.
- **drive:** saturation amount (0 = off).
- **limitThresholdDb:** device limiter threshold (0 = off).
- **levelMatchDb:** the loudness-match offset.

The Car extras (driver seat, road noise) and global settings (safety ceiling, fade time) are at the bottom of the same file.

After you change filters, drive or limiter settings, the level-match numbers are out of date:

```sh
./build/mixcheck_tests --calibrate   # prints a levelMatchDb for each profile; paste them into Profiles.h
./build.sh                           # rebuild + test + install (one command)
```

`./build.sh` configures, builds a universal binary, runs the 52 offline tests, writes plots to `tests/results/`, ad-hoc signs the plugin and installs it into `~/Library/Audio/Plug-Ins/VST3/`. **If any test fails it stops before installing.** `./build.sh --pluginval` also runs pluginval at strictness 10. Then rescan in Live, or just reopen the set, since the bundle path stays the same.

## Project layout

```
src/dsp/            pure C++ DSP (shared by plugin + tests)
  Profiles.h        <- THE profile table
  HD25Correction.h  AutoEq HD 25 filters
  MixCheckEngine.*  signal chain, crossfades, safety limiter
  LoudnessMeter.*   BS.1770-4 meter
src/plugin/         JUCE processor + editor
tests/              offline test app, AutoEq reference script, plot script, UI snapshot
tests/results/      CSVs, plots, pluginval log, summary.txt
build.sh            one-command rebuild/test/install
```

Requirements: Xcode Command Line Tools and CMake (`brew install cmake`). JUCE 8.0.15 is fetched automatically. The plots need `tools/venv` (numpy and matplotlib), which is optional.

## Credits

- [JUCE](https://juce.com) plugin framework, fetched at build time under its own license.
- HD 25 correction filters from [AutoEq](https://github.com/jaakkopasanen/AutoEq) by Jaakko Pasanen, based on crinacle's GRAS 43AG-7 measurement of the Sennheiser HD 25 Plus.
- Not affiliated with any commercial mix-translation plugin; the device profiles are original approximations, tuned by ear and by measurement.
