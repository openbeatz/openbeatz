#!/usr/bin/env python3
"""
Fits the physical tine model to measurements from analyze_takes.py.

Model per key: the tine swings sinusoidally with amplitude a(t) past a magnetic pickup whose
field is 1 / (1 + u^2), u = bias + a*sin(wt). The coil hears the rate of change of that field,
then the pickup's own inductance and the cable capacitance make a gentle resonant low-pass.
Per key we fit: bias, low-pass cutoff and Q; per take and time: the swing a(t). From a(t) we
then fit the tine's two-stage decay and how the strike amplitude follows touch.

    python3 fit_tine_model.py <analysis.json> <fit.json>
SPDX-License-Identifier: AGPL-3.0-or-later
"""
import sys, json, os
import numpy as np
FIELD_P = float(os.environ.get('FIELD_P', '1.0'))

K = 8  # harmonics used in the fit
B_GRID = np.linspace(0.0, 2.4, 49)
A_GRID = np.exp(np.linspace(np.log(0.01), np.log(6.0), 120))
N_THETA = 512


def pickup_harmonics(b, a):
    th = np.arange(N_THETA) * 2 * np.pi / N_THETA
    u = b + a * np.sin(th)
    phi = (1.0 + u * u) ** (-FIELD_P)
    Y = np.fft.rfft(phi) / N_THETA * 2
    k = np.arange(len(Y))
    return np.abs(Y[1:K + 1]) * k[1:K + 1]  # rate of change: harmonic k gets x k


# table[b, a, k] (linear amplitudes)
TABLE = np.array([[pickup_harmonics(b, a) for a in A_GRID] for b in B_GRID])


def lp_db(f, fc, q):
    """Resonant 2-pole low-pass magnitude in dB."""
    r = f / fc
    return -10 * np.log10((1 - r * r) ** 2 + (r / q) ** 2)


def key_takes(an, root):
    return [t for t in an["takes"] if t["root"] == root]


def meas_matrix(take, times, tmin, tmax):
    """rows: (time index, [H1..HK dB])"""
    rows = []
    H = take["harmonics"]
    for i, t in enumerate(times):
        if t < tmin or t > tmax:
            continue
        v = [H[k]["levels"][i] if k < len(H) else None for k in range(K)]
        if v[0] is None:
            continue
        rows.append((i, np.array([np.nan if x is None else x for x in v])))
    return rows


def fit_key(an, root, lp_fixed=None, grid_out=None):
    times = an["times"]
    takes = key_takes(an, root)
    f0 = np.median([t["f0"] for t in takes])
    tmin = max(0.01, 8.0 / f0)  # skip times where the analysis window spans the onset
    data = []
    for ti_, tk in enumerate(takes):
        for (i, v) in meas_matrix(tk, times, tmin, 2.2):
            rel = v - v[0]
            # trust harmonics within 55 dB of the fundamental and above the noise floor
            ok = np.isfinite(rel) & (v > v[0] - 55) & (v > -95)
            ok[0] = False
            if (np.arange(K) * f0 > an["sr"] * 0.45).any():
                ok &= (np.arange(1, K + 1) * f0 < an["sr"] * 0.45)
            if ok.sum() >= 1:
                data.append((ti_, i, rel, ok, v[0]))
    if not data:
        return None
    best = None
    kf = np.arange(1, K + 1) * f0
    FCS = np.exp(np.linspace(np.log(1000), np.log(12000), 25)); QS = [0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.5]
    combos = [lp_fixed] if lp_fixed else [(fc, q) for fc in FCS for q in QS]
    for fc, q in combos:
        if True:
            lp = lp_db(kf, fc, q); lp = lp - lp[0]
            for bi, b in enumerate(B_GRID):
                T = 20 * np.log10(TABLE[bi] + 1e-12)  # [a, k]
                Trel = T - T[:, :1] + lp[None, :]
                err = 0.0; picks = []
                for (ti_, i, rel, ok, h1) in data:
                    e = np.where(ok[None, :], (Trel - rel[None, :]) ** 2, 0).sum(1) / ok.sum()
                    j = int(np.argmin(e)); err += e[j]; picks.append(j)
                if grid_out is not None:
                    key_ = (round(float(fc), 3), q)
                    grid_out[key_] = min(grid_out.get(key_, 1e18), err / len(data))
                if best is None or err < best[0]:
                    best = (err, b, fc, q, picks)
    err, b, fc, q, picks = best
    rms = np.sqrt(err / len(data))
    # swing per take over time
    swings = {}
    for (ti_, i, rel, ok, h1), j in zip(data, picks):
        swings.setdefault(ti_, []).append((times[i], float(A_GRID[j]), float(h1)))
    per_take = []
    for ti_, tk in enumerate(takes):
        s = swings.get(ti_, [])
        if len(s) < 3:
            continue
        t = np.array([x[0] for x in s]); a = np.array([x[1] for x in s]); h1 = np.array([x[2] for x in s])
        la = 20 * np.log10(a)
        early = t <= 0.3; late = t >= 0.45
        fit = {}
        if early.sum() >= 2: fit["a_early_dbps"] = float(np.polyfit(t[early], la[early], 1)[0])
        if late.sum() >= 2:
            p = np.polyfit(t[late], la[late], 1); fit["a_late_dbps"] = float(p[0])
        fit["a0"] = float(a[np.argmin(t)])
        # output gain: measured H1 against modelled H1 for the fitted swing
        bi = int(np.argmin(np.abs(B_GRID - b)))
        g = [h - 20 * np.log10(np.interp(x, A_GRID, TABLE[bi, :, 0]) + 1e-12) for (_, x, h) in s]
        fit["out_gain_db"] = float(np.median(g))
        per_take.append(dict(db=tk["db"], swing=[[float(x), float(y)] for x, y in zip(t, a)], **fit))
    return dict(root=root, f0=float(f0), bias=float(b), lp_fc=float(fc), lp_q=float(q), harm_rms_db=float(rms), takes=per_take)


def main():
    an = json.load(open(sys.argv[1]))
    roots = sorted(set(t["root"] for t in an["takes"]))
    out = []
    lp_fixed = None
    if os.environ.get("GLOBAL_LP", "1") == "1":
        total = {}
        for r in roots:
            if r >= 89:
                continue  # too few harmonics to inform the shared pickup resonance
            g = {}
            fit_key(an, r, grid_out=g)
            for k_, v in g.items():
                total[k_] = total.get(k_, 0) + v
        lp_fixed = min(total, key=total.get)
        print(f"shared pickup resonance: {lp_fixed[0]:.0f} Hz, Q {lp_fixed[1]}")
    for r in roots:
        f = fit_key(an, r, lp_fixed=lp_fixed)
        if f:
            out.append(f)
            print(f"key {r:3d}  bias {f['bias']:.2f}  lp {f['lp_fc']:5.0f} Hz q {f['lp_q']:.1f}  harmonic error {f['harm_rms_db']:.1f} dB  takes {len(f['takes'])}")
    json.dump(out, open(sys.argv[2], "w"), indent=1)


if __name__ == "__main__":
    main()
