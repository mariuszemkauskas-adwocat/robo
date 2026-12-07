#pragma once

#include "PitchDetector.h"

namespace robovox
{

//==============================================================================
/**
    Classic multi-band channel vocoder.

    Each band: 4th-order band-pass on modulator (voice) and carrier, an
    envelope follower on both, and the carrier band is re-scaled by
    modEnv / carEnv ("carrier flattening"), which keeps intelligibility and
    level consistent regardless of the carrier's spectrum.

    The carrier filter bank can be shifted relative to the analysis bank to
    move the formants (formant factor).
*/
class ChannelVocoder
{
public:
    static constexpr int maxBands = 48;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        dirty = true;
        reset();
    }

    void reset()
    {
        for (auto& b : bands)
        {
            b.m1.reset(); b.m2.reset(); b.c1.reset(); b.c2.reset();
            b.modEnv = b.carEnv = 0.0f;
        }
    }

    void setParameters (int numBandsIn, double bandwidthIn, double reactionMs, double formantFactor)
    {
        numBandsIn = std::clamp (numBandsIn, 4, maxBands);
        if (numBandsIn != numBands || std::abs (bandwidthIn - bandwidth) > 1.0e-6 || std::abs (formantFactor - formant) > 1.0e-6)
        {
            numBands = numBandsIn; bandwidth = bandwidthIn; formant = formantFactor;
            dirty = true;
        }
        attackCoeff  = (float) std::exp (-1.0 / (0.0015 * sr));
        releaseCoeff = (float) std::exp (-1.0 / (std::max (1.0, reactionMs) * 0.001 * sr));
        carCoeff     = (float) std::exp (-1.0 / (0.008 * sr));
        if (dirty) updateFilters();
    }

    inline float process (float mod, float car) noexcept
    {
        float out = 0.0f;
        for (int i = 0; i < numBands; ++i)
        {
            auto& b = bands[(size_t) i];
            const float m = std::abs (b.m2.process (b.m1.process (mod)));
            const float c = b.c2.process (b.c1.process (car));

            const float coeff = m > b.modEnv ? attackCoeff : releaseCoeff;
            b.modEnv = m + coeff * (b.modEnv - m);
            const float ca = std::abs (c);
            b.carEnv = ca + carCoeff * (b.carEnv - ca);

            out += c * (b.modEnv / (b.carEnv + 1.0e-3f)) * b.gain;
        }
        return out * outScale;
    }

private:
    void updateFilters()
    {
        dirty = false;
        const double fLo = 90.0;
        const double fHi = std::min (11000.0, 0.45 * sr);
        const double ratio = std::pow (fHi / fLo, 1.0 / (numBands - 1));
        const double q = std::clamp ((1.0 / (std::sqrt (ratio) - 1.0 / std::sqrt (ratio))) / bandwidth, 0.5, 60.0);

        for (int i = 0; i < numBands; ++i)
        {
            auto& b = bands[(size_t) i];
            const double f = fLo * std::pow (ratio, i);
            const double fc = std::clamp (f * formant, 40.0, 0.45 * sr);
            b.m1.setBandpass (sr, f, q);  b.m2.setBandpass (sr, f, q);
            b.c1.setBandpass (sr, fc, q); b.c2.setBandpass (sr, fc, q);
            // slight high-frequency lift for intelligibility
            b.gain = (float) (0.8 + 0.6 * i / (double) (numBands - 1));
        }
        // keep the overall level roughly independent of the number of bands
        outScale = (float) (1.35 * std::sqrt (16.0 / numBands) / std::sqrt (bandwidth));
    }

    struct Band
    {
        Biquad m1, m2, c1, c2;
        float modEnv = 0, carEnv = 0, gain = 1;
    };

    double sr = 44100.0;
    int numBands = 20;
    double bandwidth = 1.0, formant = 1.0;
    bool dirty = true;
    float attackCoeff = 0, releaseCoeff = 0, carCoeff = 0, outScale = 1;
    Band bands[maxBands];
};

} // namespace robovox
