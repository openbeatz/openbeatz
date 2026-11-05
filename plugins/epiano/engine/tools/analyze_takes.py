#!/usr/bin/env python3
"""
Measures every take in a Studio sample bank (.obzbank) so a model can be fitted to it.
Only numbers come out; the recordings themselves are not copied.

    python3 analyze_takes.py <bank.obzbank> <out.json>

Per take: key, level, exact pitch, onset, and for each harmonic (1..24) and the strongest
non-harmonic peaks: frequency, level over time (dB at fixed times), and a two-stage decay fit.
Also: attack time, hammer/noise energy in the first 30 ms, and the overall envelope.
SPDX-License-Identifier: AGPL-3.0-or-later
"""
import sys, struct, json
import numpy as np

TIMES = [0.005, 0.01, 0.02, 0.04, 0.07, 0.1, 0.15, 0.2, 0.3, 0.45, 0.6, 0.8, 1.0, 1.3, 1.7, 2.2, 2.8, 3.5, 4.5, 6.0, 8.0]
NH = 24


def read_bank(path):
    data = open(path, "rb").read()
    assert data[:4] == b"OBZB"
    ver, sr, n = struct.unpack_from("<III", data, 4)
    off, zones = 16, []
    for _ in range(n):
        zones.append(struct.unpack_from("<iffI", data, off)); off += 16
    takes = []
    for root, db, cents, ln in zones:
        x = np.frombuffer(data, "<i2", ln, off).astype(np.float64) / 32768.0; off += 2 * ln
        takes.append(dict(root=root, db=db, cents=cents, x=x))
    return sr, takes


def onset(x, sr):
    a = np.abs(x)
    env = np.convolve(a, np.ones(32) / 32, "same")
    th = env.max() * 0.03
    i = int(np.argmax(env > th))
    # step back to where the signal starts rising from the noise floor
    floor = np.median(env[: max(i, 64)]) if i > 64 else 0
    j = i
    while j > 0 and env[j] > max(floor * 3, th * 0.1):
        j -= 1
    return j


def tone(x, sr, a, n, f):
    """Amplitude of a sinusoid at frequency f in x[a:a+n] (Hann-windowed, peak-corrected)."""
    if a < 0 or a + n > len(x) or f <= 0 or f >= sr / 2:
        return 0.0
    seg = x[a:a + n] * np.hanning(n)
    t = np.arange(n) / sr
    return 2 * abs(np.dot(seg, np.exp(-2j * np.pi * f * t))) / (n * 0.5)


def refine(x, sr, a, n, f, span):
    """Find the true peak frequency near f (within +-span Hz) by a fine search."""
    best, bf = -1, f
    for ff in np.linspace(f - span, f + span, 41):
        v = tone(x, sr, a, n, ff)
        if v > best:
            best, bf = v, ff
    return bf, best


def two_stage(times, db):
    """Fit level(t) = 10log10(A1 e^-t/T1 + A2 e^-t/T2) roughly: fast early slope + late slope."""
    t = np.array(times); d = np.array(db)
    ok = np.isfinite(d) & (d > d.max() - 70)
    t, d = t[ok], d[ok]
    if len(t) < 4:
        return None
    early = (t >= 0.02) & (t <= 0.3)
    late = t >= 0.6
    r = {}
    if early.sum() >= 3:
        r["early_dbps"] = float(np.polyfit(t[early], d[early], 1)[0])
    if late.sum() >= 3:
        p = np.polyfit(t[late], d[late], 1)
        r["late_dbps"] = float(p[0]); r["late_db0"] = float(p[1])
    return r


