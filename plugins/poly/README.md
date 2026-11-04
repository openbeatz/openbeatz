# OpenBeatz Poly (AUv3 for iPad, AU for Mac)

A warm 80s-style polysynth in the classic one-oscillator-per-voice layout, voiced for lofi, neo
soul and jazz: soft keys, velvet pads, round basses and smooth leads, all through the famous
stereo chorus. 10 voices.

The engine (`engine/`) is our own code, plain C++ with no JUCE, so it can move to KICK later.

## What's on the panel

- **LFO**: Rate, Delay (the wobble fades in after you start playing), Shape (Triangle, Sine,
  Square, S&H), Sync to the host tempo (1 bar to 1/16).
- **OSCILLATOR**: Range 16' / 8' / 4'; Saw and Pulse on or off (both together = fatter);
  PW (pulse width) with PWM source LFO (moving, chorus-like), Manual (fixed width) or Env;
  Sub (square one octave down); Noise; LFO (vibrato amount).
- **HPF**: 0 = extra bass, 1 = flat, 2 and 3 = thinner (great for keys that sit above a bass line).
- **FILTER**: Freq (cutoff), Res (resonance, sings and self-oscillates near the top), Env (how
  far the envelope opens it), Polarity (Normal or Inverted), LFO, Kybd (higher notes brighter).
- **AMP**: Mode (Env = follows the envelope, Gate = organ-style on/off), Level.
- **ENVELOPE**: A, D, S, R, shared by filter and amp like the classic polys.
- **CHORUS & CHARACTER**: Chorus Off / I / II / I+II. **Age**: every voice slightly different
  and drifting, plus a touch of chorus hiss, like an old synth. **Warmth**: soft tape-style
  saturation and a gentle top roll-off. **Wow**: tape pitch wobble for that lofi seasick feel.
- **PLAYING**: Voices (Poly, Unison = 6 detuned voices on one note, Mono), Detune (unison
  spread), Glide, Velocity (how much playing harder opens the filter and gets louder), Bend range.
- **MOD WHEEL**: what the wheel does (Vibrato, Wah, Tremolo, Open filter) and how much.
- Pitch and mod wheels on screen, Oct - / Oct + for the on-screen keys. Double-tap a fader to reset it.

## Playing it from a keyboard

- Pitch bend and mod wheel work out of the box. Aftertouch adds to the mod wheel. CC 64 sustain
  pedal holds chords. Program change picks a sound.
- Same CC block as the e-piano, FM and Mono: CC 70 Freq, 71 Res, 72 Env, 73 LFO Rate, 74 Attack,
  75 Decay, 76 Sustain, 77 Release, 78 Chorus, 79 Warmth, 80 Wow, 81 Level.
- **MIDI Learn**: tap **MIDI Learn**, tap any fader or switch, then move a knob, fader or pad on
  your keyboard. Tap it again to cancel, **Clear** to unassign, **Reset all** for the default
  map. Tap **MIDI Learn** again when done. Saved with your session.

## Sounds (24, all original)

- Keys: Velvet Keys, Lofi Poly Keys, Neo Soul Stab, Glass Ballad Keys, Funk Pluck, Soft Clav
  Pulse, Organ Haze, Jazz Bell Keys, Tremolo Keys (move the wheel).
- Pads: Warm Blanket, Haze Strings, Sunset PWM Pad, Midnight Brass, Tape Choir, Dream Sweep,
  Vinyl Night Pad.
- Bass: Round Sub Bass, Funk Unison Bass, Lofi Pluck Bass.
- Leads: Soul Unison Lead, Smooth Square Lead, Soft Flute Lead.
- Textures: Dusty Arp, Wah Keys (move the wheel).

## Put it on your iPad

Same steps as the other OpenBeatz apps. You need your Mac with Xcode, your iPad and a cable.
A free Apple account works (the app then needs reinstalling every 7 days).

1. Plug in the iPad and unlock it.
2. On the Mac, run `plugins/poly/ios/open-in-xcode.sh`. Xcode opens the project.
3. In Xcode, pick the scheme **OpenBeatzPoly_Standalone** and your iPad as the device.
4. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
5. Press **Run**. The "OpenBeatz Poly" app appears on the iPad.
6. If the iPad blocks it: Settings > General > VPN & Device Management > your Apple ID > **Trust**.
7. Open the app once. After that the AUv3 shows up in AUM, Loopy Pro, Cubasis, GarageBand and
   Logic for iPad under OpenBeatz.

## Build on a Mac (AU)

```bash
cmake -S plugins/poly -B build/poly -G Xcode
cmake --build build/poly --config Release
cp -R "build/poly/OpenBeatzPoly_artefacts/Release/AU/OpenBeatz Poly.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/poly -B build/poly -DOBZ_BUILD_TESTS=ON
cmake --build build/poly --target OpenBeatzPolyTest
```

The test plays every sound and checks chords, voice stealing, the sustain pedal, pitch bend,
MIDI learn and that a saved session restores. `OpenBeatzPolyTest --screenshot screen.png` draws
the screen to a picture. `tools/poly_render.cpp` renders a demo WAV of every sound.

## Names and licence

No trademarks in names: the plugin and its sounds use OpenBeatz names only. The engine is written
from scratch: polyBLEP oscillators, a zero-delay-feedback 4-pole filter built from the method in
Vadim Zavalishin's free book "The Art of VA Filter Design" (a description, not code), and a
chorus whose timings follow published measurements of the classic units. No GPL code is used, so
OpenBeatz can relicense its own code later (for example for the App Store). Like the rest of this
repository it is AGPL-3.0 for now.
