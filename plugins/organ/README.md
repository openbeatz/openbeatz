# OpenBeatz Tonewheel

A fully modelled tonewheel organ with a rotary speaker cabinet, as an iPad AUv3 and a Mac AU /
standalone app. No samples: every part is computed from how the real instrument works. Own code
(the open setBfree project is GPL, so it was only read for ideas, nothing copied).

## What is modelled

| Part | How |
|---|---|
| Tonewheels | 91 wheels on one motor with the real gear ratios (the organ's own tuning). Since 2.0 every wheel has its own wave: rounded-square low wheels, unfiltered middle wheels with a little 2nd/3rd harmonic, filtered upper wheels close to pure. **Age** wears them (more harmonics, wider level spread) |
| Drawbars | Upper 9, lower 9, pedal 16' + 8' (mixtures). 3 dB per step, foldback at both ends of the keyboard. Each contact has its own wire level (+/-0.5 dB), so chords are never perfectly even |
| Key click | Each key has 9 contacts that close up to 1.5 ms apart and bounce, plus the busbar spit. **Click** 0 = soft fade-in, 1 = hard |
| Leakage | Wheel-to-wheel crosstalk, neighbouring drawbar bus bleed, quiet generator hum while playing |
| Loading | Two keys on one wheel are not twice as loud |
| Percussion | 2nd / 3rd harmonic, Normal / Soft, Fast / Slow, single trigger (legato does not retrigger), takes the 1' drawbar, Normal drops the upper drawbars 3 dB |
| Vibrato / Chorus | Since 2.0 built like the real unit: an 18-section delay line (~1 ms) read by a 16-plate scanner at 6.9 Hz that blends two neighbouring taps at a time (V1 a third of the line, V2 half, V3 all). C1-C3 add the dry signal. Separate Upper / Lower switches. Percussion bypasses it |
| Expression + drive | Expression pedal (CC11 / Swell knob) before the tube drive, with the bass-heavy taper of the real pedal |
| Valve amp (1.1) | 122 or 145 style, run at 2x: preamp triode with grid-current bias shift (loud chords squash and bloom back), mismatched push-pull power tubes, power supply sag, output transformer core and bandwidth. Warm even with Drive at 0; **Cabinet** switch 122 / 145 (145: smaller amp and box, breaks up sooner, higher boom) |
| Rotary cabinet | 800 Hz crossover; horn and drum turn opposite ways with their own speed-up / slow-down (horn ~1 s, drum ~5 s); Doppler, horn beam, cabinet reflections, two mics (**Mic Spread**, and since 2.0 **Mic Distance**, 40 cm to 2 m: close = stronger swirl, far = more cabinet), a little **Room**; Slow / Fast / Stop. Since 1.1 also: horn driver and woofer breakup, the drum box's wood resonances, sound bouncing inside the cabinet, rotors that wander a little (belt slip, off-centre pulley), a breath of amp hiss and hum while playing |

Measured from the renderer: horn fast 402 rpm, slow 50 rpm, drum 342 / 42 rpm; vibrato V1 about
+/-10 cents, V3 about +/-29 cents.

## Playing

- MIDI channel 1 = upper manual, 2 = lower, 3 = pedals (organs like an SK1 send this way).
  **Split** puts the lower manual and/or pedals on the left of one keyboard.
- Mod wheel = rotary slow/fast (or Swell / Drive, see **Mod Wheel**). Sustain pedal = rotary
  toggle or hold (**Pedal**). Pitch bend bends the whole generator (off .. +/-12).
- MIDI Learn on every drawbar, switch and knob. Default CCs: upper drawbars 70-78, Drive 79,
  Click 80, Volume 81 (a keyboard with 9 faders can pull the drawbars straight away).
- Program change = sound. 23 sounds in 5 groups.

## Build

- Mac: `cmake -S plugins/organ -B build/organ -G Xcode && cmake --build build/organ --config Release`
- iPad: `plugins/organ/ios/open-in-xcode.sh`, scheme `OpenBeatzTonewheel_Standalone`. Bundle id
  `com.openbeatz.tonewheel` (pass `OBZ_BUNDLE_ID=...` to reuse a free-account slot). AU `aumu ObTw Obtz`.
- Smoke test (any OS): `-DOBZ_BUILD_TESTS=ON`, run `OpenBeatzTonewheelTest`
  (`--screenshot shot.png 1024 700 [voice|learn]` draws the screen).
- Demos: `c++ -std=c++17 -O2 -I plugins/organ/engine plugins/organ/tools/organ_render.cpp -o organ_render && ./organ_render out/`
