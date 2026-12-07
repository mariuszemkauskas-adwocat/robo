#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

//==============================================================================
class RoboVoxLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RoboVoxLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getLabelFont (juce::Label&) override;

    static const juce::Colour background, panel, accent, accent2, text, dimText;
};

//==============================================================================
class RoboVoxEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit RoboVoxEditor (RoboVoxProcessor&);
    ~RoboVoxEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };

    struct Section
    {
        juce::String title;
        juce::Rectangle<int> bounds;
        std::vector<Choice*> choices;
        std::vector<Knob*> knobs;
    };

    Knob& addKnob (const char* paramId, const juce::String& name);
    Choice& addChoice (const char* paramId, const juce::String& name);
    void layoutSection (Section&);
    void timerCallback() override;
    void updateEnablement();

    RoboVoxProcessor& processor;
    RoboVoxLookAndFeel lnf;

    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Choice>> choices;
    std::vector<Section> sections;

    juce::ComboBox presetBox;
    juce::Label presetLabel;
    juce::String pitchText { "IN  --     OUT  --" }, hintText;
    float inLevel = 0.0f, outLevel = 0.0f;

    std::map<juce::String, juce::Component*> byId;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoboVoxEditor)
};
