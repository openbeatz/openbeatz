# OpenBeatz Studio (OB Studio)

The recording half of OpenBeatz: an open-source clip-launching recorder for the Mac and iPad.
OB Stage stays the live-performance app; OB Studio is where songs get recorded.

![OB Studio](icon/OBStudio.png)

## What it does (version 2.6)

- **Audio and MIDI tracks** (up to 16). Audio tracks record an input of your audio interface: guitar,
  keys, vocals, a mic. Pick a mono input or a stereo pair per track, and hear it while armed (Hear: Auto),
  always (In) or never (Off). MIDI tracks record notes from any keyboard and play them on the track's
  instrument.
- **Plug in an interface and it is used** (Mac): Studio switches to it the moment it appears (inputs and
  outputs), says "Using ..." and remembers it. Unplug it and Studio falls back to the Mac's own sound;
  plug it back in and it returns. On iPad / iPhone the system does this by itself.
- **Clips and scenes.** Each track has 8 clip slots. Arm a track, tap an empty slot: it records
  from the next bar; tap again: it finishes on the bar and loops. Tap a clip to stop / play it on the bar.
  Scenes on the right launch a whole row. Rec (top bar) records every armed track into the picked
  scene, or overdubs a MIDI clip that's playing. Launch quantize: now / beat / bar / 2 / 4 bars.
  Fixed record lengths (1-16 bars), count-in, click, tap tempo, MIDI record quantize (1/8, 1/16, 1/32).
  **Recording starts when you play**: with the clock stopped (and Count-in off), tap an empty slot and
  it waits; your first note (MIDI track) or first sound (audio track) starts the clock and the
  recording, so you never miss the start. Settings > "Recording a clip starts" switches this to
  "right away, or after a count-in".
  **Swipe a clip up to delete it** (it turns red; let go to delete). Hold a clip (or right-click) for
  its menu: rename, duplicate, delete, import an audio file, export it as WAV,
  or **send it to OB SPL3000** (next empty pad). On the Mac you can drop audio files on clip slots.
  Transport buttons (Play, Stop, Rec, Take, Tap, Click, Count-in) have icons and react the moment
  you touch them.
- **Instruments and effects on every track.** Tap the slots in the bottom bar:
  - every OpenBeatz app, built in: OB EPiano, Mono, Poly, Penta, FM, Tonewheel, **OB SPL3000**,
    **OB Stage** (all instruments + Stage FX + its Looper) and **OB FX** (Stage's drive, mod, delay,
    reverb and lofi as an effect for any track);
  - your plugins: **AUv3** on iPad; **AU, AUv3 and VST3** on the Mac (instruments = VSTi).
    Audio Units (every AUv3 app on the iPad) show up in the slot menus by themselves, by maker.
    VST3 and LV2 on the Mac: press Plugins and scan once.
  - 4 effect slots per track and 4 on the master (Master FX).
- **Send effects A and B.** Every track has an A and a B knob (beside Pan): how much of it goes to
  send effect A (a plate reverb to start with) and B (a ping-pong delay). Tap A or B under Master FX
  to change their effects (any effect, yours too) and how loud they come back.
- **EQ and compressor on every track.** Pick a track: at the right of the bottom bar are Cut (low
  cut, takes away rumble and mud), Low, Mid (with its Freq knob) and High, a little EQ curve, and
  Comp (one knob: a little evens things out, a lot squashes; the level stays about the same). The
  thin amber bar beside Comp shows how much it is turning down. They work after the track's
  effects, before the fader. Double-click any knob to reset it. Saved with the session; Undo works.
