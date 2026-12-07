#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace robovox
{
    struct Preset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values; // parameter id -> real (unnormalised) value
    };

    const std::vector<Preset>& getFactoryPresets();

    /** Resets all parameters to default, then applies the preset's values. */
    void applyPreset (juce::AudioProcessorValueTreeState& state, const Preset& preset);
}
