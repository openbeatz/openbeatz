OPENBEATZ EFFECTS 1.0 for MPC  (OpenBeatz)
23 effects in Akai/inMusic's official MPC plugin format ("VST2 Plugins" folder):
  OB Amp, OB Mic Pre, OB Rack, OB Beat FX, and 19 single effects:
  OB Filter, OB Delay, OB Reverb, OB Lofi, OB Drive, OB Compressor, OB Duck, OB Limit,
  OB Env Filter, OB Punch, OB Tape, OB EQ, OB Kill EQ, OB Width, OB Pitch,
  OB Chorus, OB Flanger, OB Phaser, OB Tremolo.
Runs on: MPC Sample stock firmware 1.4 or later (Knob FX and Input FX), MPC Sample with SampQOL,
MPC One / Live / X / Key / Force on MPC OS 3.10.1+ (as insert effects).
NOT TESTED ON A REAL MPC YET. A faulty plugin can crash the MPC: save your project before trying.

INSTALL (MPC Sample)
 1. MPC Sample: MIDI Config > Dev Enhancements (Beta) ON, then Custom Plug-In Support ON (once).
 2. Project screen > SD Card Access. The card shows up on the computer.
 3. Make a folder called exactly  VST2 Plugins  at the top of the card (if it isn't there).
 4. Copy the "OpenBeatz - VST - ..." folders into it, as they are (all of them, or just the ones you want).
 5. Eject the card on the computer, then leave SD Card Access on the MPC.
 6. The effects are at the bottom of the FX Select list (and in the Input FX list).

EVERY OB EFFECT PLAYS THE SAME WAY
 K1 K2 K3      the three dials of the current row. Each value says what it is ("Fdbk 40%").
 SHIFT+K1      Row: moves the dials to the next set of settings (Main, Tone, ...).
 SHIFT+K2      Preset: a ready-made sound for the whole effect. Turn away and back to reload one.
 SHIFT+K3      Output level.
 The first row is always the main three. Every setting is saved with the project.

PLAY THROUGH IT LIVE AND RECORD IT INTO A PAD (guitar, keys, mic in the MPC's inputs)
 1. Input Config: Source = your input, Monitor = On, Rec Input Effects = On.
 2. Put OB Amp (guitar/bass), OB Mic Pre (vocal/acoustic) or any OB effect / OB Rack on Input FX.
 3. Play: you hear it with the effect. Sample Record: what goes into the pad includes the effect.
    Rec Input Effects Off = you hear the effect but the pad gets the dry sound (re-amp later).
 ON A SAMPLE: put the effect on Knob FX, then Sample Record with Source = Resample to print the pad
 with the effect into a new sample.
 Guitar: OB Amp's Setup row has In (input level, +6 dB = a guitar in one jack). Turn it down if it
 breaks up too early, up if it sounds weak. One jack or both, it works out the guitar's signal.

OB RACK: STACKING
 Four slots in a chain, 1 > 2 > 3 > 4. Row "Chain 1-3": K1/K2/K3 pick the effect in slots 1-3;
 row "Slot 4 + mix": slot 4 and the dry/wet of the whole chain. Then three rows per slot reach every
 setting of that slot's effect (same rows as the single effects). Presets are whole chains.
 A new effect in a slot starts from its own defaults. Long chains with reverb + pitch cost the most CPU:
 check Usage Monitor on the MPC.

OB BEAT FX: PERFORM FROM THE KNOBS (effects get no pads/MIDI on the MPC Sample)
 Row "Play": K1 Stop (turn up = the beat stops, down = spin up), K2 Repeat (turn up through
 1/4, 1/8, 1/16, 1/32, triplets; all the way down = off), K3 Reverse. Row "Gate + sweep": gate in time,
 a filter sweep (left low-pass, right high-pass) and its resonance. Follows the project tempo.

THE ROWS
OB AMP
   Amp            K1 Gain       K2 Verb       K3 Lvl
   Tone           K1 Bass       K2 Mid        K3 Treb
   Trem + gate    K1 Trem       K2 Speed      K3 Gate
   Pedals         K1 Comp       K2 Pedal      K3 Wah
   Setup          K1 Amp        K2 Cab        K3 In
   Mix            K1 Mix        K2 -          K3 -
   Presets: Clean, Clean Neo Soul, Clean Pushed, Surf Spring, Vintage Trem, Funk Wah, Warm, Warm Cranked, Blues Lead, Drive, Drive Lead, Rock Rhythm, Bass, Bass Growl, Bass Round

OB MIC PRE
   Main           K1 Drive      K2 Comp       K3 Lvl
   Tone           K1 Body       K2 Tone       K3 DeEss
   Space          K1 Verb       K2 Size       K3 Echo
   Setup          K1 Pre        K2 LoCut      K3 Time
   Input          K1 In         K2 -          K3 -
   Presets: Valve Vocal, Silky Console, Punchy Rap, Clean and Open, Soul Vocal + Plate, Slap Echo, Dub Vocal, Acoustic Guitar, Gritty Mic

OB RACK
   Chain 1-3      K1 1:         K2 2:         K3 3:
   Slot 4 + mix   K1 4:         K2 Mix        K3 -
   Slot 1 rows  Main / Row 2 / Row 3: all settings of the effect in slot 1
   Slot 2 rows  Main / Row 2 / Row 3: all settings of the effect in slot 2
   Slot 3 rows  Main / Row 2 / Row 3: all settings of the effect in slot 3
   Slot 4 rows  Main / Row 2 / Row 3: all settings of the effect in slot 4
   Presets: Empty, Lofi Keys, Vocal Chain, Drum Bus, Guitar Ambience, Dub Siren, Boom Bap Grit, Neo Soul Keys, Bass Funk, Space Pad, Master Polish, Old Radio

OB BEAT FX
   Play           K1 Stop       K2 Rep        K3 Rev
   Gate + sweep   K1 Gate       K2 Swp        K3 Reso
   Setup          K1 Len        K2 LetGo      K3 Pitch
   Reverse + mix  K1 RevSz      K2 Mix        K3 -
   Presets: Beat Tricks, Trap Rolls, Falling Stutter, Triplet Chops, Long Stop, Quick Stop, Squelch Sweep

OB FILTER
   Main           K1 Sweep      K2 Reso       K3 Drive
   Slope + LFO    K1 Slope      K2 LFO        K3 LFOdep
   Envelope       K1 EnvAmt     K2 EnvSpd     K3 Mix
   Presets: Warm Low-pass, Dark and Dirty, Thin High-pass, Acid Squelch, Wobble 1/4, Wobble 1/8, Touch Wah, Riser High-pass, Default

OB DELAY
   Main           K1 Time       K2 Fdbk       K3 Mix
   Mode + tone    K1 Mode       K2 LoCut      K3 HiCut
   Character      K1 Wobl       K2 Drive      K3 Width
   Presets: Dotted 1/8, Slapback, Ping-pong 1/4, Dub Echo, Tape Echo, Wide 1/8, Triplet Bounce, Long Wash 1/2, Default

OB REVERB
   Main           K1 Size       K2 Tone       K3 Mix
   Space          K1 Pre        K2 LoCut      K3 Width
   Motion         K1 Motn       K2 Diff       K3 Duck
   Presets: Plate, Room, Hall, Dark Chamber, Big Cloud, Vocal (ducked), Drum Space, Default

OB LOFI
   Main           K1 Bits       K2 Rate       K3 Mix
   Tone + noise   K1 Cut        K2 Noise      K3 Crkl
   Wear           K1 Wow        K2 Drive      K3 Mono
   Presets: SP Grit, Dusty Vinyl, Cassette, Crushed, Old Radio, Worn Sampler, Default

OB DRIVE
   Main           K1 Drive      K2 Tone       K3 Level
   Type           K1 Type       K2 LoCut      K3 Mix
   Bias + EQ      K1 Bias       K2 Low        K3 High
   Presets: Tube Warm, Tape Saturation, Fuzz, Fold Synth, Parallel Crunch, Bass Grit, Warm Keys, Default

OB COMPRESSOR
   Main           K1 Amt        K2 Speed      K3 Gain
   Ratio + knee   K1 Ratio      K2 Knee       K3 Mix
   Detector       K1 SCcut      K2 Det        K3 -
   Presets: Glue Bus, Vocal, Drum Smash, Gentle, Bass Even, Keys Smooth, Default

OB DUCK
   Main           K1 Depth      K2 Rel        K3 Rate
   Shape          K1 Curve      K2 Atk        K3 Band
   Presets: Pump 1/4, Pump 1/8, Half-time Pump, Kick Duck, Lows Only 1/4, Gate 1/16, Default

OB LIMIT
   Main           K1 Push       K2 Rel        K3 Ceil
   Character      K1 Clip       K2 Link       K3 -
   Presets: Loud, Gentle, Brick Wall, Safety, Default

OB ENV FILTER
   Main           K1 Sense      K2 Reso       K3 Mix
   Range          K1 Range      K2 Speed      K3 Mode
   Presets: Funk Quack, Slow Bloom, Bass Envelope, Clav Wah, Subtle Touch, Default

OB PUNCH
   Main           K1 Punch      K2 Body       K3 Mix
   Grit           K1 Grit       K2 -          K3 -
   Presets: Smack, Fat, Crunch, Subtle, Default

OB TAPE
   Main           K1 Drive      K2 Wow        K3 Mix
   Colour         K1 Warm       K2 Hiss       K3 -
   Presets: Warm Tape, Hot Tape, Wobbly, Old Reel, Clean Glue, Default

OB EQ
   Gain           K1 Low        K2 Mid        K3 High
   Frequency      K1 LoF        K2 MidF       K3 HiF
   Q + cuts       K1 Q          K2 LoCut      K3 HiCut
   Presets: Flat, Warm, Bright Vocal, Scoop, Telephone, Kick Weight, Air, Mud Cut, Default

OB KILL EQ
   Bands          K1 Low        K2 Mid        K3 High
   Splits         K1 LoSpl      K2 HiSpl      K3 -
   Presets: Flat, Kill Lows, Kill Mids, Kill Highs, Mids Only, Default

OB WIDTH
   Main           K1 Width      K2 BasMono    K3 Mix
   Bass + spread  K1 Mono<      K2 Sprd       K3 -
   Presets: Wide, Extra Wide, Mono, Mono Bass, Spread, Default

OB PITCH
   Main           K1 Semi       K2 Fine       K3 Mix
   Presets: Octave Up, Octave Down, Fifth Harmony, Detune Double, Sub Octave Blend, Octaves Stack, Default

OB CHORUS
   Main           K1 Rate       K2 Depth      K3 Mix
   Voices         K1 Voices     K2 Dly        K3 Width
   Presets: Classic, Lush 3 Voice, Slow Wide, Vibrato, Thick 80s, Dark Chorus, Default

OB FLANGER
   Main           K1 Rate       K2 Depth      K3 Fdbk
   Manual         K1 Man        K2 Width      K3 Mix
   Presets: Jet, Slow Sweep, Metallic, Negative, Subtle, Default

OB PHASER
   Main           K1 Rate       K2 Depth      K3 Mix
   Stages         K1 Stage      K2 Fdbk       K3 Centre
   Stereo         K1 Width      K2 -          K3 -
   Presets: Classic 4, Deep 8, Slow Swirl, Funk Phase, 12 Stage, Wide Phase, Default

OB TREMOLO
   Main           K1 Rate       K2 Depth      K3 Shape
   Pan            K1 Pan        K2 Smth       K3 -
   Presets: Soul Trem, Chop 1/16, Auto-pan, Slow Swell, Helicopter, Vintage Amp, Default

NOTES
 - OB Duck "Kick in": pumps on the kicks it hears in the sound (the MPC gives effects no pad hits);
   the other rates pump in time with the project tempo.
 - Delay, tremolo, filter LFO and Beat FX follow the project tempo.
 - Not on stock: our icon picker, Pad FX inserts (stock Pad FX are Akai's own) and instruments
   (stock loads effects only). Those live in OB Sampler.

Our own code (AGPL-3.0-or-later). OpenBeatz is not affiliated with Akai/inMusic or any maker of the
gear these effects are in the style of.
