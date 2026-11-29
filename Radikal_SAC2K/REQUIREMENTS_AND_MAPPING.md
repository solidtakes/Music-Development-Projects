# Radikal SAC-2K — recovered requirements and mapping

Status: 2026-11-29, updated for v0.1.1 (jog editing). Target environment: Live 13.0b28, Windows. The original v0.1.20 source and ZIP are lost. Everything below comes from repository history, the ChatGPT handoff and Ableton's stock MackieControl script. Nothing here has been checked on the hardware yet.

## Sources used

| Source | What it gave |
|---|---|
| `Main_Build/BUILD_STATUS.md` (main, f286ae5) | v0.1.20 feature list and ZIP SHA-256 |
| `Modded_Mackie_Control/Transport_Research/BUILD_STATUS.md` (main) | How multi-ARM/SOLO behaved, as copied into the fork |
| Branch `codex/radikal-issue4-research-20261110` | Issue #4 research: LEDs, SCRUB, ARM/SOLO and V-Pot risks |
| Branch `codex/mackie-issue5-research-20261110` | Issue #5 research: FF/REW runaway, the CC60 jog wheel, `jump_by` / `start_playing` |
| Branch `research/sac2k-mcu-reference` | Change requests CR-001 and CR-002, manual links, MCU tables (see warning below) |
| Issues #4 and #5 (body text) | Scope of the original research. Comment threads could not be read in this session. |
| Stock Ableton Live 12 MackieControl (decompiled public copy, used for reference only, not stored here) | The real note numbers and behaviour Ableton uses |

No Radikal or Mackie Python source exists on any of the roughly 220 branches.

**Warning:** `research/sac2k-mcu-reference/SAC2K_Mackie_MCU/MIDI_NOTE_MAP.csv` disagrees with Ableton's own script. For example, it gives Play as note 46. Ableton uses 94 for Play, 91–95 for the transport buttons and 84–90 for the marker buttons. Use the stock numbers below.

## What v0.1.20 did (recovered from build notes)

- Stock FF, REW and jog behaviour, left unmodified. None of the experimental v0.1.21–v0.1.28 transport code was included.
- SHIFT or SCRUB as a modifier for a one-bar seek.
- Multi-ARM / multi-SOLO: the first press goes through the stock MCU code. Further presses while that button is held arm or solo more strips. Releases are passed through to the stock code, and no global Live preference is changed.
- Bank-aware strips.
- V-Pot and SENDS ×20. Which encoder modes the ×20 applied to was never written down.
- LED row mapping, modifiers and marker behaviour. The details were never written down.

## Stock behaviour that matters (Live 12 MackieControl, all MIDI channel 1)

- Live forwards these to the script: notes 0–112 except F1–F16 (54–69), CC 60 (jog wheel), the V-Pot CCs and the fader pitch-bend messages. **F1–F16 are not forwarded.** They reach the script only if they are MIDI-mapped in Live, so SAC-2K buttons that send them do nothing under the stock script.
- FF/REW hold uses an internal repeat counter that is cleared on release. Each step calls `song.jump_by(±beats)`.
- SCRUB (note 101):
  - Arrangement view: it is already a latching toggle, and its LED follows the latch.
  - Session view: it launches the selected scene. With OPTION held, it stops all clips.
- Jog wheel (CC 60):
  - Arrangement view: moves the playhead with `move_current_song_time`. Steps are 4× larger while playing and ¼ size with ALT.
  - Session view: scrolls through scenes.
  - With CTRL held: changes tempo.
  - Stock has no mode where the jog moves between tracks.
- PLAY calls `song.start_playing()`, which starts from the insert marker, not from where the jog left the playhead. This is the likely cause of the "jog then Play" mismatch.

## Requirements and build plan

