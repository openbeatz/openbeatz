#!/usr/bin/env python3
"""
Turns fit_tine_model.py output into smooth per-key parameters for TineModel.h.

    python3 build_tine_tables.py <fit.json> <analysis.json> [params.json]  > TineModelData.inc

Smoothing: each parameter is fitted with a gentle curve across the keyboard, then each key keeps
part of its own measured value (a real instrument's per-key voicing), clamped near the curve.
Keys the recording could not pin down (few harmonics, single take) lean fully on the curve.
SPDX-License-Identifier: AGPL-3.0-or-later
"""
import sys, json
import numpy as np


def smooth(notes, vals, weights, sigma=5.0):
    """Local weighted average across neighbouring keys; flat beyond the measured range."""
    notes = np.asarray(notes, float); vals = np.asarray(vals, float); w = np.asarray(weights, float)
    lo, hi = notes[w > 0.5].min(), notes[w > 0.5].max()

    def f(n):
        n = float(np.clip(n, lo, hi))
        k = w * np.exp(-0.5 * ((notes - n) / sigma) ** 2)
        return float((k * vals).sum() / k.sum())
    return f


def main():
    fit = json.load(open(sys.argv[1]))
    an = json.load(open(sys.argv[2]))
    extra = json.load(open(sys.argv[3])) if len(sys.argv) > 3 else {}
    rows = []
    for k in fit:
        takes = [t for t in k["takes"] if "a_late_dbps" in t and np.isfinite(t["a_late_dbps"])]
        if not takes:
            continue
        hard = max(k["takes"], key=lambda t: t["db"])
        def a_at0(t):
            # extrapolate the measured swing back to the strike (the first measurable time can be
            # 0.1-0.2 s after it in the bass)
            s = np.array(t["swing"]); tt = s[:, 0]; la = 20 * np.log10(s[:, 1])
            m = tt <= max(0.35, tt.min() + 0.15)
            slope = np.polyfit(tt[m], la[m], 1)[0] if m.sum() >= 2 else 0.0
            slope = min(slope, 0.0)
            return float(10 ** ((la[np.argmin(tt)] - slope * tt.min()) / 20))
        a0max = min(6.0, a_at0(hard)) if extra.get("extrapolate", 1) else hard["a0"]
        late = np.median([t["a_late_dbps"] for t in takes])
        gain = np.median([t["out_gain_db"] for t in k["takes"]]) + extra.get("gain_adjust", {}).get(str(k["root"]), 0.0)
        # early drop (dB of swing) at the hardest and softest takes: level at t0 vs late line
        def drop(t):
            s = np.array(t["swing"]); tt = s[:, 0]; la = 20 * np.log10(s[:, 1])
            m = tt >= 0.45
            if m.sum() < 2:
                return 0.0
            p = np.polyfit(tt[m], la[m], 1)
            return float(max(0.0, la[np.argmin(tt)] - np.polyval(p, tt.min())))
        soft = min(k["takes"], key=lambda t: t["db"])
        # swing range covered by the recorded touches
        a_soft = soft["a0"]
        # pitch offset of the recording vs equal temperament (tuning of this instrument)
        cents = np.median([t["cents_vs_nominal"] for t in an["takes"] if t["root"] == k["root"]])
        trust = 1.0 if k["harm_rms_db"] < 4 and len(k["takes"]) >= 3 else 0.4
        if k["root"] >= 90:
            trust = 0.05
        rows.append(dict(note=k["root"], bias=k["bias"], gain=gain, fc=k["lp_fc"], q=k["lp_q"], a0max=a0max,
                         a0soft_db=20 * np.log10(a_soft / a0max), soft_db=soft["db"], late=late,
                         drop_hard=drop(hard), drop_soft=min(drop(soft), drop(hard) + 2.0),  # a soft take's early drop is noisy: keep it near the hard one
                         cents=cents, trust=trust))
    notes = [r["note"] for r in rows]; w = [r["trust"] for r in rows]
    params = ["bias", "gain", "a0max", "late", "drop_hard", "drop_soft", "fc", "q"]
    curves = {p: smooth(notes, [np.log(r[p]) if p in ("a0max", "fc", "q") else r[p] for r in rows], w) for p in params}
    keep = extra.get("keep", 0.5)  # how much of each key's own measured value survives the smoothing
    out = []
    for n in range(21, 109):
        row = {"note": n}
        for p in params:
            c = float(curves[p](n))
            meas = [r for r in rows if r["note"] == n]
            if meas:
                m = meas[0][p]; m = np.log(m) if p in ("a0max", "fc", "q") else m
                k_ = keep * meas[0]["trust"]
                c = (1 - k_) * c + k_ * m
            row[p] = float(np.exp(c)) if p in ("a0max", "fc", "q") else c
        out.append(row)
    # final per-key level touch-up (measured loudness at full touch), interpolated across keys
    post = extra.get("post_gain", {})
    if post:
        pk = sorted((int(k), v) for k, v in post.items())
        for r in out:
            r["gain"] += float(np.interp(r["note"], [a for a, _ in pk], [b for _, b in pk]))
    # voicing: regulate full-touch loudness per key (like a tech evening out the top octave)
    for r in out:
        r["gain"] += float(extra.get("voice_gain", {}).get(str(r["note"]), 0.0))
    # clamp into physical ranges
    for r in out:
        r["bias"] = float(np.clip(r["bias"], 0.2, 1.8))
        r["late"] = float(np.clip(r["late"], -40, -0.8))
        r["drop_hard"] = float(np.clip(r["drop_hard"], 0, 18)); r["drop_soft"] = float(np.clip(r["drop_soft"], 0, 18))
        r["fc"] = float(np.clip(r["fc"], 900, 16000)); r["q"] = float(np.clip(r["q"], 0.5, 6.0))
        r["a0max"] = float(np.clip(r["a0max"], 0.02, 6.0))
    print("// Generated by tools/build_tine_tables.py from measurements of a Mark I (our own fitted model data).")
    print("// note, pickup bias, output gain dB, strike swing at full touch, late decay dB/s,")
    print("// early drop dB (hard, soft), pickup low-pass Hz, Q")
    print("static constexpr TineKeyParams kTineKeys[] = {")
    for r in out:
        print(f"    {{ {r['note']}, {r['bias']:.4f}f, {r['gain']:.3f}f, {r['a0max']:.4f}f, {r['late']:.3f}f, {r['drop_hard']:.3f}f, {r['drop_soft']:.3f}f, {r['fc']:.1f}f, {r['q']:.3f}f }},")
    print("};")
    soft = np.median([r["a0soft_db"] for r in rows if r["trust"] > 0.5])
    print(f"// median swing of the softest recorded touch: {soft:.1f} dB below full")
    json.dump(dict(rows=rows, table=out), open("/dev/stderr", "w"), indent=1)


if __name__ == "__main__":
    main()
