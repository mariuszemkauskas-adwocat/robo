#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using namespace robovox;

//==============================================================================
// Both flavours: main input + output + a sidechain input.
//  - Instrument: the voice arrives on the sidechain (or the main input, in hosts that offer it).
//  - Effect: the voice is the main input; the sidechain can carry an external carrier synth.
juce::AudioProcessor::BusesProperties RoboVoxProcessor::makeBuses()
{
    using AS = juce::AudioChannelSet;
    return BusesProperties()
               .withInput  ("Input",     AS::stereo(), true)
               .withOutput ("Output",    AS::stereo(), true)
               .withInput  ("Sidechain", AS::stereo(), true);
}

RoboVoxProcessor::RoboVoxProcessor()
    : AudioProcessor (makeBuses()),
      state (*this, nullptr, "RoboVoxState", createParameterLayout())
{
    auto get = [this] (const char* id) { return state.getRawParameterValue (id); };
    pInGain = get (ids::inGain); pOutGain = get (ids::outGain); pMix = get (ids::mix);
    pPitchMode = get (ids::pitchMode); pKey = get (ids::key); pScale = get (ids::scale);
    pRetune = get (ids::retune); pTranspose = get (ids::transpose); pFormant = get (ids::formant);
    pRobotNote = get (ids::robotNote);
    pVoxMode = get (ids::voxMode); pCarrier = get (ids::carrier); pChord = get (ids::chord);
    pBands = get (ids::bands); pBandwidth = get (ids::bandwidth); pReaction = get (ids::reaction);
    pSibilance = get (ids::sibilance);
    pWave = get (ids::wave); pDetune = get (ids::detune); pOctave = get (ids::octave);
    pNoise = get (ids::noise); pAttack = get (ids::attack); pRelease = get (ids::release);
    pGlide = get (ids::glide);
    pRingMix = get (ids::ringMix); pRingFreq = get (ids::ringFreq);
    pCrushBits = get (ids::crushBits); pCrushRate = get (ids::crushRate);
    pChorusMix = get (ids::chorusMix); pChorusRate = get (ids::chorusRate); pChorusDepth = get (ids::chorusDepth);
}

bool RoboVoxProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    using AS = juce::AudioChannelSet;
    const auto out = layouts.getMainOutputChannelSet();
    if (out != AS::mono() && out != AS::stereo())
        return false;

    for (const auto& in : layouts.inputBuses)
        if (! in.isDisabled() && in != AS::mono() && in != AS::stereo())
            return false;

    return true;
}

//==============================================================================
void RoboVoxProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    voiceBuffer.setSize (1, std::max (samplesPerBlock, 8192));
    carrierBuffer.setSize (1, std::max (samplesPerBlock, 8192));
    detector.prepare (sr);
    psola.prepare (sr);
    vocoder.prepare (sr);
    talkBox.prepare (sr);
    synth.prepare (sr);
    ringMod.prepare (sr);
    crusher.reset();
    chorus.prepare (sr);
    dryDelay.prepare (psola.getLatency() + 16);
    sibHp1.setHighpass (sr, 4500.0, 0.54); sibHp1.reset();
    sibHp2.setHighpass (sr, 4500.0, 1.31); sibHp2.reset();

    mapper = PitchMapper();
    mapper.sr = sr;

    levelCoeff = (float) (1.0 - std::exp (-1.0 / (0.15 * sr)));
    gainCoeff  = (float) (1.0 - std::exp (-1.0 / (0.25 * sr)));
    lmIn = lmOut = 0.0f; lmGain = 1.0f;

    mixSmoothed.reset (sr, 0.02);
    outGainSmoothed.reset (sr, 0.02);

    updateParameters();
    mixSmoothed.setCurrentAndTargetValue (mixAmt);
    outGainSmoothed.setCurrentAndTargetValue (outGainLin);

    latency = computeLatency();
    setLatencySamples (latency);
}

int RoboVoxProcessor::computeLatency() const
{
    return pitchMode != PitchMode::off ? psola.getLatency() : 0;
}

