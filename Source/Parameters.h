#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace robovox::ids
{
    // input / output
    inline constexpr const char* inGain     = "inGain";
    inline constexpr const char* outGain    = "outGain";
    inline constexpr const char* mix        = "mix";

    // pitch stage
    inline constexpr const char* pitchMode  = "pitchMode";
    inline constexpr const char* key        = "key";
    inline constexpr const char* scale      = "scale";
    inline constexpr const char* retune     = "retune";
    inline constexpr const char* transpose  = "transpose";
    inline constexpr const char* formant    = "formant";
    inline constexpr const char* robotNote  = "robotNote";

    // vox stage (vocoder / talk box)
    inline constexpr const char* voxMode    = "voxMode";
    inline constexpr const char* carrier    = "carrier";
    inline constexpr const char* chord      = "chord";
    inline constexpr const char* bands      = "bands";
    inline constexpr const char* bandwidth  = "bandwidth";
    inline constexpr const char* reaction   = "reaction";
    inline constexpr const char* sibilance  = "sibilance";

    // carrier synth
    inline constexpr const char* wave       = "wave";
    inline constexpr const char* detune     = "detune";
    inline constexpr const char* octave     = "octave";
    inline constexpr const char* noise      = "noise";
    inline constexpr const char* attack     = "attack";
    inline constexpr const char* release    = "release";
    inline constexpr const char* glide      = "glide";

    // fx
    inline constexpr const char* ringMix    = "ringMix";
    inline constexpr const char* ringFreq   = "ringFreq";
    inline constexpr const char* crushBits  = "crushBits";
    inline constexpr const char* crushRate  = "crushRate";
    inline constexpr const char* chorusMix  = "chorusMix";
    inline constexpr const char* chorusRate = "chorusRate";
    inline constexpr const char* chorusDepth= "chorusDepth";
}

namespace robovox
{
    enum class PitchMode { off = 0, transpose, autoTune, robot, midi };
    enum class VoxMode   { off = 0, vocoder, talkBox };
    enum class Carrier   { autoSel = 0, midiOnly, followVoice, sidechain };

    juce::StringArray pitchModeNames();
    juce::StringArray voxModeNames();
    juce::StringArray carrierNames();
    juce::StringArray chordNames();
    juce::StringArray waveNames();
    juce::StringArray keyNames();
    juce::StringArray scaleNames();

    /** Semitone offsets of the chord used by the voice-following carrier. */
    int getChord (int index, float* offsets);

    /** Bit mask (bit 0 = root) of the pitch classes in a scale, relative to the key. */
    int getScaleMask (int scaleIndex);

    juce::String noteName (int midiNote);

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
}
