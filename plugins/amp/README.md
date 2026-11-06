# OB Amp and OB Preamp

Plug in and play: guitar and bass amps, and mic preamps for vocals and acoustic instruments.
Few knobs, starting sounds for each job, and room for your own plugins before or after.

Both are AUv3 plugins on iPad (inside their own app), AU plugins and apps on the Mac, and built
into OB Studio: pick an input on an audio track and Studio asks what's plugged in.

## OB Amp

Amps (our own names, after the classic circuits they model):

| Amp    | Circuit it follows | What it is |
|--------|--------------------|-----------|
| Clean  | Blackface reverb combo (AB763-style) | Glassy, scooped, sings when pushed |
| Warm   | 5E3-style tweed | Early, hairy breakup that blooms as you dig in |
| Chime  | Class-A top-boost combo, EL84s | Jangly, compresses early |
| Drive  | Plexi-style 100 W head | Crunchy mids, the classic rock roar when cranked |
| Lead   | 800-style with the cold-clipper stage | Tight, biting, singing sustain |
| Jazz   | Warm, deep-headroom clean | Dark and round |
| Bass   | Valve bass amp | Round and warm, clean lows blended in |

Each amp follows its own circuit in signal order: preamp tubes (the shared OpenBeatz 12AX7 curve from
`plugins/common/OBZTube.h`, with grid conduction where the grid really meets the cathode, partial
cathode bypass, cold bias and unbypassed cathodes where the circuit has them), volume pot with
bright cap, tone stack or tweed tone control, master, phase inverter, then a guitar power stage:
two pentodes in push-pull, class AB or A, fixed or cathode bias, grid blocking, rectifier sag and
negative feedback with presence. All 4x oversampled. The passive bass/mid/treble tone stack is
solved exactly (D. Yeh's third-order transfer function, checked against a nodal solution of the
circuit). Each amp brings its own cabinet (8 to pick from, or "No cabinet" for your own cabinet/IR
plugin), a minimum-phase impulse built from the speaker's response. The passive bass/mid/treble tone stack is solved exactly (D. Yeh's third-order
transfer function, checked against a nodal solution of the circuit). Each amp brings its own
cabinet (8 to pick from, or "No cabinet" for your own cabinet/IR plugin).

Knobs: **Gain** (clean to breakup; the volume stays even), **Tone** (dark to bright), **Body**
(thin to full), **Level**. **Set level**: tap it and play your hardest for 4 seconds, and the amp
sets your input level so it reacts like your guitar plugged straight into the real amp. In the Mac
app, the round-trip delay shows at the top; tap it to pick a smaller buffer. Pedals: Gate, Comp, Auto-wah (envelope filter), Drive (overdrive through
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
build/amp-test/AmpTest                # checks;  AmpTest harm / touch / curve / calibrate / demos <folder>
build/amp-test/RackPluginTest_artefacts/RackPluginTest shots   # both plugins + screenshots
```

All code is our own (AGPL-3.0-or-later). No samples or captures are shipped.
