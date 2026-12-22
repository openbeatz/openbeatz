# OpenBeatz instruments for the stock MPC Sample (and SampQOL)

Every OB Loops instrument as an MPC Sample plugin (official inMusic plugin SDK format, effect kind), playable from a
MIDI keyboard, plus our own plugin screen over the stock software.

- `engine/` copy of OB Loops' `keys.h` and instruments (ob-sample-os 48e6a4c).
- `mpc/common/SeqMidi.h` hears the MIDI keyboard through the ALSA sequencer (the MPC gives effects no MIDI).
- `mpc/common/KeysPlugin.h` one instrument as a plugin: Output, Sound, 15 settings, MIDI channel.
- `mpc/common/ScreenHook.h`, `ScreenUI.h` our own screen: SHIFT + KNOB FX opens it, KNOB FX closes it.
- `tools/gen_inst.py` writes each `mpc/OB<Name>/` (plugin.json + main.cpp).
- Build: `MPC_SDK=<mpc-plugin-builder-sdk> ZIG="python3 -m ziglang" plugins/mpcinst/mpc/build_mpc.sh OUT [OBEPiano ...]`.
