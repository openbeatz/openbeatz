#!/usr/bin/env python3
"""
Cut recording takes of an electric piano into single notes, sorted soft to hard.

Each input file is one take of one key: the same key played several times, from soft
to hard, letting each note ring out. The key comes from the file name ("C4.wav",
"C#4 take 2.wav", "Eb3.wav") or, if the name has no note in it, from the pitch.

For every take it finds each hit, cuts it out (a tiny fade-in, the tail trimmed where
it reaches the noise floor), sorts the hits by how hard they were played and writes
    <out>/<NOTE>_<MIDI>_v<k>.wav      k = 1 (softest) .. N (hardest)
    <out>/<NOTE>_<MIDI>_rel<k>.wav    short struck-and-released notes (damper sound)
It never changes a hit's level, so the loudness between soft and hard is kept.

It also prints a quality report per take: peak level, clipping, noise floor, mains
hum, tuning in cents and how evenly the touches were spread.

    python3 slice_takes.py <takes_dir> <out_dir> [--check]

--check only prints the report (use it on the first test key).
Needs numpy. Reads 16/24/32-bit PCM and 32-bit float WAV, mono or stereo.
"""
import os, re, sys, struct, glob
import numpy as np

NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
FLAT  = {"DB": "C#", "EB": "D#", "GB": "F#", "AB": "G#", "BB": "A#"}


