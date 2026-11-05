#!/usr/bin/env python3
"""
Build a Studio sample bank (.obzbank) for the e-piano from the notes slice_takes.py cut.

    python3 make_bank.py <cut_dir> <out.obzbank> [--max-seconds 14] [--merge 2] [--single-notes]

Reads <NOTE>_<MIDI>_v<k>.wav files (release *_rel*.wav files are skipped for now) and, for each:
  - converts to 48 kHz mono (96 kHz recordings are halved with a clean low-pass first),
  - trims the start to just before the hammer hits (keeps 1 ms),
  - fades the tail out before it sinks into the noise floor, and caps the length,
  - measures the tuning (stored in the bank; the engine corrects it while playing),
  - measures how hard the hit was (peak of the first 60 ms).
--single-notes: every file holds just one note (packs copied by import_named.py), so a take is
never left out for starting inside another note.
--merge N: packs that recorded each touch on a slightly different key (say the soft take on A#
and the loud one on B) get takes within N keys of each other gathered onto one key, retuned
offline, so every recorded key has its full set of touches.
Each key's takes are stored relative to that key's hardest hit (0 dB), and each key gets one
gain so the hardest hits follow a smooth line across the keyboard (an uneven key is evened out,
the instrument's natural low-to-high balance is kept).

The recordings are the owner's own and must stay private: never commit a bank to git.
Needs numpy. Uses slice_takes.py (same folder) for reading WAVs and pitch.
"""
import os, re, sys, glob, struct
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import slice_takes as st  # noqa: E402

OUT_SR = 48000


def halfband_decimate(x):
    """96 kHz -> 48 kHz: windowed-sinc low-pass at ~21 kHz, then keep every other sample."""
    n = np.arange(-63, 64)
    h = np.sinc(n * 0.45 * 2 / 2) * 0.45 * np.kaiser(len(n), 8.0)
    h /= h.sum()
    return np.convolve(x, h, mode="same")[::2]


def resample_linear(x, sr_in, sr_out):
    t = np.arange(0, len(x) * sr_out / sr_in) * sr_in / sr_out
    return np.interp(t, np.arange(len(x)), x)


def fft_resample(x, n):
    """Band-limited resampling of a whole take to n samples (used to retune by a key or two)."""
    X = np.fft.rfft(x)
    m = n // 2 + 1
    Y = np.zeros(m, complex)
    k = min(m, len(X))
    Y[:k] = X[:k]
    return np.fft.irfft(Y, n) * (n / len(x))


