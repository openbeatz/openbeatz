#!/usr/bin/env python3
# Writes plugins/mpcfx/mpc/<Plugin>/{plugin.json, src/main.cpp} for every OB effect.
# SPDX-License-Identifier: AGPL-3.0-or-later
# Six fixed, named knobs per effect (see mpc/common/KnobPlugin.h): parameter 0 = Output, 1 = Preset/Sound,
# the effect's settings from 2 on. The MPC shows the label written here, so it must be the setting's real name.
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
MPC = os.path.join(HERE, '..', 'mpc')
VERSION = "1.1.1"

SLOT = [  # class, FxType, name, fourcc, what it is
    ("OBFilter", "Filter", "OB Filter", "ObFl", "DJ-style filter: left = low-pass, middle = open, right = high-pass. Resonance, drive, 12/24 dB slope, tempo LFO and envelope."),
    ("OBDelay", "Delay", "OB Delay", "ObDl", "Tempo delay: ping-pong, stereo or mono, low/high cut, tape wobble and drive in the repeats."),
    ("OBReverb", "Reverb", "OB Reverb", "ObRv", "Room to hall to cloud reverb: size, tone, pre-delay, low cut, width, motion, diffusion, ducking."),
    ("OBLofi", "Lofi", "OB Lofi", "ObLf", "Old sampler and vinyl: bit depth, sample rate, cutoff, noise, crackle, wow, drive, mono."),
    ("OBDrive", "Drive", "OB Drive", "ObDr", "Tube, tape, fuzz or wave-fold drive with tone, level, low cut, mix, bias and EQ."),
    ("OBCompressor", "Glue", "OB Compressor", "ObCm", "Bus / vocal / drum compressor: amount, speed, make-up, ratio, knee, parallel mix, sidechain low cut, peak/RMS."),
    ("OBDuck", "Duck", "OB Duck", "ObDk", "Tempo pump (sidechain feel): depth, release, rate 1/2 to 1/16 or Kick in (follows kicks in the sound), curve, attack, band."),
    ("OBLimit", "Limit", "OB Limit", "ObLm", "Peak limiter: push, release, ceiling, soft clip, stereo link."),
    ("OBEnvFilter", "EnvFilter", "OB Env Filter", "ObEf", "Funk auto-wah: the harder you play, the more it opens."),
    ("OBPunch", "Punch", "OB Punch", "ObPn", "Drum punch: smack, body and grit, level-matched."),
    ("OBTape", "Tape", "OB Tape", "ObTp", "Warm tape: saturation, wow, head bump, hiss."),
    ("OBEQ", "EQ", "OB EQ", "ObEq", "3-band EQ with frequencies, mid Q, low and high cut."),
    ("OBKillEQ", "KillEQ", "OB Kill EQ", "ObKq", "DJ kill EQ: low, mid, high all the way down to silent."),
    ("OBWidth", "Width", "OB Width", "ObWd", "Stereo width 0-200%, mono bass, Haas spread."),
    ("OBPitch", "Pitch", "OB Pitch", "ObPi", "Pitch shifter: +/-12 semitones, fine, grain size, a second voice for harmonies."),
    ("OBChorus", "Chorus", "OB Chorus", "ObCh", "1-3 voice chorus with delay, width, tone and feedback."),
    ("OBFlanger", "Flanger", "OB Flanger", "ObFg", "Flanger with +/- feedback, manual, width, mix."),
    ("OBPhaser", "Phaser", "OB Phaser", "ObPh", "4 to 12 stage phaser with feedback, centre and stereo width."),
    ("OBTremolo", "Tremolo", "OB Tremolo", "ObTr", "Tempo tremolo and auto-pan: sine, triangle, square, ramp."),
]
OTHER = [  # class, header, name, shortName, fourcc, what it is
    ("OBAmp", "AmpPlugins.h", "AmpPlugin", "OB Amp", "ObAm", "Tube guitar and bass amps (Clean, Warm, Drive, Bass) with spring reverb, trem, pedals (gate, comp, drive, auto-wah) and speaker cabinets. Best on Input FX."),
    ("OBMicPre", "AmpPlugins.h", "MicPrePlugin", "OB Mic Pre", "ObMp", "Mic preamps (Valve, British, American, Clean) with opto comp, de-esser, reverb and echo. Best on Input FX."),
    ("OBBeatFX", "MorePlugins.h", "BeatFxPlugin", "OB Beat FX", "ObBx", "Beat tricks from the knobs: stop/spin-up, repeat (1/4 to 1/32, triplets, pitch fall/rise), reverse, gate and a sweep filter, in time."),
    ("OBRack", "MorePlugins.h", "RackPlugin", "OB Rack", "ObRk", "Four OB effects in a chain: pick the effect in each slot, then reach all of its settings row by row. Presets are whole chains."),
]

