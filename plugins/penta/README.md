# OpenBeatz Penta (AUv3 for iPad, AU for Mac)

A warm analog-style polysynth in the classic late-70s two-oscillator layout: the creamy keys,
brass, strings and sync leads all over soul, jazz-funk, boom bap and lofi records. Version 1.0
(shown next to the name on screen; every test build gets the next number).

The engine (`engine/`) is our own code, plain C++ with no JUCE, so it can move to KICK later.

## Where the sound comes from

- Two oscillators per voice. **Osc A** (saw, pulse or both) can be **synced** to Osc B: it
  restarts every time B does, which gives that tearing, vocal sync lead.
- **Osc B** (saw, triangle, pulse, or mixes) has its own octave, semitone Tune and Fine detune.
  **Lo Freq** turns it into a slow modulator; **Keys Off** holds it at one pitch (drones, bells).
- **Poly-Mod**: the filter envelope and Osc B can bend Osc A's pitch, its pulse width and/or the
  filter, separately in every voice. This is where the bells, clangs and sync sweeps come from.
- A 4-pole filter with two characters: **Creamy** (round and soft, a little bass loss as the
  resonance rises) and **Bright** (cleaner, more bite, keeps the low end). **Drive** pushes it.
- Separate filter and amp envelopes, one LFO for all voices (vibrato, PWM, filter) with delay
  and host-tempo sync.
- Every voice is a little different (tuning, filter, envelope times, pulse width) and drifts
  slowly; the **Vintage** fader sets how much. The oscillators run free, so no two notes start
  alike. **Spread** places the voices across the stereo field.
- After the voices: optional chorus (Soft, Deep, Fast), the lofi **Tape** stage (Wow, Warmth,
  Tone, Hiss, Crush, all off at zero) and a small reverb (**Space**).
- **Voices**: 5, 8, 10 or 16; Mode Poly, Unison (all voices on one note, spread by Detune) or
  Mono; Glide.

## Playing it from a keyboard

- Pitch bend and mod wheel work out of the box. The mod wheel can do Vibrato, Wah, Open
  (brighter), Tremolo or **Sync Sweep** (sweeps Osc A up: try it with Sync on). Aftertouch adds
  to the mod wheel. The sustain pedal (CC 64) holds chords. Program change picks a sound.
- Same CC block as the other OpenBeatz synths: CC 70 Cutoff, 71 Res, 72 Filter Env, 73 Drive,
  74 Attack, 75 Decay, 76 Sustain, 77 Release (amp envelope), 78 Poly-Mod Env, 79 Vintage,
  80 Space Mix, 81 Volume.
- **MIDI Learn**: tap **MIDI Learn**, tap any fader or switch, then move a knob, fader or pad
  on your keyboard. Tap it again to cancel, **Clear** to unassign, **Reset all** for the default
  map. Tap **MIDI Learn** again when done. Saved with your session.
- Double-tap any fader to reset it.

## Sounds (30, all original)

- Keys: Midnight Keys, Neo Soul Chords, Silk Pulse Keys, Glass Keys, Dusty Comp, Sync Keys,
  Tremolo Keys and Wah Keys (move the wheel).
- Brass: Soul Brass, Funk Stab, Big Horn Section.
- Pad: Analog Strings, Haze Pad, Slow Bloom, Night Drive Pad.
- Bass: Round Bass, Unison Funk Bass, Lofi Sub Bass, Sync Bass.
- Lead: Sync Lead (move the wheel), Soul Whistle Lead, Fat Unison Lead, Funky Square Lead.
- Bell: Poly-Mod Bell, Clang Bell, Kalimba Pluck, Harp Pluck.
- Lofi: Tape Chords, Crushed Keys, Vinyl Pad.

## Put it on your iPad

Same steps as the other OpenBeatz synths. You need your Mac with Xcode and your iPad (cable, or Wi-Fi once paired).

1. Plug in the iPad and unlock it.
2. On the Mac, run `plugins/penta/ios/open-in-xcode.sh`. Xcode opens the project.
3. In Xcode, pick the scheme **OpenBeatzPenta_Standalone** and your iPad as the device.
4. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
5. Press **Run**. The "OpenBeatz Penta" app appears on the iPad.
6. Open the app once. After that the AUv3 shows up in AUM, Loopy Pro, Cubasis, GarageBand and
   Logic for iPad under OpenBeatz.

## Build on a Mac (AU)

```bash
cmake -S plugins/penta -B build/penta -G Xcode
cmake --build build/penta --config Release
cp -R "build/penta/OpenBeatzPenta_artefacts/Release/AU/OpenBeatz Penta.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/penta -B build/penta -DOBZ_BUILD_TESTS=ON
cmake --build build/penta --target OpenBeatzPentaTest
```

The test plays every sound and checks the voice limit, pitch bend, mod wheel, MIDI learn and
that a saved session restores. `OpenBeatzPentaTest --screenshot screen.png` draws the screen.
`tools/penta_render.cpp` renders a demo WAV of every sound (chords, bass lines, leads).
The icon is drawn by `icon/make_icon.py`.

## Names and licence

No trademarks in names: the plugin and its sounds use OpenBeatz names only,
and "Penta" is our own name. The engine is written from scratch: polyBLEP oscillators
(also on sync resets), a zero-delay-feedback 4-pole filter built from the method in
Vadim Zavalishin's free book "The Art of VA Filter Design" (a description, not code), and our own
chorus, tape and reverb. No GPL code is used. Like the rest of this repository it is AGPL-3.0 for now.
