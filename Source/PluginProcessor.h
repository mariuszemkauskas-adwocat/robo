#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "dsp/PitchDetector.h"
#include "dsp/PsolaShifter.h"
#include "dsp/ChannelVocoder.h"
#include "dsp/TalkBox.h"
#include "dsp/CarrierSynth.h"
#include "dsp/Effects.h"

#ifndef ROBOVOX_INSTRUMENT
 #define ROBOVOX_INSTRUMENT 0
#endif

class RoboVoxProcessor : public juce::AudioProcessor
{
public:
    RoboVoxProcessor();
    ~RoboVoxProcessor() override = default;

    static constexpr bool isInstrument = ROBOVOX_INSTRUMENT != 0;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }

    //==========================================================================
    // Values for the UI (written on the audio thread)
    std::atomic<float> uiInputFreq { 0.0f }, uiOutputFreq { 0.0f };
    std::atomic<bool>  uiVoiced { false };
    std::atomic<float> uiInLevel { 0.0f }, uiOutLevel { 0.0f };
    std::atomic<int>   uiHeldNote { -1 };
    std::atomic<bool>  uiSidechainActive { false };

private:
    static BusesProperties makeBuses();

    //==========================================================================
    /** Decides the output pitch of each PSOLA grain. */
    struct PitchMapper : robovox::PsolaShifter::Mapper
    {
        double sr = 44100.0;
        robovox::PitchMode mode = robovox::PitchMode::off;
        int key = 0, scaleMask = 0xFFF, robotNote = 48, midiNote = -1;
        double retuneMs = 0.0, transpose = 0.0, glideMs = 20.0;

        double correction = 0.0, midiCurrent = -1.0;
        double lastOutFreq = 0.0, lastInFreq = 0.0;
        bool lastVoiced = false;

        double quantise (double midi) const noexcept;
        double mapPeriod (double inPeriod, bool voiced, double dt) override;
    };

    void updateParameters();
    void renderRange (const juce::AudioBuffer<float>& voiceIn, const juce::AudioBuffer<float>* carrierIn,
                      juce::AudioBuffer<float>& out, int start, int end);
    void handleMidi (const juce::MidiMessage& m);
    int computeLatency() const;

    juce::AudioProcessorValueTreeState state;

    // cached parameter pointers
    std::atomic<float>* pInGain {}; std::atomic<float>* pOutGain {}; std::atomic<float>* pMix {};
    std::atomic<float>* pPitchMode {}; std::atomic<float>* pKey {}; std::atomic<float>* pScale {};
    std::atomic<float>* pRetune {}; std::atomic<float>* pTranspose {}; std::atomic<float>* pFormant {};
    std::atomic<float>* pRobotNote {};
    std::atomic<float>* pVoxMode {}; std::atomic<float>* pCarrier {}; std::atomic<float>* pChord {};
    std::atomic<float>* pBands {}; std::atomic<float>* pBandwidth {}; std::atomic<float>* pReaction {};
    std::atomic<float>* pSibilance {};
    std::atomic<float>* pWave {}; std::atomic<float>* pDetune {}; std::atomic<float>* pOctave {};
    std::atomic<float>* pNoise {}; std::atomic<float>* pAttack {}; std::atomic<float>* pRelease {};
    std::atomic<float>* pGlide {};
    std::atomic<float>* pRingMix {}; std::atomic<float>* pRingFreq {};
    std::atomic<float>* pCrushBits {}; std::atomic<float>* pCrushRate {};
    std::atomic<float>* pChorusMix {}; std::atomic<float>* pChorusRate {}; std::atomic<float>* pChorusDepth {};

    // DSP
    robovox::PitchDetector detector;
    robovox::PsolaShifter psola;
    robovox::ChannelVocoder vocoder;
    robovox::TalkBox talkBox;
    robovox::CarrierSynth synth;
    robovox::RingMod ringMod;
    robovox::Bitcrusher crusher;
    robovox::Chorus chorus;
    robovox::DelayLine dryDelay;
    robovox::Biquad sibHp1, sibHp2;
    PitchMapper mapper;
    juce::AudioBuffer<float> voiceBuffer, carrierBuffer;

    // block-rate state
    double sr = 44100.0;
    float inGainLin = 1.0f, outGainLin = 1.0f, mixAmt = 1.0f, sibilanceAmt = 0.3f;
    robovox::PitchMode pitchMode = robovox::PitchMode::off;
    robovox::VoxMode voxMode = robovox::VoxMode::vocoder;
    robovox::Carrier carrierMode = robovox::Carrier::autoSel;
    float chordOffsets[4] {};
    int chordSize = 1;
    int latency = 0;
    int controlCounter = 0;
    double followFreq = 130.81;
    float inPeak = 0.0f, outPeak = 0.0f;
    float lmIn = 0.0f, lmOut = 0.0f, lmGain = 1.0f, levelCoeff = 0.0f, gainCoeff = 0.0f;
    juce::SmoothedValue<float> mixSmoothed, outGainSmoothed;

    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoboVoxProcessor)
};
