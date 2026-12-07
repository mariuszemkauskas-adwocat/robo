#include "PluginEditor.h"
#include "Presets.h"

using namespace robovox;

const juce::Colour RoboVoxLookAndFeel::background { 0xff0e1014 };
const juce::Colour RoboVoxLookAndFeel::panel      { 0xff181b22 };
const juce::Colour RoboVoxLookAndFeel::accent     { 0xffff9a2e }; // warm gold
const juce::Colour RoboVoxLookAndFeel::accent2    { 0xff35d0ff }; // cool cyan
const juce::Colour RoboVoxLookAndFeel::text       { 0xffe8e9ec };
const juce::Colour RoboVoxLookAndFeel::dimText    { 0xff8a8f9c };

//==============================================================================
RoboVoxLookAndFeel::RoboVoxLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, panel.brighter (0.08f));
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panel.brighter (0.05f));
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.8f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, dimText);
}

void RoboVoxLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                           float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float track = juce::jmax (2.5f, radius * 0.14f);
    const auto colour = s.isEnabled() ? (s.getProperties().contains ("cool") ? accent2 : accent) : dimText.withAlpha (0.4f);

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.strokePath (bg, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, angle, true);
    g.setColour (colour);
    g.strokePath (arc, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float knobR = radius - track * 2.2f;
    g.setColour (panel.brighter (0.15f));
    g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -knobR + 3.0f, 3.0f, knobR * 0.55f, 1.5f);
    g.setColour (s.isEnabled() ? text : dimText);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void RoboVoxLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.5f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (box.hasKeyboardFocus (false) ? accent : juce::Colours::white.withAlpha (0.06f));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    juce::Path arrow;
    const float ax = (float) width - 14.0f, ay = (float) height * 0.5f;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (box.isEnabled() ? accent : dimText);
    g.fillPath (arrow);
}

juce::Font RoboVoxLookAndFeel::getComboBoxFont (juce::ComboBox&) { return juce::Font (juce::FontOptions (13.0f)); }
juce::Font RoboVoxLookAndFeel::getLabelFont (juce::Label&)       { return juce::Font (juce::FontOptions (12.0f)); }

//==============================================================================
RoboVoxEditor::RoboVoxEditor (RoboVoxProcessor& p)
    : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&lnf);

    // ---- sections
    Section pitch { "PITCH", {}, {}, {} };
    pitch.choices = { &addChoice (ids::pitchMode, "Mode"), &addChoice (ids::key, "Key"), &addChoice (ids::scale, "Scale") };
    pitch.knobs   = { &addKnob (ids::retune, "Retune"), &addKnob (ids::transpose, "Transpose"),
                      &addKnob (ids::formant, "Formant"), &addKnob (ids::robotNote, "Robot Note") };

    Section vox { "VOCODER / TALK BOX", {}, {}, {} };
    vox.choices = { &addChoice (ids::voxMode, "Mode"), &addChoice (ids::carrier, "Carrier"), &addChoice (ids::chord, "Follow Chord") };
    vox.knobs   = { &addKnob (ids::bands, "Bands"), &addKnob (ids::bandwidth, "Width"),
                    &addKnob (ids::reaction, "Reaction"), &addKnob (ids::sibilance, "Sibilance") };

    Section synth { "CARRIER SYNTH", {}, {}, {} };
    synth.choices = { &addChoice (ids::wave, "Waveform") };
    synth.knobs   = { &addKnob (ids::detune, "Detune"), &addKnob (ids::octave, "Octave"), &addKnob (ids::noise, "Noise"),
                      &addKnob (ids::attack, "Attack"), &addKnob (ids::release, "Release"), &addKnob (ids::glide, "Glide") };

    Section fx { "FX", {}, {}, {} };
    fx.knobs = { &addKnob (ids::ringMix, "Ring Mix"), &addKnob (ids::ringFreq, "Ring Freq"),
                 &addKnob (ids::crushBits, "Bits"), &addKnob (ids::crushRate, "Downsample"),
                 &addKnob (ids::chorusMix, "Chorus"), &addKnob (ids::chorusRate, "Rate"), &addKnob (ids::chorusDepth, "Depth") };

    Section io { "OUTPUT", {}, {}, {} };
    io.knobs = { &addKnob (ids::inGain, "Input"), &addKnob (ids::outGain, "Output"), &addKnob (ids::mix, "Dry/Wet") };

    for (auto* k : synth.knobs) k->slider.getProperties().set ("cool", true);
    for (auto* k : fx.knobs)    k->slider.getProperties().set ("cool", true);

    sections = { pitch, vox, synth, fx, io };

    // ---- presets
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        presetBox.addItem (processor.getProgramName (i), i + 1);
    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0) { processor.setCurrentProgram (idx); processor.updateHostDisplay(); }
    };
    addAndMakeVisible (presetBox);
    presetLabel.setText ("PRESET", juce::dontSendNotification);
    presetLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (presetLabel);

    hintText = RoboVoxProcessor::isInstrument
        ? "Instrument: play MIDI on this track, send your vocal to the Sidechain input"
        : "Effect: sing on this track; route a MIDI track here to play chords / pitch";

    setResizable (true, true);
    setResizeLimits (900, 560, 1800, 1100);
    getConstrainer()->setFixedAspectRatio (1080.0 / 640.0);
    setSize (1080, 640);
    startTimerHz (30);
    updateEnablement();
}

