# Radikal v0.1.3: physical locator/punch mapping; tested jog gestures.
from __future__ import absolute_import, print_function, unicode_literals

import Live
from ableton.v2.base import liveobj_valid

try:
    from MackieControl.MackieControl import MackieControl
except ImportError:
    print("Radikal_SAC2K: could not import Ableton's stock MackieControl script. "
          "This Live version may have renamed or removed it.")
    raise

SCRIPT_VERSION = "0.1.6"
MODE_NOTES = (40, 41, 42, 43, 44, 45)
SEND_NOTE = 41
REW_NOTE = 91
FF_NOTE = 92
VPOT_SENSITIVITY_MULTIPLIER = 10.0

# True: every button press/release and unexpected CC that reaches this script is
# written to Live's Log.txt, so the physical SAC-2K buttons can be mapped from a
# single test session. Logging does not change what the buttons do.
LOG_INCOMING_BUTTONS = True

# SAC-2K buttons, as MIDI channel 1 note numbers. These are the standard Mackie
# notes. If the button log shows the SAC-2K sends something else, change them here.
SHIFT_NOTE = 70
SCRUB_NOTE = 101
LOOP_NOTE = 86
FROM_NOTE = 85
STORE_NOTE = 84
TO_NOTE = 87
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
        self._loop_held = False
        self._loop_used = False
        self._focus_listening = False
        self._marker_held = set()
        self._marker_flash_ticks = 0
        self._nav_flash = {FROM_NOTE: 0, TO_NOTE: 0}
        self._resize_held = set()
        self._mode_held = set()
        self._mixer_mode = 40
        self._mode_led_cache = None
        self._send_held = False
        self._send_index = 0
        self._send_controller = None
        self._send_originals = []
        self._scrub_down = False
        self._capture_held = False
        self._capture_ticks = 0
        self._marker_led_cache = None
        self._edit_target = TARGET_ARRANGEMENT
        self._disconnecting = False
        self._last_refused_clip = None
        self._held_ff_rew = set()
        MackieControl.__init__(self, c_instance)
        self._install_send_mapping()
        song = self.song()
        song.add_record_mode_listener(self._update_record_led)
        song.add_session_record_listener(self._update_record_led)
        self.application().view.add_is_view_visible_listener("Session", self._on_main_view_changed)
        self._update_record_led()
        self._update_scrub_led()
        self._update_marker_leds()
        print("Radikal_SAC2K: v%s loaded (stock MackieControl + jog editing + FF/REW marker sync)" % SCRIPT_VERSION)

    def disconnect(self):
        print("Radikal_SAC2K: v%s disconnecting" % SCRIPT_VERSION)
        self._disconnecting = True
        for name, original in self._send_originals:
            setattr(self._send_controller, name, original)
        self._send_originals = []
        self._loop_held = False
        self._loop_used = False
        if self._focus_listening:
            self.application().view.remove_view_focus_changed_listener(self._focus_changed)
        song = self.song()
        song.remove_record_mode_listener(self._update_record_led)
        song.remove_session_record_listener(self._update_record_led)
        self.application().view.remove_is_view_visible_listener("Session", self._on_main_view_changed)
        for note in (SCRUB_NOTE, RECORD_NOTE, FROM_NOTE, STORE_NOTE, TO_NOTE, LOOP_NOTE):
            MackieControl.send_midi(self, (_NOTE_ON, note, _LED_OFF))
        MackieControl.disconnect(self)

    def build_midi_map(self, midi_map_handle):
        # Preserve the stock mapping and ring feedback. Apply the optional
        # native sensitivity argument only to continuous channel-1 V-Pots.
        midi_map = Live.MidiMap
        name = "map_midi_cc_with_feedback_map"
        original = getattr(midi_map, name)
        counts = [0, 0]
        def accelerated(*args, **kwargs):
            if (self._mixer_mode == 41 and len(args) in (7,8) and args[0] == midi_map_handle
                    and args[2] == 0 and args[3] in _VPOT_CCS and not kwargs):
                strips = getattr(self, "_MackieControl__channel_strips", ())
                index = args[3]-16
                if index < len(strips):
                    track = strips[index].assigned_track()
                    sends = track.mixer_device.sends if liveobj_valid(track) else ()
                    selected_sends = self.song().view.selected_track.mixer_device.sends
                    if args[1] in selected_sends or args[1] in sends:
                        if self._send_index < len(sends):
                            args = (args[0], sends[self._send_index]) + args[2:]
                        else:
                            return None
            if (len(args) in (7, 8) and args[0] == midi_map_handle
                    and args[2] == 0 and args[3] in _VPOT_CCS
                    and args[4] == midi_map.MapMode.relative_signed_bit
                    and not kwargs and not getattr(args[1], "is_quantized", False)):
                sensitivity = (args[7] if len(args) == 8 else 1.0) * (1.0 if self._shift_held else VPOT_SENSITIVITY_MULTIPLIER)
                try:
                    result = original(*(args[:7] + (sensitivity,)))
                except (TypeError, ValueError, RuntimeError):
                    counts[1] += 1
                    return original(*args, **kwargs)
                counts[0] += 1
                return result
            return original(*args, **kwargs)
        try:
            setattr(midi_map, name, accelerated)
        except (AttributeError, TypeError, RuntimeError) as error:
            print("Radikal VPOT: override unavailable; stock mapping: %s" % error)
            return MackieControl.build_midi_map(self, midi_map_handle)
        try:
            return MackieControl.build_midi_map(self, midi_map_handle)
        finally:
            setattr(midi_map, name, original)
            print("Radikal VPOT: x%s mapped=%d fallback=%d" % (
                VPOT_SENSITIVITY_MULTIPLIER, counts[0], counts[1]))

    def refresh_state(self):
        self._shift_held = False
        self._loop_held = False
        self._loop_used = False
        self._held_ff_rew.clear()
        self._resize_held.clear()
        self._mode_held.clear()
        self._mode_led_cache = None
        self._send_held = False
        self._scrub_down = False
        self._capture_held = False
        self.request_rebuild_midi_map()
        self._marker_held.clear()
        self._marker_led_cache = None
        MackieControl.refresh_state(self)
        self._update_marker_leds()

    def update_display(self):
        MackieControl.update_display(self)  # stock FF/REW hold-repeat runs here
        if self._held_ff_rew:
            self._sync_insert_marker()
        if self._marker_flash_ticks > 0:
            self._marker_flash_ticks -= 1
        for note in self._nav_flash:
            self._nav_flash[note] = max(0, self._nav_flash[note] - 1)
        if self._capture_held:
            self._capture_ticks += 1
        self._update_marker_leds()
        self._update_mode_leds()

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
            if self._shift_held != pressed:
                self._shift_held = pressed
                self.request_rebuild_midi_map()
            # Stock still gets its own SHIFT note, so SHIFT+PLAY etc. stay stock.
            return SHIFT_NOTE != _STOCK_SHIFT_NOTE
        if note in _FF_REW_NOTES:
            if note in self._resize_held:
                if not pressed:
                    self._resize_held.discard(note)
                return True
            if pressed and self._loop_held and note not in self._held_ff_rew:
                self._resize_held.add(note)
                self._loop_used = True
                if not self._shift_held:
                    self._resize_loop(note == FF_NOTE)
                return True
        if note in (40, 41, 42, 43, 44):
            if not pressed:
                self._mode_held.discard(note)
                return True
            if note in self._mode_held:
                return True
            self._mode_held.add(note)
            previous = self._mixer_mode
            self._mixer_mode = note
            if note == 41:
                count = len(self.song().return_tracks)
                self._send_index = (self._send_index+1)%count if previous == 41 and count else 0
            # Stock notes: IO=40, SEND=41, PAN=42, PLUGINS=43.
            target = {40:42, 41:41, 42:40, 43:41, 44:43}[note]
            MackieControl.receive_midi(self, (_NOTE_ON, target, 127))
            MackieControl.receive_midi(self, (_NOTE_ON, target, 0))
            self.request_rebuild_midi_map()
            self._mode_led_cache = None
            self._update_mode_leds()
            print("Radikal MODE: physical=%d stock=%d send=%d" % (note,target,self._send_index))
            return True
        if note in (FROM_NOTE, STORE_NOTE, TO_NOTE):
            if not pressed:
                self._marker_held.discard(note)
                if note == STORE_NOTE and self._capture_held:
                    self._capture_held = False
                    self._capture(self._capture_ticks >= 6)
                return True
            if note in self._marker_held:
                return True
            self._marker_held.add(note)
            song = self.song()
            if note == FROM_NOTE:
                if self._shift_held:
                    song.punch_in = not song.punch_in
                elif song.can_jump_to_prev_cue:
                    song.jump_to_prev_cue()
                    self._nav_flash[FROM_NOTE] = 5
                    self._sync_insert_marker()
            elif note == TO_NOTE:
                if self._shift_held:
                    song.punch_out = not song.punch_out
                elif song.can_jump_to_next_cue:
                    song.jump_to_next_cue()
                    self._nav_flash[TO_NOTE] = 5
                    self._sync_insert_marker()
            elif self._shift_held:
                self._capture_held = True
                self._capture_ticks = 0
            else:
                song.set_or_delete_cue()
            self._update_marker_leds()
            return True
        if note == LOOP_NOTE:
            if pressed:
                if not self._loop_held:
                    self._loop_held = True
                    self._loop_used = False
                    if self._shift_held:
                        self._loop_used = True
                        self._loop_selection()
            elif self._loop_held:
                used = self._loop_used
                self._loop_held = False
                self._loop_used = False
                if not used:
                    song = self.song()
                    song.loop = not song.loop
                    self._update_marker_leds()
            return True
        if note == SCRUB_NOTE:
            if pressed and not self._scrub_down and not self._shift_held:
                self._scrub_latched = not self._scrub_latched
                self._update_scrub_led()
            self._scrub_down = pressed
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
        if value in (0, 64):
            return False
        forward = value < 64
        if self._loop_held:
            self._loop_used = True
            if self._shift_held or self.control_is_pressed():
                return True
            song = self.song()
            bar = 4.0 * song.signature_numerator / song.signature_denominator
            self._move_arrangement_loop(bar if forward else -bar)
            return True
        if self.control_is_pressed():
            return False
        if self._shift_held:
            direction = _NAV.right if forward else _NAV.left
            # This exact empty-target modified scroll worked in the owner's v0.1.2 test.
            self.application().view.scroll_view(direction, "", True)
            return True
        if self._scrub_latched:
            self._select_track(forward)
            return True
        return False


    def _install_send_mapping(self):
        # Instance-local overrides, retaining stock strip assignments and feedback.
        controller = getattr(self, "_MackieControl__channel_strip_controller", None)
        prefix = "_ChannelStripController__"
        names = ("send_parameter", "can_switch_to_prev_page", "can_switch_to_next_page",
                 "switch_to_prev_page", "switch_to_next_page", "update_assignment_display")
        if controller is None or not all(callable(getattr(controller, prefix+n, None)) for n in names):
            print("Radikal SEND: stock controller layout not recognized; unchanged")
            return
        from MackieControl.consts import CSM_SENDS, g7_seg_led_conv_table
        originals = {n: getattr(controller, prefix+n) for n in names}
        def active():
            return controller.assignment_mode() == CSM_SENDS and self._mixer_mode == 41
        def count():
            return len(self.song().return_tracks)
        def parameter(strip_index, stack_index):
            if not active():
                return originals["send_parameter"](strip_index, stack_index)
            strips = getattr(controller, prefix+"channel_strips")
            index = strip_index + stack_index
            if not 0 <= index < len(strips):
                return (None, None)
            track = strips[index].assigned_track()
            if not liveobj_valid(track):
                return (None, None)
            sends = track.mixer_device.sends
            if count():
                self._send_index = min(self._send_index, count()-1)
            if 0 <= self._send_index < len(sends):
                p = sends[self._send_index]
                return (p, p.name)
            return (None, None)
        def prev():
            return self._send_index > 0 if active() else originals["can_switch_to_prev_page"]()
        def next_():
            return self._send_index+1 < count() if active() else originals["can_switch_to_next_page"]()
        def page(direction):
            if not active():
                return originals["switch_to_next_page" if direction > 0 else "switch_to_prev_page"]()
            self._send_index = max(0, min(max(0,count()-1), self._send_index+direction))
            controller.handle_assignment_switch_ids(SEND_NOTE, 127)
        def display():
            if not active():
                return originals["update_assignment_display"]()
            letter = chr(65+self._send_index) if self._send_index < 26 else " "
            self.send_midi((_CC, 75, g7_seg_led_conv_table["S"]))
            self.send_midi((_CC, 74, g7_seg_led_conv_table[letter]))
        patches = dict(send_parameter=parameter, can_switch_to_prev_page=prev,
                       can_switch_to_next_page=next_, switch_to_prev_page=lambda: page(-1),
                       switch_to_next_page=lambda: page(1), update_assignment_display=display)
        try:
            for name, fn in patches.items():
                setattr(controller, prefix+name, fn)
                self._send_originals.append((prefix+name, originals[name]))
        except (AttributeError, TypeError) as error:
            for name, original in self._send_originals:
                setattr(controller, name, original)
            self._send_originals = []
            print("Radikal SEND: override unavailable: %s" % error)
            return
        self._send_controller = controller
        print("Radikal SEND: per-strip mapping installed")

    def _select_track(self, forward):
        song = self.song()
        tracks = list(song.visible_tracks) + list(song.return_tracks)
        if not tracks:
            return
        current = song.view.selected_track
        if current not in tracks:
            if current == song.master_track and not forward:
                song.view.selected_track = tracks[-1]
            return
        index = tracks.index(current)
        target = max(0, min(len(tracks)-1, index+(1 if forward else -1)))
        song.view.selected_track = tracks[target]
        controller = self._send_controller
        if controller is not None:
            prefix = "_ChannelStripController__"
            returns = target >= len(song.visible_tracks)
            if getattr(controller, prefix+"view_returns") != returns:
                getattr(controller, prefix+"toggle_view_returns")()
            local = target-len(song.visible_tracks) if returns else target
            offset = getattr(controller, prefix+"strip_offset")()
            width = len(getattr(controller, prefix+"channel_strips"))
            if local < offset or local >= offset+width:
                getattr(controller, prefix+"set_channel_offset")((local//width)*width)

    def _resize_loop(self, grow):
        song = self.song()
        bar = 4.0*song.signature_numerator/song.signature_denominator
        length = song.loop_length
        if grow:
            song.loop_length = length+bar
        elif length > bar:
            song.loop_length = max(bar, length-bar)

    def _capture(self, automation):
        song = self.song()
        method = getattr(song, "capture_automation" if automation else "capture_midi", None)
        if not callable(method):
            print("Radikal Capture: requested API unavailable")
            return
        try:
            if not automation and not getattr(song, "can_capture_midi", True):
                return
            method()
            self._marker_flash_ticks = 5
        except (RuntimeError, TypeError, ValueError) as error:
            print("Radikal Capture: %s" % error)

    def _loop_selection(self):
        song = self.song()
        clip = song.view.detail_clip
        if not liveobj_valid(clip):
            print("Radikal Loop: no selected clip; time selection API unavailable")
            return
        try:
            if self._session_visible():
                if clip.is_audio_clip and not clip.warping:
                    print("Radikal Loop: unwarped audio not changed")
                    return
                clip.looping = True
            elif getattr(clip, "is_arrangement_clip", False):
                # No confirmed Arrangement range getter. Do not infer a range
                # from the playhead or clip playback markers.
                start = getattr(clip, "start_time", None)
                end = getattr(clip, "end_time", None)
                if start is not None and end is not None and end > start:
                    song.loop_start = start
                    song.loop_length = end-start
                    song.loop = True
                else:
                    print("Radikal Loop: clip arrangement bounds unavailable")
            else:
                print("Radikal Loop: arrangement time selection unavailable")
        except (RuntimeError, ValueError, TypeError) as error:
            print("Radikal Loop: %s" % error)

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
            if note in (40, 41, 42, 43, 44):
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if note == self._mixer_mode else _LED_OFF)
            elif note == SCRUB_NOTE:
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if self._scrub_latched else _LED_OFF)
            elif note == RECORD_NOTE:
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if self._record_active() else _LED_OFF)
            elif note in (FROM_NOTE, STORE_NOTE, TO_NOTE, LOOP_NOTE):
                midi_event_bytes = (_NOTE_ON, note, _LED_ON if self._marker_led_state(note) else _LED_OFF)
        MackieControl.send_midi(self, midi_event_bytes)

    def _marker_led_state(self, note):
        song = self.song()
        if note == FROM_NOTE:
            return song.punch_in if self._shift_held else song.can_jump_to_prev_cue
        if note == TO_NOTE:
            return song.punch_out if self._shift_held else song.can_jump_to_next_cue
        if note == LOOP_NOTE:
            return song.loop
        position = song.current_song_time if song.is_playing else song.start_time
        return any(abs(cue.time-position) < 0.00001 for cue in song.cue_points)

    def _update_marker_leds(self):
        # Read actual Live state each stock display tick; send only changes.
        states = tuple(self._marker_led_state(n) for n in (FROM_NOTE, STORE_NOTE, TO_NOTE, LOOP_NOTE))
        if states != self._marker_led_cache:
            self._marker_led_cache = states
            for note, state in zip((FROM_NOTE, STORE_NOTE, TO_NOTE, LOOP_NOTE), states):
                self.send_midi((_NOTE_ON, note, _LED_ON if state else _LED_OFF))
                # Stock Mackie LED address; physical SAC-2K routing still needs verification.

    def _update_mode_leds(self):
        if self._mode_led_cache != self._mixer_mode:
            self._mode_led_cache = self._mixer_mode
            for note in (40, 41, 42, 43, 44):
                self.send_midi((_NOTE_ON, note, _LED_ON if note == self._mixer_mode else _LED_OFF))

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