//==============================================================================
double RoboVoxProcessor::PitchMapper::quantise (double midi) const noexcept
{
    const int centre = (int) std::lround (midi);
    double best = midi; double bestDist = 1.0e9;
    for (int n = centre - 6; n <= centre + 6; ++n)
    {
        const int pc = ((n - key) % 12 + 12) % 12;
        if ((scaleMask >> pc) & 1)
        {
            const double d = std::abs (n - midi);
            if (d < bestDist) { bestDist = d; best = n; }
        }
    }
    return best;
}

double RoboVoxProcessor::PitchMapper::mapPeriod (double inPeriod, bool voiced, double dt)
{
    if (! voiced)
    {
        lastVoiced = false;
        return inPeriod; // keep noise-like segments untouched (formant shift still applies)
    }

    const double inFreq = sr / inPeriod;
    const double inMidi = 69.0 + 12.0 * std::log2 (inFreq / 440.0);
    double outMidi = inMidi;

    switch (mode)
    {
        case PitchMode::transpose:
            outMidi = inMidi + transpose;
            break;

        case PitchMode::autoTune:
        {
            const double target = quantise (inMidi);
            const double wanted = target - inMidi;
            if (retuneMs <= 0.5 || ! lastVoiced)
                correction = wanted;
            else
                correction += (wanted - correction) * (1.0 - std::exp (-dt / (retuneMs * 0.001 * sr)));
            outMidi = inMidi + correction + transpose;
            break;
        }

        case PitchMode::robot:
            outMidi = robotNote + transpose;
            break;

        case PitchMode::midi:
            if (midiNote >= 0)
            {
                if (midiCurrent < 0 || glideMs <= 0.5)
                    midiCurrent = midiNote;
                else
                    midiCurrent += (midiNote - midiCurrent) * (1.0 - std::exp (-dt / (glideMs * 0.001 * sr)));
                outMidi = midiCurrent + transpose;
            }
            else
            {
                midiCurrent = -1.0;
                outMidi = inMidi + transpose;
            }
            break;

        case PitchMode::off:
        default:
            break;
    }

    lastVoiced = true;
    lastInFreq = inFreq;
    lastOutFreq = 440.0 * std::pow (2.0, (outMidi - 69.0) / 12.0);
    return sr / lastOutFreq;
}

//==============================================================================
void RoboVoxProcessor::updateParameters()
{
    inGainLin = juce::Decibels::decibelsToGain (pInGain->load());
    outGainLin = juce::Decibels::decibelsToGain (pOutGain->load());
    mixAmt = pMix->load();
    sibilanceAmt = pSibilance->load();

    const auto newPitchMode = (PitchMode) juce::roundToInt (pPitchMode->load());
    if (newPitchMode != pitchMode && pitchMode == PitchMode::off)
        psola.reset(); // start clean when the pitch stage is switched on
    pitchMode = newPitchMode;
    voxMode = (VoxMode) juce::roundToInt (pVoxMode->load());
    carrierMode = (Carrier) juce::roundToInt (pCarrier->load());
    chordSize = getChord (juce::roundToInt (pChord->load()), chordOffsets);

    mapper.mode = pitchMode;
    mapper.key = juce::roundToInt (pKey->load());
    mapper.scaleMask = getScaleMask (juce::roundToInt (pScale->load()));
    mapper.retuneMs = pRetune->load();
    mapper.transpose = pTranspose->load();
    mapper.robotNote = juce::roundToInt (pRobotNote->load());
    mapper.glideMs = pGlide->load();

    const double formantFactor = std::pow (2.0, pFormant->load() / 12.0);
    psola.setFormantFactor (formantFactor);
    const double voxFormant = pitchMode == PitchMode::off ? formantFactor : 1.0;
    vocoder.setParameters (juce::roundToInt (pBands->load()), pBandwidth->load(), pReaction->load(), voxFormant);
    talkBox.setFormantFactor (voxFormant);

    CarrierSynth::Settings s;
    s.wave = (CarrierSynth::Wave) juce::roundToInt (pWave->load());
    s.detune = pDetune->load();
    s.noise = pNoise->load();
    s.octave = juce::roundToInt (pOctave->load());
    s.attackMs = pAttack->load();
    s.releaseMs = pRelease->load();
    s.glideMs = pGlide->load();
    synth.setSettings (s);

    ringMod.set (pRingFreq->load(), pRingMix->load());
    crusher.set (pCrushBits->load(), pCrushRate->load());
    chorus.set (pChorusRate->load(), pChorusDepth->load(), pChorusMix->load());
}

void RoboVoxProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                synth.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())          synth.noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())       synth.setPitchBend (m.getPitchWheelValue());
    else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
}

//==============================================================================
void RoboVoxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    updateParameters();
    mixSmoothed.setTargetValue (mixAmt);
    outGainSmoothed.setTargetValue (outGainLin);

    const int newLatency = computeLatency();
    if (newLatency != latency)
    {
        latency = newLatency;
        setLatencySamples (latency);
    }

    // ---- gather inputs (mono) before the output overwrites the shared buffer
    // (setSize with avoidReallocating = true does not allocate once capacity is reached)
    auto& voice = voiceBuffer;
    auto& carrier = carrierBuffer;
    voice.setSize (1, numSamples, false, false, true);
    carrier.setSize (1, numSamples, false, false, true);
    voice.clear(); carrier.clear();

    auto addMono = [numSamples] (const juce::AudioBuffer<float>& src, juce::AudioBuffer<float>& dst)
    {
        const int ch = src.getNumChannels();
        if (ch <= 0) return false;
        const float g = 1.0f / (float) ch;
        bool hasSignal = false;
        for (int c = 0; c < ch; ++c)
        {
            dst.addFrom (0, 0, src, c, 0, numSamples, g);
            hasSignal = hasSignal || src.getMagnitude (c, 0, numSamples) > 1.0e-6f;
        }
        return hasSignal;
    };

    bool sidechainHasSignal = false;
    if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled())
        addMono (getBusBuffer (buffer, true, 0), voice);

    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if constexpr (isInstrument)
            sidechainHasSignal = addMono (sc, voice);
        else
            sidechainHasSignal = addMono (sc, carrier);
    }
    uiSidechainActive.store (sidechainHasSignal);

    const bool externalCarrier = ! isInstrument && carrierMode == Carrier::sidechain && getBusCount (true) > 1
                                 && getBus (true, 1)->isEnabled();

    // ---- render, splitting at MIDI events for sample accuracy
    buffer.clear();
    auto out = getBusBuffer (buffer, false, 0);

    int pos = 0;
    for (const auto meta : midi)
    {
        const int evPos = juce::jlimit (0, numSamples, meta.samplePosition);
        if (evPos > pos)
        {
            renderRange (voice, externalCarrier ? &carrier : nullptr, out, pos, evPos);
            pos = evPos;
        }
        handleMidi (meta.getMessage());
    }
    if (pos < numSamples)
        renderRange (voice, externalCarrier ? &carrier : nullptr, out, pos, numSamples);

    midi.clear();

    // ---- UI meters
    uiInLevel.store (std::max (inPeak, uiInLevel.load() * 0.8f));
    uiOutLevel.store (std::max (outPeak, uiOutLevel.load() * 0.8f));
    inPeak = outPeak = 0.0f;
    uiHeldNote.store (synth.getHeldNote());
}

