"""Unit tests for the Radikal_SAC2K jog editing, SCRUB, REC and FF/REW logic.

Runs without Live or Ableton's scripts: a fake MackieControl base class and a
fake Live song stand in for them. It checks this script's own decisions only;
behaviour inside Live and on the SAC-2K still needs the hardware checklist.

Usage: python3 test_jog_editing.py
"""
import os
import sys
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

NAV_LEFT, NAV_RIGHT = 2, 3


class FakeView(object):
    def __init__(self):
        self.session_visible = False
        self.clip_view_visible = False
        self.scrolls = []
        self.listeners = []

    def is_view_visible(self, name):
        if name == "Session":
            return self.session_visible
        if name == "Detail/Clip":
            return self.clip_view_visible
        return not self.session_visible

    def scroll_view(self, direction, view_name, modifier_pressed):
        self.scrolls.append((direction, view_name, modifier_pressed))

    def add_is_view_visible_listener(self, name, callback):
        self.listeners.append(callback)

    def remove_is_view_visible_listener(self, name, callback):
        self.listeners.remove(callback)


class FakeClip(object):
    def __init__(self, audio=False, warping=True):
        self.is_audio_clip = audio
        self.warping = warping
        self.looping = True
        self.loop_start = 4.0
        self.loop_end = 8.0
        self.name = "clip"

    @property
    def position(self):
        return self.loop_start

    @position.setter
    def position(self, value):
        length = self.loop_end - self.loop_start
        self.loop_start = value
        self.loop_end = value + length


class FakeSong(object):
    def __setattr__(self, name, value):
        object.__setattr__(self, name, value)
        if name in ("record_mode", "session_record") and "listeners" in self.__dict__:
            for cb in list(self.listeners):   # Live fires these listeners on change
                cb()

    def __init__(self):
        self.loop = False
        self.loop_start = 8.0
        self.loop_length = 16.0
        self.record_mode = False
        self.session_record = False
        self.current_song_time = 0.0
        self.start_time = 0.0
        self.is_playing = False
        self.view = types.SimpleNamespace(detail_clip=None)
        self.listeners = []

    def add_record_mode_listener(self, cb):
        self.listeners.append(cb)

    def add_session_record_listener(self, cb):
        self.listeners.append(cb)

    def remove_record_mode_listener(self, cb):
        self.listeners.remove(cb)

    def remove_session_record_listener(self, cb):
        self.listeners.remove(cb)


class FakeMackieControl(object):
    """Records what would reach the stock script."""

    def __init__(self, c_instance):
        self.stock_received = []
        self.sent = []
        self.ctrl = False
        self.ff_rew_held = {}
        self.send_midi((0x90, 101, 0))   # stock writes SCRUB / REC LEDs during init
        self.send_midi((0x90, 95, 0))

    def song(self):
        return SONG

    def application(self):
        return APP

    def control_is_pressed(self):
        return self.ctrl

    def receive_midi(self, midi_bytes):
        self.stock_received.append(tuple(midi_bytes))
        status, note, value = midi_bytes
        if status & 0xF0 == 0x90 and note in (91, 92):   # stock FF/REW: jump_by on press, repeat while held
            if value:
                self.ff_rew_held[note] = True
                self._jump(note)
            else:
                self.ff_rew_held.pop(note, None)

    def _jump(self, note):
        SONG.current_song_time = max(0.0, SONG.current_song_time + (4.0 if note == 92 else -4.0))

    def update_display(self):
        for note in list(self.ff_rew_held):
            self._jump(note)

    def send_midi(self, midi_bytes):
        self.sent.append(tuple(midi_bytes))

    def refresh_state(self):
        pass

    def disconnect(self):
        self.send_midi((0x90, 101, 0))
        self.send_midi((0x90, 95, 0))


def install_fakes():
    live = types.ModuleType("Live")
    live.Application = types.SimpleNamespace(Application=types.SimpleNamespace(
        View=types.SimpleNamespace(NavDirection=types.SimpleNamespace(left=NAV_LEFT, right=NAV_RIGHT))))
    sys.modules["Live"] = live
    for name in ("ableton", "ableton.v2"):
        sys.modules[name] = types.ModuleType(name)
    base = types.ModuleType("ableton.v2.base")
    base.liveobj_valid = lambda obj: obj is not None
    sys.modules["ableton.v2.base"] = base
    sys.modules["MackieControl"] = types.ModuleType("MackieControl")
    stock = types.ModuleType("MackieControl.MackieControl")
    stock.MackieControl = FakeMackieControl
    sys.modules["MackieControl.MackieControl"] = stock


SONG = None
APP = None
install_fakes()
import Radikal_SAC2K  # noqa: E402
module = sys.modules["Radikal_SAC2K.Radikal_SAC2K"]  # the package name is shadowed by the class

module.LOG_INCOMING_BUTTONS = False

