# OpenBeatz Poly (AUv3 for iPad, AU for Mac)

A warm analog-style polysynth in the classic 80s one-oscillator layout, made for lofi, neo soul
and jazz chords: soft keys, dusty pads, round basses and brass stabs. The famous stereo chorus is
built in, with a lofi tape stage and a small reverb after it.

The engine (`engine/`) is our own code, plain C++ with no JUCE, so it can move to KICK later.

## Where the warmth comes from

- Every voice is a little different (tuning, filter, envelope times, pulse width) and drifts
  slowly, like real hardware where no two voice cards match. The **Analog** fader sets how much.
- A soft 4-pole filter that saturates gently in every stage, and loses a little bass as the
  resonance goes up, like the originals.
- The bucket-brigade style chorus: dulled, slightly gritty, swept left and right in opposite
  directions. Mode I is slow and wide, II is deeper, I+II is the fast shimmer.
- Voices are spread over all the voice cards in turn, so repeated chords never sound the same twice.

## What's on the panel

- **LFO**: Rate, Delay (the LFO fades in after you start playing), Shape (Triangle, Sine,
  Square, S&H), Sync to the host tempo (1 bar to 1/16).
- **DCO**: Range 16' / 8' / 4', LFO (vibrato), PWM amount and what moves it (LFO, Manual = fixed
  width, Env), then levels for Saw, Pulse, Sub (one octave down) and Noise.
- **HPF**: Boost (extra low end), Flat, Thin, Thinner.
- **VCF**: Freq, Res (self-oscillates at the top), Env amount and +/- direction, LFO, Key follow.
- **ENV & VCA**: one A D S R for filter and loudness, like the originals. VCA Gate = organ-style
  on/off loudness while the envelope still moves the filter.
- **CHORUS**: Off, I, II, I+II, and Depth.
- **TAPE** (lofi): Wow (tape wobble), Warmth (tape saturation), Tone (darker to the left),
  Hiss (tape hiss and a little vinyl crackle, only while you play), Crush (lower sample rate
  and bits, sampler style). All off at zero.
- **SPACE**: a small reverb, Mix and Size.
- **VOICES**: 6, 8, 12 or 16 voices; Mode Poly, Unison (all voices on one note, spread by
  Detune) or Mono; Glide.
- **PLAYING**: Velocity (playing harder opens the filter and gets louder), Analog, what the
  mod wheel does (Vibrato, Wah, Open = brighter, Tremolo), how much (Wheel Amt) and how fast
  (Wheel Rate: at the bottom it follows the LFO's Rate and Sync, above that its own speed from
  0.3 to 15 Hz), Bend range.
- **OUTPUT**: Volume.
- Pitch and mod wheels on screen, Oct - / Oct + for the on-screen keys.
- Double-tap any fader to reset it.

## Playing it from a keyboard

- Pitch bend and mod wheel work out of the box. Aftertouch adds to the mod wheel. The sustain
  pedal (CC 64) holds chords. Program change picks a sound.
- Same CC block as the other OpenBeatz synths: CC 70 Freq, 71 Res, 72 Env, 73 VCF LFO,
  74 Attack, 75 Decay, 76 Sustain, 77 Release, 78 Wow, 79 Warmth, 80 Space Mix, 81 Volume.
- **MIDI Learn**: tap **MIDI Learn**, tap any fader or switch, then move a knob, fader or pad
  on your keyboard. Tap it again to cancel, **Clear** to unassign, **Reset all** for the default
  map. Tap **MIDI Learn** again when done. Saved with your session.

## Sounds (32, all original)

- Keys: Velvet Keys, Sunday Chords, Lofi Study Keys, Mellow Square Keys, Dusty Tines, Tremolo Keys (move the wheel), Wah Keys (move the wheel),
  Jazz Organ, Smoky Clav (wheel = wah).
- Pad: Warm Blanket, Late Night Strings, Cassette Pad, Hazy Choir, Sunset Swell, Dream Sweep.
- Bass: Round Poly Bass, Neo Soul Bass, Plucky Sub, Funk Unison Bass.
- Lead: Soul Sine Lead, Fat Unison Lead, Soft Flute Lead.
- Brass: Soul Brass, Soul Stab, Deep Chord.
- Pluck: Glass Pluck, Kalimba Dream, Lofi Bell, Funk Pluck.
- Lofi: Worn Tape Keys, Bitcrushed Chords, Vinyl Dreams.

## Put it on your iPad

Same steps as the other OpenBeatz synths. You need your Mac with Xcode, your iPad and a cable.

1. Plug in the iPad and unlock it.
2. On the Mac, run `plugins/poly/ios/open-in-xcode.sh`. Xcode opens the project.
3. In Xcode, pick the scheme **OpenBeatzPoly_Standalone** and your iPad as the device.
4. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
5. Press **Run**. The "OpenBeatz Poly" app appears on the iPad.
6. Open the app once. After that the AUv3 shows up in AUM, Loopy Pro, Cubasis, GarageBand and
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

The test plays every sound and checks the voice limit, pitch bend, mod wheel, MIDI learn and
that a saved session restores. `OpenBeatzPolyTest --screenshot screen.png` draws the screen.
`tools/poly_render.cpp` renders a demo WAV of every sound (chords, bass lines, leads).

## Names and licence

No trademarks in names: the plugin and its sounds use OpenBeatz names only. The engine is written
from scratch: polyBLEP oscillators, a zero-delay-feedback 4-pole filter built from the method in
Vadim Zavalishin's free book "The Art of VA Filter Design" (a description, not code), and our own
chorus, tape and reverb. No GPL code is used. Like the rest of this repository it is AGPL-3.0 for now.
