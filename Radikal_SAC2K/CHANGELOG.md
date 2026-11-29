# Changelog — Radikal_SAC2K reconstruction

Numbering restarts at v0.1.0. These are reconstruction builds, not the lost originals (v0.1.20 stable, v0.1.21–v0.1.28 experimental).

## v0.1.1 — 2026-11-29 — jog editing (not hardware tested)

Built on v0.1.0. Only the items below differ from stock. FF, REW, STOP, PLAY, the normal jog, the mixer, faders and every other LED are unchanged. The button log is still on.

- **SHIFT held + jog**: extends or shrinks the time selection with `Application.View.scroll_view(2 left / 3 right, 'Arranger', True)`, using the MF BentoBox method.
  - One call per jog message. The step size follows the Arrangement grid; a fixed one-beat step isn't available through this call.
  - Releasing SHIFT keeps the selection.
  - In Session view, SHIFT + jog stays stock (scrolls scenes).
- **SCRUB**: now a latching toggle in every view, owned by this script, with its LED following the latch.
  - While latched, the jog moves the loop bracket by 1 beat through `song.loop_start`, with `loop_length` restored if Live changed it.
  - It never goes below 0. Loop on/off and the playhead are left alone.
  - **Removed stock behaviour:** SCRUB no longer launches the selected scene in Session view, and OPTION+SCRUB no longer stops all clips.
- **SHIFT + SCRUB**: does nothing (unassigned). If SHIFT is held while SCRUB is latched, the jog follows SHIFT.
- **CTRL + jog**: still stock tempo control, even with SCRUB latched.
- **REC**: Arrangement view toggles `song.record_mode`; Session view toggles `song.session_record`, using the MF BentoBox method. The LED follows whichever one applies to the visible view.
- **Clip editing** (built, but not reachable until a button is approved):
  - SCRUB + jog moves the loop of the clip in the Clip view through `clip.position`, keeping loop length and looping state.
  - SHIFT + jog calls `scroll_view(..., 'Detail/Clip', True)`; this is unverified.
  - Unwarped audio clips are skipped, and Warp is never switched on.
  - The target is switched explicitly by `EDIT_TARGET_TOGGLE_NOTE` (None = Arrangement only).
- `SHIFT_NOTE`, `SCRUB_NOTE` and `RECORD_NOTE` can be set at the top of `Radikal_SAC2K.py` if the button log shows the SAC-2K uses other notes.
- Checks run:
  - `tools/test_jog_editing.py`: 14 offline unit tests against a fake stock base class, all passing.
  - Python compile, ZIP integrity test, reproducible ZIP hash.
- Not run: Live loading, hardware.

## v0.1.0 — 2026-11-29 — stock reconstruction baseline (not hardware tested)

- New script folder `Radikal_SAC2K` (Live shows it as "Radikal SAC2K"). It builds on Ableton's installed MackieControl script, imported rather than copied.
- Behaviour is identical to stock Mackie Control, covering transport, mixer, V-Pots, display and LEDs.
- Added a button log: every incoming button press and release, plus any CC other than the jog wheel and V-Pots, goes to Log.txt so the SAC-2K mapping can be captured. Set `LOG_INCOMING_BUTTONS = False` in `Radikal_SAC2K.py` to turn it off.
- Load and disconnect lines in Log.txt give the version.
- ZIP: `releases/Radikal_SAC2K_v0.1.0.zip`, SHA-256 in `releases/SHA256SUMS.txt`.
- Checks run: Python compile, ZIP integrity test, reproducible ZIP hash. Not run: `tools/smoke_test.py` (blocked in the build environment), Live loading, hardware.
