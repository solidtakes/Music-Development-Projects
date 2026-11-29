# LPC VOCODER Alpha 0.6.0: Advanced Tuning + NuWah Lab

Alpha 0.5.4 remains the fallback. At default settings, TalkBox and NuVo are
bit-identical to 0.5.4 and 0.5.3. That covers latency too, which stays at the
fixed 25 ms lookahead.

## Phase 1: Advanced Tuning (ADV)

The **ADV** button next to the engine buttons opens a compact tuning panel for
the selected engine. The panel is hidden by default, and the window returns
to its original size when it is closed. TalkBox and NuVo each keep their own
settings. **RESET TUNING** resets the selected engine only.

| Control | Engines | Range | Default |
|---|---|---|---|
| Formant Width, Nasal Reduction, Spectral Tilt, Formant Shift, Resonance, Presence | TalkBox, NuVo | as in 0.5.4 | neutral |
| Fricative | NuVo | −48 to 0 dB | 0 dB |
| LPC Response | TalkBox, NuVo | 0–100 % | 100 % |
| LPC Smoothing | TalkBox, NuVo | 0–100 % | 0 % |

TalkBox applies the six envelope controls to its own half-rate LPC model.
Frequencies are mapped to its true analysis rate.

### LPC Response

The existing analysis fits a new LPC model for every frame (about 33 ms, with
50 % overlap). Below 100 %, each frame's spectral shape (its autocorrelation
divided by its energy) is blended with a running average of earlier frames
before Durbin solves it. At 0 % the time constant is up to 300 ms. Level
still follows every frame.

The effect is that the vocal model adapts more slowly and steadily. Frame
length and latency do not change. A blend of positive-definite
autocorrelations stays positive-definite, so the filter is always stable.

### LPC Smoothing

Previously the coefficients were fixed for the whole frame, and frames were
only overlap-added. Above 0 %, synthesis glides the reflection coefficients
from the previous frame's model to the new one over that fraction of the
frame. Every intermediate set has |k| < 1, so the lattice stays stable.

Smoothing only shapes transitions within a frame. In the tests, after a vowel
change Smoothing at 100 % departs from the default output for about 85 ms,
while Response at 50 % lags by about 300 ms and at 0 % by 600 ms or more.

Neither control changes the Quality/order setting, Formant Width or
Resonance.

## Phase 2: NuWah (experimental)

NuWah is a third engine in which the instrument itself drives a talking vowel
filter. No microphone or sidechain is needed: NuWah processes the main input.

- The mouth moves through **OOH → AH → EEE**, with smooth glides between the
  vowels.
- Each mouth shape is a five-resonance all-pole vowel model. It runs as a
  cascade of resonators (Klatt style) built from trapezoidal state-variable
  filters, so it stays stable and click-free while the mouth moves.
- A lattice like TalkBox's was tried first, but it produced transients when
  its high-Q coefficients moved quickly.
- **Output level** is normalised by the cascade's own gain for the current
  vowel, measured over a pink reference spectrum. Nothing rides the gain
  based on the signal.
- **Classic** profile: TalkBox-style first-difference brightness, a nasal
  resonance near 1 kHz and narrower formants.
- **Natural** profile: broader formants, no brightness tilt and a soft air
  band.
- **Envelope mode:** a 5 ms level stage, then Attack and Release, then the
  detector maps −36 to −12 dBFS onto the sweep. Mouth Position sets the
  resting point, Sweep Range sets how far the envelope moves the mouth, and
  Forward/Reverse sets the direction.
- **Manual mode:** Mouth Position alone sets the vowel. It is automatable and
  MIDI-mappable.
- **Formant Smoothing** (0–200 ms) smooths the mouth movement independently of
  Attack and Release.
- **Latency:** NuWah uses the same 25 ms lookahead, so host PDC never
  changes. The detector reads the live signal, so it leads the audio.
- **Switching** between TalkBox/NuVo and NuWah uses the existing rule: the
  outgoing engine plays on until the incoming one is ready, then a 10 ms
  crossfade.
- **Retro** colouring applies to TalkBox and NuVo only.

The DigiTech Talker NuWah program is the inspiration only. Its algorithm is
unknown, and NuWah has not been compared against the hardware.

### Controls

| Control | Range | Default |
|---|---|---|
| Sensitivity | −24 to +24 dB | 0 dB |
| Attack | 1–200 ms | 10 ms |
| Release | 10–1000 ms | 150 ms |
| Sweep Range | 0–100 % | 100 % |
| Mouth Position | 0–100 % (OOH–AH–EEE) | 0 % |
| Formant Smoothing | 0–200 ms | 20 ms |
| Resonance | 0–100 % | 50 % |
| Formant Size | −6 to +6 st | 0 |
| Wet | 0–100 % | 100 % |
| Dry | 0–100 % | 0 % |
| Manual (Envelope / Manual) | switch | Envelope |
| Reverse (Forward / Reverse) | switch | Forward |
| Natural (Classic / Natural) | switch | Classic |

### Parameters and compatibility

All the new parameters are appended after every earlier ID, with version
hint 4. Sessions and presets saved before 0.6.0 load every new parameter at
its default. The voice mode is saved as "NuWah", and older builds read
unknown modes as TalkBox.
