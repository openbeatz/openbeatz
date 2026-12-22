OB PALETTE 1.2 for MPC  (OpenBeatz)
A four-module colour console: TONE -> MOTION -> SPACE -> TEXTURE, 5 effects each, 20 in all,
plus 27 ready-made scenes, in ONE plugin with six fixed knobs.
Built with Akai/inMusic's official MPC plugin format (VST2 folder), so the same folder loads on:
  - MPC Sample, stock firmware 1.4 or later  (as Knob FX / Input FX)
  - MPC Sample with SampQOL                   (Knob FX and PAD FX inserts)
  - MPC Sample with DFOS                      (loads inMusic VST2 effects; not tried yet)
  - MPC One / Live / X / Key / Force on MPC OS 3.10.1+ (as insert effects, all settings visible)
NOT TESTED ON A REAL MPC YET. A faulty plugin can crash the MPC: save your project before trying.

INSTALL (MPC Sample)
 1. MPC Sample: MIDI Config > Dev Enhancements (Beta) ON, then Custom Plug-In Support ON (once).
 2. Project screen > SD Card Access. The card shows up on the computer.
 3. Make a folder called exactly  VST2 Plugins  at the top of the card (if it isn't there).
 4. Copy the folder "OpenBeatz - VST - OB Palette" into it, as it is.
    Had 1.0? Delete its 5 old "OpenBeatz - VST - OB Palette..." folders first.
 5. Eject the card on the computer, then leave SD Card Access on the MPC.
 6. OB Palette is at the bottom of the FX Select list.

HOW TO PLAY IHOW TO PLAY IT
 K1 Scene    picks all four modules at once (27 scenes, plus Manual)
 K2 Amount   how much colour: drive, wobble, texture. 50% = as the scene was designed
 K3 Mix      dry .. wet
 SHIFT+K1 Tone    Dark .. Flat .. Brite
 SHIFT+K2 Speed   faster or slower; shows the real rate or echo time ("3.1Hz", "350ms", "1/8")
 SHIFT+K3 Space   how much echo / reverb. 50% = as designed, 0% = none
 The knobs keep their names; each value says what it is.

 What each scene uses (module types):
 Tone:    Drive, Polish, Fuzz, Growl, Swell
 Motion:  Double, Vibrato, Phaser, Tremolo, Pitch
 Space:   Bucket (analog delay), Tape (echo), Verb, Splice (loop delay at the project tempo), Reverse
 Texture: Filter, Squash, Cassette, Warp, Static
 On MPCs with a screen (One/Live/X/Key/Force) every module setting is there too; pick
 Scene "Manual" to build your own.

l, Warm Glow, Lofi Keys, Dusty Tape, Soul Trem, Chorus Dream, Phase Funk, Dub Echo,
 Cloud Pad, Reverse Dream, Octave Up, Sub Octave, Fuzz Wall, Fuzz Phase, Growl Synth, Howl Pad,
 Old Radio, Warped Record, Glitch Splice, Analog Slap, Smashed Drums, Vibe Machine,
 Ambient Swell, Broken Tape, Phone Line, Space Chorus, Backwards Haze, Lofi Filter

NOT IN 1.2 (no footswitches / MIDI for effects on the Sample): Capture looper, Gesture recording,
tap tempo (Splice and synced rates follow the project tempo instead).

Our own code (AGPL-3.0-or-later). OpenBeatz is not affiliated with any pedal maker or with Akai/inMusic.
