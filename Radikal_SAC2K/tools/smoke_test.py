"""Offline smoke test for the Radikal_SAC2K Remote Script.

Loads the script against a copy of Ableton's stock MackieControl package with
Live's runtime modules replaced by mocks, then runs startup, MIDI map build,
button input, display ticks and disconnect. It proves imports and wiring only;
it does not prove behaviour in Live or on the SAC-2K.

Usage: python3 smoke_test.py <folder containing the stock MackieControl package>

Ableton's stock script is not stored in this repository. Point this at the
"MIDI Remote Scripts" folder of an installed Live, or at another copy of it.
"""
import os
import sys
import types
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT_PARENT = os.path.dirname(HERE)


def _stub(name, **attrs):
    module = types.ModuleType(name)
    module.__dict__.update(attrs)
    module.__getattr__ = lambda attr: mock.MagicMock(name="%s.%s" % (name, attr))
    sys.modules[name] = module
    return module


def _old_div(a, b):
    if isinstance(a, int) and isinstance(b, int):
        return a // b
    return a / b


def install_live_stubs():
    live = _stub("Live")
    live.MidiMap = mock.MagicMock(name="Live.MidiMap")
    _stub("MidiRemoteScript")
    _stub("ableton")
    _stub("ableton.v2")
    _stub("ableton.v2.base", liveobj_valid=lambda obj: obj is not None,
          move_current_song_time=lambda *a, **k: None)
    _stub("ableton.v3")
    _stub("ableton.v3.base", as_ascii=lambda text, **k: [ord(c) for c in str(text)])
    _stub("_Generic")
    _stub("_Generic.Devices")
    _stub("_Framework")
    _stub("_Framework.Capabilities")
    try:
        import past.utils  # noqa: F401  (from the "future" package, if installed)
    except ImportError:
        _stub("past")
        _stub("past.utils", old_div=_old_div)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    stock_parent = os.path.abspath(sys.argv[1])
    if not os.path.isfile(os.path.join(stock_parent, "MackieControl", "MackieControl.py")):
        sys.exit("No MackieControl/MackieControl.py under %s" % stock_parent)
    install_live_stubs()
    sys.path[:0] = [SCRIPT_PARENT, stock_parent]

    import Radikal_SAC2K
    from MackieControl.MackieControl import MackieControl

    c_instance = mock.MagicMock(name="c_instance")
    script = Radikal_SAC2K.create_instance(c_instance)
    assert isinstance(script, MackieControl), "script must subclass stock MackieControl"
    assert type(script).__name__ == "Radikal_SAC2K"

    script.build_midi_map(mock.MagicMock(name="midi_map_handle"))
    forward = sys.modules["Live"].MidiMap.forward_midi_note
    forwarded = {call.args[3] for call in forward.call_args_list}
    assert {91, 92, 93, 94, 95, 101}.issubset(forwarded), "transport and SCRUB notes must be forwarded"

    script.refresh_state()
    sent_before = c_instance.send_midi.call_count
    for note in (93, 101, 101, 0, 8):     # STOP, SCRUB on/off, ARM 1, SOLO 1
        script.receive_midi((0x90, note, 0x7F))
        script.receive_midi((0x90, note, 0x00))
    script.receive_midi((0xB0, 60, 0x01))  # jog clockwise
    script.receive_midi((0xB0, 60, 0x41))  # jog counter-clockwise
    for _ in range(40):
        script.update_display()
    assert c_instance.send_midi.call_count > sent_before, "stock components should send LED/display MIDI"

    script.disconnect()
    print("smoke test passed: %d MIDI messages sent to the mock surface" % c_instance.send_midi.call_count)


if __name__ == "__main__":
    main()