- **Glue on the master.** Tap Master FX: the Glue knob is a gentle bus compressor for the whole
  mix (2:1 up to 4:1, ignores the deep lows so the kick doesn't pump everything). 30-50% is a good
  start. It works before the master fader and the limiter.
- **Master limiter** (on by default): nothing goes over -0.3 dB, live or in a take. The Limiter
  button gets an amber edge while it works.
- **Change the tempo any time**, with audio clips too: they are time-stretched to the new tempo
  (same pitch, Signalsmith Stretch). The stretched copy is made in the background in a second or two;
  until then the clip plays slowed down / sped up like a record, so it never falls out of time.
- **Edit a clip** (long-press it, Edit notes... / Edit audio...): a piano roll for MIDI clips (tap to add a
  note, tap a note to remove it, drag to move, drag its right edge to resize, quantize, octave, length) and
  trim, fades, gain, reverse and normalise for audio clips. Changes land when you let go, while the clip
  keeps playing, and each one can be undone
- **MIDI clock** (Settings > Live): send Studio's tempo, Start and Stop to a drum machine, synth or
  another app; or follow the MIDI clock coming in (tempo, Start, Stop).
- **Headphones (cue)**: pick a second pair of outputs of your interface (turn them on in the audio
  settings first). The S buttons become **Cue**: cued tracks play in your headphones (with none cued,
  the headphones get the whole mix), and the click can play only there ("Click plays on").
- **Undo / Redo** (buttons in the second bar, Cmd+Z / Shift+Cmd+Z, KeyLab Undo / Redo): recordings,
  overdubs, deleted / duplicated / renamed clips, volume, pan, sends, track names and colours,
  instruments and effects, adding, deleting and moving tracks. Mute, solo, arm and launching are
  playing, not editing, so they aren't undone.
- **Autosave**: every minute while there are changes, into Documents/OB Studio/_Autosave. If Studio
  didn't close properly, it asks "Get your work back?" the next time it opens.
- **Stuck notes**: a note you start on a track always ends on that track, even if you pick or arm
  another track before letting go (the sustain pedal too). Press **Stop twice** to silence every
  instrument if anything still hangs.
- **Mixer**: volume, pan, mute, solo, arm, meters, master volume.
- **Takes and export.** The red **Take** button records everything you hear (without the click) as a
  32-bit float WAV at your interface's sample rate, optionally with every track as its own file
  (stems, in Settings). **Export** then makes WAV (16 / 24 / 32-bit float), AIFF, FLAC or MP3
  (128-320 kbps) at 44.1, 48, 88.2 or 96 kHz, with dither and normalise if you want.
- **Recording quality**: Settings shows the audio interface, its inputs and outputs, sample rate and
  buffer size, plus how audio clips are saved (24-bit or 32-bit float) and how much recording memory
  to keep. Recordings are shifted by the interface's own delay so they land on the beat.
- **Sessions**: **Save** and **Open** are always in the second bar (Save * = unsaved changes; Cmd+S on
  the Mac). The first Save asks for a name. Sessions save to Documents/OB Studio/<name>/ (Session.obstudio + Audio/ + Takes/ + Exports/).
  On iPad that folder is in the Files app (On My iPad > OB Studio). Plugins are saved with their settings.
- **Akai APC40 MK2.** Plug it in (USB) and it lights up: Studio switches it to its clip-launch mode with
  the introduction message from Akai's published APC40 MK2 protocol. A red box on the screen shows the 8 tracks x 5 scenes its pads play.
  - Pads: launch / stop / record a clip (track colour = has a clip, green = playing, red = recording,
    blinking = waiting for the bar, faint red = empty slot on an armed track). **Shift + pad: delete that clip** (no undo yet).
  - Arrows move the box by one (Shift or Bank: a whole page). Scene buttons launch a row
    (Shift + scene: just pick it). Clip Stop, Stop All Clips (Shift + Stop All stops the clock).
  - Track Select, Activator (mute), Solo, Record Arm; Master picks the master (its effects).
    Shift + Track Select 1-5: launch quantize (now, beat, bar, 2 bars, 4 bars).
  - Faders: volume (0 dB at about three quarters, top = +6 dB); master fader: master volume.
  - Top knobs: pan (Pan button) or MIDI CC 48-55 to the picked track (User button, for MIDI Learn).
    Sends does nothing yet (no return tracks).
  - Right knobs: the picked instrument / effect's first 8 settings. Device arrows (the first two
    buttons under the knobs) = the track's previous / next device, Bank arrows = settings 9-16 ...,
    On/Off = bypass, Lock = keep these knobs on this device, Clip/Dev View or Detail View = open its
    window. Shift + one of the 8 buttons = settings bank 1-8.
  - Play (again = stop), Record = Take, Session = session record (the foot pedal too), Metronome,
    Tap Tempo, the Tempo knob (Shift = fine), Nudge -/+ = tempo -1 / +1 BPM.
  - The APC's pads and knobs never play the instruments, so it can sit next to your keyboard.
