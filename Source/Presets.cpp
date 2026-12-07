#include "Presets.h"
#include "Parameters.h"

namespace robovox
{

// Choice parameters are given by index (see Parameters.cpp):
//   pitchMode: 0 Off, 1 Transpose, 2 Auto-Tune, 3 Robot, 4 MIDI Pitch
//   voxMode:   0 Off, 1 Vocoder, 2 Talk Box
//   carrier:   0 Auto, 1 MIDI Only, 2 Follow Voice, 3 Sidechain
//   chord:     0 Unison, 1 Octaves, 2 Fifth, 3 Major, 4 Minor, 5 Sus4, 6 Power+Oct
//   wave:      0 Saw, 1 Supersaw, 2 Square, 3 Pulse
//   scale:     0 Chromatic, 1 Major, 2 Minor, ...
const std::vector<Preset>& getFactoryPresets()
{
    using namespace ids;
    static const std::vector<Preset> presets = {
        { "Init", {} },

        // Talk-box lead: play notes via MIDI (or let it follow your voice)
        { "French Robot Talk Box",
          { { voxMode, 2 }, { carrier, 0 }, { wave, 0 }, { detune, 0.15f }, { noise, 0.15f },
            { sibilance, 0.25f }, { glide, 25 }, { release, 80 }, { chorusMix, 0.15f } } },

        // Talk box with a buzzy square and an octave chord, very "funky robot"
        { "Funk Talk Box Octaves",
          { { voxMode, 2 }, { carrier, 0 }, { chord, 1 }, { wave, 3 }, { detune, 0.4f }, { noise, 0.1f },
            { sibilance, 0.2f }, { glide, 40 } } },

        // Hard auto-tune: instant retune, strong "stepped" robotic pitch
        { "Hard-Tune Disco Vocal",
          { { pitchMode, 2 }, { retune, 0 }, { scale, 1 }, { voxMode, 0 }, { chorusMix, 0.2f }, { chorusRate, 0.4f } } },

        // Natural pitch correction
        { "Gentle Pitch Correction",
          { { pitchMode, 2 }, { retune, 80 }, { scale, 1 }, { voxMode, 0 } } },

        // Lush polyphonic vocoder - play chords
        { "Vocoder Choir (Play Chords)",
          { { voxMode, 1 }, { carrier, 0 }, { wave, 1 }, { detune, 0.45f }, { bands, 24 }, { noise, 0.15f },
            { attack, 30 }, { release, 350 }, { reaction, 25 }, { chorusMix, 0.45f }, { chorusRate, 0.35f } } },

        // Auto-tuned vocoder that follows your singing, no MIDI needed
        { "Hard-Tune Vocoder (No MIDI)",
          { { pitchMode, 2 }, { retune, 0 }, { scale, 1 }, { voxMode, 1 }, { carrier, 2 }, { chord, 1 },
            { wave, 1 }, { detune, 0.35f }, { bands, 24 }, { noise, 0.15f }, { chorusMix, 0.3f } } },

        // Classic 16-band analog-style vocoder
        { "Classic 16-Band Vocoder",
          { { voxMode, 1 }, { carrier, 0 }, { wave, 0 }, { detune, 0.2f }, { bands, 16 }, { reaction, 15 },
            { noise, 0.2f }, { sibilance, 0.35f } } },

        // Monotone robot speech
        { "Robot Monotone",
          { { pitchMode, 3 }, { robotNote, 48 }, { voxMode, 0 }, { ringMix, 0.15f }, { ringFreq, 50 } } },

        // Monotone vocoder robot
        { "Robot Vocoder Monotone",
          { { pitchMode, 3 }, { robotNote, 45 }, { voxMode, 1 }, { carrier, 2 }, { wave, 2 }, { bands, 20 },
            { noise, 0.15f }, { sibilance, 0.3f } } },

        // Lo-fi 8-bit robot
        { "Lo-Fi 8-Bit Robot",
          { { pitchMode, 3 }, { robotNote, 50 }, { voxMode, 1 }, { carrier, 2 }, { wave, 2 }, { bands, 12 },
            { crushBits, 6 }, { crushRate, 4 }, { noise, 0.1f } } },

        { "Chipmunk",            { { pitchMode, 1 }, { transpose, 7 },  { formant, 5 },  { voxMode, 0 } } },
        { "Demon",               { { pitchMode, 1 }, { transpose, -10 }, { formant, -6 }, { voxMode, 0 }, { ringMix, 0.1f }, { ringFreq, 30 } } },
        { "Deeper Voice",        { { pitchMode, 1 }, { transpose, -4 }, { formant, -3 }, { voxMode, 0 } } },
        { "Higher Voice",        { { pitchMode, 1 }, { transpose, 5 },  { formant, 3 },  { voxMode, 0 } } },
        { "Formant Only: Giant", { { pitchMode, 1 }, { transpose, 0 },  { formant, -5 }, { voxMode, 0 } } },
        { "Formant Only: Tiny",  { { pitchMode, 1 }, { transpose, 0 },  { formant, 5 },  { voxMode, 0 } } },

        // Sing on an audio track, play the melody with MIDI routed to the plugin
        { "MIDI-Controlled Pitch",
          { { pitchMode, 4 }, { glide, 30 }, { voxMode, 0 } } },

        // External synth on the sidechain as carrier (FX version)
        { "Sidechain Carrier Vocoder",
          { { voxMode, 1 }, { carrier, 3 }, { bands, 24 }, { sibilance, 0.3f } } },
    };
    return presets;
}

void applyPreset (juce::AudioProcessorValueTreeState& state, const Preset& preset)
{
    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            rp->setValueNotifyingHost (rp->getDefaultValue());

    for (const auto& [id, value] : preset.values)
        if (auto* rp = state.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

} // namespace robovox