| # | Requirement | Stock already does it? | Build |
|---|---|---|---|
| 1 | PLAY / STOP / REC normal. FF/REW stop on release, with no runaway. | Yes. Never replace this. | v0.1.0 |
| 2 | Mixer: faders, master, motor feedback, select, mute/solo/arm, pan, banking, V-Pots, display | Yes | v0.1.0 |
| 3 | Multiple ARM and multiple SOLO, with release ownership kept per physical button | No | v0.1.2 (moved behind jog editing at the owner's request) |
| 4 | SCRUB latch with LED, in every view | Arrangement view only | v0.1.1 (built) |
| 5 | Jog moves the playhead and sets the insert point while stopped | Yes | v0.1.0 |
| 5a | SHIFT held + jog extends or shrinks the time selection | No | v0.1.1 (built, Arrangement) |
| 5b | SCRUB latched + jog moves the loop bracket 1 beat, keeping its length | No | v0.1.1 (built, Arrangement) |
| 5c | The same editing in the Clip editor, with an explicit target switch | No | v0.1.1 code built; its button awaits owner approval |
| 5d | REC: arrangement record in Arrangement view, session record in Session view | No | v0.1.1 (built) |
| 6 | Jog navigates tracks in a mode still to be defined | No | Later (owner must say which mode) |
| 7 | SHIFT + SCRUB | — | Unassigned by owner decision (the old one-bar seek is not restored) |
| 8 | SENDS ×20, applied only in the modes the owner names | No | v0.1.3 |
| 9 | SAC-2K marker buttons (CR-002, owner-confirmed 2026-11-09) | Partly | v0.1.4 |
| 10 | LEDs match Live. Investigate the Bank 2 flashing while stopped. | Mostly | v0.1.4 |

## Mapping table

Note numbers below are **candidates**, taken from Ableton's stock interpretation of the standard MCU layout. What the SAC-2K actually sends is not captured yet. The v0.1.0 button log (see README) captures it in one session.

| Physical SAC-2K control | Candidate MIDI (ch 1) | Stock Ableton function | Intended custom function | LED feedback | Status |
|---|---|---|---|---|---|
| Strip ARM 1–8 | note 0–7 | Arm track (Live's exclusive-arm preference applies) | Multi-arm while held (v0.1.20) | Track arm state | Unverified |
| Strip SOLO 1–8 | note 8–15 | Solo track | Multi-solo while held (v0.1.20) | Track solo state | Unverified |
| Strip MUTE 1–8 | note 16–23 | Mute track | Stock | Track mute state | Unverified |
| Strip SELECT 1–8 | note 24–31 | Select track | Stock | Selected track | Unverified |
| V-Pot push 1–8 | note 32–39 | Depends on mode (for example, reset pan) | Stock | — | Unverified |
| V-Pot turn 1–8 | CC 16–23, signed relative | Pan / send / plug-in parameter | ×20 in SENDS mode (which modes is unknown) | Ring CC 48–55 | Unverified |
| Faders 1–8 / master | pitch bend ch 1–8 / 9 | Volume | Stock | Motor feedback | Unverified |
| Pan | note 42 (Assign Pan) | Pan mode | Stock | Mode LED | Candidate per 3rd-party map |
| Inserts/Sends | note 41 (Assign Sends)? | Sends mode | Mode for ×20 | Mode LED | Unknown |
| EQs | note 44 (Assign EQ)? | EQ mode | Stock | Mode LED | Unknown |
| Dynamics | note 45 (Assign Dynamic)? | Dynamic mode | Stock | Mode LED | Unknown |
| Snd/Ins 1–4 | F1–F4 (54–57)? | Not forwarded (MIDI-mappable only) | Unknown | — | Unknown |
| Low / LowMid / HiMid / High | F5–F8 (58–61)? | Not forwarded (MIDI-mappable only) | Unknown | — | Unknown |
| 1–8 / 9–16 | note 48 / 49? | Bank one channel left / right | Stock | — | Unknown |
| 17–24 / 25–32 | note 46 / 47? | Bank eight channels left / right | Stock (Bank 2 LED issue) | — | Unknown |
| REW | note 91 | Rewind, repeats while held | Stock | Lit while held | Unverified |
| FF | note 92 | Fast forward, repeats while held | Stock | Lit while held | Unverified |
| STOP | note 93 | Stop | Stock | — | Unverified |
| PLAY | note 94 | Play from the insert marker | Stock | Lit while playing | Unverified |
| REC | note 95 (`RECORD_NOTE`) | Arrangement record | Arrangement view: `record_mode`. Session view: `session_record`. (v0.1.1) | Follows the visible view | Unverified |
| SCRUB | note 101 (`SCRUB_NOTE`) | Latch in Arrangement; launch scene in Session | Latch in every view; while on, jog moves the loop bracket (v0.1.1) | Latch state | Unverified |
| Jog wheel | CC 60 (1–63 clockwise, 65–127 counter-clockwise) | Move playhead / scroll scenes / tempo with CTRL | Stock normally; SHIFT = selection; SCRUB = loop bracket (v0.1.1); track navigation later | — | Unverified |
| SHIFT | note 70? (`SHIFT_NOTE`) | Shift modifier | Momentary: SHIFT + jog = time selection (v0.1.1). SHIFT + SCRUB unassigned. | — | Unknown (CR-002 says it looked inactive) |
| Editing target toggle | not assigned (`EDIT_TARGET_TOGGLE_NOTE`) | — | Switch jog editing between Arrangement and Clip | — | Awaiting owner approval |
| STORE MARKER | unknown (82 Marker? 87–88?) | — | Add a locator at the playhead (CR-002) | — | Unknown |
| FROM | unknown (84?) | 84 = previous locator | Previous locator (CR-002) | — | Unknown |
| TO | unknown (85?) | 85 = next locator | Next locator (CR-002) | — | Unknown |
| RECALL MARKER | unknown (86?) | 86 = loop on/off | Toggle Arrangement loop (CR-002) | Loop state | Unknown |

Anything marked "?" or "unknown" will not be assigned until the button log confirms the note number. CR-001 (pan ×8) was an earlier request. The later ×20 replaced it, so it is not a requirement.

## Jog editing (v0.1.1) — implementation notes

- **Time selection:** `Application.View.scroll_view(direction, 'Arranger', True)`, with 2 = left and 3 = right (`NavDirection.left` / `right`). This is the MF BentoBox method. Each jog message makes one call, and the step is whatever Live's grid gives. The API has no way to request one beat. Hardware check: compare the step at two zoom levels.
- **Arrangement loop bracket:** `song.loop_start += ±1.0` beat, clamped at 0, then `loop_length` is restored if Live changed it. `song.loop` and the playhead are not touched.
- **Clip loop bracket:** `clip.position += ±1.0`. Per the Live Object Model, setting `position` moves the loop and keeps its length. Clips without `position` fall back to moving `loop_start` and `loop_end` in an order that keeps start before end. `looping` is not touched. Audio clips must already be warped; Warp is never switched on. The clip is the one shown in the Clip view (`song.view.detail_clip`).
- **Clip time selection:** `scroll_view(..., 'Detail/Clip', True)`. **Unverified.** Clip cursor navigation and selection are unconfirmed in MF Range Lab.
- **Targeting:** explicit only, because MF Range Lab showed Live's focus interfaces don't reliably tell Arrangement focus from Clip editor focus. The target starts on Arrangement and switches only through `EDIT_TARGET_TOGGLE_NOTE`, which is unassigned until the owner approves a button. A visible Clip view is never taken to mean it has focus.
- **SCRUB and REC LEDs:** stock components still write these LEDs from their own state. `send_midi` rewrites those writes to this script's state, so the LED is right whoever sent last. No stock component is patched.
- **Precedence:** CTRL + jog goes to stock tempo control. Otherwise SHIFT + jog does the time selection, then SCRUB + jog moves the loop, and anything else is the stock jog. In Session view with the Arrangement target, SHIFT + jog is the stock jog (scene scroll).
- **Removed stock behaviour:** SCRUB in Session view no longer launches the selected scene, and OPTION + SCRUB no longer stops all clips.
- **Not built:** range memory, independent control of the selection start, moving the whole selection, SHIFT + SCRUB.

## Regressions to avoid

These are all from v0.1.21–v0.1.28 or from the issue research:

- FF/REW runaway after release.
- Held-note release asymmetry: press and release handled by different code.
- Leftover repeat state.
- The jog and the transport drifting apart.
- Odd movement near bar 1.
- FF misbehaving during playback.
- The insert marker and `current_song_time` disagreeing.
- Bank 2 LEDs flashing.

Rule: until v0.1.2, FF, REW and PLAY stay 100% stock. Later builds add one gesture owner per button: whichever code handles the press also handles the release.

## Open questions for the owner

1. Which SAC-2K button should switch the editing target between Arrangement and Clip?
2. Is losing SCRUB's Session-view scene launch acceptable?
3. Track navigation with the jog: which mode triggers it (SCRUB off? SHIFT held?), and does it select the next track or bank?
4. SENDS ×20: did it apply only in SENDS mode, or to the V-Pots in every mode except pan?
5. Bank 2 flashing: which LEDs flash, and only while stopped?
6. Should ARM/SOLO pressed while a bank change is in progress follow the new bank? The recommended answer is no: the strip you pressed keeps its original track.
