# OpenBeatz Synths (one AUv3 for iPad, AU for Mac)

Mono, Poly, Penta and FM in one app and one plugin. Tap a name in the strip at the top to switch
synth. Version 1.0 (shown in the app name and on screen; every test build gets the next number).

- **Mono**: fat 3-oscillator mono bass and lead.
- **Poly**: warm 80s poly with chorus.
- **Penta**: two-oscillator analog poly with sync and poly-mod.
- **FM**: 6-operator FM, loads classic .syx banks.

Each synth is the same code as its own single app (`plugins/mono`, `poly`, `penta`, `fm`), built
in unchanged, so it sounds exactly the same (the smoke test checks this sample for sample), with
the same sounds, pitch bend, mod wheel, MIDI Learn and CC 70-81 map. Each synth keeps its own
settings and MIDI map; switching keeps them all, and your session saves all four plus which one
is picked.

Switching while you play: the old synth lets go of its notes and fades out in 40 ms, the new one
starts with the next note. Only the picked synth uses the processor.

The host's sound list (program change, preset menu in AUM etc.) is the picked synth's sounds.

## Put it on your iPad

1. Plug in the iPad (or use Wi-Fi once paired) and unlock it.
2. On the Mac, run `plugins/synths/ios/open-in-xcode.sh`. Xcode opens the project.
3. Pick the scheme **OpenBeatzSynths_Standalone** and your iPad, and press **Run**.
4. Open the "OB Synths 1.0" app once. The AUv3 then shows up in AUM, Loopy Pro, Cubasis,
   GarageBand and Logic for iPad under OpenBeatz as "OpenBeatz Synths 1.0".

It's one app with one extension, so it takes one of the free Apple account's 3 app slots.
If Apple says the App ID limit is reached (free accounts get 10 new ids a week), reuse the id of an
app you took off the iPad: `OBZ_BUNDLE_ID=com.openbeatz.poly plugins/synths/ios/open-in-xcode.sh`.

## Build on a Mac (AU)

```bash
cmake -S plugins/synths -B build/synths -G Xcode
cmake --build build/synths --config Release
cp -R "build/synths/OpenBeatzSynths_artefacts/Release/AU/OpenBeatz Synths.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/synths -B build/synths -DOBZ_BUILD_TESTS=ON
cmake --build build/synths --target OpenBeatzSynthsTest
build/synths/OpenBeatzSynthsTest_artefacts/*/OpenBeatzSynthsTest
```
