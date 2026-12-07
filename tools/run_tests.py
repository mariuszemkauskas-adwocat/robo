#!/usr/bin/env python3
"""DSP regression tests: render the built VST3s with RenderTest and check the results.

usage: run_tests.py <build-dir>
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from analyze import load, pitch_track  # noqa: E402

build = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "build")
render = os.path.join(build, "RenderTest_artefacts", "Release", "RenderTest")
fx = os.path.join(build, "RoboVoxFX_artefacts", "Release", "VST3", "RoboVox FX.vst3")
inst = os.path.join(build, "RoboVox_artefacts", "Release", "VST3", "RoboVox.vst3")
tmp = tempfile.mkdtemp()
voice = os.path.join(tmp, "voice.wav")
subprocess.run([sys.executable, os.path.join(HERE, "make_test_voice.py"), voice], check=True)
_, vin = load(voice)

failures = []


def run(plugin, name, *args):
    out = os.path.join(tmp, name + ".wav")
    subprocess.run([render, plugin, voice, out, *args], check=True, capture_output=True)
    sr, x = load(out)
    return sr, x


def rms_db(x):
    return 20 * np.log10(np.sqrt(np.mean(x ** 2)) + 1e-12)


def check(name, cond, detail):
    status = "PASS" if cond else "FAIL"
    print(f"[{status}] {name}: {detail}")
    if not cond:
        failures.append(name)


def stats(sr, x, t0=0.0, t1=3.0):
    seg = x[int(t0 * sr):int(t1 * sr)]
    f = pitch_track(seg, sr)
    v = f[f > 0]
    midi = 69 + 12 * np.log2(v / 440) if len(v) else np.array([0.0])
    cents = np.abs(midi - np.round(midi)) * 100
    return seg, v, midi, cents


in_db = rms_db(vin[: int(3 * 48000)])

# bypass
sr, x = run(fx, "bypass", "Pitch Mode=Off", "Vox Mode=Off")
check("bypass is transparent", np.max(np.abs(x[:, ] - vin[: len(x)])) < 1e-4 if x.shape == vin.shape else False,
      "output equals input")

# auto-tune
sr, x = run(fx, "autotune", "Pitch Mode=Auto-Tune", "Vox Mode=Off", "Retune Speed=0")
seg, v, midi, cents = stats(sr, x)
_, _, _, cents_in = stats(sr, vin)
check("auto-tune snaps to semitones", np.mean(cents) < 6 and np.mean(cents_in) > 15,
      f"mean |cents| in {np.mean(cents_in):.1f} -> out {np.mean(cents):.1f}")
check("auto-tune level", abs(rms_db(seg) - in_db) < 3, f"{rms_db(seg) - in_db:+.1f} dB")

# robot
sr, x = run(fx, "robot", "Pitch Mode=Robot (Monotone)", "Vox Mode=Off", "Robot Note=48")
seg, v, midi, cents = stats(sr, x)
check("robot monotone on C3", abs(np.median(v) - 130.81) < 1.5 and np.ptp(midi) < 0.3,
      f"median {np.median(v):.1f} Hz, spread {np.ptp(midi):.2f} st")

# transpose + formant
sr, x = run(fx, "chip", "Pitch Mode=Transpose", "Transpose=7", "Formant=5", "Vox Mode=Off")
seg, v, midi, cents = stats(sr, x, 1.6, 2.9)
_, vi, _, _ = stats(48000, vin, 1.6, 2.9)
ratio = 12 * np.log2(np.median(v) / np.median(vi))
check("transpose +7", abs(ratio - 7) < 0.3, f"{ratio:+.2f} st")
check("transpose level", abs(rms_db(seg) - rms_db(vin[int(1.6 * sr):int(2.9 * sr)])) < 3.5,
      f"{rms_db(seg) - rms_db(vin[int(1.6 * sr):int(2.9 * sr)]):+.1f} dB")

sr, x = run(fx, "formant", "Pitch Mode=Transpose", "Formant=-6", "Vox Mode=Off")
seg, v, midi, cents = stats(sr, x, 1.6, 2.9)
ratio = 12 * np.log2(np.median(v) / np.median(vi))


def centroid(s, sr):
    S = np.abs(np.fft.rfft(s * np.hanning(len(s))))
    f = np.fft.rfftfreq(len(s), 1 / sr)
    return np.sum(f * S) / np.sum(S)


c_in = centroid(vin[int(1.6 * sr):int(2.9 * sr)], sr)
c_out = centroid(seg, sr)
check("formant-only keeps pitch", abs(ratio) < 0.2, f"{ratio:+.2f} st")
check("formant -6 lowers spectrum", c_out < 0.9 * c_in, f"centroid {c_in:.0f} -> {c_out:.0f} Hz")

# vocoder / talk box with MIDI
for mode in ("Vocoder", "Talk Box"):
    sr, x = run(fx, mode, f"Vox Mode={mode}", "Carrier=MIDI Only", "--note", "57,0,4")
    seg, v, midi, cents = stats(sr, x)
    check(f"{mode} plays MIDI A3", abs(np.median(v) - 220) < 2, f"median {np.median(v):.1f} Hz")
    check(f"{mode} level", abs(rms_db(seg) - in_db) < 4, f"{rms_db(seg) - in_db:+.1f} dB")
    check(f"{mode} finite", np.all(np.isfinite(x)) and np.max(np.abs(x)) < 1.5, f"peak {np.max(np.abs(x)):.2f}")

# instrument via sidechain
sr, x = run(inst, "inst", "--sidechain", "Vox Mode=Vocoder", "--note", "60,0,4")
seg, v, midi, cents = stats(sr, x)
check("instrument (sidechain voice) plays C4", abs(np.median(v) - 261.6) < 2.5, f"median {np.median(v):.1f} Hz")

# block-size independence + state round-trip, every preset
for p in range(19):
    _, a = run(fx, f"pa{p}", "--program", str(p), "--note", "57,0.2,1.8", "--note", "60,2,3.8")
    _, b = run(fx, f"pb{p}", "--program", str(p), "--note", "57,0.2,1.8", "--note", "60,2,3.8",
               "--varblocks", "--state-roundtrip")
    ok = np.all(np.isfinite(a)) and np.max(np.abs(a)) < 2.0 and np.max(np.abs(a - b)) < 1e-6
    check(f"preset {p} stable & block-size independent", ok,
          f"peak {np.max(np.abs(a)):.2f}, diff {np.max(np.abs(a - b)):.1e}")

print()
print("ALL PASSED" if not failures else f"{len(failures)} FAILED: {failures}")
sys.exit(1 if failures else 0)