- **Controllers.** KeyLab Essential mk3 in DAW mode: Stop, Play, Rec (session record), Loop (launch
  scene), << / >> (track), Metronome, Tap, Save, Punch (arm); big knob = scene, press = launch the clip;
  the screen buttons are < Track, Track >, Scene, Stop; the KeyLab screen shows the track and clip.
  MPK Mini Plus: << / >> track, Stop, Play, Rec. Every other note / knob goes to the armed (or picked)
  MIDI track, so MIDI Learn in the OB instruments works as always.

## Not yet (next steps)

- Arrangement view (timeline), clip editing (piano roll, audio trim / fades), automation.
- Plugin latency compensation.
- MP3 uses the small shine encoder, which needs headroom: MP3s come out about 3 dB quieter than the WAV.
  (A LAME-based encoder would fix that.)
- Hosting VST2 (Steinberg no longer licenses its SDK).

## Build

```
# Mac app (AU / AUv3 / VST3 hosting):
cmake -S plugins/studio -B build/studio -G Xcode
cmake --build build/studio --config Release --target OpenBeatzStudio
open "build/studio/OpenBeatzStudio_artefacts/Release/OB Studio.app"

# iPad (AUv3 hosting); a free Apple account allows 3 apps, so reuse an id you freed:
OBZ_BUNDLE_ID=com.openbeatz.penta plugins/studio/ios/open-in-xcode.sh   # scheme OpenBeatzStudio

# Tests (no screen, no sound card):
cmake -S plugins/studio -B build/studio-test -DOBZ_BUILD_TESTS=ON
cmake --build build/studio-test --target StudioEngineTest Apc40Test StudioHostTest
```

Private e-piano banks: `-DOBZ_STUDIO_BANK=... -DOBZ_STUDIO_REED_BANK=...` exactly like OB EPiano and
OB Stage (local builds only, never commit a bank).

## Code

| | |
|---|---|
| `engine/StudioEngine.*` | tracks, clips, transport, recording, mixer, take recorder (no screen; tested) |
| `../common/OBZChannel.h` | the channel strip: EQ, compressor and Glue (plain C++, shared with other apps) |
| `engine/Exporter.*` | export to WAV / AIFF / FLAC / MP3, sample-rate conversion, loading audio files |
| `Source/PluginHost.*` | makes OpenBeatz apps and scanned plugins; saving their identity + settings |
| `Source/ObFx.h` | Stage's effects chain as a track effect |
| `Source/Apc40.*` | Akai APC40 MK2: pads, buttons, knobs and lights, from Akai's published protocol (tested with a pretend APC) |
| `Source/SessionFile.*` | saving / opening sessions |
| `Source/StudioApp.*` | audio device, MIDI controllers, KeyLab screen, sessions, takes |
| `Source/ClipGrid.*`, `Source/Panels.*` | the screens |
| `Tests/` | `StudioEngineTest` (engine + export), `Apc40Test` (the APC40 MK2), `StudioHostTest` (every OB app plays in Studio, save / open) |

Studio compiles each OpenBeatz app from its own folder (like OB Stage does), so an update to any
instrument, SPL3000, Stage or the Looper is in the next Studio build automatically.

## Trademarks

Akai, APC and APC40 are trademarks of inMusic Brands; Arturia and KeyLab are trademarks of Arturia.
They are named only to say which controllers OB Studio works with. OpenBeatz is not affiliated with,
or endorsed by, any of them.
