# Radikal_SAC2K — Ableton Live Remote Script for the Radikal SAC-2K

Reconstruction of the lost custom SAC-2K script (last stable original: v0.1.20). The reconstruction is numbered from v0.1.0 and shares no code with the lost builds.

| Path | What |
|---|---|
| `Radikal_SAC2K/` | The script folder, exactly as it goes into Remote Scripts |
| `releases/` | Installable ZIPs and `SHA256SUMS.txt` |
| `CHANGELOG.md` | What each build changed |
| `REQUIREMENTS_AND_MAPPING.md` | Recovered requirements, mapping table, open questions |
| `tools/build_release.py` | Rebuilds the ZIP and manifest (same source gives the same hash) |
| `tools/smoke_test.py` | Offline load test against a copy of the stock MackieControl script |
| `tools/test_jog_editing.py` | Offline unit tests for the jog, SCRUB and REC logic |
| `Main_Build/BUILD_STATUS.md` | Record of the lost v0.1.20 |

## How it works

`Radikal_SAC2K` imports Ableton's own `MackieControl` script from the Live installation and builds on it. Nothing of Ableton's is copied or modified. The factory MackieControl stays available, and Ableton's fixes come along with Live updates. The cost: it depends on Ableton's internal class names. If a Live update breaks it, Log.txt shows `Radikal_SAC2K: could not import Ableton's stock MackieControl script`.

What differs from stock in the current build (v0.1.2):

| Control | Behaviour |
|---|---|
| Jog | Stock: moves the playhead. While stopped, it also sets the insert marker. |
| FF / REW | Stock. While stopped, the insert marker now follows, so PLAY starts where FF/REW stopped. Unchanged during playback. |
| SHIFT (hold) + jog | Extends or shrinks the time selection by one grid step. Releasing SHIFT keeps it. Works in the Arrangement, or on the clip when in Session view with the Clip view open. |
| SCRUB | Latching toggle with LED. While on, the jog moves the whole loop bracket by 1 beat (Arrangement loop, or the clip loop in Session view with the Clip view open). Loop length, loop on/off and the playhead are untouched. |
| SHIFT + SCRUB | Unassigned |
| REC | Arrangement view: arrangement record. Session view: session record. The LED follows the visible view. |
| STOP, PLAY, mixer, faders, other LEDs | Stock |

Editing a clip shown under the Arrangement still needs a target button, which isn't assigned yet. See `REQUIREMENTS_AND_MAPPING.md`.

Every button press is also written to Log.txt, which is used to map the SAC-2K buttons.

## Install (Windows, Live 13)

1. In Live, open **Settings → Library** and note **Location of User Library**. The default is `C:\Users\<you>\Documents\Ableton\User Library`. Use whatever path that setting shows.
2. Inside that folder, open `Remote Scripts`. Create the folder if it doesn't exist.
3. Delete any existing `Radikal_SAC2K` folder there. Then unzip the release, `Radikal_SAC2K_v0.1.2.zip`. You should end up with `...\User Library\Remote Scripts\Radikal_SAC2K\__init__.py`. Never put it in Live's program folder.
4. Restart Live.
5. Open **Settings → Link, Tempo & MIDI**. In a Control Surface slot, choose **Radikal SAC2K**, and set its Input and Output to the SAC-2K ports.
6. Make sure no other slot uses **MackieControl** on the same SAC-2K ports.

To roll back, delete the `Radikal_SAC2K` folder, unzip the previous ZIP from `releases/` (for example v0.1.0), and restart Live. To return to the factory script, choose **MackieControl** in the slot instead.

## Hardware test checklist (v0.1.2)

Log.txt is at `C:\Users\<you>\AppData\Roaming\Ableton\Live 13.0b28\Preferences\Log.txt` (the folder name follows your Live version).

Do these steps in Arrangement view unless a step says otherwise.

1. **Load:** Log.txt contains `Radikal_SAC2K: v0.1.2 loaded`.
2. **FF / REW:**
   - Stopped: tap and hold FF, then press PLAY. Playback must start where the playhead went, and the insert line must sit on the green marker. Repeat with REW, including back to bar 1.
   - Playing: FF/REW behave as before.
   - Both cases: movement stops the moment you let go.
3. **Normal jog:**
   - It moves the playhead both ways.
   - While stopped, jog to a spot and press PLAY: playback starts where you jogged.
4. **SHIFT + jog:**
   - Click a spot in the Arrangement, hold SHIFT and turn right, then left: the selection grows, then shrinks.
   - Note how far one click moves at two zoom levels. The step follows the grid, so it is not a fixed beat.
   - Release SHIFT: the selection stays.
   - Jog without SHIFT: the playhead and insert point move.
5. **SCRUB + jog:**
   - Press SCRUB: the LED goes on.
   - Turn the jog: the loop bracket moves 1 beat per click and keeps its length. Loop on/off is unchanged, and the playhead doesn't jump.
   - Try it with the loop both on and off, and while playing.
   - Press SCRUB again: the LED goes off, and the jog moves the playhead again.
6. **SHIFT + SCRUB:** hold SHIFT and press SCRUB: nothing should happen.
7. **REC:**
   - In Arrangement view, it toggles arrangement record, and the LED follows.
   - Switch to Session view (Tab): the LED now shows session record, and REC toggles session record.
8. **Mixer (stock):** faders, motors, MUTE, SOLO, ARM, SELECT, banking and V-Pots work as in v0.1.0.
9. **Clip (Session view):** open a MIDI clip in the Clip view.
   - SCRUB + jog moves the clip loop 1 beat and keeps its length.
   - SHIFT + jog changes the clip selection. This is unverified, so report what happens.
   - With an unwarped audio clip, nothing should move.
10. **Reconnect:** switch the Control Surface slot to None and back. The SCRUB and REC LEDs go off, then come back correctly, with no errors in Log.txt.

If SHIFT, SCRUB or REC does nothing, the SAC-2K probably sends a different note for that button. Send Log.txt from pressing it, and only the note number at the top of `Radikal_SAC2K.py` needs to change.

## Building a release

```bash
python3 tools/build_release.py
```

Run the unit tests:

```bash
python3 tools/test_jog_editing.py
```

Run the smoke test against the `MIDI Remote Scripts` folder of any Live install, or any other copy of the stock MackieControl script:

```bash
python3 tools/smoke_test.py "/path/to/MIDI Remote Scripts"
```
