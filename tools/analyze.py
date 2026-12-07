#!/usr/bin/env python3
"""Measure pitch / level / spectral properties of rendered WAV files.

usage: analyze.py file.wav [t0 t1]
"""
import sys
import numpy as np
from scipy.io import wavfile


def load(path):
    sr, x = wavfile.read(path)
    if x.dtype == np.int32:
        x = x.astype(np.float64) / 2 ** 31
    elif x.dtype == np.int16:
        x = x.astype(np.float64) / 2 ** 15
    else:
        x = x.astype(np.float64)
    if x.ndim > 1:
        x = x.mean(axis=1)
    return sr, x


def yin(frame, sr, fmin=70, fmax=1000, thresh=0.15):
    maxtau = int(sr / fmin)
    mintau = int(sr / fmax)
    w = len(frame) - maxtau
    d = np.array([np.sum((frame[:w] - frame[tau:tau + w]) ** 2) for tau in range(maxtau + 1)])
    cmnd = np.ones_like(d)
    cmnd[1:] = d[1:] * np.arange(1, len(d)) / np.maximum(np.cumsum(d[1:]), 1e-12)
    for tau in range(mintau, maxtau):
        if cmnd[tau] < thresh:
            while tau + 1 < maxtau and cmnd[tau + 1] < cmnd[tau]:
                tau += 1
            a, b, c = cmnd[tau - 1], cmnd[tau], cmnd[tau + 1]
            den = a + c - 2 * b
            shift = 0.5 * (a - c) / den if abs(den) > 1e-12 else 0
            return sr / (tau + shift)
    return 0.0


def pitch_track(x, sr, hop=0.01):
    # decimate to 12k for speed
    q = max(1, sr // 12000)
    from scipy.signal import decimate
    y = decimate(x, q) if q > 1 else x
    dsr = sr / q
    flen = int(dsr * 0.04)
    out = []
    for i in range(0, len(y) - flen, int(dsr * hop)):
        fr = y[i:i + flen]
        if np.sqrt(np.mean(fr ** 2)) < 1e-3:
            out.append(0.0)
            continue
        out.append(yin(fr, dsr))
    return np.array(out)


def main():
    sr, x = load(sys.argv[1])
    t0 = float(sys.argv[2]) if len(sys.argv) > 2 else 0
    t1 = float(sys.argv[3]) if len(sys.argv) > 3 else len(x) / sr
    seg = x[int(t0 * sr):int(t1 * sr)]
    rms = np.sqrt(np.mean(seg ** 2))
    f = pitch_track(seg, sr)
    v = f[f > 0]
    print(f"file={sys.argv[1]} span={t0}-{t1}s rms={20*np.log10(rms+1e-12):.1f}dBFS peak={np.max(np.abs(seg)):.3f} nan={np.isnan(seg).any()}")
    if len(v):
        midi = 69 + 12 * np.log2(v / 440)
        cents = (midi - np.round(midi)) * 100
        print(f"  voiced frames {len(v)}/{len(f)}  median f0 {np.median(v):.1f} Hz  midi range {midi.min():.2f}..{midi.max():.2f}")
        print(f"  |cents off semitone|: mean {np.mean(np.abs(cents)):.1f}  p90 {np.percentile(np.abs(cents), 90):.1f}")
        notes, counts = np.unique(np.round(midi).astype(int), return_counts=True)
        print("  notes:", {int(a): int(b) for a, b in zip(notes, counts)})
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    freqs = np.fft.rfftfreq(len(seg), 1 / sr)
    centroid = np.sum(freqs * spec) / np.sum(spec)
    print(f"  spectral centroid {centroid:.0f} Hz")


if __name__ == "__main__":
    main()
