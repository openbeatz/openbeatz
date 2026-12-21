OB PALETTE 1.0 for MPC  (OpenBeatz)
A four-module colour console: TONE -> MOTION -> SPACE -> TEXTURE, 5 effects each, 20 in all.
Built with Akai/inMusic's official MPC plugin format (VST2 folder), so the same folders load on:
  - MPC Sample, stock firmware 1.4 or later  (as Knob FX / Input FX)
  - MPC Sample with SampQOL                   (Knob FX and PAD FX inserts)
  - MPC Sample with DFOS                      (loads inMusic VST2 effects; not tried yet)
  - MPC One / Live / X / Key / Force on MPC OS 3.10.1+ (as insert effects, all settings visible)
NOT TESTED ON A REAL MPC YET. A faulty plugin can crash the MPC: save your project before trying.

INSTALL (MPC Sample)
 1. MPC Sample: MIDI Config > Dev Enhancements (Beta) ON, then Custom Plug-In Support ON (once).
 2. Project screen > SD Card Access. The card shows up on the computer.
 3. Make a folder called exactly  VST2 Plugins  at the top of the card (if it isn't there).
 4. Copy the folders that start with "OpenBeatz - VST - " into it, as they are.
 5. Eject the card on the computer, then leave SD Card Access on the MPC.
 6. The effects are at the bottom of the FX Select list.
Remove one = delete its folder the same way.

THE FIVE PLUGINS
 OB Palette          knobs: Scene, Amount, Mix          SHIFT: Tone, Speed, Drift
                     Scene picks all four modules at once. The other knobs lean on the scene,
                     50% = as designed (Tone: Flat = as designed).
 OBP Tone            knobs: Type, Amount, Tone          SHIFT: Sense, Level, Mix
                     Drive, Polish, Fuzz, Growl, Swell
 OBP Motion          knobs: Type, Rate, Amount          SHIFT: Drift, Level, Mix
                     Double, Vibrato, Phaser, Tremolo, Pitch (Rate = interval, -1 oct .. +1 oct)
 OBP Space           knobs: Type, Time, Amount          SHIFT: Drift, Echo Lvl, Mix
                     Bucket (analog delay), Tape (echo), Verb (chamber>room>plate>hall>cloud),
                     Splice (loop delay, Time = note value at the project tempo), Reverse
 OBP Texture         knobs: Type, Amount, Style         SHIFT: Tone, Level, Mix
                     Filter (Style: Low-pass / Tilt / High-pass), Squash, Cassette, Warp, Static
 Type "Off" is at the top end of each Type knob.

SCENES (OB Palette)
 Manual (uses the module settings, set them on a big MPC), Warm Glow, Lofi Keys, Dusty Tape,
 Soul Trem, Chorus Dream, Phase Funk, Dub Echo, Cloud Pad, Reverse Dream, Octave Up, Sub Octave,
 Fuzz Wall, Fuzz Phase, Growl Synth, Howl Pad, Old Radio, Warped Record, Glitch Splice,
 Analog Slap, Smashed Drums, Vibe Machine, Ambient Swell, Broken Tape, Phone Line,
 Space Chorus, Backwards Haze, Lofi Filter

NOT IN 1.0 (no footswitches / MIDI for effects on the Sample): Capture looper, Gesture recording,
tap tempo (Splice follows the project tempo instead).

Our own code (AGPL-3.0-or-later). OpenBeatz is not affiliated with any pedal maker or with Akai/inMusic.
