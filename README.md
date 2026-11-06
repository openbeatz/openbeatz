<p align="center"><img src="plugins/common/brand/openbeatz_logo_white_purple_square.png" width="160" alt="OpenBeatz"></p>

<h3 align="center">Music without boundaries.</h3>

<p align="center">
Free, open-source instruments and music apps for beatmakers:<br>
modelled keys, warm synths, a pad sampler, a stage rig with a looper, and a recorder that ties them all together.
</p>

<p align="center">
<a href="#where-things-stand">Status</a> ·
<a href="CHANGELOG.md">Changelog</a> ·
<a href="#the-story">The story</a> ·
<a href="#whats-next">What's next</a> ·
<a href="#building">Build it</a>
</p>

<p align="center"><img src="docs/images/all-apps.jpg" width="100%" alt="The OpenBeatz apps: Stage, Loop, Studio, SPL3000, EPiano, Tonewheel, Mono, Poly, Penta, FM, Synths and the Stage effects page"></p>

## The story

OpenBeatz is the fastest, most seamless route from the music in your head to an audience,
live or on a record.

It started with a drum machine. The Behringer KICK's source code came out, and the first idea was
simply to put our own sounds inside it. That grew into something bigger: a full set of instruments
made by a beatmaker for beatmakers, aimed at neo-soul, hip hop, funk and lofi. Keys that feel like
the real thing, synths that sound fat, drums that knock, and tape and vinyl character baked in.

A few things guide every decision:

- **Simple first.** Great sounds the moment you open an app, and only the knobs you need. No rabbit
  holes of settings. If you need more, plug in your own third-party plugins.
- **Everything works together.** Every instrument is its own app and plugin, and also lives inside
  OB Stage (for playing live) and OB Studio (for recording). Sample in SPL3000, loop it in Stage,
  resample it, layer synths on top, record the whole session to WAV or MP3.
- **Modelled, not sample libraries.** The keys, organ and amps are physical models fitted to
  measurements of real instruments, so they respond to your touch and stay small enough to run on
  an iPad.
- **Free and open.** The instruments are free and the code is open (AGPL), so anyone can learn from
  it, fix it and build on it.

**Where it's going:** one set of OpenBeatz sounds that you can play on an iPad, a Mac, on stage with a
keyboard, and inside hardware like the Behringer KICK.

## Where things stand

Everything below runs today on iPad (AUv3 + app) and Mac (AU + app), and is being tested in real
sessions. Nothing has had a public release yet.

| App | Folder | Version | What it is |
|---|---|---|---|
| OB Studio | `plugins/studio` | 2.7 | Clip-launching recorder: audio and MIDI tracks, hosts every OpenBeatz app plus AUv3/AU/VST3, mixer with EQ and compressors, WAV/MP3 export |
| OB Stage | `plugins/stage` | 2.15 | Live keyboard rig driven from an Arturia KeyLab: every instrument, effects, lofi slot and a looper (`plugins/looper`) |
| OpenBeatz EPiano | `plugins/epiano` | 3.0 | Modelled electric pianos: tine, reed and electric grand |
| OB SPL3000 | `plugins/sampler` | 1.9 | Pad sampler and drum sequencer with four built-in kits |
| OB Amp / OB Preamp | `plugins/amp` | 1.1 | Guitar and bass amps and mic preamps for audio inputs |
| OpenBeatz Tonewheel | `plugins/organ` | 1.2 | Modelled tonewheel organ with rotary speaker |
| OpenBeatz Piano | `plugins/piano` | 1.0 | Acoustic grand: real recordings with a modelled ring-out, felt and lofi |
| OpenBeatz Synths | `plugins/synths` | 1.4 | Mono, Poly, Penta and FM in one plugin |
| OpenBeatz Penta | `plugins/penta` | 1.0 | Two-oscillator analog-style poly synth |
| OpenBeatz Mono | `plugins/mono` | 1.0 | Fat analog-style mono synth for bass and leads |
| OpenBeatz Poly | `plugins/poly` | 1.0 | Warm 80s-style poly synth for pads and chords |
| OpenBeatz FM | `plugins/fm` | 1.0 | Six-operator FM synth; loads classic `.syx` banks |

Shared look and feel (fonts, colours, controls, logo) and the shared tube amp live in `plugins/common`.
See the [changelog](CHANGELOG.md) for what changed in each version.

## What's next

- **OB Studio:** song mode (arrange clips into a full song).
- **OpenBeatz Flow:** a quick sketchpad for small controllers like the Akai MPK Mini.
- **More keys and character:** clav, more lofi and tape colour.
- **Hardware:** the Behringer KICK first (see below), then other open devices.
- **A first public release**, once the apps have been tested in real sessions.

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
