# OpenBeatz Piano

An acoustic grand piano for beatmakers, as an iPad AUv3 and a Mac AU / standalone app, and inside
OB Stage and OB Studio. Eight ready sounds and six knobs, nothing else to set up.

## Where the sound comes from

The recordings are the **Salamander Grand Piano V3** by Alexander Holm: a 6-foot concert grand
recorded with two mics, every third key, 16 loudness layers, plus the damper noise of every key.
They are licensed **CC BY 3.0**, so they can be shipped inside a free (or paid) app as long as he
is credited. The credit is on the plugin screen and in this file.

The full set is about 1.2 GB, too big for an iPad. So the piano is a hybrid:

1. **The strike is the real recording.** The first 0.35 s (top keys) to 2 s (bottom keys) of each
   note play straight from the recording: the hammer, the attack and the bloom, where all the
   character is.
2. **The ring-out is a model of that same note.** Every partial (overtone) of the recording is
   measured over the whole note: its exact pitch, its level and stereo position, and how both
   wander frame by frame (that's the beating between the two or three strings of a key, and the
   fast-then-slow decay of a real piano). The engine crossfades from the recording into this model
   with the phases lined up, so you can't hear the join. Checked against the recordings, the level
   matches within 0.1 dB through the join, and what's left over is mostly the room's hum.

That keeps the whole piano at about 85 MB, with 8 of the 16 loudness layers.

Also modelled: dampers (bigger bass strings take longer to stop; the top keys have no dampers, as
on a real grand), re-striking a ringing key, the soft pedal (CC 67), and the sustain pedal letting
the whole instrument ring (a soft bloom of the open strings).

## The knobs

| Knob | What it does |
|---|---|
| **Tone** | Dark to bright. Picks softer or harder hammer strikes for the same loudness (like a voiced piano), plus a gentle tilt |
| **Felt** | A felt strip between hammers and strings: the soft, intimate felt-piano sound. Darker the softer you play |
| **Touch** | How hard you have to play: light to heavy |
| **Room** | Dry to a big hall |
| **Lofi** | Tape and old-sampler character: wow and flutter, the shared OpenBeatz tube for warmth, rolled-off ends, a little hiss |
| **Volume** | |

Mod wheel adds tape wobble on top of Lofi. Pitch bend: +/- 2 semitones. Knobs on CC 70-75 by
default; **MIDI Learn** moves any of them to any control. Program change picks the sound.

Sounds: Grand, Neo Soul Felt, Lofi Keys, Late Night, Bright Pop, Gospel, Dusty Sample, Ballad Hall.

## Building

The bank (`piano.obzpiano`) is not in git. Make it once from the Salamander files (FLAC or WAV,
from https://freepats.zenvoid.org/Piano/acoustic-grand-piano.html or archive.org):

```bash
python3 plugins/piano/engine/tools/make_piano_bank.py ~/Salamander piano.obzpiano
```

then build with `-DOBZ_PIANO_BANK=/path/to/piano.obzpiano`. Without it, the build downloads the
published bank from the GitHub release `piano-bank-v1` (see `PianoBank.cmake`); with neither, the
piano builds but is silent and says so on its screen. OB Stage and OB Studio take the same option.

```bash
cmake -S plugins/piano -B build/piano -G Xcode -DOBZ_PIANO_BANK=$PWD/piano.obzpiano
cmake --build build/piano --config Release
```

Engine-only demos and a CPU check, no JUCE needed:

```bash
c++ -std=c++17 -O2 -I plugins/piano/engine plugins/piano/tools/piano_render.cpp -o piano_render
./piano_render piano.obzpiano demos/
```

## Credits

Piano recordings: Salamander Grand Piano V3 by Alexander Holm, CC BY 3.0
(https://creativecommons.org/licenses/by/3.0/). Trimmed and analysed for this instrument.
