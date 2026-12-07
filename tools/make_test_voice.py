#!/usr/bin/env python3
"""Generate a synthetic, voice-like test signal (glottal source + moving formants).

0.0-1.5 s : vowel glide 140 -> 260 Hz (tests auto-tune quantisation)
1.5-3.0 s : 196 Hz with 5.5 Hz vibrato (+-35 cents)
3.0-3.3 s : 's' noise (unvoiced)
3.3-4.0 s : 150 Hz vowel
"""
import sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

sr = 48000
dur = 4.0
n = int(sr * dur)
t = np.arange(n) / sr

f0 = np.zeros(n)
seg1 = t < 1.5
f0[seg1] = 140 * (260 / 140) ** (t[seg1] / 1.5)
seg2 = (t >= 1.5) & (t < 3.0)
f0[seg2] = 196 * 2 ** (0.35 / 12 * np.sin(2 * np.pi * 5.5 * t[seg2]))
seg4 = t >= 3.3
f0[seg4] = 150
voiced = f0 > 0

# additive glottal source (band-limited, ~-12 dB/oct)
phase = np.cumsum(np.where(voiced, f0, 150) / sr)
src = np.zeros(n)
for k in range(1, 120):
    amp = 1.0 / k ** 1.6
    hk = k * np.where(voiced, f0, 150)
    src += np.where(hk < 0.45 * sr, amp * np.sin(2 * np.pi * k * phase), 0.0)
src *= voiced
rng = np.random.default_rng(1)
src += 0.01 * rng.standard_normal(n) * voiced  # breath

vowels = {"a": (730, 1090, 2440), "i": (270, 2290, 3010), "u": (300, 870, 2240), "e": (530, 1840, 2480)}
seq = ["a", "e", "i", "a", "u", "a", "e", "a"]
bw = (80, 100, 140)
block = 240
out = np.zeros(n)
zis = [np.zeros(2) for _ in range(3)]
for b in range(0, n, block):
    tc = (b + block / 2) / sr
    idx = min(int(tc / 0.5), len(seq) - 1)
    nxt = min(idx + 1, len(seq) - 1)
    frac = (tc % 0.5) / 0.5
    frac = 0.0 if frac < 0.6 else (frac - 0.6) / 0.4
    y = src[b:b + block]
    acc = np.zeros_like(y)
    for j in range(3):
        F = (1 - frac) * vowels[seq[idx]][j] + frac * vowels[seq[nxt]][j]
        r = np.exp(-np.pi * bw[j] / sr)
        a = [1, -2 * r * np.cos(2 * np.pi * F / sr), r * r]
        g = (1 - r) * 2
        yj, zis[j] = lfilter([g], a, y, zi=zis[j])
        acc += yj * (1.0, 0.6, 0.35)[j]
    out[b:b + block] = acc

# 's' noise burst
s = (t >= 3.0) & (t < 3.3)
noise = rng.standard_normal(n)
hp = lfilter([1, -1], [1, -0.3], noise)
out[s] += 0.08 * hp[s]

# amplitude envelope (attacks/releases between phrases)
env = np.ones(n)
fade = int(0.02 * sr)
for edge in (0.0, 1.5, 3.0, 3.3):
    i = int(edge * sr)
    env[i:i + fade] *= np.linspace(0, 1, fade)
env[-fade:] *= np.linspace(1, 0, fade)
out *= env
out = 0.3 * out / np.max(np.abs(out))

wavfile.write(sys.argv[1] if len(sys.argv) > 1 else "voice.wav", sr, out.astype(np.float32))
