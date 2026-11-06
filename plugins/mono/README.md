# OpenBeatz Mono (AUv3 for iPad, AU for Mac)

A fat analog-style mono synth in the classic 70s bass/lead layout, made for funk, neosoul,
hip hop and 808s. Three oscillators and noise go into a mixer you can drive hard, then a 4-pole
ladder-style low-pass filter, with glide and note priority like the old mono synths.

The engine (`engine/`) is our own code, plain C++ with no JUCE, so it can move to KICK later.

## What's on the panel

- **OSC 1-3**: Sine, Triangle, Shark (rounded saw), Saw, Square, Wide and Narrow pulse.
  Range 32', 16', 8', 4', 2' (8' = the key's own pitch). Osc 2 and 3 have Tune (fine near the
  middle, up to a fifth either way).
- **MIXER**: a level for each oscillator, Noise, and **Drive** (push the mixer into the filter for grit).
- **FILTER**: Cutoff, Emphasis (resonance; screams and self-oscillates near the top), Contour
  (how far the filter contour opens it), Key Track.
- **FILTER CONTOUR** and **LOUDNESS CONTOUR**: Attack, Decay, Sustain, Release each.
- **GLIDE & KEYS**: Glide time; Mode (Off, Always, or Legato = only when keys overlap);
  Priority (Last, Low like the classic synths, or High); Trigger (Legato = contours keep going
  when you slur notes, Retrigger = every key hits again).
- **MODULATION**: an LFO (Rate, Shape: Triangle, Square, Saw, S&H; Sync to the host tempo
  from 1 bar to 1/16, locked to the beat when the host plays), Depth, and what the **mod wheel**
  does: Vibrato, Wobble (LFO on the filter), Growl (oscillator 3 shakes the filter at audio rate,
  a vowel-like snarl) or Open (opens the filter).
- **OUTPUT**: **Punch** (808-style pitch drop at the start of each hit), Velocity (how much
  playing harder opens the filter and gets louder), Drift (analog wander), Volume, Bend range
  (+/- 1, 2, 3, 5, 7, 12 or 24 semitones).
- Pitch and mod wheels on screen, Oct - / Oct + for the on-screen keys.
- Double-tap any knob to reset it.

## Playing it from a keyboard

- Pitch bend and mod wheel work out of the box. Aftertouch adds to the mod wheel. CC 64 sustain
  holds the note. Program change picks a sound.
- Same CC block as the e-piano and FM: CC 70 Cutoff, 71 Emphasis, 72 Contour, 73 Drive,
  74 Filter Decay, 75 Filter Sustain, 76 Amp Attack, 77 Amp Release, 78 Glide, 79 Osc 2 Tune,
  80 Punch, 81 Volume.
- **MIDI Learn** (same as the e-piano and FM): tap **MIDI Learn**, tap any knob or switch, then
  move a knob, fader or pad on your keyboard. Tap it again to cancel, **Clear** to unassign,
  **Reset all** for the default map. Tap **MIDI Learn** again when done. Saved with your session.

## Sounds (23, all original)

- Bass: Fat Funk Bass, Neo Soul Sub, Rubber Funk, Dusty Lofi Bass, Wobble Bass (move the wheel),
  Squelch, Boom Bap Pluck, Thunder Pedal.
- 808: 808 Glide, 808 Boom, Dirty 808, Long 808 Sustain (overlap keys to slide).
- Lead: West Coast Whistle, Soul Lead, Brass Stab, Screamer, Vowel Growl (move the wheel),
  Shark Fin Lead, Airy Flute, Hollow Square.
- FX: Laser Zap, Riser, Dark Drone.

## Put it on your iPad

Same steps as the e-piano and FM. You need your Mac with Xcode, your iPad and a cable. A free
Apple account works (the app then needs reinstalling every 7 days).

1. Plug in the iPad and unlock it.
2. On the Mac, run `plugins/mono/ios/open-in-xcode.sh`. Xcode opens the project.
3. In Xcode, pick the scheme **OpenBeatzMono_Standalone** and your iPad as the device.
4. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
5. Press **Run**. The "OpenBeatz Mono" app appears on the iPad.
6. If the iPad blocks it: Settings > General > VPN & Device Management > your Apple ID > **Trust**.
7. Open the app once. After that the AUv3 shows up in AUM, Loopy Pro, Cubasis, GarageBand and
   Logic for iPad under OpenBeatz.

## Build on a Mac (AU)

```bash
cmake -S plugins/mono -B build/mono -G Xcode
cmake --build build/mono --config Release
cp -R "build/mono/OpenBeatzMono_artefacts/Release/AU/OpenBeatz Mono.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/mono -B build/mono -DOBZ_BUILD_TESTS=ON
cmake --build build/mono --target OpenBeatzMonoTest
```

The test plays every sound and checks pitch bend, MIDI learn and that a saved session restores.
`OpenBeatzMonoTest --screenshot screen.png` draws the screen to a picture.
`tools/mono_render.cpp` renders a demo WAV of every sound.

## Names and licence

No trademarks in names: the plugin and its sounds use OpenBeatz names only. The engine is written
from scratch: polyBLEP oscillators, and a zero-delay-feedback ladder filter built from the method
in Vadim Zavalishin's free book "The Art of VA Filter Design" (a description, not code). No GPL
code is used, so OpenBeatz can relicense its own code later (for example for the App Store).
Like the rest of this repository it is AGPL-3.0 for now.
