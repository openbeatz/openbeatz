# OB Amp and OB Preamp

Plug in and play: guitar and bass amps, and mic preamps for vocals and acoustic instruments.
Few knobs, starting sounds for each job, and room for your own plugins before or after.

Both are AUv3 plugins on iPad (inside their own app), AU plugins and apps on the Mac, and built
into OB Studio: pick an input on an audio track and Studio asks what's plugged in.

## OB Amp

Amps (our own names, after the classic circuits they model):

| Amp    | What it is |
|--------|-----------|
| Clean  | American blackface-style clean: sparkly, scooped, lots of headroom |
| Chime  | British class-A "top boost" combo: jangly, compresses early |
| Crunch | British plexi-style head: mid-forward, chewy breakup |
| Lead   | Four cascaded stages with tight lows and a master volume: smooth sustain |
| Jazz   | Warm, dark clean with deep headroom |
| Bass   | Valve bass amp with clean lows blended in |

Each amp is modelled stage by stage on the shared OpenBeatz tube model (`plugins/common/OBZTube.h`,
the same 12AX7 curve, grid-conduction bloom and push-pull sag as the e-piano and the Stage drive),
4x oversampled. The passive bass/mid/treble tone stack is solved exactly (D. Yeh's third-order
transfer function, checked against a nodal solution of the circuit). Each amp brings its own
cabinet (8 to pick from, or "No cabinet" for your own cabinet/IR plugin).

Knobs: **Gain** (clean to breakup; the volume stays even), **Tone** (dark to bright), **Body**
(thin to full), **Level**. Pedals: Gate, Comp, Auto-wah (envelope filter), Drive (overdrive through
the shared tube model), then Mod, Delay and Reverb from OB Stage. There's a tuner at the top.

## OB Preamp

| Preamp   | What it is |
|----------|-----------|
| Valve    | Valve channel: two 12AX7 stages, warm and smooth |
| British  | Class-A transistor console channel with big transformers: thick lows, silky top |
| American | Discrete op-amp console channel: punchy, forward, tight lows |
| Clean    | Modern transformerless preamp: honest and open |

Knobs: **Drive** (colour; the volume stays even), **Tone**, **Body**, **Level**, Low cut. Then
Comp (opto-style vocal leveller), De-ess, Mod, Delay, Reverb.

## Recording

OB Studio records the clean signal and plays it back through the track's effects, so you can
change the amp or preamp after recording.

## Building

```
cmake -S plugins/amp -B build/amp -G Xcode && cmake --build build/amp --config Release   # Mac
plugins/amp/ios/open-in-xcode.sh                                                        # iPad
cmake -S plugins/amp -B build/amp-test -DOBZ_BUILD_TESTS=ON && cmake --build build/amp-test --target AmpTest RackPluginTest
build/amp-test/AmpTest                # checks;  AmpTest harm / calibrate / demos <folder>
build/amp-test/RackPluginTest_artefacts/RackPluginTest shots   # both plugins + screenshots
```

All code is our own (AGPL-3.0-or-later). No samples or captures are shipped.