def prepare(path, max_seconds, single=False):
    x, sr, _ = st.load(path)
    x = x.mean(1)
    if sr == 2 * OUT_SR:
        x = halfband_decimate(x)
    elif sr != OUT_SR:
        x = resample_linear(x, sr, OUT_SR)
    sr = OUT_SR
    # Start: the hammer hit, not a stray click or noise before it. The hit is the biggest jump in
    # level (1 ms frames against the 20 ms before them) among frames that reach 10% of the loudest;
    # from there step back to where it rose out of the background (at most 25 ms) and keep 1 ms.
    fr = sr // 1000
    nf = len(x) // fr
    rms = np.sqrt(np.mean(x[:nf * fr].reshape(nf, fr) ** 2, 1)) + 1e-9
    db = 20 * np.log10(rms)
    jump = np.array([db[i] - db[max(0, i - 20):i].min() if i > 0 else 0.0 for i in range(nf)])
    jump[rms < 0.1 * rms.max()] = -1e9
    hit = int(np.argmax(jump))
    start = hit
    while start > 0 and hit - start < 25 and rms[start - 1] > 0.004 * rms.max():
        start -= 1
    # A take that begins inside another note (that note's sound within ~25 dB of this hit, just
    # before it starts rising) can't be cleaned up: leave it out. Not checked with --single-notes,
    # where every file holds one note (what's before the hit is just the file's own lead-in).
    before = rms[max(0, start - 60):max(0, start - 2)]
    if not single and len(before) and before.max() > 0.056 * rms[hit:hit + 50].max():
        return None
    x = x[max(0, (start - 1) * fr):].copy()
    fin = fr // 2
    x[:fin] *= np.linspace(0, 1, fin)
    # tail: 50 ms RMS envelope; fade out over 0.8 s ending where it gets within 10 dB of the floor
    hop = sr // 200
    nfr = len(x) // hop
    env = 20 * np.log10(np.sqrt(np.mean(x[:nfr * hop].reshape(nfr, hop) ** 2, 1)) + 1e-12)
    floor = np.percentile(env[-max(10, nfr // 10):], 20) if nfr > 40 else env.min()
    above = np.where(env > floor + 10)[0]
    end = min(len(x), (above[-1] + 1) * hop if len(above) else len(x), int(max_seconds * sr))
    x = x[:end].copy()
    fade = min(int(0.8 * sr), len(x) // 3)
    x[-fade:] *= np.cos(np.linspace(0, np.pi / 2, fade)) ** 2
    strike = np.abs(x[:int(0.06 * sr)]).max()
    body = x[int(0.4 * sr):int(1.4 * sr)] if len(x) > 1.5 * sr else x[int(0.1 * sr):]
    f0 = st.f0_estimate(body, sr) if len(body) > sr // 10 else 0.0
    return x, 20 * np.log10(strike + 1e-12), f0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    max_seconds = 14.0
    if "--max-seconds" in sys.argv:
        max_seconds = float(sys.argv[sys.argv.index("--max-seconds") + 1])
        args = [a for a in args if a != sys.argv[sys.argv.index("--max-seconds") + 1]]
    merge = 0
    if "--merge" in sys.argv:
        merge = int(sys.argv[sys.argv.index("--merge") + 1])
        args = [a for a in args if a != str(merge)]
    single = "--single-notes" in sys.argv
    cut_dir, out = args[0], args[1]

    keys = {}
    for f in sorted(glob.glob(os.path.join(cut_dir, "*_v*.wav"))):
        m = re.search(r"_(\d{3})_v(\d+)\.wav$", f)
        if not m:
            continue
        midi = int(m.group(1))
        got = prepare(f, max_seconds, single)
        if got is None:
            print(f"  {os.path.basename(f)}: starts inside another note, left out")
            continue
        x, db, f0 = got
        cents = 1200 * np.log2(f0 / (440 * 2 ** ((midi - 69) / 12))) if f0 > 0 else 0.0
        bad = abs(cents) > 40
        if bad:  # pitch read failed or a stray note: measure nothing, trust the key
            print(f"  {os.path.basename(f)}: tuning read {cents:+.0f} cents, ignored")
            cents = 0.0
        keys.setdefault(midi, []).append({"x": x, "db": db, "cents": cents, "bad": bad, "file": os.path.basename(f)})

    # Gather takes recorded on neighbouring keys onto the key with the most takes, retuning them.
    if merge > 0:
        for k in sorted(keys, key=lambda k: (-len(keys[k]), k)):
            if k not in keys:
                continue
            for o in sorted(keys):
                if o != k and o in keys and abs(o - k) <= merge and len(keys[o]) <= len(keys[k]):
                    for t in keys[o]:
                        t["x"] = fft_resample(t["x"], int(round(len(t["x"]) * 2 ** ((o - k) / 12))))
                    print(f"  {st.name_of(o)}: {len(keys[o])} take(s) retuned onto {st.name_of(k)}")
                    keys[k] += keys.pop(o)

    # A key with one take whose pitch couldn't be read, sitting between other recorded keys, is
    # most likely a stray note mis-filed by pitch: leave it out (its neighbours cover it).
    for k in sorted(keys):
        others = [o for o in keys if o != k]
        if len(keys[k]) == 1 and keys[k][0]["bad"] and others and min(others) < k < max(others):
            print(f"  {st.name_of(k)}: single take with an unreadable pitch, left out")
            del keys[k]
    roots = sorted(keys)
    hard = np.array([max(t["db"] for t in keys[k]) for k in roots])
    # smooth target: running median of the hardest hits over neighbouring keys
    target = np.array([np.median(hard[max(0, i - 2):i + 3]) for i in range(len(roots))])
    key_gain_db = np.clip(target - hard, -6, 6)

    zones = []
    all_peaks = []
    for k, g_db in zip(roots, key_gain_db):
        takes = keys[k]
        top = max(t["db"] for t in takes)
        g = 10 ** (g_db / 20)
        for t in takes:
            t["x"] = t["x"] * g
            all_peaks.append(np.abs(t["x"]).max())
        for t in sorted(takes, key=lambda t: t["db"]):
            zones.append((k, t["db"] - top, t["cents"], t))

    # one overall gain so the loudest take peaks at -1 dBFS in 16-bit
    norm = 0.89 / max(all_peaks)
    body = bytearray()
    head = bytearray(b"OBZB" + struct.pack("<III", 1, OUT_SR, len(zones)))
    for k, db, cents, t in zones:
        pcm = np.clip(np.round(t["x"] * norm * 32767), -32768, 32767).astype("<i2")
        head += struct.pack("<iffI", k, float(db), float(cents), len(pcm))
        body += pcm.tobytes()
    with open(out, "wb") as f:
        f.write(head + body)

    print(f"wrote {out}: {len(roots)} keys, {len(zones)} takes, {len(body) / 1e6:.0f} MB")
    for k, g_db in zip(roots, key_gain_db):
        dbs = sorted(t["db"] for t in keys[k])
        cents = np.median([t["cents"] for t in keys[k]])
        print(f"  {st.name_of(k):4s} {len(dbs)} takes, range {dbs[-1] - dbs[0]:4.1f} dB, key gain {g_db:+4.1f} dB, tuning {cents:+5.1f} c")


if __name__ == "__main__":
    main()
