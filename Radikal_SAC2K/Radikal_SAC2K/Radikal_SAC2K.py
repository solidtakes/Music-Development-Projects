# Radikal_SAC2K v0.1.2 - jog editing, FF/REW insert-marker sync.
#
# Built on Ableton's own MackieControl script (imported, never copied). Only
# the items below differ from stock. STOP, PLAY, the normal jog, the mixer,
# faders and every other LED are stock.
#
#   FF / REW          stock press, repeat and release. While the transport is
#                     stopped, the insert marker (song.start_time) is moved to
#                     the new play position after every FF/REW step, so PLAY
#                     starts where FF/REW left it. This is the rule stock jog
#                     already uses (ableton.v2.base.move_current_song_time).
#
#   Normal jog        stock: moves the playhead; while stopped it also sets
#                     the insert marker (song.start_time).
#   SHIFT held + jog  extends or shrinks the highlighted time selection:
#                     Application.View.scroll_view(2 left / 3 right, view, True).
#                     The step follows the editor's grid. Releasing SHIFT keeps
#                     the selection.
#   SCRUB (latching)  jog moves the whole loop bracket by one beat.
#                     Arrangement: song.loop_start, with loop_length restored.
#                     Clip: clip.position (keeps loop length). Audio clips must
#                     already be warped; Warp is never switched on.
#   SHIFT + SCRUB     unassigned (does nothing).
#   REC               Arrangement view: song.record_mode.
#                     Session view: song.session_record.
#
# Editing target. Live cannot report reliably which editor has keyboard focus,
# so the target follows what Live does report reliably, the main view:
#   Session view   -> the clip in the Clip view, when the Clip view is open
#   Arrangement    -> the Arrangement, unless EDIT_TARGET_TOGGLE_NOTE (not
#                     assigned yet) has switched it to the clip shown below it.
#
# Dependency: MackieControl.MackieControl.MackieControl from Live's built-in
# "MIDI Remote Scripts" folder. That is an unpublished, internal Ableton API; if
# a Live update renames it, this import fails and Live's Log.txt says so.
from __future__ import absolute_import, print_function, unicode_literals

import Live
from ableton.v2.base import liveobj_valid

try:
    from MackieControl.MackieControl import MackieControl
except ImportError:
    print("Radikal_SAC2K: could not import Ableton's stock MackieControl script. "
          "This Live version may have renamed or removed it.")
    raise

SCRIPT_VERSION = "0.1.2"

# True: every button press/release and unexpected CC that reaches this script is
# written to Live's Log.txt, so the physical SAC-2K buttons can be mapped from a
# single test session. Logging does not change what the buttons do.
LOG_INCOMING_BUTTONS = True

# SAC-2K buttons, as MIDI channel 1 note numbers. These are the standard Mackie
# notes. If the button log shows the SAC-2K sends something else, change them here.
SHIFT_NOTE = 70
SCRUB_NOTE = 101
RECORD_NOTE = 95

# Note of the button that switches the Arrangement-view editing target between
# the Arrangement and the clip shown below it. None = not assigned. Awaiting
# owner approval. (Session view always targets the clip.)
EDIT_TARGET_TOGGLE_NOTE = None

# Loop bracket step for SCRUB + jog, in beats (quarter notes).
LOOP_STEP_BEATS = 1.0

TARGET_ARRANGEMENT = "Arrangement"
TARGET_CLIP = "Clip"

_STOCK_SHIFT_NOTE = 70
_FF_REW_NOTES = (91, 92)  # stock Mackie REW / FF; stock keeps handling them
_JOG_CC = 60
_VPOT_CCS = range(16, 24)
_NOTE_OFF = 0x80
_NOTE_ON = 0x90
_CC = 0xB0
_LED_OFF = 0
_LED_ON = 127
_NAV = Live.Application.Application.View.NavDirection  # left == 2, right == 3


