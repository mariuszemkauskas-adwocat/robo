#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>

namespace robovox
{

//==============================================================================
/**
    Polyphonic carrier synth for the vocoder / talk box.

    - MIDI voices (8-voice poly, last-note stealing, pitch bend)
    - "Follow" voices that track a frequency given by the host processor
      (the voice's - possibly auto-tuned - pitch), optionally as a chord
    - Saw / Supersaw / Square / Pulse with PolyBLEP anti-aliasing, plus noise
*/
class CarrierSynth
{
public:
    enum class Wave { saw = 0, supersaw, square, pulse };

    static constexpr int numMidiVoices = 8;
    static constexpr int numFollowVoices = 4;
    static constexpr int maxUnison = 7;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& v : voices) v = Voice();
        uint32_t seed = 12345;
        for (auto& v : voices)
            for (auto& p : v.phase) { seed = seed * 1664525u + 1013904223u; p = (seed >> 8) / 16777216.0; }
        noiseState = 0x9E3779B9u;
    }

    struct Settings
    {
        Wave wave = Wave::saw;
        float detune = 0.3f;      // 0..1
        float noise = 0.05f;      // 0..1
        int octave = 0;           // -2..2
        float attackMs = 5.0f, releaseMs = 120.0f, glideMs = 30.0f;
    };

    void setSettings (const Settings& s) noexcept
    {
        settings = s;
        attackInc = (float) (1.0 / std::max (1.0, s.attackMs * 0.001 * sr));
        releaseCoeff = (float) std::exp (-1.0 / std::max (1.0, s.releaseMs * 0.001 * sr));
        glideCoeff = (float) std::exp (-1.0 / std::max (1.0, s.glideMs * 0.001 * sr));
    }

    //==========================================================================
    void noteOn (int note, float velocity) noexcept
    {
        int idx = -1;
        for (int i = 0; i < numMidiVoices; ++i)
            if (voices[(size_t) i].active && voices[(size_t) i].note == note) { idx = i; break; }
        if (idx < 0)
            for (int i = 0; i < numMidiVoices; ++i)
                if (! voices[(size_t) i].active) { idx = i; break; }
        if (idx < 0) // steal the oldest
        {
            uint64_t oldest = UINT64_MAX;
            for (int i = 0; i < numMidiVoices; ++i)
                if (voices[(size_t) i].age < oldest) { oldest = voices[(size_t) i].age; idx = i; }
        }

        auto& v = voices[(size_t) idx];
        const bool wasActive = v.active;
        v.active = true; v.gate = true; v.note = note;
        v.velocity = 0.4f + 0.6f * velocity;
        v.age = ++ageCounter;
        v.targetFreq = noteToFreq (note);
        if (! wasActive)
        {
            // glide from the last played note (mono-style legato feel)
            v.freq = lastMidiFreq > 0 ? lastMidiFreq : v.targetFreq;
            if (settings.glideMs < 1.0f) v.freq = v.targetFreq;
        }
        lastMidiFreq = v.targetFreq;
        lastNote = note;
    }

    void noteOff (int note) noexcept
    {
        for (int i = 0; i < numMidiVoices; ++i)
            if (voices[(size_t) i].active && voices[(size_t) i].note == note)
                voices[(size_t) i].gate = false;
    }

    void allNotesOff() noexcept
    {
        for (auto& v : voices) v.gate = false;
    }

    void setPitchBend (int value14bit) noexcept
    {
        bendSemis = (value14bit - 8192) / 8192.0f * 2.0f;
    }

    bool anyMidiVoiceActive() const noexcept
    {
        for (int i = 0; i < numMidiVoices; ++i)
            if (voices[(size_t) i].active) return true;
        return false;
    }

    bool anyMidiGateOn() const noexcept
    {
        for (int i = 0; i < numMidiVoices; ++i)
            if (voices[(size_t) i].gate) return true;
        return false;
    }

    /** Most recently pressed MIDI note that is still held (or -1). */
    int getHeldNote() const noexcept
    {
        int best = -1; uint64_t bestAge = 0;
        for (int i = 0; i < numMidiVoices; ++i)
            if (voices[(size_t) i].gate && voices[(size_t) i].age >= bestAge) { bestAge = voices[(size_t) i].age; best = voices[(size_t) i].note; }
        return best;
    }

    /** Enable/disable the voice-following voices and set their chord. */
    void setFollow (bool enabled, double baseFreq, const float* semitoneOffsets, int numNotes) noexcept
    {
        numNotes = std::clamp (numNotes, 0, numFollowVoices);
        for (int i = 0; i < numFollowVoices; ++i)
        {
            auto& v = voices[(size_t) (numMidiVoices + i)];
            const bool on = enabled && i < numNotes && baseFreq > 0.0;
            if (on)
            {
                const double f = baseFreq * std::pow (2.0, semitoneOffsets[i] / 12.0);
                if (! v.active) { v.freq = (float) f; v.velocity = 0.9f; }
                v.targetFreq = (float) f;
                v.active = true;
            }
            v.gate = on;
        }
    }

    //==========================================================================
    inline float render() noexcept
    {
        const float octaveMul = std::pow (2.0f, (float) settings.octave);
        const float bendMul = std::pow (2.0f, bendSemis / 12.0f);
        float out = 0.0f;
        int sounding = 0;

        for (int vi = 0; vi < numMidiVoices + numFollowVoices; ++vi)
        {
            auto& v = voices[(size_t) vi];
            if (! v.active) continue;

            // envelope
            if (v.gate) v.env = std::min (1.0f, v.env + attackInc);
            else
            {
                v.env *= releaseCoeff;
                if (v.env < 1.0e-4f) { v.active = false; v.env = 0.0f; continue; }
            }

            v.freq = v.targetFreq + glideCoeff * (v.freq - v.targetFreq);
            const bool isMidi = vi < numMidiVoices;
            const double f = (double) v.freq * octaveMul * (isMidi ? bendMul : 1.0f);
            out += oscillator (v, f) * v.env * v.velocity;
            ++sounding;
        }

        // noise helps consonants come through the vocoder
        noiseState ^= noiseState << 13; noiseState ^= noiseState >> 17; noiseState ^= noiseState << 5;
        const float noise = ((noiseState >> 8) / 8388608.0f - 1.0f);
        const float n = settings.noise * settings.noise;
        out = out * (sounding > 1 ? 1.0f / std::sqrt ((float) sounding) : 1.0f) + noise * n * 0.7f * (sounding > 0 ? 1.0f : 0.0f);
        return out * 0.5f;
    }

