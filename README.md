<p align="center"><img src="plugins/common/brand/openbeatz_logo_white_purple_square.png" width="140" alt="OpenBeatz"></p>

# OpenBeatz apps

Instruments and music apps for beatmakers: modelled keys, warm synths, a pad sampler, a stage
keyboard with a looper, and a clip-launching recorder that hosts them all. Everything here is
synthesized or modelled in code. No sample libraries ship in this repository.

Every instrument runs as its own app and plugin (iPad AUv3, Mac AU and standalone), and inside
OpenBeatz Stage and OpenBeatz Studio, so they all work together.

| App | Folder | What it is |
|---|---|---|
| OpenBeatz EPiano | `plugins/epiano` | Modelled electric pianos: Tine, Reed and Grand models |
| OpenBeatz Mono | `plugins/mono` | Fat analog-style mono synth for bass and leads |
| OpenBeatz Poly | `plugins/poly` | Warm 80s-style poly synth for pads and chords |
| OpenBeatz Penta | `plugins/penta` | Two-oscillator analog-style poly synth |
| OpenBeatz FM | `plugins/fm` | Six-operator FM synth; loads classic `.syx` banks |
| OpenBeatz Tonewheel | `plugins/organ` | Modelled tonewheel organ with rotary speaker |
| OpenBeatz Synths | `plugins/synths` | Mono, Poly, Penta and FM in one plugin |
| OB SPL3000 | `plugins/sampler` | Pad sampler and drum sequencer |
| OB Stage | `plugins/stage` | Live keyboard rig with FX, lofi slot and looper (`plugins/looper`) |
| OB Studio | `plugins/studio` | Clip-launching recorder that hosts every OpenBeatz app plus AUv3/AU/VST3 plugins, with WAV/MP3 export |

Shared look and feel (fonts, colours, controls, logo) lives in `plugins/common`.

## Building

Each app builds on its own with CMake; JUCE is downloaded automatically.

```bash
# Mac (AU + standalone app)
cmake -S plugins/epiano -B build/epiano -G Xcode
cmake --build build/epiano --config Release

# iPad: open an Xcode project, then run it on your iPad from Xcode
plugins/epiano/ios/open-in-xcode.sh
```

Swap `epiano` for any folder in the table. Each app's README has the details.
GitHub Actions builds the Mac and iPad versions on every push (see the Actions tab).

## Behringer KICK

Support for the Behringer KICK is in development. The KICK versions of these instruments live in
our KICK fork, [openbeatz/kick](https://github.com/openbeatz/kick), and we keep sending
improvements there.

## Licence

Copyright (C) 2026 OpenBeatz and contributors.

This program is free software: you can redistribute it and/or modify it under the terms of the
GNU Affero General Public License as published by the Free Software Foundation, version 3 or
(at your option) any later version. See [LICENSE](LICENSE). Third-party parts are listed in
[NOTICE.md](NOTICE.md).
