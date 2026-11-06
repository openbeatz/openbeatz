#!/usr/bin/env python3
"""
Build a version-2 sample bank (.obzbank) for Tine 3.0 / Reed 3.0 straight from a multi-touch
sample pack: every key's touches, plus the pack's own key-release (and key-down) noises.

    python3 make_bank3.py named <samples_dir> <out.obzbank> [--max-seconds 12] [--release-tag release]
    python3 make_bank3.py dspreset <file.dspreset> <out.obzbank> --notes "Line" [--release "Release"]
                          [--keys "Key noise group"] [--max-seconds 12]

named:    files named like <anything>_<NOTE>_<touch>.wav (e.g. rhodes_C#3_med.wav). Any file whose
          name contains the release tag is a key-release noise.
dspreset: a Decent Sampler preset; the groups named with --notes / --release / --keys give the
          note touches, the release noises and key-down noises, with their root notes.

For each take:
  - mono, kept at the pack's own sample rate (no resampling, so nothing is lost),
  - notes trimmed to just before the hammer hits, release noises to where they start,
  - cut once it is 55 dB under the take's start, or at --max-seconds (default 5) in the bass and
    less going up; the engine carries the note on from there (harmonics 1-3 at the fade rates
    measured here), so the bank stays small,
  - stored at full scale, with the amount it was raised in its level field (so soft takes keep
    every bit),
  - tuning measured (the engine corrects it), brightness measured (energy above the 3rd
    harmonic in the first 0.3 s, which the engine uses to fill in the tone between touches).
Octave numbering differs between packs: it is checked against the measured pitch.
Each key gets one gain so the hardest hits follow a smooth line across the keyboard; release and
key noises get their key's gain too, so they stay at their true level next to the notes.

The packs are free for personal use only: never commit a bank to git or share a build that holds one.
Needs numpy.
"""
import os, re, sys, glob, struct
import numpy as np

