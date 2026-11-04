# OpenBeatz EPiano plugin (AUv3 for iPad, AU for Mac)

The same synthesized electric piano as KICK's Plugin program, packaged for iPad music apps
(AUM, Loopy Pro, Cubasis, GarageBand, Logic for iPad and others) and Mac (Logic, GarageBand, MainStage).

The sound is not copied: the plugin builds straight from
`Kick/modules/engine/audio_program/synth/epiano/EPianoEngine.h`, so any sound change made for KICK
shows up here on the next build, and the other way round.

## What's in it

- All factory presets (host preset menu, or the menu at top right).
- Model switch (Tine, Reed, Grand) and 12 knobs: Filter, Bark, Decay, Bell, Trem Depth, Trem Rate, Vel Sens,
  Release, Spread, Level, Drive, Chorus. Double-tap a knob to reset it.
- On-screen keys for quick testing.
- Same MIDI map as KICK: CC 70 to 81 move the knobs, CC 64 sustain, mod wheel adds tremolo,
  program change picks a preset.
- MIDI learn: tap **MIDI Learn**, tap a knob (or the model switch), then move a knob, fader or pad
  on your keyboard. Tap the knob again to cancel, **Clear** to unassign it, **Reset all** to go back
  to the KICK map. Tap **MIDI Learn** again when done. The map is saved with your session.
  If a knob jumps or only creeps, set that control to "Absolute" mode in your keyboard's
  editor software (Arturia MIDI Control Center for KeyLab).
- Settings are saved with your host's session.

## Put it on your iPad

You need: your Mac with Xcode, your iPad, and a cable. A free Apple account works (the app then
needs reinstalling every 7 days; a paid developer account makes it a year).

1. On the Mac, open Xcode > Settings > Accounts and sign in with your Apple ID (once).
2. Plug in the iPad and unlock it. If it asks, tap **Trust**.
3. On the iPad: Settings > Privacy & Security > **Developer Mode** > on (the iPad restarts).
   This option appears after the iPad has been connected to Xcode once.
4. On the Mac, run `plugins/epiano/ios/open-in-xcode.sh`. Xcode opens the project.
5. In Xcode, at the top, pick the scheme **OpenBeatzEPiano_Standalone** and your iPad as the device.
6. If Xcode shows a signing error: click the project, then each target ending in `_Standalone`
   and `_AUv3` > Signing & Capabilities > Team > your name.
7. Press **Run** (the play button). The "OpenBeatz EPiano" app appears on the iPad.
8. The first time, the iPad blocks it: Settings > General > VPN & Device Management > your
   Apple ID > **Trust**.
9. Open the app once. After that, the AUv3 shows up in your music apps under OpenBeatz.

## Build on a Mac (AU)

```bash
cmake -S plugins/epiano -B build/epiano -G Xcode
cmake --build build/epiano --config Release
cp -R "build/epiano/OpenBeatzEPiano_artefacts/Release/AU/OpenBeatz EPiano.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/epiano -B build/epiano -DOBZ_BUILD_TESTS=ON
cmake --build build/epiano --target OpenBeatzEPianoTest
```

The test plays a chord on every preset and checks the sound starts, stops, and restores from a save.

## License note

The engine and plugin are AGPL-3.0 like the rest of this repository. That's fine for testing on your
own devices. Selling on the App Store would need the engine relicensed, which OpenBeatz can do because
it wrote this code.
