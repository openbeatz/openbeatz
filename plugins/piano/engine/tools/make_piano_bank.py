#!/usr/bin/env python3
"""
Build the OpenBeatz Piano sample bank (piano.obzpiano) from the Salamander Grand Piano V3 recordings
(Alexander Holm, CC-BY 3.0: free to ship in the app as long as he is credited).

    python3 make_piano_bank.py <salamander_dir> <out.obzpiano> [--layers 1,3,5,7,9,11,13,16]

<salamander_dir> holds the original note files (A0v1.wav ... C8v16.wav) and the key-release noises
(rel1.wav ... rel88.wav), in any folder depth. FLAC, WAV or OGG all work (decoded with ffmpeg if it
is installed, otherwise with macOS afconvert).

How the bank stays small enough for an iPad: each note keeps only its strike and the first second or
two of ringing as a real recording (that's where all the character is). From there the piano is
carried on by a model of the same string: every partial (overtone) of the recording is measured over
the whole note, with its exact pitch, its stereo position and how its level moves over time (beating
between the strings and the fast-then-slow piano decay included). The engine crossfades from the
recording into that model with the phases lined up, so you can't hear the join.

Needs numpy.
"""
import argparse, glob, os, re, shutil, struct, subprocess, sys, tempfile
import numpy as np

SR = 48000
HOP = 1024                 # envelope frame step (21 ms at 48k)
PC = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
MAX_PARTIALS = 64


def decode(path):
    """Stereo float32 at 48 kHz."""
    if shutil.which("ffmpeg"):
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ac", "2", "-ar", str(SR), "-"],
                             check=True, capture_output=True).stdout
        return np.frombuffer(raw, "<f4").reshape(-1, 2).astype(np.float64)
    with tempfile.TemporaryDirectory() as d:  # macOS without ffmpeg
        out = os.path.join(d, "x.wav")
        subprocess.run(["afconvert", "-f", "WAVE", "-d", f"LEF32@{SR}", "-c", "2", path, out], check=True)
        b = open(out, "rb").read()
        i = 12
        while i + 8 <= len(b):
            cid, sz = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
            if cid == b"data":
                return np.frombuffer(b[i + 8:i + 8 + sz], "<f4").reshape(-1, 2).astype(np.float64)
            i += 8 + sz + (sz & 1)
    raise ValueError(path)


def midi_of(name):
    m = re.fullmatch(r"([A-G])(#|b)?(\d)", name)
    pc = PC[m.group(1)] + {"#": 1, "b": -1}.get(m.group(2) or "", 0)
    return (int(m.group(3)) + 1) * 12 + pc


def hz(note):
    return 440.0 * 2 ** ((note - 69) / 12)


def highpass(x, fc=20.0):
    """Take out the room rumble under the piano (below 20 Hz; the lowest A is 27.5 Hz)."""
    n = 1 << int(np.ceil(np.log2(len(x) + SR)))
    f = np.fft.rfftfreq(n, 1 / SR)
    g = 1 / np.sqrt(1 + (fc / np.maximum(f, 1e-3)) ** 8)  # 4th-order Butterworth-shaped
    return np.stack([np.fft.irfft(np.fft.rfft(x[:, c], n) * g, n)[:len(x)] for c in range(x.shape[1])], 1)


def onset(x):
    env = np.abs(x).max(1)
    pk = env.max()
    i = int(np.argmax(env > pk * 0.03))
    return max(0, i - int(0.002 * SR))


def crossfade_point(note):
    """Seconds of real recording kept: long in the bass where the strike rings longest, short on top."""
    t = np.interp(note, [21, 48, 72, 96, 108], [2.0, 1.4, 0.9, 0.5, 0.35])
    xl = np.interp(note, [21, 60, 108], [0.20, 0.12, 0.06])
    return int(t * SR), int(xl * SR)


def find_partials(seg, f0):
    """The strongest spectral peaks around the join: string partials, plus anything else that rings
    (soundboard, the 'phantom' partials of a real piano). Strongest first, at least f0 * 0.4 apart."""
    n = 1 << int(np.ceil(np.log2(len(seg) * 2)))
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    df = SR / n
    fmax = min(16000, 0.45 * SR)
    lo = int(max(20, 0.8 * f0) / df)
    hi = int(fmax / df)
    Y = X[lo:hi]
    pk = np.nonzero((Y[1:-1] > Y[:-2]) & (Y[1:-1] >= Y[2:]))[0] + 1
    pk = pk[np.argsort(-Y[pk])]
    top = Y[pk[0]]
    gap = max(0.4 * f0, 12.0) / df
    chosen = []
    for j in pk:
        if Y[j] < top * 10 ** (-66 / 20) or len(chosen) >= MAX_PARTIALS:
            break
        if all(abs(j - c) > gap for c in chosen):
            chosen.append(j)
    out = []
    for j in sorted(chosen):
        a, b, c = np.log(Y[j - 1] + 1e-12), np.log(Y[j] + 1e-12), np.log(Y[j + 1] + 1e-12)
        d = a - 2 * b + c
        p = 0.5 * (a - c) / d if d != 0 else 0.0
        out.append((len(out) + 1, (lo + j + p) * df, Y[j]))
    return out


