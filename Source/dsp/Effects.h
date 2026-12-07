#pragma once

#include "PitchDetector.h"

namespace robovox
{

//==============================================================================
/** Ring modulator (sine), mono. */
class RingMod
{
public:
    void prepare (double sampleRate) { sr = sampleRate; phase = 0.0; }
    void set (float freqHz, float mixIn) noexcept { inc = freqHz / sr; mix = mixIn; }

    inline float process (float x) noexcept
    {
        if (mix <= 0.0f) return x;
        const float m = x * (float) std::sin (2.0 * M_PI * phase);
        phase += inc; if (phase >= 1.0) phase -= 1.0;
        return x + mix * (m - x);
    }

private:
    double sr = 44100.0, phase = 0.0, inc = 0.0;
    float mix = 0.0f;
};

//==============================================================================
/** Bit depth + sample rate reduction, mono. */
class Bitcrusher
{
public:
    void set (float bits, float downsample) noexcept
    {
        bitDepth = bits; rateDiv = std::max (1.0f, downsample);
        levels = std::pow (2.0f, bitDepth - 1.0f);
    }

    inline float process (float x) noexcept
    {
        if (bitDepth >= 16.0f && rateDiv <= 1.0f) return x;
        counter += 1.0f;
        if (counter >= rateDiv)
        {
            counter -= rateDiv;
            held = bitDepth >= 16.0f ? x : std::round (x * levels) / levels;
        }
        return held;
    }

    void reset() { counter = 0.0f; held = 0.0f; }

private:
    float bitDepth = 16.0f, rateDiv = 1.0f, levels = 32768.0f, counter = 0.0f, held = 0.0f;
};

//==============================================================================
/** Stereo ensemble chorus: mono in, stereo out. Three taps per side. */
class Chorus
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        int size = 1;
        while (size < (int) (0.06 * sr) + 4) size <<= 1;
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        pos = 0; phase = 0.0;
    }

    void set (float rateHz, float depthIn, float mixIn) noexcept { rate = rateHz; depth = depthIn; mix = mixIn; }

    inline void process (float x, float& outL, float& outR) noexcept
    {
        buf[(size_t) (pos & mask)] = x;
        if (mix <= 0.0f) { outL = outR = x; ++pos; return; }

        phase += rate / sr; if (phase >= 1.0) phase -= 1.0;
        float wetL = 0.0f, wetR = 0.0f;
        for (int t = 0; t < 3; ++t)
        {
            const double ph = phase + t / 3.0;
            const double baseMs = 9.0 + 4.0 * t;
            const double dL = (baseMs + depth * 5.0 * std::sin (2.0 * M_PI * ph)) * 0.001 * sr;
            const double dR = (baseMs + depth * 5.0 * std::sin (2.0 * M_PI * (ph + 0.25))) * 0.001 * sr;
            wetL += read ((double) pos - dL);
            wetR += read ((double) pos - dR);
        }
        wetL *= 0.45f; wetR *= 0.45f;
        outL = x * (1.0f - 0.5f * mix) + wetL * mix;
        outR = x * (1.0f - 0.5f * mix) + wetR * mix;
        ++pos;
    }

private:
    inline float read (double p) const noexcept
    {
        const double fl = std::floor (p);
        const float fr = (float) (p - fl);
        const int64_t i = (int64_t) fl;
        const float a = buf[(size_t) (i & mask)], b = buf[(size_t) ((i + 1) & mask)];
        return a + fr * (b - a);
    }

    double sr = 44100.0, phase = 0.0;
    float rate = 0.5f, depth = 0.5f, mix = 0.0f;
    std::vector<float> buf;
    int64_t pos = 0, mask = 0;
};

//==============================================================================
/** Integer-sample delay line (used to keep the dry path aligned with PSOLA latency). */
class DelayLine
{
public:
    void prepare (int maxDelay)
    {
        int size = 1;
        while (size < maxDelay + 2) size <<= 1;
        mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        pos = 0;
    }

    inline float process (float x, int delay) noexcept
    {
        buf[(size_t) (pos & mask)] = x;
        const float y = buf[(size_t) ((pos - delay) & mask)];
        ++pos;
        return y;
    }

    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); }

private:
    std::vector<float> buf;
    int64_t pos = 0, mask = 0;
};

} // namespace robovox
