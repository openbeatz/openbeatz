# OpenBeatz FM (AUv3 for iPad, AU for Mac)

A 6-operator FM synth in the classic 80s style, made for neosoul, R&B, hip hop and lofi. It plays
standard 6-operator FM `.syx` patch files (the 32-voice banks made for the famous 1983 FM keyboard,
and every editor and clone since), and adds OpenBeatz knobs on top so any old patch can be made
warmer, dustier or wider.

The engine (`engine/`) is our own code, plain C++ with no JUCE, so it can move to KICK later.

## What's in it

- 6 operators, all 32 algorithms, feedback, 4-stage envelopes, keyboard level and rate scaling,
  velocity, pitch envelope, LFO (6 shapes, delay, pitch and amp modulation), fixed-frequency operators.
- 21 OpenBeatz sounds: FM keys (Glass, Velvet, Dusty, Ballad Shimmer), Funk Clav, Drawbar Organ,
  basses (Solid Sub, Rubber Funk, Knock 808 with glide, Wood Pluck), mallets and bells (Marimba,
  Kalimba, Vibes, Music Box, Glow Bell, Glass Pluck), pads (Crystal, Warm Choir, Haze Strings),
  Sine Whistle Lead (legato glide) and Soul Brass Stab.
- **Load .syx**: pick any 32-voice bank or single-voice file; its patches appear under the
  factory sounds. **Save bank** writes the loaded bank (or the OpenBeatz sounds) as a `.syx` file.
- 12 knobs that work on any patch: Tone (brightness), Attack, Decay, Release, Vel Sens, Warmth
  (low-pass), Chorus, Vintage (80s converter grit), Wobble (tape wow/flutter), Spread (stereo and
  detune), Glide, Level. Double-tap a knob to reset it. Loaded patches keep your knob settings, so
  you can set up "dusty" once and browse a whole bank through it.
- Poly, Mono and Legato voice modes (16 voices).
- A screen that shows the patch name and draws its algorithm (pink = operators you hear).
- Expressive playing: pitch bend with a selectable range (+/- 1, 2, 3, 5, 7, 12 or 24 semitones),
  mod wheel set to Vibrato, Brightness (opens up the FM bite) or Tremolo, aftertouch adds vibrato,
  CC 64 sustain, program change picks a sound.
- Same MIDI map as the e-piano and KICK: CC 70 to 81 move the 12 knobs.
- MIDI learn (same as the e-piano): tap **MIDI Learn**, tap a knob (or Voice, Bend, Mod wheel),
  then move a knob, fader or pad on your keyboard. Tap it again to cancel, **Clear** to unassign,
  **Reset all** to go back to the default map. Tap **MIDI Learn** again when done. The map is saved
  with your session. If you learn CC 1 onto a knob, the wheel moves that knob instead.
- Everything (knobs, chosen sound, loaded bank) is saved with your host's session.

## Put it on your iPad

Same steps as the e-piano. You need your Mac with Xcode, your iPad and a cable. A free Apple
account works (the app then needs reinstalling every 7 days).

1. Plug in the iPad and unlock it.
2. On the Mac, run `plugins/fm/ios/open-in-xcode.sh`. Xcode opens the project.
3. In Xcode, at the top, pick the scheme **OpenBeatzFM_Standalone** and your iPad as the device.
4. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
5. Press **Run** (the play button). The "OpenBeatz FM" app appears on the iPad.
6. If the iPad blocks it: Settings > General > VPN & Device Management > your Apple ID > **Trust**.
7. Open the app once. After that, the AUv3 shows up in your music apps (AUM, Loopy Pro, Cubasis,
   GarageBand, Logic for iPad) under OpenBeatz.

To load your own patch banks on the iPad, put the `.syx` files in the Files app (iCloud Drive or
On My iPad), then tap **Load .syx**.

## Build on a Mac (AU)

```bash
cmake -S plugins/fm -B build/fm -G Xcode
cmake --build build/fm --config Release
cp -R "build/fm/OpenBeatzFM_artefacts/Release/AU/OpenBeatz FM.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/fm -B build/fm -DOBZ_BUILD_TESTS=ON
cmake --build build/fm --target OpenBeatzFMTest
```

The test plays every sound, loads a bank, and checks a saved session restores.
`tools/fm_render.cpp` renders demo WAVs of every sound (or of every patch in a `.syx` file).

## Names and licence

No trademarks in names: the plugin and its sounds use OpenBeatz names only. The engine is written
from scratch; its envelope, level and velocity curves follow published measurements of the
original hardware (as documented by the Apache-2.0 "Music Synthesizer for Android" project).
No GPL code is used, so OpenBeatz can relicense its own code later (for example for the App Store).
Like the rest of this repository it is AGPL-3.0 for now. Classic factory patch banks are not
included; load your own.
