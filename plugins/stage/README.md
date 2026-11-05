# OpenBeatz Stage (stage keyboard app for iPad and Mac)

Every OpenBeatz instrument in one app, set up like a stage keyboard, and driven from an Arturia
KeyLab Essential mk3. Version 1.0 (shown in the app name and on screen; every test build gets the
next number).

- **E-Piano**: tine, reed and electric grand keys.
- **Mono**: fat 3-oscillator mono bass and lead.
- **Poly**: warm 80s poly with chorus.
- **Penta**: two-oscillator analog poly with sync and poly-mod.
- **FM**: 6-operator FM, loads classic .syx banks.

Each instrument is the same code as its own single app (`plugins/epiano`, `mono`, `poly`, `penta`,
`fm`), built in unchanged, so it sounds exactly the same (the smoke test checks this sample for
sample), with the same sounds, pitch bend, mod wheel, MIDI Learn and CC map. Switching keeps every
instrument's settings; your session saves all of them plus which one is picked.

## On screen

- Top: tap an instrument. Top right: whether the KeyLab is linked.
- Under it: the playing sound, with `<` / `>` for the previous / next sound.
- **Sounds**: every instrument's sounds side by side. Tap one to play it.

## Effects

**FX** (next to **Sounds**) opens the playing instrument's effects, in this order:

- **Drive**: tube overdrive (drive, tone, level).
- **Mod**: phaser, flanger, chorus, tremolo or auto-pan (rate, depth, mix).
- **Delay**: tape echo (darker, a little wobble), clean digital, or ping-pong (time, repeats, tone, mix).
- **Reverb**: spring, room, hall or studio plate (decay, tone, mix).

Each instrument keeps its own effects, saved with the session; everything starts off. Picking a
type switches that effect on. When you change instrument, the old one's delay and reverb ring out.
Double-tap a knob to put it back. All the effects are our own code (`Source/StageFX.cpp`).

## Loop mode (looper)

**Loop** (next to **FX**, or the KeyLab's **Loop** button) turns OB Stage into a looper: 8 tracks of
audio or MIDI loops that start and stop on the bar, launched from the KeyLab pads, with the faders as
track volumes and the transport buttons for play, stop, overdub, undo, tap tempo and click. See
[`plugins/looper/README.md`](../looper/README.md). The app asks for the microphone once, so loops can
also record an audio input.

## Favorites

16 favorite slots, laid out like the KeyLab's pads (bank A: 1-4 on top, 5-8 below; bank B: 9-16).
Each holds an instrument and a sound.

- Tap a filled slot to play it. Tap an empty slot to save the playing sound there.
- Instrument colours: right-click an instrument button (or turn on **Edit** and tap it) to pick
  its colour; the app and the KeyLab pads use it.
- **Edit** on: tapping a slot offers "Save here", "Clear", and picking a pad / control for it.
- **MIDI**: pick a pad, button or key (any controller) for next / previous favorite, sound or
  instrument. Picked controls don't play notes on the instruments. "Back to the defaults" sets the
  KeyLab pads to favorites 1-16 again (pads send notes 36-51 on channel 11 in DAW mode).

## From the KeyLab Essential mk3

1. Plug the KeyLab into the iPad (USB) or Mac and open the **OB Stage** app (the stand-alone app;
   the plugin inside AUM / Logic leaves the keyboard alone).
2. Press **Prog** on the KeyLab until it shows **DAW** (the app also asks for this when it links).
   The dot at the top right of the app turns green: "KeyLab linked".
3. The KeyLab screen shows the instrument and sound. Then:
   - **Turn the big knob**: browse every sound of every instrument (one long list). The name shows
     on the KeyLab with a `>` in front, and the app opens the sound list so you can see where you are.
   - **Press the big knob**: load that sound. (No press for 6 seconds: back to what's playing.)
   - **Buttons under the screen**: `<Inst` / `Inst>` jump to the previous / next instrument,
     `<Snd` / `Snd>` load the previous / next sound right away.
   - **Pads**: favorites 1-8 (press Pad Bank for 9-16). Empty pads glow soft white; filled ones
     light in their instrument's colour, bright for the one playing.
4. The other knobs and faders reach the instrument as usual, so MIDI Learn works with them.

How it works: the KeyLab has a second USB-MIDI port called "DAW". The app opens that port, says
"a DAW is here" (the same messages Ableton Live's KeyLab script uses), writes text and an icon to
the screen, labels the four buttons, and reads the knob (CC 116, relative), its press (CC 117) and
the buttons (CC 44-47). See `Source/KeyLab.cpp`.

## Put it on your iPad

1. Plug in the iPad (or use Wi-Fi once paired) and unlock it.
2. On the Mac, run `plugins/stage/ios/open-in-xcode.sh`. Xcode opens the project.
3. Pick the scheme **OpenBeatzStage_Standalone** and your iPad, and press **Run**.

Free Apple account: to reuse the id of an app you took off the iPad, e.g. Penta:
`OBZ_BUNDLE_ID=com.openbeatz.penta plugins/stage/ios/open-in-xcode.sh` (installing replaces that app).

Private e-piano recordings (local builds only, never commit them): pass the same
`-DOBZ_STUDIO_BANK=...` / `-DOBZ_STUDIO_REED_BANK=...` options as `plugins/epiano`.

## Build on a Mac (AU + app)

```bash
cmake -S plugins/stage -B build/stage -G Xcode
cmake --build build/stage --config Release
cp -R "build/stage/OpenBeatzStage_artefacts/Release/AU/OpenBeatz Stage.component" ~/Library/Audio/Plug-Ins/Components/
```

## Check it without a host

```bash
cmake -S plugins/stage -B build/stage -DOBZ_BUILD_TESTS=ON
cmake --build build/stage --target OpenBeatzStageTest
build/stage/OpenBeatzStageTest_artefacts/*/OpenBeatzStageTest
```

## Adding more instruments later

Add the plugin folder to the `foreach(s ...)` list in `CMakeLists.txt`, and one line to the table
and the constructor in `Source/StageProcessor.cpp` (raise `NumInstruments`).
