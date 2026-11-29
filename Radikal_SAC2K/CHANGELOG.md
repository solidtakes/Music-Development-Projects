# Changelog — Radikal_SAC2K reconstruction

Numbering restarts at v0.1.0. These are reconstruction builds, not the lost originals (v0.1.20 stable, v0.1.21–v0.1.28 experimental).

## v0.1.0 — 2026-11-29 — stock reconstruction baseline (not hardware tested)

- New script folder `Radikal_SAC2K` (Live shows it as "Radikal SAC2K"). It builds on Ableton's installed MackieControl script, imported rather than copied.
- Behaviour is identical to stock Mackie Control, covering transport, mixer, V-Pots, display and LEDs.
- Added a button log: every incoming button press and release, plus any CC other than the jog wheel and V-Pots, goes to Log.txt so the SAC-2K mapping can be captured. Set `LOG_INCOMING_BUTTONS = False` in `Radikal_SAC2K.py` to turn it off.
- Load and disconnect lines in Log.txt give the version.
- ZIP: `releases/Radikal_SAC2K_v0.1.0.zip`, SHA-256 in `releases/SHA256SUMS.txt`.
- Checks run: Python compile, ZIP integrity test, reproducible ZIP hash. Not run: `tools/smoke_test.py` (blocked in the build environment), Live loading, hardware.
