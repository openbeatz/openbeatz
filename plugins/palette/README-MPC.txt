OB PALETTE 1.1 for MPC  (OpenBeatz)
A four-module colour console: TONE -> MOTION -> SPACE -> TEXTURE, 5 effects each, 20 in all,
plus 27 ready-made scenes. ONE plugin; you move between rows with SHIFT+K1.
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

HOW TO PLAY IT
 SHIFT+K1 = Row: Scene, Tone, Motion, Space, Texture.
 K1, K2, K3 = the three dials of that row. SHIFT+K2 = Type, SHIFT+K3 = Level.
 Each value says what it is ("Amt 45%", "Drift 10%", "3.1Hz", "Room").

   Row      K1          K2           K3          SHIFT+K2      SHIFT+K3
   Scene    Scene       Amount       Mix         Order         Output
   Tone     Amount      Tone (tilt)  Sense       Tone type     Level
   Motion   Rate        Amount       Drift       Motion type   Level
   Space    Time        Amount       Drift       Space type    Echo level
   Texture  Amount      Style        Tone (tilt) Texture type  Level

 Picking a scene sets up all four rows; then change anything row by row.
 Scene "Manual" keeps whatever you set. "Off" is at the top end of each Type.
 Scene Amount leans the whole scene: 50% = as designed.

 Tone types:    Drive, Polish, Fuzz, Growl, Swell
 Motion types:  Double, Vibrato, Phaser, Tremolo, Pitch (Rate = interval, -1 oct .. +1 oct)
 Space types:   Bucket (analog delay), Tape (echo), Verb (Time: chamber>room>plate>hall>cloud),
                Splice (loop delay, Time = note value at the project tempo), Reverse
 Texture types: Filter (Style: Low-pass / Tilt / High-pass), Squash, Cassette, Warp, Static
 Order: T>M>S>X is the usual chain; the others move Texture or Space earlier.

SCENES
 Manual, Warm Glow, Lofi Keys, Dusty Tape, Soul Trem, Chorus Dream, Phase Funk, Dub Echo,
 Cloud Pad, Reverse Dream, Octave Up, Sub Octave, Fuzz Wall, Fuzz Phase, Growl Synth, Howl Pad,
 Old Radio, Warped Record, Glitch Splice, Analog Slap, Smashed Drums, Vibe Machine,
 Ambient Swell, Broken Tape, Phone Line, Space Chorus, Backwards Haze, Lofi Filter

NOT IN 1.1 (no footswitches / MIDI for effects on the Sample): Capture looper, Gesture recording,
tap tempo (Splice and synced rates follow the project tempo instead).

Our own code (AGPL-3.0-or-later). OpenBeatz is not affiliated with any pedal maker or with Akai/inMusic.
