# LPC VOCODER Alpha 0.5.4: NuVo Tuning

Seven NuVo-only controls, shown in the editor's NuVo Tuning strip in NuVo mode.
At their defaults NuVo is bit-identical to Alpha 0.5.3, and TalkBox ignores
them completely.

| Control | Range | Default | What it does |
|---|---|---|---|
| Formant Width | 0–100 % | 50 % | Moves every formant's bandwidth by the same amount of hertz: −80 Hz at 0 % (narrower, ringing) to +400 Hz at 100 % (broader, softer). |
| Nasal Reduction | 0 to −12 dB | 0 dB | Broad dip in the vocal envelope around 1.1 kHz (σ 0.5 octave). |
| Spectral Tilt | −6 to +6 dB/oct | 0 | Tilts the vocal envelope around 1 kHz. |
| Formant Shift | −6 to +6 st | 0 | Moves the vocal resonances up or down. The carrier's pitch is unchanged. |
| Resonance | 0–100 % | 50 % | Scales the envelope's peak-to-valley contrast in dB, from ×0.5 at 0 % to ×2 at 100 %. It sets how prominent the formants are, while Width sets how wide they are. |
| Presence | −12 to +12 dB | 0 dB | Broad bell around 3.5 kHz (σ 0.6 octave). |
| Fricative | −48 to 0 dB | 0 dB | Attenuates NuVo's Unvoiced passthrough. Has no effect while UNVOICED is off. Cut only, no boost. |

## How it works

The full-rate LPC analysis and lattice synthesis are unchanged. Once per LPC
frame, the fitted all-pole envelope is sampled on a 512-bin grid and then
edited in the log domain: Shift resamples it in frequency, Resonance scales it,
and Tilt, Nasal and Presence add their EQ curve. The edited envelope is turned
back into an autocorrelation and solved again with Durbin.

Because the edited spectrum is strictly positive, the resulting lattice is
stable, and the existing 0.995 reflection clamp still applies. The reshaped
frame's gain is matched to the 0.5.3 fit's output energy on that frame's own
carrier, so the controls change tone rather than level.

## Smoothing and automation

- Changes glide over about three LPC frames, and the overlapping windows
  crossfade between them.
- Fricative is smoothed per sample (20 ms).
- All seven controls are automatable host parameters with new IDs
  (`nuvo_width`, `nuvo_nasal`, `nuvo_tilt`, `nuvo_shift`, `nuvo_resonance`,
  `nuvo_presence`, `nuvo_fricative`), appended after every existing ID.
  Earlier IDs, ranges and mappings are unchanged.
- Sessions and presets saved before 0.5.4 load with neutral tuning.
- Double-click a fader to restore its default. RESET NUVO TUNING restores all
  seven defaults as host gestures.

## CPU

Neutral tuning costs nothing extra. While any envelope control is away from
its default, NuVo's cost rises from about 7.5 to about 33 ms per second of
audio (48 kHz, High Order, one core). The increase comes from the envelope
reshaping and the per-frame energy match.
