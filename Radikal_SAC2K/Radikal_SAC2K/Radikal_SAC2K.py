# Radikal_SAC2K v0.1.0 - stock reconstruction baseline.
#
# Behaviour is identical to Ableton's own MackieControl script. This class only
# adds a name, a version line in Log.txt and an optional button log used to
# recover the SAC-2K button-to-MIDI mapping (see REQUIREMENTS_AND_MAPPING.md).
#
# Dependency: MackieControl.MackieControl.MackieControl from Live's built-in
# "MIDI Remote Scripts" folder. That is an unpublished, internal Ableton API; if
# a Live update renames it, this import fails and Live's Log.txt says so.
from __future__ import absolute_import, print_function, unicode_literals

try:
    from MackieControl.MackieControl import MackieControl
except ImportError:
    print("Radikal_SAC2K: could not import Ableton's stock MackieControl script. "
          "This Live version may have renamed or removed it.")
    raise

SCRIPT_VERSION = "0.1.0"

# True: every button press/release and unexpected CC that reaches this script is
# written to Live's Log.txt, so the physical SAC-2K buttons can be mapped from a
# single test session. Logging does not change what the buttons do.
LOG_INCOMING_BUTTONS = True

_JOG_CC = 60
_VPOT_CCS = range(16, 24)


class Radikal_SAC2K(MackieControl):

    def __init__(self, c_instance):
        MackieControl.__init__(self, c_instance)
        print("Radikal_SAC2K: v%s loaded (stock MackieControl baseline)" % SCRIPT_VERSION)

    def disconnect(self):
        print("Radikal_SAC2K: v%s disconnecting" % SCRIPT_VERSION)
        MackieControl.disconnect(self)

    def receive_midi(self, midi_bytes):
        if LOG_INCOMING_BUTTONS:
            _log_button(midi_bytes)
        MackieControl.receive_midi(self, midi_bytes)


def _log_button(midi_bytes):
    if len(midi_bytes) != 3:
        return
    status, number, value = midi_bytes
    kind = status & 0xF0
    channel = (status & 0x0F) + 1
    if kind in (0x80, 0x90):
        state = "press" if kind == 0x90 and value > 0 else "release"
        print("Radikal_SAC2K: IN note %d (0x%02X) ch%d %s" % (number, number, channel, state))
    elif kind == 0xB0 and number != _JOG_CC and number not in _VPOT_CCS:
        print("Radikal_SAC2K: IN cc %d (0x%02X) ch%d value %d" % (number, number, channel, value))
