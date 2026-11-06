#!/usr/bin/env python3
"""
Print what is inside a Studio sample bank (.obzbank), one line per take, to find uneven notes.

    python3 inspect_bank.py <bank.obzbank> [lowMIDI highMIDI]

Per take: key, stored level (dB below the key's hardest), tuning, length, peak, loudness of
the first 100 ms, and brightness (spectral centroid of 30-300 ms, in Hz). Needs numpy only.
"""
import sys, struct
import numpy as np

def main():
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(1)
    lo, hi = (int(sys.argv[2]), int(sys.argv[3])) if len(sys.argv) > 3 else (0, 127)
    data = open(sys.argv[1], "rb").read()
    assert data[:4] == b"OBZB"
    ver, sr, n = struct.unpack_from("<III", data, 4)
    off = 16
    zones = []
    for _ in range(n):
        zones.append(struct.unpack_from("<iffI", data, off)); off += 16
    pos = off
    print(f"bank v{ver}, {sr} Hz, {n} takes, keys: {sorted(set(z[0] for z in zones))}")
    print(" key   db    cents  secs   peak  rms100ms  bright_Hz")
    for root, db, cents, ln in zones:
        x = np.frombuffer(data, "<i2", ln, pos).astype(float) / 32768; pos += 2 * ln
        if not lo <= root <= hi:
            continue
        rms = 20 * np.log10(np.sqrt(np.mean(x[:sr // 10] ** 2)) + 1e-12)
        seg = x[int(0.03 * sr):int(0.3 * sr)]
        S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) if len(seg) > 64 else np.zeros(2)
        f = np.fft.rfftfreq(len(seg), 1 / sr) if len(seg) > 64 else np.zeros(2)
        bright = (S * f).sum() / (S.sum() + 1e-12)
        print(f" {root:3d} {db:6.1f} {cents:+6.1f} {ln / sr:5.1f} {20*np.log10(np.abs(x).max()+1e-12):6.1f} {rms:8.1f} {bright:9.0f}")

if __name__ == "__main__":
    main()