RoboVoxEditor::~RoboVoxEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

RoboVoxEditor::Knob& RoboVoxEditor::addKnob (const char* paramId, const juce::String& name)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    k->slider.setDoubleClickReturnValue (true, 0.0); // replaced by the attachment's default below
    k->label.setText (name, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.getState(), paramId, k->slider);
    if (auto* param = processor.getState().getParameter (paramId))
        k->slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    byId[paramId] = &k->slider;
    knobs.push_back (std::move (k));
    return *knobs.back();
}

RoboVoxEditor::Choice& RoboVoxEditor::addChoice (const char* paramId, const juce::String& name)
{
    auto c = std::make_unique<Choice>();
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (processor.getState().getParameter (paramId)))
        c->box.addItemList (param->choices, 1);
    c->label.setText (name, juce::dontSendNotification);
    addAndMakeVisible (c->box);
    addAndMakeVisible (c->label);
    c->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.getState(), paramId, c->box);
    c->box.onChange = [this] { updateEnablement(); };
    byId[paramId] = &c->box;
    choices.push_back (std::move (c));
    return *choices.back();
}

//==============================================================================
void RoboVoxEditor::paint (juce::Graphics& g)
{
    using L = RoboVoxLookAndFeel;
    g.fillAll (L::background);

    const float sc = getWidth() / 1080.0f;

    // header
    auto header = getLocalBounds().removeFromTop ((int) (64 * sc)).reduced ((int) (16 * sc), 0);
    g.setColour (L::accent);
    g.setFont (juce::FontOptions (30.0f * sc, juce::Font::bold));
    g.drawText ("ROBOVOX", header.removeFromLeft ((int) (170 * sc)), juce::Justification::centredLeft);
    g.setColour (L::dimText);
    g.setFont (juce::FontOptions (13.0f * sc));
    g.drawText (RoboVoxProcessor::isInstrument ? "VOCODER INSTRUMENT" : "VOCODER FX",
                header.removeFromLeft ((int) (150 * sc)), juce::Justification::centredLeft);

    // pitch readout
    auto readout = juce::Rectangle<int> ((int) (330 * sc), (int) (14 * sc), (int) (330 * sc), (int) (36 * sc));
    g.setColour (L::panel);
    g.fillRoundedRectangle (readout.toFloat(), 6.0f);
    g.setColour (L::accent2);
    g.setFont (juce::FontOptions (15.0f * sc, juce::Font::bold));
    g.drawText (pitchText, readout, juce::Justification::centred);

    // meters
    auto drawMeter = [&] (juce::Rectangle<float> r, float level, const juce::String& name)
    {
        g.setColour (L::panel);
        g.fillRoundedRectangle (r, 3.0f);
        const float db = juce::Decibels::gainToDecibels (level, -60.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (level > 0.99f ? juce::Colours::red : L::accent2);
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * frac), 3.0f);
        g.setColour (L::dimText);
        g.setFont (juce::FontOptions (10.0f * sc));
        g.drawText (name, r.translated (-30.0f * sc, 0).withWidth (26.0f * sc), juce::Justification::centredRight);
    };
    drawMeter ({ 708 * sc, 18 * sc, 110 * sc, 10 * sc }, inLevel, "IN");
    drawMeter ({ 708 * sc, 36 * sc, 110 * sc, 10 * sc }, outLevel, "OUT");

    // sections
    for (const auto& s : sections)
    {
        g.setColour (L::panel);
        g.fillRoundedRectangle (s.bounds.toFloat(), 8.0f);
        g.setColour (s.title == "CARRIER SYNTH" || s.title == "FX" ? L::accent2 : L::accent);
        g.setFont (juce::FontOptions (13.0f * sc, juce::Font::bold));
        g.drawText (s.title, s.bounds.withHeight ((int) (26 * sc)).reduced ((int) (12 * sc), 0), juce::Justification::centredLeft);
    }

    // footer hint
    g.setColour (L::dimText);
    g.setFont (juce::FontOptions (12.0f * sc));
    g.drawText (hintText, getLocalBounds().removeFromBottom ((int) (24 * sc)).reduced ((int) (16 * sc), 0),
                juce::Justification::centredLeft);
}

