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
| `Main_Build/BUILD_STATUS.md` | Record of the lost v0.1.20 |

## How it works

`Radikal_SAC2K` imports Ableton's own `MackieControl` script from the Live installation and builds on it. Nothing of Ableton's is copied or modified. The factory MackieControl stays available, and Ableton's fixes come along with Live updates. The cost: it depends on Ableton's internal class names. If a Live update breaks it, Log.txt shows `Radikal_SAC2K: could not import Ableton's stock MackieControl script`.

v0.1.0 behaves exactly like stock Mackie Control. It also writes every button press to Log.txt, which is used to map the SAC-2K buttons.

## Install (Windows, Live 13)

1. In Live, open **Settings → Library** and note **Location of User Library**. The default is `C:\Users\<you>\Documents\Ableton\User Library`. Use whatever path that setting shows.
2. Inside that folder, open `Remote Scripts`. Create the folder if it doesn't exist.
3. Unzip `Radikal_SAC2K_v0.1.0.zip` there. You should end up with `...\User Library\Remote Scripts\Radikal_SAC2K\__init__.py`. Remove any older `Radikal_SAC2K` folder first. Never put it in Live's program folder.
4. Restart Live.
5. Open **Settings → Link, Tempo & MIDI**. In a Control Surface slot, choose **Radikal SAC2K**, and set its Input and Output to the SAC-2K ports.
6. Make sure no other slot uses **MackieControl** on the same SAC-2K ports.

To roll back, delete the `Radikal_SAC2K` folder and choose **MackieControl** in the slot instead.

## Hardware test checklist (v0.1.0)

Log.txt is at `C:\Users\<you>\AppData\Roaming\Ableton\Live 13.0b27\Preferences\Log.txt` (the folder name follows your Live version).

1. **Load:** Log.txt contains `Radikal_SAC2K: v0.1.0 loaded`, and the SAC-2K display shows track names.
2. **Transport:** PLAY, STOP and REC work. Hold FF and REW, both stopped and playing: movement must stop the moment you let go, including near bar 1.
3. **Mixer:**
   - Faders 1–8 and master move the tracks, and the motors follow when you move the volume with the mouse.
   - MUTE, SOLO, ARM and SELECT work, and their LEDs match Live.
   - Banking works.
   - V-Pots work in pan mode.
4. **SCRUB and jog:** in Arrangement view, SCRUB toggles on and off and its LED follows. The jog moves the playhead both ways.
5. **Button map (one pass):** close Live, delete Log.txt, then start Live. Press every SAC-2K button once, left to right, top to bottom, and write down the order. Then send that list and Log.txt. Buttons that log nothing send notes the stock script ignores (F1–F16 or non-standard notes).
6. **Reconnect:** switch the Control Surface slot to None and back. No errors should appear in Log.txt.

Expected gaps in v0.1.0: these are stock behaviour, not bugs.

- ARM and SOLO affect one track at a time (Live's exclusive arm/solo preferences apply).
- No SENDS ×20.
- No SHIFT/SCRUB seek.
- The SAC-2K marker buttons are not mapped.

## Building a release

```bash
python3 tools/build_release.py
```

Run the smoke test against the `MIDI Remote Scripts` folder of any Live install, or any other copy of the stock MackieControl script:

```bash
python3 tools/smoke_test.py "/path/to/MIDI Remote Scripts"
```