PC = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def load(path):
    b = open(path, "rb").read()
    if b[:4] != b"RIFF":
        raise ValueError(f"{path}: not a WAV file")
    i, fmt, data = 12, None, None
    while i + 8 <= len(b):
        cid, sz = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", b[i + 8:i + 24])
            if fmt[0] == 0xFFFE:  # extensible: the real format is in the sub-format GUID
                fmt = (struct.unpack("<H", b[i + 32:i + 34])[0],) + fmt[1:]
        elif cid == b"data":
            data = b[i + 8:i + 8 + sz]
        i += 8 + sz + (sz & 1)
    tag, ch, sr, _, _, bits = fmt
    if tag == 3:
        a = np.frombuffer(data, "<f4" if bits == 32 else "<f8").astype(np.float64)
    elif bits == 24:
        u = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
        a = (u[:, 0] | (u[:, 1] << 8) | (u[:, 2] << 16))
        a = np.where(a >= 1 << 23, a - (1 << 24), a) / float(1 << 23)
    else:
        a = np.frombuffer(data, {16: "<i2", 32: "<i4"}[bits]) / float(2 ** (bits - 1))
    return a[:len(a) // ch * ch].reshape(-1, ch).mean(1), sr


def note_number(name, octave_c=-1):
    """MIDI note from a name like C#3 / Db3 (C<octave_c> = MIDI 0, so C4 = 60 by default)."""
    m = re.fullmatch(r"([A-G])(#|b|s)?(-?\d)", name)
    if not m:
        return None
    pc = PC[m.group(1)] + {"#": 1, "s": 1, "b": -1}.get(m.group(2) or "", 0)
    return (int(m.group(3)) - octave_c) * 12 + pc


def f0_estimate(x, sr, guess):
    """Pitch near a guessed frequency: the strongest spectral peak within +-1 semitone of it, refined."""
    x = x * np.hanning(len(x))
    n = 1 << int(np.ceil(np.log2(len(x) * 4)))
    X = np.abs(np.fft.rfft(x, n))
    fr = np.fft.rfftfreq(n, 1 / sr)
    band = (fr > guess * 2 ** (-1.5 / 12)) & (fr < guess * 2 ** (1.5 / 12))
    if not band.any():
        return 0.0
    k = np.argmax(np.where(band, X, 0))
    if 0 < k < len(X) - 1:  # parabolic peak
        a, b, c = np.log(X[k - 1] + 1e-12), np.log(X[k] + 1e-12), np.log(X[k + 1] + 1e-12)
        k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return k * sr / n


def env_db(x, hop):
    nf = len(x) // hop
    return 20 * np.log10(np.sqrt(np.mean(x[:nf * hop].reshape(nf, hop) ** 2, 1)) + 1e-12)


def trim_note(x, sr, max_seconds):
    fr = sr // 1000
    db = env_db(x, fr)
    jump = np.array([db[i] - db[max(0, i - 20):i].min() if i > 0 else 0.0 for i in range(len(db))])
    jump[db < db.max() - 20] = -1e9
    hit = int(np.argmax(jump))
    start = hit
    while start > 0 and hit - start < 25 and db[start - 1] > db.max() - 48:
        start -= 1
    x = x[max(0, (start - 1) * fr):].copy()
    x[:fr // 2] *= np.linspace(0, 1, fr // 2)
    return fade_tail(x, sr, max_seconds, 55, fade_s=0.01)  # the engine takes over from the tail


def trim_noise(x, sr, max_seconds):
    fr = sr // 1000
    db = env_db(x, fr)
    above = np.where(db > db.max() - 45)[0]
    start = max(0, (above[0] - 2) * fr) if len(above) else 0
    x = x[start:].copy()
    x[:fr] *= np.linspace(0, 1, fr)
    return fade_tail(x, sr, max_seconds, 50)


def fades(x, sr, f0):
    """How fast harmonics 1..3 fade over the last part of the take, in dB/s (the engine continues
    the note with them once the recording runs out)."""
    out = []
    n = 4096 if f0 < 120 else 2048
    hop = sr // 50
    start = max(int(0.25 * sr), len(x) - int(1.5 * sr))
    frames = [x[i:i + n] * np.hanning(n) for i in range(start, len(x) - n, hop)]
    if len(frames) < 4:
        return [6.0, 9.0, 12.0]
    S = np.abs(np.fft.rfft(np.array(frames), axis=1))
    fr = np.fft.rfftfreq(n, 1 / sr)
    t = np.arange(len(frames)) * hop / sr
    top = 20 * np.log10(S.max() + 1e-12)
    for h in (1, 2, 3):
        f = f0 * h
        if f > 0.45 * sr:
            out.append(40.0)
            continue
        band = np.abs(fr - f) <= max(0.015 * f, 1.5 * sr / n)
        a = 20 * np.log10(S[:, band].max(1) + 1e-12) if band.any() else np.full(len(frames), -200.0)
        if a.max() < top - 70:
            out.append(40.0)  # too quiet to matter: let it go quickly
            continue
        slope = np.polyfit(t, a, 1)[0]
        out.append(float(np.clip(-slope, 1.0, 80.0)))
    # Overtones never outlast the fundamental on a struck tine or reed: a flatter reading is the
    # recording's noise floor, not the note.
    return [out[0]] + [max(v, out[0]) for v in out[1:]]


def fade_tail(x, sr, max_seconds, below, fade_s=0.5):
    hop = sr // 20
    db = env_db(x, hop)
    ref = db[:max(1, int(0.3 * sr) // hop)].max() if len(db) else 0
    keep = np.where(db > ref - below)[0]
    end = min(len(x), (keep[-1] + 1) * hop if len(keep) else len(x), int(max_seconds * sr))
    x = x[:end].copy()
    fade = min(int(fade_s * sr), len(x) // 3)
    if fade > 0:
        x[-fade:] *= np.cos(np.linspace(0, np.pi / 2, fade)) ** 2
    return x


def brightness(x, sr, f0):
    seg = x[int(0.02 * sr):int(0.32 * sr)]
    if len(seg) < sr // 50 or f0 <= 0:
        return 0.0
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
    fr = np.fft.rfftfreq(len(seg), 1 / sr)
    hi = X[(fr > 3 * f0 * 0.97) & (fr < 10000)].sum()
    tot = X[(fr > f0 * 0.5) & (fr < 10000)].sum() + 1e-20
    return 10 * np.log10(hi / tot + 1e-9)


def collect_named(d, release_tag):
    out = []
    for f in sorted(glob.glob(os.path.join(d, "**", "*.wav"), recursive=True)):
        base = os.path.splitext(os.path.basename(f))[0]
        toks = re.split(r"[_\- ]+", base)
        note = next((t for t in toks if re.fullmatch(r"[A-G](#|b|s)?-?\d", t)), None)
        if not note:
            continue
        kind = 1 if release_tag.lower() in base.lower() else 0
        out.append((f, note, kind))
    return out


def collect_dspreset(path, notes, release, keys):
    # Read tolerantly (with regular expressions, not an XML parser): some packs' presets are not
    # strictly well-formed (e.g. a missing space between two attributes), which Decent Sampler accepts.
    text = open(path, encoding="utf-8", errors="replace").read()
    base = os.path.dirname(path)
    attrs = lambda tag: dict(re.findall(r'(\w+)="([^"]*)"', tag))
    files = {}
    for gm in re.finditer(r"<group\b([^>]*)>(.*?)</group>", text, re.S):
        name = attrs(gm.group(1)).get("name")
        kind = 0 if name == notes else 1 if name == release else 2 if keys and name == keys else None
        if kind is None:
            continue
        for sm in re.finditer(r"<sample\b([^>]*)/?>", gm.group(2)):
            a = attrs(sm.group(1))
            p = a.get("path")
            if not p or "rootNote" not in a:
                continue
            # paths are case-insensitive on the Mac: find the file as it is on disk
            cand = os.path.join(base, p)
            if not os.path.exists(cand):
                d, n = os.path.split(cand)
                for real in os.listdir(base):
                    if real.lower() == os.path.basename(d).lower():
                        cand = os.path.join(base, real, n)
            files[(cand, kind)] = int(a["rootNote"])
    return [(f, midi, kind) for (f, kind), midi in sorted(files.items())]


def main():
    a = sys.argv[1:]
    if len(a) < 3:
        print(__doc__)
        sys.exit(1)
    mode, src, out = a[0], a[1], a[2]
    opt = lambda k, d=None: a[a.index(k) + 1] if k in a else d
    max_seconds = float(opt("--max-seconds", 5))
    # How much of each recording is kept: from max_seconds at the bottom of a 73-key range to 40% of
    # it at the top. The engine carries each note on past that (see fades()), so this only needs to
    # hold the strike and the first part of the ring, where all the character is.
    secs = lambda midi: max_seconds * float(np.interp(midi, [28, 64, 100], [1.0, 0.7, 0.4]))

    takes = []  # (file, midi, kind)
    if mode == "named":
        named = collect_named(src, opt("--release-tag", "release"))
        # octave convention: try C4=60 and C3=60, keep the one the measured pitch agrees with
        best = None
        for oc in (-1, -2, 0):
            errs = []
            for f, n, k in named[::max(1, len(named) // 24)]:
                if k:
                    continue
                x, sr = load(f)
                midi = note_number(n, oc)
                g = 440 * 2 ** ((midi - 69) / 12)
                f0 = f0_estimate(x[int(0.3 * sr):int(1.3 * sr)], sr, g)
                errs.append(abs(1200 * np.log2(f0 / g)) if f0 > 0 else 600)
            score = np.median(errs)
            if best is None or score < best[0]:
                best = (score, oc)
        print(f"octave numbering: C{best[1] + 1}... middle C = C{4 + best[1] + 1} (median pitch error {best[0]:.0f} cents)")
        takes = [(f, note_number(n, best[1]), k) for f, n, k in named]
    elif mode == "dspreset":
        takes = collect_dspreset(src, opt("--notes"), opt("--release"), opt("--keys"))
    else:
        print(__doc__)
        sys.exit(1)

    keys, noises, rates = {}, {}, set()
    for f, midi, kind in takes:
        x, sr = load(f)
        rates.add(sr)
        if kind == 0:
            x = trim_note(x, sr, secs(midi))
            g = 440 * 2 ** ((midi - 69) / 12)
            body = x[int(0.3 * sr):int(1.3 * sr)] if len(x) > 1.4 * sr else x[int(0.05 * sr):]
            f0 = f0_estimate(body, sr, g) if len(body) > sr // 20 else 0.0
            cents = 1200 * np.log2(f0 / g) if f0 > 0 else 0.0
            if abs(cents) > 40:
                cents = 0.0
            strike = 20 * np.log10(np.abs(x[:int(0.06 * sr)]).max() + 1e-12)
            keys.setdefault(midi, []).append({"x": x, "db": strike, "cents": cents, "bright": brightness(x, sr, g),
                                              "fades": fades(x, sr, g * 2 ** (cents / 1200))})
        else:
            noises.setdefault(midi, []).append({"x": trim_noise(x, sr, 3.0), "kind": kind})
    if len(rates) != 1:
        sys.exit(f"the pack mixes sample rates {sorted(rates)}: not supported")
    sr = rates.pop()

    roots = sorted(keys)
    hard = np.array([max(t["db"] for t in keys[k]) for k in roots])
    target = np.array([np.median(hard[max(0, i - 2):i + 3]) for i in range(len(roots))])
    key_gain_db = dict(zip(roots, np.clip(target - hard, -6, 6)))

    zones = []
    for k in roots:
        g = 10 ** (key_gain_db[k] / 20)
        top = max(t["db"] for t in keys[k])
        for t in sorted(keys[k], key=lambda t: t["db"]):
            zones.append((k, t["db"] - top, t["cents"], 0, t["bright"], t["x"] * g, t["fades"]))
    for k in sorted(noises):
        near = min(roots, key=lambda r: abs(r - k))
        g = 10 ** (key_gain_db[near] / 20)
        for t in noises[k]:
            zones.append((k, 0.0, 0.0, t["kind"], 0.0, t["x"] * g, [0.0, 0.0, 0.0]))

    # Every take is stored at full scale (so soft takes and quiet tails keep all 16 bits); its level
    # field says how many dB it was raised, relative to the loudest take of the bank at -1 dBFS.
    norm = 0.89 / max(np.abs(z[5]).max() for z in zones)
    head = bytearray(b"OBZB" + struct.pack("<III", 2, sr, len(zones)))
    body = bytearray()
    for k, db, cents, kind, bright, x, fd in zones:
        y = x * norm
        lift = 0.89 / max(np.abs(y).max(), 1e-9)
        pcm = np.clip(np.round(y * lift * 32767), -32768, 32767).astype("<i2")
        head += struct.pack("<iffIIffff", k, float(20 * np.log10(lift)), float(cents), len(pcm), kind, float(bright), *fd)
        body += pcm.tobytes()
    with open(out, "wb") as f:
        f.write(head + body)

    nn = sum(1 for z in zones if z[3] == 0)
    print(f"wrote {out}: {len(roots)} keys, {nn} takes, {len(zones) - nn} noises, {sr} Hz, {len(body) / 1e6:.0f} MB")
    for k in roots:
        ts = sorted(keys[k], key=lambda t: t["db"])
        print(f"  {k:3d} {len(ts)} takes, range {ts[-1]['db'] - ts[0]['db']:4.1f} dB, gain {key_gain_db[k]:+4.1f} dB, "
              f"tuning {np.median([t['cents'] for t in ts]):+5.1f} c, bright " + " ".join(f"{t['bright']:5.1f}" for t in ts)
              + f", {max(len(t['x']) for t in ts) / sr:4.1f} s, fades " + "/".join(f"{v:.0f}" for v in ts[-1]["fades"]) + " dB/s")


if __name__ == "__main__":
    main()