void RoboVoxEditor::layoutSection (Section& s)
{
    const float sc = getWidth() / 1080.0f;
    auto area = s.bounds.reduced ((int) (10 * sc));
    area.removeFromTop ((int) (20 * sc));

    if (! s.choices.empty())
    {
        auto row = area.removeFromTop ((int) (46 * sc));
        const int w = row.getWidth() / (int) s.choices.size();
        for (auto* c : s.choices)
        {
            auto cell = row.removeFromLeft (w).reduced ((int) (4 * sc), 0);
            c->label.setBounds (cell.removeFromTop ((int) (16 * sc)));
            c->box.setBounds (cell.removeFromTop ((int) (26 * sc)));
        }
        area.removeFromTop ((int) (4 * sc));
    }

    if (! s.knobs.empty())
    {
        const int n = (int) s.knobs.size();
        const int w = area.getWidth() / n;
        const int knobH = juce::jmin (area.getHeight(), (int) (110 * sc));
        auto row = area.withHeight (knobH).withY (area.getY() + (area.getHeight() - knobH) / 2);
        for (auto* k : s.knobs)
        {
            auto cell = row.removeFromLeft (w);
            k->label.setBounds (cell.removeFromTop ((int) (16 * sc)));
            k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, cell.getWidth(), (int) (16 * sc));
            k->slider.setBounds (cell);
        }
    }
}

