# OB SPL3000

A pad sampler and drum sequencer in the spirit of the early-90s boom-bap machines, the last piece of
the OpenBeatz LOFI pack. iPad AUv3 + app, Mac AU + app. Version 1 is the quick-to-use one: get a
sound in, trim it, put it on a pad, get a beat looping.

## What it does

- **4 banks x 16 pads.** Pad 1 is bottom-left. Each pad: start / end trim, tune, fine, level, pan,
  attack, decay, low-pass filter + reso, velocity amount, one-shot or note-on, loop, reverse, mono /
  poly, choke groups (closed hat cuts the open hat).
- **Sounds in:** import audio files or **the sound of a video** (screen recordings, phone videos:
  mp4 / mov / m4v, through Apple's AVFoundation), pick a video straight **from Photos** on iPad,
  **record** from the mic / audio interface (starts when it hears sound), or **resample** the beat.
  Then **Crop** keeps just the trimmed part, **Chop** cuts it into 2-16 slices on the next pads.
- **Built-in kits:** Starter, Boom Bap, Lofi, 808 and Neo-Soul Live, 16 pads each, every sound
  synthesized in code (nothing to license, nothing to download). **Kits** (Sample tab) or **Kit** in
  the KeyLab menu puts one on the current bank; if the current sequence is empty its two-bar beat
  comes along, at the tempo and swing it was made for. Every kit keeps the same layout (1-2 kicks,
  3-4 snares, 5-6 hats, 13 bass ...), so beats move between kits. The 808 Bass, Sub Stab and Sub
  Warm are tuned to C, so they play basslines from the keys.
- **Sequencer:** 16 sequences of 1-16 bars, 96 ticks a beat. Record live from the pads (overdub,
  quantize 1/8 to 1/32 with triplets, swing 50-75%), note repeat, erase while playing, undo / redo,
  x2 (double with a copy), step grid. Sequences switch at the end of the loop. Follows the host's
  tempo and transport inside a DAW / AUM.
- **16 levels** (one sound across all pads, by pitch or by velocity) and **full level**.
- **Character:** Clean, Warm 16, Gritty 12 (12-bit, 40 kHz), Dusty 26k (12-bit, 26 kHz).
- **Resample** records the whole sequence from its top onto a pad, so it loops. **Export beat** writes
  a loop-ready WAV.
- Mod wheel muffles the whole beat (low-pass), pitch bend bends it. MIDI Learn for every knob and
  button.

## KeyLab Essential mk3 (DAW mode)

| Control | Does |
|---|---|
| Pads (bank A / B) | pads 1-8 / 9-16 of the current bank (they also pick the pad for editing) |
| Knobs 1-7 | Tune, Decay, Filter, Reso, Attack, Start, End of the picked pad |
| Knob 8 / 9 | Swing / Tempo |
| Faders 1-8 | levels of pads 1-8 (or 9-16 after Pad Bank) |
| Fader 9 | master |
| Play / Stop / Rec | start-stop / stop (twice: silence) / overdub record |
| Tap / Metronome | tap tempo / click |
| Loop | note repeat while held |
| << / >> | previous / next sequence |
| Save / Punch | full level / erase while held |
| Undo / Redo | undo / redo |
| Big knob | pick a pad |
| Big knob press | open the menu on the KeyLab screen (below) |
| Screen buttons | bank down, bank up, Browse (samples), resample (onto the first empty pad; again = cancel) |

### The KeyLab menu (so the iPad can stay on its stand)

Press the big knob. Turn to choose a line, press to do it (or to edit a value: press, turn, press).
The screen buttons become Back, -, +, Exit. Lines that clear something ask for a second press.

- Resample (onto the first empty pad), Record in (audio input, starts on sound; again = stop)
- Browse (the sample browser, below), Samples folder (opens the folder picker on the iPad)
- Chop (2 / 4 / 8 / 16 slices onto the next pads), Crop to trim, Normalise
- The picked pad: Reverse, Loop, Play (one shot / while held), Voicing, Choke, Pan, Fine, Velocity,
  Level, 16 levels, Copy pad (to the first empty pad), Clear pad
- The beat: Bars, Quantize, Count-in, Double bars, Clear hits (picked pad), Clear seq, Character,
  Keys, Kit (turn to pick, press to load), Save beat (WAV into Documents/OB SPL3000)

Keys outside 36-51 play the picked pad up and down (C3 = as recorded).

### The sample browser

Pick your samples folder once (Samples folder button, e.g. iCloud Drive > Samples; the Mac finds
iCloud Drive/Samples by itself). Then Browse on the KeyLab: turn = next file (you hear it when the
knob rests), press = load it onto the picked pad (hit a pad first to pick it) or open a folder.
Buttons: Up (folder up / out), Hear (again), +Empty (load onto the next empty pad), Exit. iCloud
files that aren't on the iPad yet download when you land on them.

On the screen (also inside OB Studio): the **Browse** tab. Tap a sound to hear it, double-tap it (or
Load to A01 ...) to put it on the picked pad, or Next empty pad to fill a kit pad after pad.
Double-tap a folder to open it, Up to go back.

## MPK Mini Plus (its "MPC" program)

Setup > Controller: Auto picks it when an MPK is plugged in (and no KeyLab), or choose it.
The MPK's own Shift, Note Repeat, Full Level, Arp and Tap send nothing to apps, and its
transport buttons send only presses, so SPL uses a tap on << as its Shift (SHIFT shows on the
screen; a pad or button uses it up, knob turns keep it for 10 s, << again turns it off).

| Control | Does | With Shift (tap <<) |
|---|---|---|
| Pads (Pad Bank A / B) | pads 1-16 | Undo, Redo, Erase, Click / Note repeat, Crop, 16 levels, Count-in / Quantize, Bars, Double, Clear hits (x2) / Resample, Record in, Browse, Chop 8 |
| K1-K8 | Tune, Decay, Filter, Reso, Attack, Start, End, Level (browsing: K8 = next sample) | Swing, Tempo, Master, Pan, Fine tune, Start (fine), End (fine), Bank A-D |
| Play / Stop / Rec | play-stop / stop / overdub | Tap tempo / Undo / Resample |
| >> | next sequence (browsing: load) | previous sequence |
| Joystick up / down | note repeat while pushed | |
| Joystick left / right | muffle (springs back) | |
| Pitch / mod wheel | bend / muffle | |

## Working with OB Stage, the Looper and OB Studio (later)

The engine (`engine/SamplerEngine.*`) is plain C++ with no screen, so OB Stage / OB Studio can host
it. `SamplerEngine::assignSample(pad, sample)` is the hand-over point for audio from the looper (a
looper loop resampled onto a pad), and `resample()` / `render()` give the sampler's sound to anyone
who records it. Recording the whole session to WAV / MP3 is the looper's master recorder.

## Building

- Tests (Linux / Mac): `cmake -S plugins/sampler -B build/sampler -DOBZ_BUILD_TESTS=ON`, build, run
  `SamplerEngineTest` and `OBSPL3000Test` (`--screenshot f.png W H [sample|steps|setup|learn]`,
  `--demos folder`).
- iPad: `plugins/sampler/ios/open-in-xcode.sh` (free account: reuse an app id you freed, e.g.
  `OBZ_BUNDLE_ID=com.openbeatz.poly`).
- Icon: `python3 icon/make_icon.py icon/OBSPL3000.png`.
