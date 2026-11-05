#!/usr/bin/env python3
"""
Turn a folder of already-cut, note-named samples (for example the Samples folder of a free
Kontakt or Decent Sampler pack) into the layout make_bank.py reads:
    <out>/<NOTE>_<MIDI>_v<k>.wav

    python3 import_named.py <samples_dir> <out_dir> [--only TEXT] [--skip TEXT ...]

- The note comes from the file name (C4, F#2, Db3, with or without an octave). The octave is
  always checked against the pitch, since packs number octaves differently (C3 or C4 for
  middle C), and some leave the octave out.
- --only keeps files whose name contains TEXT (e.g. --only _DI_ for the direct-out set).
- --skip drops files whose name contains TEXT (release, mech, noise files are skipped anyway).
- Velocity layers and round robins don't need to be named: make_bank.py measures how hard each
  take was played and sorts them itself.
Files are copied as they are (format unchanged). For personal use of the pack only: never commit.
"""
import os, re, sys, glob, shutil
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import slice_takes as st  # noqa: E402

SKIP_ALWAYS = ("release", "_rt_", "_rel", "mech", "noise", "pedal", "key_up", "keyup")
PC = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def parse_note(name):
    """Pitch class and octave (or None) from the last note-like token in a file name."""
    base = os.path.splitext(os.path.basename(name))[0]
    best = None
    for m in re.finditer(r"(?<![A-Za-z])([A-G])(#|b|s)?(-?\d)?(?![A-Za-z])", base):
        best = m
    if not best:
        return None, None
    pc = PC[best.group(1)] + {"#": 1, "s": 1, "b": -1}.get(best.group(2) or "", 0)
    octave = int(best.group(3)) if best.group(3) is not None else None
    return pc % 12, octave


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    src, out = args[0], args[1]
    only = [args[i + 1] for i, a in enumerate(args) if a == "--only"]
    skip = [args[i + 1].lower() for i, a in enumerate(args) if a == "--skip"]
    os.makedirs(out, exist_ok=True)
    files = sorted(f for f in glob.glob(os.path.join(src, "**", "*"), recursive=True)
                   if f.lower().endswith((".wav", ".aif", ".aiff", ".flac")))
    counts = {}
    for f in files:
        low = os.path.basename(f).lower()
        if any(s in low for s in SKIP_ALWAYS + tuple(skip)):
            continue
        if only and not any(o in os.path.basename(f) for o in only):
            continue
        pc, octave = parse_note(f)
        if pc is None:
            print(f"  {os.path.basename(f)}: no note in the name, skipped")
            continue
        x, sr, _ = st.load(f)
        mono = x.mean(1)
        peak_at = int(np.argmax(np.abs(mono) > 0.05 * np.abs(mono).max()))
        body = mono[peak_at + int(0.3 * sr):peak_at + int(1.3 * sr)]
        if len(body) < sr // 5:
            body = mono[peak_at:]
        f0 = st.f0_estimate(body, sr)
        heard = 69 + 12 * np.log2(f0 / 440) if f0 > 0 else None
        # the key: the file's pitch class, in the octave closest to what we hear
        if heard is not None:
            midi = int(pc + 12 * round((heard - pc) / 12))
            cents = 100 * (heard - midi)
        else:
            midi, cents = (pc + 12 * (octave + 1) if octave is not None else None), 0.0
        if midi is None or abs(cents) > 60:
            print(f"  {os.path.basename(f)}: pitch {f0:.1f} Hz doesn't match its name, skipped")
            continue
        k = counts.get(midi, 0) + 1
        counts[midi] = k
        ext = os.path.splitext(f)[1].lower()
        shutil.copyfile(f, os.path.join(out, f"{st.name_of(midi).replace('#', 's')}_{midi:03d}_v{k}{ext}"))
    print(f"{sum(counts.values())} takes on {len(counts)} keys: " + ", ".join(f"{st.name_of(m)}x{n}" for m, n in sorted(counts.items())))


if __name__ == "__main__":
    main()