void RoboVoxEditor::resized()
{
    const float sc = getWidth() / 1080.0f;
    auto S = [sc] (int x, int y, int w, int h) { return juce::Rectangle<int> ((int) (x * sc), (int) (y * sc), (int) (w * sc), (int) (h * sc)); };

    presetLabel.setBounds (S (830, 18, 50, 28));
    presetBox.setBounds (S (884, 18, 180, 28));

    sections[0].bounds = S (16, 70, 516, 260);    // pitch
    sections[1].bounds = S (548, 70, 516, 260);   // vox
    sections[2].bounds = S (16, 342, 440, 268);   // synth
    sections[3].bounds = S (468, 342, 390, 268);  // fx
    sections[4].bounds = S (870, 342, 194, 268);  // output

    // FX & output: two rows of knobs instead of one
    for (size_t i = 0; i < sections.size(); ++i)
    {
        auto& s = sections[i];
        if (i == 3 || i == 4 || i == 2)
        {
            auto area = s.bounds.reduced ((int) (10 * sc));
            area.removeFromTop ((int) (20 * sc));
            if (! s.choices.empty())
            {
                auto row = area.removeFromTop ((int) (46 * sc));
                auto cell = row.removeFromLeft (row.getWidth() / 2).reduced ((int) (4 * sc), 0);
                s.choices[0]->label.setBounds (cell.removeFromTop ((int) (16 * sc)));
                s.choices[0]->box.setBounds (cell.removeFromTop ((int) (26 * sc)));
            }
            const int n = (int) s.knobs.size();
            const int perRow = i == 4 ? 2 : (n + 1) / 2;
            const int rows = (n + perRow - 1) / perRow;
            const int rowH = area.getHeight() / rows;
            for (int r = 0; r < rows; ++r)
            {
                auto row = area.removeFromTop (rowH);
                const int w = row.getWidth() / perRow;
                for (int c = 0; c < perRow; ++c)
                {
                    const int idx = r * perRow + c;
                    if (idx >= n) break;
                    auto* k = s.knobs[(size_t) idx];
                    auto cell = row.removeFromLeft (w).reduced ((int) (2 * sc));
                    k->label.setBounds (cell.removeFromTop ((int) (16 * sc)));
                    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, cell.getWidth(), (int) (16 * sc));
                    k->slider.setBounds (cell);
                }
            }
        }
        else
        {
            layoutSection (s);
        }
    }
}

//==============================================================================
void RoboVoxEditor::updateEnablement()
{
    auto& st = processor.getState();
    const auto pm = (PitchMode) juce::roundToInt (st.getRawParameterValue (ids::pitchMode)->load());
    const auto vm = (VoxMode) juce::roundToInt (st.getRawParameterValue (ids::voxMode)->load());
    const auto cm = (Carrier) juce::roundToInt (st.getRawParameterValue (ids::carrier)->load());

    auto enable = [this] (const char* id, bool on) { if (auto* c = byId[id]) c->setEnabled (on); };
    const bool pitchOn = pm != PitchMode::off;
    const bool tune = pm == PitchMode::autoTune;
    enable (ids::key, tune);
    enable (ids::scale, tune);
    enable (ids::retune, tune);
    enable (ids::transpose, pitchOn);
    enable (ids::robotNote, pm == PitchMode::robot);

    const bool voxOn = vm != VoxMode::off;
    const bool synthOn = voxOn && cm != Carrier::sidechain;
    enable (ids::carrier, voxOn);
    enable (ids::chord, synthOn && cm != Carrier::midiOnly);
    enable (ids::bands, vm == VoxMode::vocoder);
    enable (ids::bandwidth, vm == VoxMode::vocoder);
    enable (ids::reaction, vm == VoxMode::vocoder);
    enable (ids::sibilance, voxOn);
    for (auto id : { ids::wave, ids::detune, ids::octave, ids::noise, ids::attack, ids::release })
        enable (id, synthOn);
    enable (ids::glide, synthOn || pm == PitchMode::midi);
}

void RoboVoxEditor::timerCallback()
{
    const float inF = processor.uiInputFreq.load();
    const float outF = processor.uiOutputFreq.load();
    auto describe = [] (float f) -> juce::String
    {
        if (f <= 0.0f) return "--";
        const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
        const int n = (int) std::lround (midi);
        const int cents = (int) std::lround ((midi - n) * 100.0);
        return noteName (n) + (cents == 0 ? juce::String() : juce::String (cents > 0 ? " +" : " ") + juce::String (cents) + "c");
    };
    juce::String t = "IN  " + describe (inF) + "     OUT  " + describe (outF);
    const int held = processor.uiHeldNote.load();
    if (held >= 0) t << "     MIDI " << noteName (held);

    inLevel = processor.uiInLevel.load();
    outLevel = processor.uiOutLevel.load();

    if (presetBox.getSelectedId() != processor.getCurrentProgram() + 1)
        presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);

    pitchText = t;
    updateEnablement();
    repaint (0, 0, getWidth(), (int) (64 * getWidth() / 1080.0f));
}
