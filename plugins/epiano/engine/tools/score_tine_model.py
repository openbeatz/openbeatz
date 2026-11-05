#!/usr/bin/env python3
"""
Scores TineModel.h (and the engine's original Tine model as a baseline) against the measured takes.

For every recorded take: pick the velocity whose render matches the take's loudness (0.1-0.45 s),
then compare harmonic levels H1..H8 at fixed times from 0.02 s to 2.2 s (dB, floored at -90),
plus the overall envelope out to 4.5 s. Lower is better; 0 would be a perfect match.

    python3 score_tine_model.py <analysis.json> <render_tool> <work_dir> [new|old] [tunable=value ...]
SPDX-License-Identifier: AGPL-3.0-or-later
"""
import sys, os, json, subprocess
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import analyze_takes as at

FS = 48000
K = 8
FLOOR = -90.0
FLOOR_ABS = -80.0
FLOOR_REL = 55.0


def render(tool, jobs, args):
    p = subprocess.run([tool] + args, input="".join(f"{n} {v:.5f} {s} {path}\n" for n, v, s, path in jobs),
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise RuntimeError(p.stderr)


def load(path):
    return np.fromfile(path, np.float32).astype(np.float64)


def loudness(x, sr, t0=0.1, t1=0.45):
    o = at.onset(x, sr)
    seg = x[o + int(t0 * sr):o + int(t1 * sr)]
    return 20 * np.log10(np.sqrt(np.mean(seg ** 2)) + 1e-12)


def take_loudness(tk):
    T = at.TIMES
    v = [e for t, e in zip(T, tk["env_db"]) if e is not None and 0.1 <= t <= 0.45]
    return float(np.mean(v)) if v else None


def compare(meas, model):
    T = at.TIMES
    tmin = max(0.02, 8.0 / meas["f0"])
    errs = []
    for k in range(min(K, len(meas["harmonics"]), len(model["harmonics"]))):
        for i, t in enumerate(T):
            if t < tmin or t > 2.2:
                continue
            a = meas["harmonics"][k]["levels"][i]; b = model["harmonics"][k]["levels"][i]
            h1 = meas["harmonics"][0]["levels"][i]
            if a is None or b is None or h1 is None:
                continue
            # the recording's noise floor (hiss, hum) is not the instrument: only score harmonics
            # within 55 dB of the fundamental and above -80 dBFS; below that, only penalise a model
            # that is louder than the floor
            fl = max(FLOOR_ABS, h1 - FLOOR_REL)
            if a < fl:
                if b > fl:
                    errs.append(b - fl)
                continue
            b = max(b, fl - 10)
            errs.append(abs(a - b))
    env = []
    for i, t in enumerate(T):
        a = meas["env_db"][i]; b = model["env_db"][i]
        if a is None or b is None or t < 0.02:
            continue
        env.append(abs(max(a, FLOOR) - max(b, FLOOR)))
    return float(np.mean(errs)) if errs else np.nan, float(np.mean(env)) if env else np.nan


def main():
    an = json.load(open(sys.argv[1])); tool = sys.argv[2]; work = sys.argv[3]
    which = sys.argv[4] if len(sys.argv) > 4 else "new"
    args = (["old"] if which == "old" else []) + sys.argv[5:]
    os.makedirs(work, exist_ok=True)
    takes = an["takes"]
    # velocity search: coarse grid in one batch, then refine around the best
    grid = np.linspace(0.05, 1.0, 20)
    jobs = []
    for ti, tk in enumerate(takes):
        for gi, v in enumerate(grid):
            jobs.append((tk["root"], v, 0.6, f"{work}/v_{ti}_{gi}.raw"))
    render(tool, jobs, args)
    pick = []
    for ti, tk in enumerate(takes):
        target = take_loudness(tk)
        L = np.array([loudness(load(f"{work}/v_{ti}_{gi}.raw"), FS) for gi in range(len(grid))])
        # monotone interpolation of velocity for the target loudness
        order = np.argsort(L)
        v = float(np.interp(target, L[order], grid[order])) if target is not None else 0.7
        pick.append(v)
    jobs = [(tk["root"], pick[ti], 5.0, f"{work}/r_{ti}.raw") for ti, tk in enumerate(takes)]
    render(tool, jobs, args)
    rows = []
    for ti, tk in enumerate(takes):
        x = load(f"{work}/r_{ti}.raw")
        m = at.analyze(dict(root=tk["root"], cents=0.0, x=x, db=tk["db"]), FS)
        h, e = compare(tk, m)
        rows.append(dict(root=tk["root"], db=tk["db"], vel=pick[ti], harm=h, env=e))
    for f in os.listdir(work):
        if f.endswith(".raw"):
            os.remove(os.path.join(work, f))
    json.dump(rows, open(f"{work}/score_{which}.json", "w"), indent=1)
    H = np.nanmean([r["harm"] for r in rows]); E = np.nanmean([r["env"] for r in rows])
    print(f"{which}: harmonic error {H:.2f} dB, envelope error {E:.2f} dB (mean over {len(rows)} takes)")
    for root in sorted(set(r["root"] for r in rows)):
        rr = [r for r in rows if r["root"] == root]
        print(f"  key {root:3d}: harm {np.nanmean([r['harm'] for r in rr]):5.1f}  env {np.nanmean([r['env'] for r in rr]):5.1f}  "
              + " ".join(f"{r['db']:.0f}:{r['harm']:.0f}/v{r['vel']:.2f}" for r in sorted(rr, key=lambda r: r['db'])))


if __name__ == "__main__":
    main()