private:
    struct Voice
    {
        bool active = false, gate = false;
        int note = -1;
        float velocity = 1.0f, env = 0.0f;
        float freq = 220.0f, targetFreq = 220.0f;
        uint64_t age = 0;
        double phase[maxUnison] {};
    };

    static float noteToFreq (int note) noexcept { return 440.0f * std::pow (2.0f, (note - 69) / 12.0f); }

    static inline double polyBlep (double t, double dt) noexcept
    {
        if (t < dt)       { t /= dt; return t + t - t * t - 1.0; }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    static inline double blepSaw (double phase, double dt) noexcept
    {
        return 2.0 * phase - 1.0 - polyBlep (phase, dt);
    }

    static inline double blepPulse (double phase, double dt, double width) noexcept
    {
        double p2 = phase + width; if (p2 >= 1.0) p2 -= 1.0;
        return blepSaw (phase, dt) - blepSaw (p2, dt);
    }

    inline float oscillator (Voice& v, double freq) noexcept
    {
        const double dt0 = std::min (0.45, freq / sr);
        switch (settings.wave)
        {
            case Wave::saw:
            {
                // two slightly detuned saws for a fuller sound
                const double det = 1.0 + settings.detune * 0.006;
                const double dtA = dt0, dtB = std::min (0.45, dt0 * det);
                const double s = blepSaw (v.phase[0], dtA) + settings.detune * blepSaw (v.phase[1], dtB);
                advance (v.phase[0], dtA); advance (v.phase[1], dtB);
                return (float) (s / (1.0 + settings.detune));
            }
            case Wave::supersaw:
            {
                static constexpr double offs[maxUnison] = { 0.0, -0.11, 0.11, -0.06, 0.06, -0.02, 0.02 };
                double s = 0.0;
                for (int i = 0; i < maxUnison; ++i)
                {
                    const double dt = std::min (0.45, dt0 * (1.0 + offs[i] * settings.detune * 0.35));
                    s += blepSaw (v.phase[i], dt) * (i == 0 ? 1.0 : 0.7);
                    advance (v.phase[i], dt);
                }
                return (float) (s * 0.33);
            }
            case Wave::square:
            {
                const double s = blepPulse (v.phase[0], dt0, 0.5);
                advance (v.phase[0], dt0);
                return (float) (s * 0.7);
            }
            case Wave::pulse:
            default:
            {
                // slowly-moving pulse width, per voice
                v.phase[6] += 0.4 / sr; if (v.phase[6] >= 1.0) v.phase[6] -= 1.0;
                const double width = 0.5 - (0.1 + 0.3 * settings.detune) * (0.5 + 0.5 * std::sin (2.0 * M_PI * v.phase[6]));
                const double s = blepPulse (v.phase[0], dt0, width);
                advance (v.phase[0], dt0);
                return (float) (s * 0.7);
            }
        }
    }

    static inline void advance (double& p, double dt) noexcept { p += dt; if (p >= 1.0) p -= 1.0; }

    double sr = 44100.0;
    Settings settings;
    float attackInc = 0.01f, releaseCoeff = 0.999f, glideCoeff = 0.99f;
    float bendSemis = 0.0f, lastMidiFreq = 0.0f;
    int lastNote = -1;
    uint64_t ageCounter = 0;
    uint32_t noiseState = 1;
    std::array<Voice, numMidiVoices + numFollowVoices> voices;
};

} // namespace robovox