def read_wav(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a WAV file")
    pos, fmt, pcm = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            tag, ch, sr = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
            if tag == 0xFFFE:
                tag = struct.unpack("<H", body[24:26])[0]
            fmt = (tag, ch, sr, bits)
        elif cid == b"data":
            pcm = body
        pos += 8 + size + (size & 1)
    tag, ch, sr, bits = fmt
    if tag == 3 and bits == 32:
        x = np.frombuffer(pcm, "<f4").astype(np.float64)
    elif bits == 16:
        x = np.frombuffer(pcm, "<i2") / 32768.0
    elif bits == 24:
        b = np.frombuffer(pcm[:len(pcm) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        x = np.where(v >= 1 << 23, v - (1 << 24), v) / 8388608.0
    elif bits == 32:
        x = np.frombuffer(pcm, "<i4") / 2147483648.0
    else:
        raise ValueError(f"unsupported WAV format (tag {tag}, {bits} bit)")
    x = x[:len(x) // ch * ch].reshape(-1, ch)
    return x, sr, bits


def write_wav(path, x, sr):
    """24-bit PCM, same channel count as the input."""
    x = np.clip(x, -1, 1 - 1 / 8388608.0)
    v = np.round(x * 8388608.0).astype(np.int32).reshape(-1)
    b = np.stack([v & 255, (v >> 8) & 255, (v >> 16) & 255], 1).astype(np.uint8).tobytes()
    ch = x.shape[1]
    hdr = b"RIFF" + struct.pack("<I", 36 + len(b)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, ch, sr, sr * ch * 3, ch * 3, 24)
    with open(path, "wb") as f:
        f.write(hdr + b"data" + struct.pack("<I", len(b)) + b)


def note_from_name(fname):
    m = re.search(r"(?<![A-Za-z])([A-Ga-g])([#b]?)(-?\d)(?!\d)", os.path.basename(fname))
    if not m:
        return None
    n = m.group(1).upper() + m.group(2).replace("b", "B")
    n = FLAT.get(n, n).replace("B", "b") if len(n) == 2 and n[1] == "B" else n
    n = FLAT.get(n.upper(), n)
    return NAMES.index(n) + 12 * (int(m.group(3)) + 1)


def name_of(midi):
    return f"{NAMES[midi % 12]}{midi // 12 - 1}"


def f0_estimate(seg, sr, lo=25.0, hi=4500.0):
    """Fundamental by a harmonic sum over a high-resolution spectrum."""
    n = 1 << int(np.ceil(np.log2(len(seg) * 4)))
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    freqs = np.fft.rfftfreq(n, 1 / sr)
    cand = np.exp(np.linspace(np.log(lo), np.log(hi), 4000))
    score = np.zeros_like(cand)
    for h in range(1, 5):
        score += np.interp(cand * h, freqs, spec, right=0) / h
    f = cand[np.argmax(score)]
    # Soft low notes can have a weak fundamental, and a tine's bending mode sits near 6x the note,
    # so check whether a whole fraction of f is the real note (energy there within 30 dB).
    pk = lambda q: spec[max(0, int(q * 0.97 / freqs[1])):int(q * 1.03 / freqs[1]) + 2].max()
    ref = pk(f)
    for k in (6, 5, 4, 3, 2):
        if f / k >= lo and pk(f / k) > ref * 0.03:
            f = f / k
            break
    # refine on the spectrum peak near f
    i = np.searchsorted(freqs, f)
    w = max(2, int(0.03 * f / (freqs[1])))
    j = i - w + np.argmax(spec[max(0, i - w):i + w])
    if 0 < j < len(spec) - 1:
        a, b, c = np.log(spec[j - 1:j + 2] + 1e-20)
        j = j + 0.5 * (a - c) / (a - 2 * b + c)
    return j * freqs[1]


def load(path):
    """WAV directly; anything else (m4a, aif, flac, mp3) through ffmpeg. Lossy files are flagged."""
    if path.lower().endswith(".wav"):
        return read_wav(path)
    import subprocess, tempfile
    with tempfile.TemporaryDirectory() as td:
        tmp = os.path.join(td, "x.wav")
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", path, "-c:a", "pcm_f32le", tmp], check=True)
        x, sr, _ = read_wav(tmp)
    return x, sr, "lossy" if path.lower().endswith((".m4a", ".mp3", ".aac")) else "converted"


def analyse(path, out_dir=None):
    x, sr, bits = load(path)
    mono = x.mean(1)
    hop = int(0.005 * sr)
    nfr = len(mono) // hop
    rms = np.sqrt(np.mean(mono[:nfr * hop].reshape(nfr, hop) ** 2, 1) + 1e-12)  # floor at -120 dBFS
    db = 20 * np.log10(rms)

    noise_db = np.percentile(db, 3)
    # Smooth out the ripple of low notes (one cycle of a low E is 24 ms, longer than a frame)
    # so a decaying note never looks like a new hit.
    env = np.array([db[max(0, i - 7):i + 1].max() for i in range(nfr)])
    # Onsets: the level jumps well above where it was a moment ago and well above the noise.
    onsets, last = [], -10 ** 9
    for i in range(8, nfr):
        prev = env[max(0, i - 30):i - 8].min() if i > 9 else env[0]
        if db[i] > noise_db + 20 and db[i] - prev > 10 and db[i] >= db[i - 1] and i - last > 60:
            # step back to where the rise starts
            k = i
            while k > 0 and db[k - 1] < db[k] - 1 and db[k - 1] > prev + 3:
                k -= 1
            onsets.append(k)
            last = i
    report = {"file": os.path.basename(path), "bits": bits, "sr": sr, "hits": len(onsets)}

    peak = np.abs(x).max()
    report["peak_dbfs"] = 20 * np.log10(peak + 1e-20)
    report["clipped"] = int(np.sum(np.abs(x) > 0.999))
    report["noise_dbfs"] = noise_db

    # Mains hum (50/60 Hz and their 2nd harmonics) in the quietest second.
    qf = int(np.argmin(np.convolve(db, np.ones(200), "valid")))
    quiet = mono[qf * hop:qf * hop + sr]
    if len(quiet) == sr:
        sp = np.abs(np.fft.rfft(quiet * np.hanning(sr))) / sr * 4
        hum = max(sp[50], sp[100], sp[60], sp[120])
        report["hum_dbfs"] = 20 * np.log10(hum + 1e-20)

    midi = note_from_name(path)
    hits = []
    for h, s in enumerate(onsets):
        a = max(0, s * hop - int(0.004 * sr))
        e = onsets[h + 1] * hop - int(0.004 * sr) if h + 1 < len(onsets) else len(mono)
        seg = x[a:e].copy()
        env = db[a // hop:e // hop]
        # tail: last point clearly above the noise floor
        above = np.where(env > noise_db + 6)[0]
        end = min(len(seg), (above[-1] + 1) * hop + int(0.05 * sr)) if len(above) else len(seg)
        seg = seg[:end]
        fin, fout = int(0.001 * sr), min(int(0.08 * sr), len(seg) // 4)
        seg[:fin] *= np.linspace(0, 1, fin)[:, None]
        seg[-fout:] *= np.linspace(1, 0, fout)[:, None]
        strike = np.abs(seg[:int(0.06 * sr)]).max()
        body = seg[int(0.4 * sr):int(1.4 * sr), :].mean(1) if len(seg) > 1.5 * sr else seg[int(0.1 * sr):, :].mean(1)
        f0 = f0_estimate(body, sr) if len(body) > sr // 10 else 0.0
        hits.append({"seg": seg, "strike": strike, "len": len(seg) / sr, "f0": f0})

    # Group hits by key. A take may hold one key (named in the file) or many keys in a row.
    for hh in hits:
        hh["midi"] = int(round(69 + 12 * np.log2(hh["f0"] / 440))) if hh["f0"] > 0 else None
    # A single odd reading between two hits of the same key belongs to that key.
    for i in range(1, len(hits) - 1):
        if hits[i - 1]["midi"] == hits[i + 1]["midi"] != hits[i]["midi"]:
            hits[i]["midi"] = hits[i - 1]["midi"]
    if midi is not None and all(hh["midi"] in (None, midi) for hh in hits):
        for hh in hits:
            hh["midi"] = midi
    groups, releases = {}, {}
    for hh in hits:
        # A short note (struck and let go within ~2 s) is a damper / release sample, not a touch layer.
        (releases if hh["len"] < 2.0 else groups).setdefault(hh["midi"], []).append(hh)
    if out_dir:
        for m, g in releases.items():
            if m is None:
                continue
            os.makedirs(out_dir, exist_ok=True)
            for k, hh in enumerate(sorted(g, key=lambda hh: hh["strike"]), 1):
                write_wav(os.path.join(out_dir, f"{name_of(m).replace('#', 's')}_{m:03d}_rel{k}.wav"), hh["seg"], sr)
    report["releases"] = sum(len(g) for g in releases.values())

    reports = []
    for m in sorted(groups, key=lambda k: (k is None, k or 0)):
        g = groups[m]
        r = dict(report)
        r["hits"] = len(g)
        r["note"] = name_of(m) if m is not None else "?"
        f0 = float(np.median([hh["f0"] for hh in g]))
        if m is not None and f0 > 0:
            r["cents"] = 1200 * np.log2(f0 / (440 * 2 ** ((m - 69) / 12)))
        if midi is not None and m != midi:
            r["warning"] = f"file name says {name_of(midi)} but it sounds like {r['note']}"
        g.sort(key=lambda hh: hh["strike"])
        lv = [20 * np.log10(hh["strike"]) for hh in g]
        r["touch_range_db"] = lv[-1] - lv[0]
        r["biggest_gap_db"] = float(np.diff(lv).max()) if len(lv) > 1 else 0.0
        r["levels"] = " ".join(f"{v:.0f}" for v in lv)
        r["lengths"] = " ".join(f"{hh['len']:.1f}" for hh in g)
        if out_dir and m is not None:
            os.makedirs(out_dir, exist_ok=True)
            for k, hh in enumerate(g, 1):
                write_wav(os.path.join(out_dir, f"{name_of(m).replace('#', 's')}_{m:03d}_v{k}.wav"), hh["seg"], sr)
        reports.append(r)
    return reports or [report]


def advice(r):
    tips = []
    if r["bits"] == "lossy":
        tips.append("compressed file (m4a/mp3): fine for this check, but record the real session as 24-bit WAV")
    if r.get("clipped", 0) > 0 or r["peak_dbfs"] > -1:
        tips.append("too loud: lower the interface gain a little")
    elif r["peak_dbfs"] < -18:
        tips.append("quite quiet: raise the interface gain a bit")
    if r["noise_dbfs"] > -70:
        tips.append("background noise is high: check cables, fans, the piano's volume knob")
    if r.get("hum_dbfs", -200) > -75:
        tips.append("mains hum: try another outlet or a ground-lift / DI box")
    if r.get("cents") is not None and abs(r["cents"]) > 8:
        tips.append(f"this key is {r['cents']:+.0f} cents off, may want a touch-up tune (fine to leave, I can correct small amounts)")
    if r.get("biggest_gap_db", 0) > 9:
        tips.append("a big jump between two touches: add one in between")
    if r.get("touch_range_db", 99) < 18:
        tips.append("touches are close together: play softer on the soft ones and dig in more on the hard ones")
    if "warning" in r:
        tips.append(r["warning"])
    return tips


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    check = "--check" in sys.argv
    if not args:
        print(__doc__)
        sys.exit(1)
    src = args[0]
    out = None if check or len(args) < 2 else args[1]
    exts = (".wav", ".aif", ".aiff", ".flac", ".m4a", ".mp3")
    files = sorted(f for f in glob.glob(os.path.join(src, "*")) if f.lower().endswith(exts)) if os.path.isdir(src) else [src]
    for f in files:
        try:
            reps = analyse(f, out)
        except Exception as e:  # keep going through the rest of the takes
            print(f"{os.path.basename(f)}: could not read ({e})")
            continue
        for r in reps:
            print(f"\n{r['file']}  note {r.get('note', '?')}  {r['hits']} hits  {r['bits']}{'' if isinstance(r['bits'], str) else '-bit'} {r['sr']} Hz")
            print(f"  peak {r['peak_dbfs']:.1f} dBFS, noise {r['noise_dbfs']:.0f} dBFS, hum {r.get('hum_dbfs', float('nan')):.0f} dBFS, clipped samples {r['clipped']}")
            if r["hits"]:
                print(f"  tuning {r.get('cents', float('nan')):+.1f} cents, touch range {r['touch_range_db']:.0f} dB, biggest gap {r['biggest_gap_db']:.1f} dB")
                print(f"  hit levels (dBFS): {r['levels']}")
                print(f"  ring lengths (s):  {r['lengths']}")
            print(f"  short damper/release notes in this file: {r.get('releases', 0)}")
            for t in advice(r):
                print("  * " + t)


if __name__ == "__main__":
    main()
