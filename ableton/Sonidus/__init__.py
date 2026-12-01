# Sonidus Remote Script for Ableton Live 12.
#
# Lets the Sonidus plugin/app create tracks with its stems and MIDI, which a VST3 can't do by itself.
# Install: copy this folder to "<User Library>/Remote Scripts/Sonidus" and pick "Sonidus" as a
# Control Surface in Preferences > Link, Tempo & MIDI (no MIDI ports needed).
from .sonidus_bridge import SonidusBridge


def create_instance(c_instance):
    return SonidusBridge(c_instance)
