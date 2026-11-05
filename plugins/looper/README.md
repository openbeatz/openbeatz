# OpenBeatz Loop (the looper in OB Stage)

A session looper you play from the Arturia KeyLab Essential mk3, scaled down from Ableton's clip view
and Loopy Pro to what the KeyLab has: 16 pads, 9 faders, the transport buttons. It lives inside
OB Stage, so it records every OpenBeatz instrument directly.

- **8 tracks, 2 clips each.** Clip A of tracks 1-8 = pad bank A (pads 1-8), clip B = bank B (pads 9-16).
  One clip per track plays at a time.
- **Audio or MIDI per track.** Audio records the sound (the keys, an audio input, or both). MIDI records
  the notes and plays them back on the instrument they were played on, even while you play another
  one. Out of the box the top pad row (tracks 1-4) records audio and the bottom row (5-8) MIDI.
- **In time.** Clips start, close and stop on the next bar (or beat, or right away). The first loop
  starts the clock the moment you hit the pad. Tap tempo / +/- set the tempo while there are no loops.
- **Overdub with undo / redo**, fixed lengths (1, 2, 4, 8 bars) or open length, click, count-in.

## On the KeyLab (Loop mode)

Press **Loop** on the KeyLab (or the **Loop** button in OB Stage) to switch the pads to loops.

| Control | Does |
|---|---|
| Pad (empty) | record; tap again to close the loop on the bar |
| Pad (playing / stopped) | stop / play on the next bar; tap again before the bar to cancel |
| Hold a pad | clear that clip |
| Hold Stop + pad | mute / unmute that track |
| Hold Punch + pad | that track records audio <-> MIDI |
| Faders 1-8 / fader 9 | track volumes / all loops (they glide, no crackle) |
| Knob 9 | tempo 60-187 BPM (while there are no loops) |
| Knobs 1-8 | the playing instrument (MIDI Learn), as always |
| Play | start / pause everything |
| Stop | stop every clip on the next bar (twice: at once); hold 1 s: clear every loop |
| Rec | overdub the picked track (or record its next empty clip) |
| << / >> | pick the previous / next track |
| Undo / Redo | take back / put back the picked track's last pass |
| Tap | tap tempo (while there are no loops) |
| Metronome | click on / off; hold: count-in on / off |
| Save | recording length: open, 1, 2, 4, 8 bars; hold: start on bar / beat / right away |
| Punch | picked track audio <-> MIDI; hold: it records keys / input / both |
| Loop | Loop mode on / off (pads = clips or favorites) |
| Big knob, 4 screen buttons | browse and pick sounds, as always |

Only "Hear input" (play the audio input through the speakers) is on the screen alone, on purpose:
switching it on by accident without headphones would howl.

Pad lights: red = recording, the instrument's colour = playing (dim = stopped), blinking = waiting for
the bar. The big knob and the four screen buttons still pick sounds, so you can change sound between
loops. The KeyLab screen pops up what just happened ("Track 3: looping").

Not yet: saving loops with the session or exporting them as WAV files, and sample chopping onto pads.

Code: `engine/LoopEngine.*` (no screen, tested by `Tests/LoopEngineTest.cpp`), `Source/LoopPage.*` (the
screen). Stage hooks: `plugins/stage/Source/StageProcessor.cpp` (search "looper").