JOG_CW = (0xB0, 60, 0x01)
JOG_CCW = (0xB0, 60, 0x41)


def press(note):
    return (0x90, note, 0x7F)


def release(note):
    return (0x90, note, 0x00)


class JogEditingTest(unittest.TestCase):

    def setUp(self):
        global SONG, APP
        SONG = FakeSong()
        APP = types.SimpleNamespace(view=FakeView())
        self.script = Radikal_SAC2K.create_instance(object())

    def last_led(self, note):
        return [m[2] for m in self.script.sent if m[:2] == (0x90, note)][-1]

    def test_normal_jog_goes_to_stock(self):
        self.script.receive_midi(JOG_CW)
        self.script.receive_midi(JOG_CCW)
        self.assertEqual(self.script.stock_received, [JOG_CW, JOG_CCW])
        self.assertEqual(APP.view.scrolls, [])

    def test_transport_buttons_go_to_stock(self):
        for note in (91, 92, 93, 94):
            self.script.receive_midi(press(note))
            self.script.receive_midi(release(note))
        self.assertEqual(len(self.script.stock_received), 8)

    def test_shift_jog_steps_arrangement_selection(self):
        self.script.receive_midi(press(70))
        self.script.receive_midi(JOG_CW)
        self.script.receive_midi(JOG_CCW)
        self.script.receive_midi(release(70))
        self.script.receive_midi(JOG_CW)
        self.assertEqual(APP.view.scrolls, [(NAV_RIGHT, "Arranger", True), (NAV_LEFT, "Arranger", True)])
        # SHIFT itself still reaches stock; the jog after release is stock jog.
        self.assertEqual(self.script.stock_received, [press(70), release(70), JOG_CW])

    def test_session_view_without_clip_view(self):
        APP.view.session_visible = True
        SONG.view.detail_clip = FakeClip()
        self.script.receive_midi(press(70))
        self.script.receive_midi(JOG_CW)               # SHIFT + jog: stock scene scroll
        self.assertEqual(APP.view.scrolls, [])
        self.assertIn(JOG_CW, self.script.stock_received)
        self.script.receive_midi(release(70))
        self.script.receive_midi(press(101))
        self.script.receive_midi(JOG_CW)               # SCRUB + jog: nothing to edit
        self.assertEqual((SONG.loop_start, SONG.view.detail_clip.loop_start), (8.0, 4.0))

    def test_session_view_with_clip_view_targets_clip_automatically(self):
        APP.view.session_visible = True
        APP.view.clip_view_visible = True
        clip = FakeClip()
        SONG.view.detail_clip = clip
        self.script.receive_midi(press(101))
        self.script.receive_midi(JOG_CW)
        self.assertEqual((clip.loop_start, clip.loop_end, SONG.loop_start), (5.0, 9.0, 8.0))
        self.script.receive_midi(press(101))           # SCRUB off
        self.script.receive_midi(press(70))
        self.script.receive_midi(JOG_CCW)
        self.assertEqual(APP.view.scrolls, [(NAV_LEFT, "Detail/Clip", True)])

    def test_arrangement_view_ignores_open_clip_view(self):
        APP.view.clip_view_visible = True
        SONG.view.detail_clip = FakeClip()
        self.script.receive_midi(press(101))
        self.script.receive_midi(JOG_CW)
        self.assertEqual((SONG.loop_start, SONG.view.detail_clip.loop_start), (9.0, 4.0))

    def test_ff_rew_moves_insert_marker_when_stopped(self):
        SONG.current_song_time = SONG.start_time = 8.0
        self.script.receive_midi(press(92))
        self.assertEqual((SONG.current_song_time, SONG.start_time), (12.0, 12.0))
        self.script.update_display()                     # stock hold-repeat step
        self.assertEqual((SONG.current_song_time, SONG.start_time), (16.0, 16.0))
        self.script.receive_midi(release(92))
        self.script.update_display()                     # nothing after release
        self.assertEqual((SONG.current_song_time, SONG.start_time), (16.0, 16.0))
        self.script.receive_midi(press(91))
        self.script.receive_midi(release(91))
        self.assertEqual((SONG.current_song_time, SONG.start_time), (12.0, 12.0))
        self.assertEqual([m[1] for m in self.script.stock_received], [92, 92, 91, 91])

    def test_ff_rew_leaves_insert_marker_alone_while_playing(self):
        SONG.is_playing = True
        SONG.current_song_time = SONG.start_time = 8.0
        self.script.receive_midi(press(92))
        self.script.update_display()
        self.script.receive_midi(release(92))
        self.assertEqual((SONG.current_song_time, SONG.start_time), (16.0, 8.0))

    def test_ff_rew_near_bar_one(self):
        SONG.current_song_time = SONG.start_time = 2.0
        self.script.receive_midi(press(91))
        self.script.update_display()
        self.script.receive_midi(release(91))
        self.assertEqual((SONG.current_song_time, SONG.start_time), (0.0, 0.0))

    def test_scrub_latches_and_moves_loop_by_one_beat(self):
        self.script.receive_midi(press(101))
        self.script.receive_midi(release(101))
        self.assertEqual(self.last_led(101), 127)
        self.script.receive_midi(JOG_CW)
        self.script.receive_midi(JOG_CW)
        self.assertEqual((SONG.loop_start, SONG.loop_length, SONG.loop), (10.0, 16.0, False))
        self.script.receive_midi(JOG_CCW)
        self.assertEqual(SONG.loop_start, 9.0)
        self.assertEqual(SONG.current_song_time, 0.0)
        self.script.receive_midi(press(101))
        self.assertEqual(self.last_led(101), 0)
        self.script.receive_midi(JOG_CW)
        self.assertEqual(SONG.loop_start, 9.0)
        self.assertNotIn(press(101), self.script.stock_received)

    def test_loop_does_not_go_below_zero(self):
        SONG.loop_start = 0.5
        self.script.receive_midi(press(101))
        self.script.receive_midi(JOG_CCW)
        self.script.receive_midi(JOG_CCW)
        self.assertEqual(SONG.loop_start, 0.0)

    def test_shift_scrub_is_unassigned(self):
        self.script.receive_midi(press(70))
        self.script.receive_midi(press(101))
        self.script.receive_midi(release(101))
        self.script.receive_midi(release(70))
        self.script.receive_midi(JOG_CW)
        self.assertEqual(SONG.loop_start, 8.0)
        self.assertEqual(self.last_led(101), 0)

    def test_shift_wins_over_scrub_latch(self):
        self.script.receive_midi(press(101))
        self.script.receive_midi(press(70))
        self.script.receive_midi(JOG_CW)
        self.assertEqual(SONG.loop_start, 8.0)
        self.assertEqual(APP.view.scrolls, [(NAV_RIGHT, "Arranger", True)])

    def test_ctrl_jog_stays_stock_tempo(self):
        self.script.receive_midi(press(101))
        self.script.ctrl = True
        self.script.receive_midi(JOG_CW)
        self.assertEqual(SONG.loop_start, 8.0)
        self.assertIn(JOG_CW, self.script.stock_received)

    def test_stock_scrub_led_write_is_corrected(self):
        self.script.receive_midi(press(101))
        self.script.send_midi((0x90, 101, 0))   # e.g. stock refresh after a view change
        self.assertEqual(self.last_led(101), 127)

    def test_record_follows_main_view(self):
        self.script.receive_midi(press(95))
        self.script.receive_midi(release(95))
        self.assertEqual((SONG.record_mode, SONG.session_record), (True, False))
        self.assertEqual(self.last_led(95), 127)
        APP.view.session_visible = True
        for cb in APP.view.listeners:
            cb()
        self.assertEqual(self.last_led(95), 0)   # session_record is off
        self.script.receive_midi(press(95))
        self.assertEqual((SONG.record_mode, SONG.session_record), (True, True))
        self.assertEqual(self.last_led(95), 127)
        self.assertNotIn(press(95), self.script.stock_received)

    def test_clip_target_moves_clip_loop(self):
        module.EDIT_TARGET_TOGGLE_NOTE = 120
        try:
            clip = FakeClip()
            SONG.view.detail_clip = clip
            self.script.receive_midi(press(120))
            self.script.receive_midi(press(101))
            self.script.receive_midi(JOG_CW)
            self.assertEqual((clip.loop_start, clip.loop_end, clip.looping), (5.0, 9.0, True))
            self.assertEqual(SONG.loop_start, 8.0)
            self.script.receive_midi(release(101))
            self.script.receive_midi(press(70))
            self.script.receive_midi(JOG_CCW)
            self.assertEqual(APP.view.scrolls, [(NAV_LEFT, "Detail/Clip", True)])
        finally:
            module.EDIT_TARGET_TOGGLE_NOTE = None

    def test_unwarped_audio_clip_is_left_alone(self):
        module.EDIT_TARGET_TOGGLE_NOTE = 120
        try:
            clip = FakeClip(audio=True, warping=False)
            SONG.view.detail_clip = clip
            self.script.receive_midi(press(120))
            self.script.receive_midi(press(101))
            self.script.receive_midi(JOG_CW)
            self.assertEqual((clip.loop_start, clip.warping), (4.0, False))
        finally:
            module.EDIT_TARGET_TOGGLE_NOTE = None

    def test_disconnect_removes_listeners_and_turns_leds_off(self):
        self.script.receive_midi(press(101))
        self.script.disconnect()
        self.assertEqual(SONG.listeners, [])
        self.assertEqual(APP.view.listeners, [])
        self.assertEqual(self.last_led(101), 0)
        self.assertEqual(self.last_led(95), 0)


if __name__ == "__main__":
    unittest.main()
