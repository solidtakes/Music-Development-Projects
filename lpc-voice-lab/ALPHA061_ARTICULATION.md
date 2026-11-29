# LPC VOCODER Alpha 0.6.1: Articulation Lab (experimental)

Alpha 0.6.0 remains the fallback. With every articulation control at its
default, TalkBox and NuVo are bit-identical to 0.6.0, latency is unchanged
(fixed 25 ms lookahead), and NuWah is untouched.

## ART panel

The **ART** button next to **ADV** opens the Articulation panel for the
selected LPC engine. ADV and ART share the same space, so only one is open at
a time. The panel is hidden in NuWah mode.

TalkBox and NuVo each keep their own settings, IDs `art_tb_*` and `art_nv_*`.
Every control can be automated and MIDI-mapped, and is saved with presets and
DAW projects. **RESET ART** returns the selected engine to neutral.

| Control | Range | Neutral |
|---|---|---|
| R Resonance | 0–100 % | 0 % |
| Trill Depth | 0–200 % | 0 % |
| Trill Sensitivity | 0–100 % | 50 % |
| Plosive Punch | 0–200 % | 0 % |
| Plosive Body | 0–100 % | 0 % |
| Plosive Snap | 0–100 % | 0 % |
| Plosive Decay | 5–120 ms | 30 ms |
| Fricative Source | Mic / White / Pink / Hybrid | Mic |
| Noise Colour | 0–100 % (dark to bright) | 50 % |
| Noise Blend | 0–100 % (Hybrid: microphone to synthetic) | 50 % |
| Mid Fricative | −12 to +12 dB | 0 dB |
| High Sibilance | −12 to +12 dB | 0 dB |
| Articulation Sensitivity | 0–100 % | 50 % |

None of these needs extra latency. Detectors that have to lead the audio read
the live voice, which runs 25 ms ahead of the delayed signal path.

## Phase 1: ordinary R and rolled R

These are processed differently.

**R Resonance (ordinary, English R)** is a spectral effect inside the LPC
envelope reshape.

- In every frame, the first three envelope peaks give a rhotic likelihood.
  English R has F3 below about 2.4 kHz, sitting within about 1 kHz of F2.
- Only in proportion to that likelihood, F3 is pulled down towards F2 and
  given up to +6 dB more prominence.
- Plain vowels (AH, EE, OOH) are measured as non-rhotic and pass bit-identical.
  There is no static F3 cut.

**Trill Depth / Trill Sensitivity (rolled R)** is a temporal effect that
follows the performance.

- **Detection:**
  - A fast level envelope of the voice is band-passed around 15–40 Hz in the
    dB domain.
  - A trill is detected only when that modulation is deep, dominates the
    slower syllable band (2–12 Hz) and has been sustained above the level gate
    for 60 ms.
  - This rejects pitch (above 80 Hz), vibrato (5–7 Hz), plain vowels, quiet
    passages and background noise.
- **Transfer:**
  - The 33 ms LPC frames smear a trill out, leaving about a third of it.
  - The vocoder output's own 15–40 Hz modulation is measured, and topped up
    to Depth × the voice's modulation, re-timed by the lookahead.
  - At 100 % the output's trill depth matches the voice. 200 % exaggerates it
    (about 2.5× in the tests).
  - It is never a fixed-rate tremolo: rate and shape come from the voice.

The LPC prediction residual was considered as a trill and transient source.
It is only available inside the per-frame lattice, after the 33 ms analysis.
The fast envelope is both earlier and cleaner, so the residual is not used.

## Phase 2: plosives (B, P, D, T, K)

Detection is independent of the LPC frames and works in the band above
2.5 kHz. A burst must meet all of these conditions:

- It is at least 12 dB above the recent level (30 ms).
- It is at least 2.5× (8 dB) above the loudest 1 ms block 3–12 ms earlier, so
  periodic glottal pulses never qualify.
- Its high band rises at least 6 dB more than the band below 400 Hz. Vowel
  onsets, even from silence, raise both together.
- No trill is in progress, since each tongue reopening is a small burst too.

Voicing (energy below 400 Hz) and high-band share are measured at the burst.

- **Punch** lifts the synthesized output, by up to +6 dB at 200 %.
- **Body** adds the low band (160 Hz) of the synthesized output, weighted
  towards voiced bursts (B, D). The microphone's low band is never used, so
  pops and rumble are not boosted.
- **Snap** adds the microphone's own burst above 2.5 kHz, blended with noise
  shaped to that burst's envelope.
- **Decay** sets how long the burst envelope lasts.
- **Articulation Sensitivity** also scales the burst threshold.

## Phase 3: fricatives and noise

**Mic** stays the default and is the 0.6.0 high-passed microphone
passthrough. All fricative controls act on the **UNVOICED** passthrough, so
UNVOICED must be on.

- **White / Pink:** synthetic noise replaces the microphone band. It follows
  the microphone band's own envelope, so it is only as loud and as long as the
  fricative actually performed. In the tests it matched the microphone level
  to within about 1 dB, with no noise reaching the vowels.
- **Hybrid:** the microphone band and synthetic noise mixed by **Noise Blend**.
  **Noise Colour** tilts the synthetic noise from dark to bright.
- **Mid Fricative / High Sibilance:** a bell at 2.8 kHz (F, SH, CH) and a
  shelf at 5.5 kHz (S, Z, TS). Both are always running and act only where a
  sound has energy, with no phoneme switching. Source changes crossfade over
  20 ms.
- **Articulation Sensitivity:** scales the unvoiced detector thresholds from
  ×8 at 0 % to ×1/8 at 100 %. 50 % keeps the fixed 0.6.0 thresholds.

When any articulation is active, the wet path uses the same soft ceiling
NuVo already had (3.0 + tanh) on both engines.

## Known limits

- These are acoustic detectors, not phoneme recognition.
- Windows TTS voices produce B and P with almost no burst, so they are not
  detected and are left unchanged. Their D, T and K bursts are only partly
  detected.
- About one in three TTS vowel onsets from silence still triggers a plosive.
- The real-voice audition recordings listed in the brief (RRRRR, BRRRR,
  TRRRR, rolled against ordinary R, B and P syllables) are still needed from
  the owner. Rolled R was tested with a physical trill model, because TTS
  cannot roll an R.