# per single effect: the labels of its settings 0..8 (as on the knobs) and which two go on SHIFT+K1/K2
# (None = Output there). K1-K3 are always settings 0-2, SHIFT+K3 the Preset.
SLOT_KNOBS = {
    "Filter":    (["Sweep", "Reso", "Drive", "Slope", "LFO", "LFO Dep", "Env Amt", "Env Spd", "Mix"], 4, 5),
    "Delay":     (["Time", "Feedback", "Mix", "Mode", "Low Cut", "High Cut", "Wobble", "Drive", "Width"], 5, 6),
    "Reverb":    (["Size", "Tone", "Mix", "Pre-dly", "Low Cut", "Width", "Motion", "Diffuse", "Duck"], 3, 4),
    "Lofi":      (["Bits", "Rate", "Mix", "Cutoff", "Noise", "Crackle", "Wow", "Drive", "Mono"], 3, 5),
    "Drive":     (["Drive", "Tone", "Level", "Type", "Low Cut", "Mix", "Bias", "Low", "High"], 3, 5),
    "Glue":      (["Amount", "Speed", "Makeup", "Ratio", "Knee", "Mix", "SC Cut", "Detect", ""], 3, 5),
    "Duck":      (["Depth", "Release", "Rate", "Curve", "Attack", "Band", "", "", ""], 3, 5),
    "Limit":     (["Push", "Release", "Ceiling", "Clip", "Link", "", "", "", ""], 3, 4),
    "EnvFilter": (["Sense", "Reso", "Mix", "Range", "Speed", "Mode", "", "", ""], 3, 4),
    "Punch":     (["Punch", "Body", "Mix", "Grit", "", "", "", "", ""], 3, None),
    "Tape":      (["Drive", "Wow", "Mix", "Warmth", "Hiss", "", "", "", ""], 3, 4),
    "EQ":        (["Low", "Mid", "High", "Low Frq", "Mid Frq", "High Frq", "Mid Q", "Low Cut", "High Cut"], 4, 7),
    "KillEQ":    (["Low", "Mid", "High", "Lo Split", "Hi Split", "", "", "", ""], 3, 4),
    "Width":     (["Width", "BassMono", "Mix", "Mono <", "Spread", "", "", "", ""], 3, 4),
    "Pitch":     (["Semis", "Fine", "Mix", "Grain", "Voice 2", "V2 Level", "", "", ""], 4, 5),
    "Chorus":    (["Rate", "Depth", "Mix", "Voices", "Delay", "Width", "Tone", "Feedback", ""], 3, 6),
    "Flanger":   (["Rate", "Depth", "Feedback", "Manual", "Width", "Mix", "", "", ""], 3, 5),
    "Phaser":    (["Rate", "Depth", "Mix", "Stages", "Feedback", "Centre", "Width", "", ""], 3, 4),
    "Tremolo":   (["Rate", "Depth", "Shape", "Pan", "Smooth", "", "", "", ""], 3, 4),
}
OUT = {"parameter": 0, "label": "Output"}
def slot_knobs(typ):
    names, a, b = SLOT_KNOBS[typ]
    k = lambda i: {"parameter": 2 + i, "label": names[i]} if i is not None else OUT
    return [k(0), k(1), k(2)], [k(a), k(b), {"parameter": 1, "label": "Preset"}]
OTHER_KNOBS = {  # (K1-K3, SHIFT+K1-K3) as (parameter, label)
    "OBAmp":    ([(3, "Gain"), (6, "Treble"), (7, "Level")], [(1, "Sound"), (8, "Spring"), (5, "Mid")]),
    "OBMicPre": ([(3, "Drive"), (4, "Comp"), (5, "Level")], [(1, "Sound"), (9, "Reverb"), (11, "Echo")]),
    "OBBeatFX": ([(2, "Stop"), (3, "Repeat"), (4, "Reverse")], [(5, "Gate"), (6, "Sweep"), (1, "Setup")]),
    "OBRack":   ([(2, "Slot 1"), (3, "Slot 2"), (4, "Slot 3")], [(1, "Chain"), (5, "Slot 4"), (6, "Mix")]),
}
def other_knobs(cls):
    a, b = OTHER_KNOBS[cls]
    return [{"parameter": p, "label": l} for p, l in a], [{"parameter": p, "label": l} for p, l in b]

def write(cls, name, fourcc, desc, cpp, kn):
    slug = name.lower().replace(' ', '-')
    d = os.path.join(MPC, cls)
    os.makedirs(os.path.join(d, 'src'), exist_ok=True)
    k, sk = kn
    for e in k + sk: assert len(e["label"]) <= 8, e
    j = {"name": name, "manufacturer": "OpenBeatz", "version": VERSION, "sdk-version": "1.2", "format": "vst2", "kind": "effect",
         "uid": fourcc, "numInputs": 2, "numOutputs": 2, "category": "Effect", "shortName": name[:12], "knobs": k, "shiftKnobs": sk,
         "file32": f"VST/{slug}-arm32.so", "file64": f"VST/{slug}-arm64.so",
         "description": desc + " Knobs: " + ", ".join(e["label"] for e in k) + "; with SHIFT: " + ", ".join(e["label"] for e in sk) + ".",
         "author": "OpenBeatz", "url": "", "license": "AGPL-3.0-or-later"}
    assert len(j["shortName"]) <= 12, name
    open(os.path.join(d, 'plugin.json'), 'w').write(json.dumps(j, indent=2) + "\n")
    open(os.path.join(d, 'src', 'main.cpp'), 'w').write(
        f"// {name} for MPC hardware. Generated by tools/gen_plugins.py.\n// SPDX-License-Identifier: AGPL-3.0-or-later\n{cpp}")

for cls, typ, name, fc, desc in SLOT:
    write(cls, name, fc, desc, f'#include "../../common/FxSlotPlugin.h"\n\nOBFX_SLOT_PLUGIN( {cls}, {typ}, "{name}", \'{fc[0]}\', \'{fc[1]}\', \'{fc[2]}\', \'{fc[3]}\', 1101 )\n', slot_knobs(typ))
for cls, hdr, klass, name, fc, desc in OTHER:
    write(cls, name, fc, desc, f'#include "../../common/{hdr}"\n\nusing {cls} = obfx::{klass};\nMPC_PLUGIN_ENTRY( {cls} )\n', other_knobs(cls))
print("\n".join([s[0] for s in SLOT] + [o[0] for o in OTHER]))