def analyze(take, sr):
    x = take["x"]
    root = take["root"]
    f_nom = 440.0 * 2 ** ((root - 69 + take["cents"] / 100.0) / 12)
    o = onset(x, sr)
    # exact pitch from 0.3..1.3 s
    n_p = min(int(sr * 1.0), len(x) - o - int(0.3 * sr) - 1)
    f0 = f_nom
    if n_p > sr // 10:
        f0, _ = refine(x, sr, o + int(0.3 * sr), n_p, f_nom, f_nom * 0.01)
    out = dict(root=root, db=take["db"], f0=f0, cents_vs_nominal=1200 * np.log2(f0 / (440 * 2 ** ((root - 69) / 12))),
               onset_s=o / sr, length_s=len(x) / sr)
    # window: >= 6 periods, >= 20 ms, so early times are resolved for high notes
    def win(t):
        return int(max(6 * sr / f0, 0.02 * sr if t < 0.1 else 0.05 * sr))
    harms = []
    for k in range(1, NH + 1):
        fk = k * f0
        if fk > sr * 0.45:
            break
        # partials can sit slightly sharp (stiffness); refine once on an early window
        n0 = win(0.05)
        fk_r, _ = refine(x, sr, o + int(0.03 * sr), n0, fk, max(2.0, fk * 0.004))
        lv = []
        for t in TIMES:
            n = win(t)
            a = o + int(t * sr) - n // 2
            v = tone(x, sr, a, n, fk_r)
            lv.append(20 * np.log10(v + 1e-9) if a >= 0 and a + n <= len(x) else None)
        harms.append(dict(k=k, f=fk_r, ratio=fk_r / f0, levels=lv,
                          fit=two_stage([t for t, v in zip(TIMES, lv) if v is not None], [v for v in lv if v is not None])))
    out["harmonics"] = harms
    # strongest non-harmonic peaks in the first 60 ms (tine higher modes, tone bar, hammer)
    seg = x[o:o + int(0.06 * sr)]
    if len(seg) > 256:
        N = 1 << 15
        S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), N))
        fr = np.fft.rfftfreq(N, 1 / sr)
        mask = (fr > f0 * 0.6) & (fr < sr * 0.45)
        for k in range(1, 200):
            mask &= np.abs(fr - k * f0) > max(15, 0.04 * f0)
        Sm = np.where(mask, S, 0)
        peaks = []
        for _ in range(6):
            i = int(np.argmax(Sm))
            if Sm[i] <= 0:
                break
            peaks.append(dict(f=float(fr[i]), ratio=float(fr[i] / f0), db_rel_h1=float(20 * np.log10(Sm[i] / (S[np.argmin(np.abs(fr - f0))] + 1e-12)))))
            Sm[max(0, i - 40):i + 40] = 0
        out["inharmonic"] = peaks
        # hammer/noise: non-harmonic energy share in the first 30 ms
        seg2 = x[o:o + int(0.03 * sr)]
        S2 = np.abs(np.fft.rfft(seg2 * np.hanning(len(seg2)), N)) ** 2
        out["noise_share_db"] = float(10 * np.log10((S2 * mask).sum() / (S2.sum() + 1e-18) + 1e-12))
    # overall envelope and attack
    env = np.convolve(np.abs(x[o:]), np.ones(int(sr * 0.002)) / int(sr * 0.002), "same")
    out["attack_ms"] = float(np.argmax(env[: int(0.1 * sr)]) / sr * 1000)
    out["env_db"] = [float(20 * np.log10(np.sqrt(np.mean(x[o + int(t * sr):o + int(t * sr) + int(0.01 * sr)] ** 2)) + 1e-9))
                     if o + int(t * sr) + int(0.01 * sr) < len(x) else None for t in TIMES]
    return out


def main():
    sr, takes = read_bank(sys.argv[1])
    res = dict(sr=sr, times=TIMES, takes=[])
    for i, t in enumerate(takes):
        res["takes"].append(analyze(t, sr))
        print(f"{i + 1}/{len(takes)} key {t['root']} db {t['db']:.1f}", file=sys.stderr)
    json.dump(res, open(sys.argv[2], "w"), indent=1, default=float)


if __name__ == "__main__":
    main()
