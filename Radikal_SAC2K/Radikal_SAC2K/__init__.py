# Radikal_SAC2K - custom Ableton Live Remote Script for the Radikal Technologies
# SAC-2K running Mackie Control emulation.
#
# Reconstruction build. The stock Ableton MackieControl script installed with
# Live is imported, never copied or modified. See ../README.md.
from __future__ import absolute_import, print_function, unicode_literals

from .Radikal_SAC2K import Radikal_SAC2K


def create_instance(c_instance):
    return Radikal_SAC2K(c_instance)
