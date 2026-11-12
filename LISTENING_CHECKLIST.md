# Morning listening checklist (about 20 minutes)

The goal: check that each simulated profile sounds like your **real** device, then send me feedback I can turn straight into numbers in `src/dsp/Profiles.h`.

## Setup (5 min)

1. Bounce one finished track you know well, ideally a melodic techno or house track with a clear kick, sub bass, a pad and a vocal or lead. Export **without** MixCheck on the master. Name the file `ref.wav`.
2. Put `ref.wav` on your phone (AirDrop it and play it in Files or Voice Memos, not a streaming app with its own EQ or normalisation). Also have it ready on the laptop and on your earbuds' source.
3. In Live, make a new set and put `ref.wav` on an audio track. Put **AED MixCheck** last on the master. Turn **HD-25 Correction** on and **Level Match** on, and wear your HD 25s.
4. Set system volume so the OFF profile is comfortable. Leave it there.

## For each device: real vs simulated (3 min each)

Loop a 30-second section with the drop **and** a breakdown. Alternate about 10 s on the real device with about 10 s on the plugin profile in your HD 25s. Match the volume by ear first: louder always sounds "better".

Answer these 5 questions for each device:

| # | Question | Example answer |
|---|---|---|
| 1 | **Lowest audible bass:** where does the kick or sub disappear? | "On my real phone I still hear some kick body; the sim cuts more." |
| 2 | **Bass amount** of what remains | "Sim has more bass than my phone." |
| 3 | **Mids / honk / boxiness** | "Real laptop is more nasal around the vocal." |
| 4 | **Harshness / presence** (hats, claps, vocal "s") | "Sim is harsher than my earbuds at 3–4 kHz." |
| 5 | **Top air / stereo width / loudness pumping** | "Real BT speaker pumps more on the kick" or "Laptop sim is too narrow." |

### Phone
- Hold it the way you normally listen, about 40 cm away, speaker facing you. Compare with **Phone**.
- Also check: does the real phone distort or squash on the drop? (That's the sim's drive and limiter.)

### Laptop
- Built-in speakers at about 70 % volume. Compare with **Laptop**.
- Also check: how wide is the real stereo image compared with the sim?

### Earbuds
- Your usual consumer earbuds, not the HD 25. Swap between earbuds playing `ref.wav` and the HD 25 playing **Earbuds**.
- Note which earbuds they are (model).

### Car (when you next drive)
- Play `ref.wav`, then later play the **Car** profile in the HD 25 with Driver Seat on.
- Mostly judge the **sub boom** (cabin gain below 70 Hz) and the **110 Hz bump**.

### Mono and BT Speaker
- **Mono:** just listen in the sim. Does anything vanish (pads, a wide lead, reverb)? That's a mix note for you, not a plugin note.
- **BT speaker:** only if you own one. Same five questions.

## Check the meter (1 min)

- Play `ref.wav` from start to end, press **Reset** at the start, and note **Integrated LUFS** and **True peak** at the end.
- Compare with Live's own meter, Youlean, or whatever you trust. Tell me if they differ by more than 0.3 LU.

## What to send me

Copy this block, fill it in, and paste it in. Use "more" or "less" plus a rough size ("a bit" ≈ 1–2 dB, "clearly" ≈ 3–4 dB, "a lot" ≈ 6 dB+). Give a frequency if you can; a word like "kick body" or "vocal s" is fine too.

```
Device: Phone (model: ______)
- Lowest bass: sim cuts [more / less / same] than real, around ___ Hz / "kick body"
- Bass amount: sim has [more / less / same] bass, [a bit / clearly / a lot]
- Mids: sim is [more / less / same] honky/boxy around ___
- Presence: sim is [harsher / duller / same] around ___
- Top / width / squash: ______
- Loudness: with Level Match on, switching OFF -> Phone sounds [louder / quieter / same]

Device: Laptop (model: ______)
...

Device: Earbuds (model: ______)
...

Car (model: ______): sub boom [more / less / same], 110 Hz bump ___, treble ___
Meter: MixCheck says ___ LUFS / ___ dBTP; reference meter says ___ / ___
Anything else: ______
```

Good feedback examples:
- "Phone sim has more bass than my phone. Real phone loses the kick almost completely; the sim keeps some 300–400 Hz punch."
- "Laptop sim is too wide. My MacBook sounds almost mono."
- "Earbuds sim is fine, maybe a bit less bass than my AirPods."
- "Car: the sim's sub is way too much; my car is boomy around 100 Hz but not at 40."
- "Level match: Phone always sounds quieter than OFF."

Each line becomes a direct edit to `Profiles.h`: a filter frequency, gain, Q, stereo width or limiter setting. Then I rerun `--calibrate`, then `./build.sh`.
