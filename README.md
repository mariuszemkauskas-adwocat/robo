# RoboVox

A vocoder / voice-changer plug-in (VST3 + AU, built with JUCE) aimed at the classic
French-house robot vocal sounds: talk box, vocoder, hard-tuned vocals and more.

![RoboVox](docs/screenshot-fx.png)

It comes as **two plug-ins** built from the same code:

| Plug-in | Type | Use it on | Voice comes from | Notes come from |
|---|---|---|---|---|
| **RoboVox** | Instrument | a MIDI track | the **Sidechain** input | the MIDI track itself |
| **RoboVox FX** | Audio effect | your vocal **audio** track | the track's audio | MIDI routed from another track (optional) |

## Signal flow

```
voice ─► [PITCH]  ─────────► [VOCODER / TALK BOX] ─► [FX] ─► dry/wet ─► out
          Off                   Off                   Ring mod
          Transpose (+formant)  Vocoder (8–40 bands)  Bitcrusher
          Auto-Tune (key/scale) Talk Box (LPC)        Stereo chorus
          Robot (monotone)           ▲
          MIDI Pitch                 │ carrier
                                [CARRIER SYNTH] ◄─ MIDI notes, or follows your
                                 saw/supersaw/       (auto-tuned) voice pitch,
                                 square/PWM + noise  or an external sidechain synth
```

All stages can be combined. For example, *Auto-Tune + Vocoder with carrier = Follow Voice* gives a
hard-tuned robot vocoder that needs no MIDI at all.

### Modes

- **Talk Box**: LPC (linear prediction) imposes your mouth's resonances on the synth, the classic
  "talk box" lead sound. Play notes via MIDI, or let it follow your voice.
- **Vocoder**: multi-band channel vocoder with carrier flattening (consistent intelligibility),
  adjustable band count, band width, reaction time and sibilance pass-through.
- **Auto-Tune**: pitch correction to any key/scale. `Retune = 0 ms` gives the hard, stepped
  robotic effect; higher values sound natural.
- **Robot (Monotone)**: forces the voice onto one note.
- **Transpose + Formant**: PSOLA pitch shifting with independent formant control
  (chipmunk, demon, gender change, giant/tiny).
- **MIDI Pitch**: your voice sings whatever melody you play via MIDI.
- **Carrier synth**: 8-voice poly, Saw / Supersaw / Square / PWM, detune, noise (for consonants),
  attack/release, glide, octave, and a *Follow Chord* option (octaves, fifths, major, minor…)
  when following the voice.

### Factory presets

Init · French Robot Talk Box · Funk Talk Box Octaves · Hard-Tune Disco Vocal ·
Gentle Pitch Correction · Vocoder Choir (Play Chords) · Hard-Tune Vocoder (No MIDI) ·
Classic 16-Band Vocoder · Robot Monotone · Robot Vocoder Monotone · Lo-Fi 8-Bit Robot ·
Chipmunk · Demon · Deeper Voice · Higher Voice · Formant Only: Giant · Formant Only: Tiny ·
MIDI-Controlled Pitch · Sidechain Carrier Vocoder

For the famous sounds:
- *Around the World* / *Harder, Better, Faster, Stronger*-style lead: **French Robot Talk Box**,
  played with MIDI (mono lines with a little glide work best).
- *One More Time*-style vocal: **Hard-Tune Disco Vocal**. Set Key/Scale to your song.
- *Digital Love*-style chords: **Vocoder Choir (Play Chords)**.

## Using it in Ableton Live

**Option A: instrument (sidechain)**
1. Put **RoboVox** on a MIDI track and draw or play notes/chords.
2. In the device title bar, open the sidechain section (the ▸ triangle) and set *Audio From* to
   your vocal track (or a mic input track). Set that vocal track's monitoring so it is not heard
   twice (e.g. mute it, or set its output to "Sends Only").
3. Pick a preset.

**Option B: audio effect (with or without MIDI)**
1. Put **RoboVox FX** on your vocal audio track.
2. Without MIDI it already works: Auto-Tune, Robot, Transpose/Formant, and the vocoder or talk box
   with *Carrier = Follow Voice* or *Auto*.
3. To play chords or melodies: create a MIDI track, set its *MIDI To* to the vocal track and pick
   **RoboVox FX** in the second chooser. Set that MIDI track's monitoring to *In*.
4. To use your own synth as the carrier: set *Carrier = Sidechain* and pick the synth track as
   the sidechain source.

**Latency:** when the Pitch stage is on, the plug-in reports about 45–50 ms of latency (needed for
low voices). Live compensates on playback. For live singing, keep *Pitch Mode = Off*: the vocoder
and talk box alone add no latency.

## Install (macOS)

Download `RoboVox-macOS.zip` from the GitHub Actions run (or a Release), then follow
`INSTALL-macOS.txt` inside it:

```bash
cp -R VST3/*.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

```bash
cp -R Components/*.component ~/Library/Audio/Plug-Ins/Components/
```

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/RoboVox*.vst3 ~/Library/Audio/Plug-Ins/Components/RoboVox*.component
```

The builds are ad-hoc signed, not notarized, so the `xattr` step is needed once.

## Building

Requirements: CMake ≥ 3.22, a C++17 compiler (Xcode on macOS). JUCE 8.0.9 is fetched automatically.

```bash
cmake -B build -G Xcode
```

```bash
cmake --build build --config Release --target RoboVox_VST3 RoboVox_AU RoboVoxFX_VST3 RoboVoxFX_AU
```

Products land in `build/RoboVox_artefacts/Release/` and `build/RoboVoxFX_artefacts/Release/`.

### Tests

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DROBOVOX_BUILD_TESTS=ON
```

```bash
cmake --build build --target RoboVox_VST3 RoboVoxFX_VST3 RenderTest
```

```bash
python3 tools/run_tests.py build
```

`RenderTest` hosts the built VST3 offline and renders a synthetic voice (`tools/make_test_voice.py`).
The test script then checks pitch accuracy (auto-tune, robot, transpose, MIDI), formant shift,
level matching, finite output, and that output is identical for random block sizes and after a
state save/restore, for every preset.

## Source layout

```
Source/
  PluginProcessor.*   signal flow, buses, MIDI, presets/state
  PluginEditor.*      GUI
  Parameters.*        parameter layout, scales, chords
  Presets.*           factory presets
  dsp/PitchDetector.h YIN pitch tracker (decimated, with history)
  dsp/PsolaShifter.h  TD-PSOLA pitch shifter with formant control
  dsp/ChannelVocoder.h
  dsp/TalkBox.h       LPC + time-varying lattice filter
  dsp/CarrierSynth.h  PolyBLEP poly synth + voice-follow voices
  dsp/Effects.h       ring mod, bitcrusher, chorus, delay
tools/                offline render host, GUI snapshot, tests
```

## License

The code in this repository is yours to license. It links JUCE, which is available under AGPLv3
or a commercial JUCE licence. Distributing the plug-in requires complying with one of those.