def demod(Xs, nfft, f, band):
    """Complex envelope of one partial at every HOP: amplitude and phase relative to cos(2 pi f n / SR)."""
    L = nfft // HOP
    df = SR / nfft
    kc = f / df
    k0, k1 = int(np.floor(kc - band / df)), int(np.ceil(kc + band / df))
    k0 = max(k0, 1)
    ks = np.arange(k0, k1 + 1)
    sig = band / 2.2
    g = np.exp(-0.5 * ((ks * df - f) / sig) ** 2)
    out = []
    for X in Xs:
        acc = np.zeros(L, complex)
        np.add.at(acc, ks % L, X[k0:k1 + 1] * g)
        b = np.fft.ifft(acc) * L * 2 / nfft
        m = np.arange(L)
        out.append(b * np.exp(-2j * np.pi * f * m * HOP / SR))
    return out


def analyse(x, note):
    """Keep the strike as a recording, measure the rest as partials. Returns a dict for the writer."""
    x = highpass(x)
    x = x[onset(x):]
    xs, xl = crossfade_point(note)
    xs = min(xs, len(x) // 2)
    f0 = hz(note)
    mono = x.mean(1)
    a0 = max(0, xs - SR // 4)
    found = find_partials(mono[a0:a0 + min(len(mono) - a0, int(1.25 * SR))], f0)

    nfft = 1 << int(np.ceil(np.log2(len(x) + 4 * HOP)))
    Xs = [np.fft.rfft(x[:, c], nfft) for c in (0, 1)]
    nfr = (len(x) + HOP - 1) // HOP
    fx = xs // HOP  # first frame the model plays from
    parts = []
    freqs = [f for _, f, _ in found]
    for i, (k, f, _) in enumerate(found):
        near = min([abs(f - g) for j, g in enumerate(freqs) if j != i] + [1e9])
        band = max(4.0, min(0.45 * near, 21.0))
        cl, cr = demod(Xs, nfft, f, band)
        cl, cr = cl[:nfr], cr[:nfr]
        # pitch refinement: slope of the phase over a second or two after the join
        a, b = fx, min(nfr - 1, fx + int(1.5 * SR / HOP))
        c = cl[a:b] + cr[a:b]
        mag = np.abs(c)
        if b - a > 8 and mag.max() > 0:
            ph = np.unwrap(np.angle(c))
            w = mag / mag.max()
            t = np.arange(a, b) * HOP / SR
            W = np.sum(w)
            tm, pm = np.sum(w * t) / W, np.sum(w * ph) / W
            slope = np.sum(w * (t - tm) * (ph - pm)) / max(np.sum(w * (t - tm) ** 2), 1e-12)
            if abs(slope) < 2 * np.pi * 3:
                f += slope / (2 * np.pi)
                cl, cr = demod(Xs, nfft, f, band)
                cl, cr = cl[:nfr], cr[:nfr]
        al, ar = np.abs(cl), np.abs(cr)
        level = max(al[fx], ar[fx])
        # phases as they stand at the join (frame fx), which is where the engine starts the model
        # and how far each channel's phase wanders from a steady f, frame by frame (the beating between
        # a key's two or three strings moves the phase as well as the level)
        turn = 2 * np.pi * f * fx * HOP / SR
        tl, tr = np.unwrap(np.angle(cl)), np.unwrap(np.angle(cr))
        parts.append(dict(k=k, f=f, al=al, ar=ar, pl=float(tl[fx] + turn), pr=float(tr[fx] + turn),
                          tl=tl - tl[fx], tr=tr - tr[fx], level=level))
    # keep partials that matter at the join: within 66 dB of the strongest one
    top = max(p["level"] for p in parts)
    parts = [p for p in parts if p["level"] > top * 10 ** (-66 / 20)]
    return dict(x=x[:xs + xl], xs=xs, xl=xl, parts=parts, fx=fx, full=x)


def resynth(a, n0, n1):
    """The model, rendered the way the engine does it (for checking the join)."""
    t = np.arange(n0, n1)
    out = np.zeros((n1 - n0, 2))
    for p in a["parts"]:
        for c, (env, ph, tr) in enumerate(((p["al"], p["pl"], p["qtl"]), (p["ar"], p["pr"], p["qtr"]))):
            fr = t / HOP
            e = np.interp(fr, np.arange(len(env)), env)
            w = np.interp(fr, np.arange(len(tr)), tr)
            out[:, c] += e * np.cos(2 * np.pi * p["f"] * (t - a["fx"] * HOP) / SR + ph + w)
    return out


def q8(env, peak):
    """Envelope as bytes: 0.5 dB steps under the partial's peak; 255 ends it."""
    db = 20 * np.log10(np.maximum(env, 1e-12) / peak)
    q = np.clip(np.round(-db * 2), 0, 254).astype(np.uint8)
    alive = np.nonzero(q < 200)[0]  # stop once 100 dB down
    end = alive[-1] + 2 if len(alive) else 1
    return q[:end]


def qphase(track, fx, n):
    """Phase wander from the join on, as one signed byte per frame (steps of 2 pi / 256), quantised so
    the error never builds up. Returns the bytes and the track as the engine will rebuild it."""
    step = 2 * np.pi / 256
    out = np.zeros(n, np.int8)
    rebuilt = np.zeros(len(track))
    acc = 0.0
    for m in range(n):
        target = track[fx + m + 1] if fx + m + 1 < len(track) else track[-1]
        d = int(np.clip(np.round((target - acc) / step), -127, 127))
        out[m] = d
        acc += d * step
        if fx + m + 1 < len(rebuilt):
            rebuilt[fx + m + 1] = acc
    rebuilt[fx + n + 1:] = acc
    return out, rebuilt


def pcm16(x):
    g = max(np.abs(x).max(), 1e-9)
    return (np.round(x / g * 32767)).astype("<i2"), g


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--layers", default="1,3,5,7,9,11,13,16")
    ap.add_argument("--check", action="store_true", help="print how well the model matches each recording")
    args = ap.parse_args()
    layers = [int(v) for v in args.layers.split(",")]

    files = {}
    rels = {}
    for f in glob.glob(os.path.join(args.src, "**", "*"), recursive=True):
        b = os.path.basename(f)
        m = re.fullmatch(r"([A-G]#?\d)v(\d+)\.(wav|flac|ogg)", b, re.I)
        if m:
            files[(midi_of(m.group(1)), int(m.group(2)))] = f
        m = re.fullmatch(r"rel(\d+)\.(wav|flac|ogg)", b, re.I)
        if m:
            rels[20 + int(m.group(1))] = f
    roots = sorted({n for n, _ in files})
    if not roots:
        sys.exit("no Salamander note files found")
    print(f"{len(roots)} roots, layers {layers}, {len(rels)} release noises")

    blob = bytearray()
    blob += b"OBZP" + struct.pack("<IIII", 1, SR, HOP, len(roots)) + struct.pack("<I", len(layers))
    blob += struct.pack(f"<{len(roots)}I", *roots)
    total_pcm = 0
    gains = {}
    for note in roots:
        for li, lay in enumerate(layers):
            x = decode(files[(note, lay)])
            a = analyse(x, note)
            pcm, g = pcm16(a["x"])
            total_pcm += pcm.nbytes
            blob += struct.pack("<IIIfI", len(pcm), a["xs"], a["xl"], g, len(a["parts"]))
            blob += pcm.tobytes()
            fx = a["fx"]
            for p in a["parts"]:
                # frames from the join on: level (0.5 dB steps under the partial's peak) and phase step
                pk = max(p["al"][fx:].max(), p["ar"][fx:].max(), 1e-12)
                el, er = q8(p["al"][fx:], pk), q8(p["ar"][fx:], pk)
                n = max(len(el), len(er))
                el = np.pad(el, (0, n - len(el)), constant_values=254)
                er = np.pad(er, (0, n - len(er)), constant_values=254)
                dl, p["qtl"] = qphase(p["tl"], fx, n)
                dr, p["qtr"] = qphase(p["tr"], fx, n)
                blob += struct.pack("<ffffI", p["f"], pk, p["pl"], p["pr"], n)
                blob += el.tobytes() + er.tobytes() + dl.tobytes() + dr.tobytes()
            if args.check:
                n0, n1 = a["xs"], min(len(a["full"]), a["xs"] + 2 * SR)
                ref = a["full"][n0:n1]
                syn = resynth(a, n0, n1)
                err = 10 * np.log10(np.sum((ref - syn) ** 2) / max(np.sum(ref ** 2), 1e-20))
                print(f"  {note:3d} v{lay:<2d} partials {len(a['parts']):2d} keep {a['xs'] / SR:4.2f}s "
                      f"model error {err:6.1f} dB")
        print(f"note {note} done, {len(blob) / 1e6:.1f} MB so far", flush=True)

    blob += struct.pack("<I", len(rels))
    for note in sorted(rels):
        x = highpass(decode(rels[note]))
        x = x[onset(x):]
        env = np.abs(x).max(1)
        live = np.nonzero(env > env.max() * 10 ** (-60 / 20))[0]
        x = x[:live[-1] + 1 if len(live) else 1]
        fade = min(len(x), int(0.02 * SR))
        x[-fade:] *= np.linspace(1, 0, fade)[:, None]
        pcm, g = pcm16(x)
        blob += struct.pack("<IIf", note, len(pcm), g) + pcm.tobytes()
    open(args.out, "wb").write(blob)
    print(f"wrote {args.out}: {len(blob) / 1e6:.1f} MB ({total_pcm / 1e6:.1f} MB of recordings)")


if __name__ == "__main__":
    main()