class Radikal_SAC2K(MackieControl):

    def __init__(self, c_instance):
        # Set before the stock constructor runs: it already sends LEDs through
        # send_midi below.
        self._shift_held = False
        self._scrub_latched = False
        self._edit_target = TARGET_ARRANGEMENT
        self._disconnecting = False
        self._last_refused_clip = None
        self._held_ff_rew = set()
        MackieControl.__init__(self, c_instance)
        song = self.song()
        song.add_record_mode_listener(self._update_record_led)
        song.add_session_record_listener(self._update_record_led)
        self.application().view.add_is_view_visible_listener("Session", self._on_main_view_changed)
        self._update_record_led()
        self._update_scrub_led()
        print("Radikal_SAC2K: v%s loaded (stock MackieControl + jog editing + FF/REW marker sync)" % SCRIPT_VERSION)

    def disconnect(self):
        print("Radikal_SAC2K: v%s disconnecting" % SCRIPT_VERSION)
        self._disconnecting = True
        song = self.song()
        song.remove_record_mode_listener(self._update_record_led)
        song.remove_session_record_listener(self._update_record_led)
        self.application().view.remove_is_view_visible_listener("Session", self._on_main_view_changed)
        for note in (SCRUB_NOTE, RECORD_NOTE):
            MackieControl.send_midi(self, (_NOTE_ON, note, _LED_OFF))
        MackieControl.disconnect(self)

    def refresh_state(self):
        self._shift_held = False
        self._held_ff_rew.clear()
        MackieControl.refresh_state(self)

    def update_display(self):
        MackieControl.update_display(self)  # stock FF/REW hold-repeat runs here
        if self._held_ff_rew:
            self._sync_insert_marker()

    # --- MIDI in -------------------------------------------------------------

    def receive_midi(self, midi_bytes):
        if LOG_INCOMING_BUTTONS:
            _log_button(midi_bytes)
        if len(midi_bytes) == 3:
            kind = midi_bytes[0] & 0xF0
            number, value = midi_bytes[1], midi_bytes[2]
            if kind in (_NOTE_ON, _NOTE_OFF):
                pressed = kind == _NOTE_ON and value > 0
                if self._handle_button(number, pressed):
                    return
                if number in _FF_REW_NOTES:
                    MackieControl.receive_midi(self, midi_bytes)  # stock moves the play position
                    if pressed:
                        self._held_ff_rew.add(number)
                    else:
                        self._held_ff_rew.discard(number)
                    self._sync_insert_marker()
                    return
            elif kind == _CC and number == _JOG_CC:
                if self._handle_jog(value):
                    return
        MackieControl.receive_midi(self, midi_bytes)

    def _sync_insert_marker(self):
        """While stopped, put the insert marker where FF/REW moved the play position."""
        song = self.song()
        if not song.is_playing and song.start_time != song.current_song_time:
            song.start_time = song.current_song_time

    def _handle_button(self, note, pressed):
        """Returns True when the button is handled here and kept from stock."""
        if note == SHIFT_NOTE:
            self._shift_held = pressed
            # Stock still gets its own SHIFT note, so SHIFT+PLAY etc. stay stock.
            return SHIFT_NOTE != _STOCK_SHIFT_NOTE
        if note == SCRUB_NOTE:
            if pressed and not self._shift_held:
                self._scrub_latched = not self._scrub_latched
                self._update_scrub_led()
            return True
        if note == RECORD_NOTE:
            if pressed:
                self._toggle_record()
            return True
        if EDIT_TARGET_TOGGLE_NOTE is not None and note == EDIT_TARGET_TOGGLE_NOTE:
            if pressed:
                self._edit_target = TARGET_CLIP if self._edit_target == TARGET_ARRANGEMENT else TARGET_ARRANGEMENT
                print("Radikal_SAC2K: Arrangement-view editing target = %s" % self._edit_target)
            return True
        return False

    def _handle_jog(self, value):
        """Returns True when the jog step is handled here and kept from stock."""
        if value in (0, 64) or self.control_is_pressed():
            return False  # CTRL + jog = stock tempo control
        forward = value < 64
        if not (self._shift_held or self._scrub_latched):
            return False
        target = self._current_target()
        if target is None:
            # Session view without an open Clip view: nothing to edit.
            # SHIFT + jog falls back to stock; SCRUB + jog does nothing.
            return not self._shift_held
        if self._shift_held:
            self._step_time_selection(target, forward)
        else:
            delta = LOOP_STEP_BEATS if forward else -LOOP_STEP_BEATS
            if target == TARGET_CLIP:
                self._move_clip_loop(delta)
            else:
                self._move_arrangement_loop(delta)
        return True

    def _current_target(self):
        """Arrangement, Clip, or None when there is nothing visible to edit."""
        if self._session_visible():
            view = self.application().view
            clip = self.song().view.detail_clip
            if view.is_view_visible("Detail/Clip") and liveobj_valid(clip):
                return TARGET_CLIP
            return None
        return self._edit_target

    # --- Jog editing ---------------------------------------------------------

    def _step_time_selection(self, target, forward):
        view_name = "Detail/Clip" if target == TARGET_CLIP else "Arranger"
        direction = _NAV.right if forward else _NAV.left
        self.application().view.scroll_view(direction, view_name, True)

    def _move_arrangement_loop(self, delta):
        song = self.song()
        length = song.loop_length
        start = max(0.0, song.loop_start + delta)
        if start == song.loop_start:
            return
        song.loop_start = start
        if song.loop_length != length:
            song.loop_length = length

    def _move_clip_loop(self, delta):
        clip = self.song().view.detail_clip
        if not liveobj_valid(clip):
            return
        if clip.is_audio_clip and not clip.warping:
            if clip != self._last_refused_clip:
                self._last_refused_clip = clip
                print("Radikal_SAC2K: clip '%s' is unwarped audio; loop not moved" % clip.name)
            return
        try:
            if hasattr(clip, "position"):
                clip.position = clip.position + delta
            elif delta > 0:
                clip.loop_end = clip.loop_end + delta
                clip.loop_start = clip.loop_start + delta
            else:
                clip.loop_start = clip.loop_start + delta
                clip.loop_end = clip.loop_end + delta
        except (RuntimeError, ValueError) as error:
            print("Radikal_SAC2K: clip loop not moved: %s" % error)

    # --- REC -----------------------------------------------------------------

    def _toggle_record(self):
        song = self.song()
        if self._session_visible():
            song.session_record = not song.session_record
        else:
            song.record_mode = not song.record_mode

    # --- LEDs owned by this script (SCRUB, REC) --------------------------------

    def send_midi(self, midi_event_bytes):
        # Stock components also write the SCRUB and REC LEDs (from their own
        # state). Rewrite those messages to this script's state, so the LED is
        # always right whichever code sent last.
        if not self._disconnecting and len(midi_event_bytes) == 3 and midi_event_bytes[0] == _NOTE_ON:
            note = midi_event_bytes[1]
            if note == SCRUB_NOTE:
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if self._scrub_latched else _LED_OFF)
            elif note == RECORD_NOTE:
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if self._record_active() else _LED_OFF)
        MackieControl.send_midi(self, midi_event_bytes)

    def _record_active(self):
        song = self.song()
        return song.session_record if self._session_visible() else song.record_mode

    def _update_record_led(self):
        self.send_midi((_NOTE_ON, RECORD_NOTE, _LED_OFF))  # value rewritten in send_midi

    def _update_scrub_led(self):
        self.send_midi((_NOTE_ON, SCRUB_NOTE, _LED_OFF))  # value rewritten in send_midi

    def _on_main_view_changed(self):
        self._update_record_led()
        self._update_scrub_led()

    def _session_visible(self):
        return self.application().view.is_view_visible("Session")


def _log_button(midi_bytes):
    if len(midi_bytes) != 3:
        return
    status, number, value = midi_bytes
    kind = status & 0xF0
    channel = (status & 0x0F) + 1
    if kind in (_NOTE_OFF, _NOTE_ON):
        state = "press" if kind == _NOTE_ON and value > 0 else "release"
        print("Radikal_SAC2K: IN note %d (0x%02X) ch%d %s" % (number, number, channel, state))
    elif kind == _CC and number != _JOG_CC and number not in _VPOT_CCS:
        print("Radikal_SAC2K: IN cc %d (0x%02X) ch%d value %d" % (number, number, channel, value))