void RoboVoxProcessor::renderRange (const juce::AudioBuffer<float>& voiceIn, const juce::AudioBuffer<float>* carrierIn,
                                    juce::AudioBuffer<float>& out, int start, int end)
{
    const float* vin = voiceIn.getReadPointer (0);
    const float* cin = carrierIn != nullptr ? carrierIn->getReadPointer (0) : nullptr;
    float* outL = out.getWritePointer (0);
    float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    const bool pitchOn = pitchMode != PitchMode::off;

    for (int i = start; i < end; ++i)
    {
        const float x = vin[i] * inGainLin;
        inPeak = std::max (inPeak, std::abs (x));

        detector.push (x);
        float v = pitchOn ? psola.process (x, detector, mapper) : x;
        const float dry = dryDelay.process (x, latency);

        // automatic level match of the pitch stage (PSOLA output vs. time-aligned input)
        if (pitchOn)
        {
            lmIn  += levelCoeff * (dry * dry - lmIn);
            lmOut += levelCoeff * (v * v - lmOut);
            if (lmIn > 1.0e-6f && lmOut > 1.0e-9f)
            {
                const float target = juce::jlimit (0.5f, 4.0f, std::sqrt (lmIn / lmOut));
                lmGain += gainCoeff * (target - lmGain);
            }
            v *= lmGain;
        }

        // ---- control-rate updates
        if (--controlCounter <= 0)
        {
            controlCounter = 32;

            if (pitchOn)
            {
                if (mapper.lastVoiced) followFreq = mapper.lastOutFreq;
            }
            else if (detector.isVoiced())
            {
                followFreq = detector.getFrequency();
            }
            followFreq = juce::jlimit (30.0, 2000.0, followFreq);

            const bool follow = voxMode != VoxMode::off
                                && (carrierMode == Carrier::followVoice
                                    || (carrierMode == Carrier::autoSel && ! synth.anyMidiGateOn()));
            synth.setFollow (follow, followFreq, chordOffsets, chordSize);
            mapper.midiNote = synth.getHeldNote();

            uiVoiced.store (detector.isVoiced());
            uiInputFreq.store (detector.isVoiced() ? (float) detector.getFrequency() : 0.0f);
            uiOutputFreq.store (pitchOn ? (mapper.lastVoiced ? (float) mapper.lastOutFreq : 0.0f)
                                        : (detector.isVoiced() ? (float) detector.getFrequency() : 0.0f));
        }

        // ---- vocoder / talk box
        float wet = v;
        if (voxMode != VoxMode::off)
        {
            const float car = cin != nullptr ? cin[i] : synth.render();
            wet = voxMode == VoxMode::vocoder ? vocoder.process (v, car)
                                              : talkBox.process (v, car);
            wet += sibilanceAmt * sibHp2.process (sibHp1.process (v));
        }

        // ---- FX
        wet = ringMod.process (wet);
        wet = crusher.process (wet);
        float l, r;
        chorus.process (wet, l, r);

        const float m = mixSmoothed.getNextValue();
        const float g = outGainSmoothed.getNextValue();
        const float dryAmt = 1.0f - m;
        l = (dry * dryAmt + l * m) * g;
        r = (dry * dryAmt + r * m) * g;

        if (outR != nullptr) { outL[i] = l; outR[i] = r; }
        else                 { outL[i] = 0.5f * (l + r); }

        outPeak = std::max (outPeak, std::max (std::abs (l), std::abs (r)));
    }
}

//==============================================================================
int RoboVoxProcessor::getNumPrograms()
{
    return (int) getFactoryPresets().size();
}

void RoboVoxProcessor::setCurrentProgram (int index)
{
    const auto& presets = getFactoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;
    currentProgram = index;
    applyPreset (state, presets[(size_t) index]);
}

const juce::String RoboVoxProcessor::getProgramName (int index)
{
    const auto& presets = getFactoryPresets();
    return juce::isPositiveAndBelow (index, (int) presets.size()) ? juce::String (presets[(size_t) index].name) : juce::String();
}

void RoboVoxProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto s = state.copyState();
    s.setProperty ("program", currentProgram, nullptr);
    if (auto xml = s.createXml())
        copyXmlToBinary (*xml, destData);
}

void RoboVoxProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            auto s = juce::ValueTree::fromXml (*xml);
            currentProgram = s.getProperty ("program", 0);
            state.replaceState (s);
        }
}

juce::AudioProcessorEditor* RoboVoxProcessor::createEditor()
{
    return new RoboVoxEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RoboVoxProcessor();
}
