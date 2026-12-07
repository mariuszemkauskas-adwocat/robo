#include "Parameters.h"

namespace robovox
{

juce::StringArray pitchModeNames() { return { "Off", "Transpose", "Auto-Tune", "Robot (Monotone)", "MIDI Pitch" }; }
juce::StringArray voxModeNames()   { return { "Off", "Vocoder", "Talk Box" }; }
juce::StringArray carrierNames()   { return { "Auto (MIDI / Voice)", "MIDI Only", "Follow Voice", "Sidechain" }; }
juce::StringArray chordNames()     { return { "Unison", "Octaves", "Fifth", "Major", "Minor", "Sus4", "Power + Oct" }; }
juce::StringArray waveNames()      { return { "Saw", "Supersaw", "Square", "Pulse (PWM)" }; }
juce::StringArray keyNames()       { return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; }
juce::StringArray scaleNames()
{
    return { "Chromatic", "Major", "Minor", "Harmonic Minor", "Dorian", "Mixolydian",
             "Major Pentatonic", "Minor Pentatonic", "Blues" };
}

int getChord (int index, float* o)
{
    switch (index)
    {
        case 1:  o[0] = 0; o[1] = -12; o[2] = 12;           return 3;
        case 2:  o[0] = 0; o[1] = 7;   o[2] = -12;          return 3;
        case 3:  o[0] = 0; o[1] = 4;   o[2] = 7; o[3] = -12; return 4;
        case 4:  o[0] = 0; o[1] = 3;   o[2] = 7; o[3] = -12; return 4;
        case 5:  o[0] = 0; o[1] = 5;   o[2] = 7; o[3] = -12; return 4;
        case 6:  o[0] = 0; o[1] = 7;   o[2] = 12; o[3] = -12; return 4;
        default: o[0] = 0;                                   return 1;
    }
}

int getScaleMask (int scaleIndex)
{
    auto mask = [] (std::initializer_list<int> steps) { int m = 0; for (int s : steps) m |= 1 << s; return m; };
    switch (scaleIndex)
    {
        case 1:  return mask ({ 0, 2, 4, 5, 7, 9, 11 });
        case 2:  return mask ({ 0, 2, 3, 5, 7, 8, 10 });
        case 3:  return mask ({ 0, 2, 3, 5, 7, 8, 11 });
        case 4:  return mask ({ 0, 2, 3, 5, 7, 9, 10 });
        case 5:  return mask ({ 0, 2, 4, 5, 7, 9, 10 });
        case 6:  return mask ({ 0, 2, 4, 7, 9 });
        case 7:  return mask ({ 0, 3, 5, 7, 10 });
        case 8:  return mask ({ 0, 3, 5, 6, 7, 10 });
        default: return 0xFFF;
    }
}

juce::String noteName (int midiNote)
{
    return keyNames()[((midiNote % 12) + 12) % 12] + juce::String (midiNote / 12 - 1);
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    using C = AudioParameterChoice;
    using I = AudioParameterInt;
    using Attr = AudioParameterFloatAttributes;

    auto dB  = Attr().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; });
    auto ms  = Attr().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ms"; });
    auto pct = Attr().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; });
    auto st  = Attr().withLabel ("st").withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " st"; });
    auto hz  = Attr().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return String (v, v < 10 ? 2 : 0) + " Hz"; });

    auto skewed = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };

    AudioProcessorValueTreeState::ParameterLayout layout;

    auto io = std::make_unique<AudioProcessorParameterGroup> ("io", "Input/Output", "|");
    io->addChild (std::make_unique<P> (ParameterID { ids::inGain, 1 },  "Input Gain",  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB));
    io->addChild (std::make_unique<P> (ParameterID { ids::outGain, 1 }, "Output Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB));
    io->addChild (std::make_unique<P> (ParameterID { ids::mix, 1 },     "Dry/Wet",     NormalisableRange<float> (0.0f, 1.0f), 1.0f, pct));
    layout.add (std::move (io));

    auto pitch = std::make_unique<AudioProcessorParameterGroup> ("pitch", "Pitch", "|");
    pitch->addChild (std::make_unique<C> (ParameterID { ids::pitchMode, 1 }, "Pitch Mode", pitchModeNames(), 0));
    pitch->addChild (std::make_unique<C> (ParameterID { ids::key, 1 },       "Key",   keyNames(), 0));
    pitch->addChild (std::make_unique<C> (ParameterID { ids::scale, 1 },     "Scale", scaleNames(), 0));
    pitch->addChild (std::make_unique<P> (ParameterID { ids::retune, 1 },    "Retune Speed", skewed (0.0f, 400.0f, 50.0f), 0.0f, ms));
    pitch->addChild (std::make_unique<P> (ParameterID { ids::transpose, 1 }, "Transpose", NormalisableRange<float> (-24.0f, 24.0f, 1.0f), 0.0f, st));
    pitch->addChild (std::make_unique<P> (ParameterID { ids::formant, 1 },   "Formant",   NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f, st));
    pitch->addChild (std::make_unique<I> (ParameterID { ids::robotNote, 1 }, "Robot Note", 36, 84, 48,
                                          AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return noteName (v); })));
    layout.add (std::move (pitch));

    auto vox = std::make_unique<AudioProcessorParameterGroup> ("vox", "Vocoder/Talk Box", "|");
    vox->addChild (std::make_unique<C> (ParameterID { ids::voxMode, 1 }, "Vox Mode", voxModeNames(), 1));
    vox->addChild (std::make_unique<C> (ParameterID { ids::carrier, 1 }, "Carrier",  carrierNames(), 0));
    vox->addChild (std::make_unique<C> (ParameterID { ids::chord, 1 },   "Follow Chord", chordNames(), 0));
    vox->addChild (std::make_unique<I> (ParameterID { ids::bands, 1 },   "Bands", 8, 40, 20));
    vox->addChild (std::make_unique<P> (ParameterID { ids::bandwidth, 1 }, "Band Width", skewed (0.5f, 2.0f, 1.0f), 1.0f,
                                        Attr().withStringFromValueFunction ([] (float v, int) { return String (v, 2) + "x"; })));
    vox->addChild (std::make_unique<P> (ParameterID { ids::reaction, 1 },  "Reaction", skewed (2.0f, 200.0f, 25.0f), 20.0f, ms));
    vox->addChild (std::make_unique<P> (ParameterID { ids::sibilance, 1 }, "Sibilance", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pct));
    layout.add (std::move (vox));

    auto synth = std::make_unique<AudioProcessorParameterGroup> ("synth", "Carrier Synth", "|");
    synth->addChild (std::make_unique<C> (ParameterID { ids::wave, 1 },    "Waveform", waveNames(), 0));
    synth->addChild (std::make_unique<P> (ParameterID { ids::detune, 1 },  "Detune", NormalisableRange<float> (0.0f, 1.0f), 0.3f, pct));
    synth->addChild (std::make_unique<I> (ParameterID { ids::octave, 1 },  "Octave", -2, 2, 0));
    synth->addChild (std::make_unique<P> (ParameterID { ids::noise, 1 },   "Noise", NormalisableRange<float> (0.0f, 1.0f), 0.2f, pct));
    synth->addChild (std::make_unique<P> (ParameterID { ids::attack, 1 },  "Attack",  skewed (0.0f, 1000.0f, 60.0f), 5.0f, ms));
    synth->addChild (std::make_unique<P> (ParameterID { ids::release, 1 }, "Release", skewed (5.0f, 2000.0f, 200.0f), 120.0f, ms));
    synth->addChild (std::make_unique<P> (ParameterID { ids::glide, 1 },   "Glide",   skewed (0.0f, 500.0f, 60.0f), 20.0f, ms));
    layout.add (std::move (synth));

    auto fx = std::make_unique<AudioProcessorParameterGroup> ("fx", "FX", "|");
    fx->addChild (std::make_unique<P> (ParameterID { ids::ringMix, 1 },    "Ring Mod Mix",  NormalisableRange<float> (0.0f, 1.0f), 0.0f, pct));
    fx->addChild (std::make_unique<P> (ParameterID { ids::ringFreq, 1 },   "Ring Mod Freq", skewed (10.0f, 2000.0f, 150.0f), 80.0f, hz));
    fx->addChild (std::make_unique<P> (ParameterID { ids::crushBits, 1 },  "Crush Bits",    NormalisableRange<float> (2.0f, 16.0f, 0.1f), 16.0f,
                                       Attr().withStringFromValueFunction ([] (float v, int) { return v >= 16.0f ? String ("Off") : String (v, 1) + " bit"; })));
    fx->addChild (std::make_unique<P> (ParameterID { ids::crushRate, 1 },  "Crush Downsample", skewed (1.0f, 32.0f, 6.0f), 1.0f,
                                       Attr().withStringFromValueFunction ([] (float v, int) { return v <= 1.0f ? String ("Off") : String (v, 1) + "x"; })));
    fx->addChild (std::make_unique<P> (ParameterID { ids::chorusMix, 1 },  "Chorus Mix",   NormalisableRange<float> (0.0f, 1.0f), 0.0f, pct));
    fx->addChild (std::make_unique<P> (ParameterID { ids::chorusRate, 1 }, "Chorus Rate",  skewed (0.05f, 5.0f, 0.8f), 0.6f, hz));
    fx->addChild (std::make_unique<P> (ParameterID { ids::chorusDepth, 1 },"Chorus Depth", NormalisableRange<float> (0.0f, 1.0f), 0.5f, pct));
    layout.add (std::move (fx));

    return layout;
}

} // namespace robovox
