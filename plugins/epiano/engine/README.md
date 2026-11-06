# Electric piano (synthesized)

The sound engine behind OpenBeatz EPiano, OB Stage and OB Studio. No samples: each note is computed
from a small model of a struck tine (or reed), its pickup, and the instrument's tremolo.

- `EPianoEngine.h`: the sound engine. Plain C++17, no JUCE, so it can be tested on its own and
  dropped into other hosts (a Behringer KICK version lives in the openbeatz/kick fork).
- `TineModel.h`, `ReedModel.h`, `GrandModel.h` and their `*Data.inc` tables: the fully modelled keys.
- `tools/epiano_render.cpp`: renders a demo WAV per preset and runs basic checks.

## Sound settings (all 0..1)

| Setting | What it does | External MIDI CC |
|---|---|---|
| Model | Tine (bell-like, stereo tremolo), Reed (buzzier, volume tremolo), Grand (electric grand: struck strings, bright and chorus-friendly) Studio or Studio Reed (recordings of a real tine or reed piano from a sample bank; see tools/make_bank.py and tools/import_named.py) | preset only |
| Filter | dark to bright (saved as `tone`) | 70 |
| Bark | pickup growl on hard hits | 71 |
| Decay | how long notes ring | 72 |
| Bell | soft chime two octaves up at the attack | 73 |
| Trem Depth | tremolo amount (mod wheel adds to it) | 74 |
| Trem Rate | tremolo speed, 0.6 to 9.6 Hz | 75 |
| Vel Sens | touch response: 0 = every note about as loud, 1 = the full ~35 dB range of a real instrument (soft notes also purer, hard notes bark more) | 76 |
| Release | how quickly notes stop when released | 77 |
| Spread | low notes left, high notes right | 78 |
| Level | output level | 79 |
| Drive | tube amp overdrive: clean when you play softly, breaks up as you dig in (two-stage tube with bias shift and power-supply sag) | 80 |
| Chorus | stereo chorus shimmer (kept narrow so it stays in tune) | 81 |
| Bass | EQ low shelf at 150 Hz, +-15 dB (middle = flat) | - |
| Mid | EQ peak at 800 Hz, +-12 dB | - |
| Treble | EQ high shelf at 2.5 kHz, +-15 dB | - |

CC 64 is the sustain pedal and program change picks a factory preset (0 to 10). New programs start on "Neo Soul".

## Test on its own

```bash
cd plugins/epiano/engine
c++ -std=c++17 -O2 -I . tools/epiano_render.cpp -o epiano_render
./epiano_render /tmp     # writes one WAV per preset, exits non-zero if a check fails
```
