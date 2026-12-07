#pragma once

#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace robovox
{

//==============================================================================
/** Simple TDF-II biquad used across the DSP code. */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0; }

    inline float process (float xIn) noexcept
    {
        const double x = xIn;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    void setLowpass (double sr, double f, double q)
    {
        const double w = 2.0 * M_PI * std::min (f, 0.49 * sr) / sr;
        const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (1.0 - c) * 0.5 / a0; b1 = (1.0 - c) / a0; b2 = b0;
        a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
    }

    void setHighpass (double sr, double f, double q)
    {
        const double w = 2.0 * M_PI * std::min (f, 0.49 * sr) / sr;
        const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; b2 = b0;
        a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
    }

    /** Band-pass with 0 dB peak gain. */
    void setBandpass (double sr, double f, double q)
    {
        const double w = 2.0 * M_PI * std::min (f, 0.49 * sr) / sr;
        const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + al;
        b0 = al / a0; b1 = 0.0; b2 = -al / a0;
        a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
    }
};

//==============================================================================
/**
    Streaming YIN pitch detector. Works on a decimated copy of the input
    (~11 kHz) to keep the CPU cost low, and keeps a short history of estimates
    so that delayed processors (PSOLA) can ask for the pitch at a past time.
*/
class PitchDetector
{
public:
    static constexpr double minFreq = 70.0;
    static constexpr double maxFreq = 1000.0;

    struct Estimate
    {
        int64_t time = 0;     // full-rate sample index of the analysis window centre
        double period = 0;    // in full-rate samples (0 if never voiced)
        bool voiced = false;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        decim = std::max (1, (int) std::lround (sr / 11025.0));
        dsr = sr / decim;

        maxTau = (int) std::ceil (dsr / minFreq) + 2;
        minTau = std::max (2, (int) std::floor (dsr / maxFreq));
        window = maxTau;
        bufLen = window + maxTau + 2;

        ring.assign ((size_t) bufLen * 2, 0.0f);
        lin.assign ((size_t) bufLen, 0.0f);
        diff.assign ((size_t) maxTau + 2, 0.0f);

        aa1.setLowpass (sr, 0.42 * dsr, 0.54);
        aa2.setLowpass (sr, 0.42 * dsr, 1.31);
        hp.setHighpass (sr, 50.0, 0.707);

        reset();
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        writePos = 0; decimCounter = 0; hopCounter = 0; fullTime = 0;
        aa1.reset(); aa2.reset(); hp.reset();
        for (auto& h : history) h = {};
        histPos = 0;
        lastPeriod = sr / 150.0;
        voiced = false;
        unvoicedHops = 0;
    }

    /** Push one full-rate sample. */
    inline void push (float x) noexcept
    {
        ++fullTime;
        float y = hp.process (x);
        if (decim > 1)
            y = aa2.process (aa1.process (y));

        if (++decimCounter < decim)
            return;
        decimCounter = 0;

        ring[(size_t) writePos] = y;
        ring[(size_t) (writePos + bufLen)] = y; // mirrored so a linear read never wraps
        writePos = (writePos + 1) % bufLen;

        if (++hopCounter >= hop)
        {
            hopCounter = 0;
            analyse();
        }
    }

    bool isVoiced() const noexcept           { return voiced; }
    double getPeriod() const noexcept        { return lastPeriod; }  // full-rate samples
    double getFrequency() const noexcept     { return sr / lastPeriod; }
    int64_t getTime() const noexcept         { return fullTime; }

    /** The estimate closest to the given (past) full-rate time. */
    Estimate getEstimateAt (int64_t t) const noexcept
    {
        Estimate best = history[(size_t) ((histPos + histSize - 1) % histSize)];
        int64_t bestDist = std::llabs (best.time - t);
        for (const auto& e : history)
        {
            if (e.period <= 0) continue;
            const int64_t d = std::llabs (e.time - t);
            if (d < bestDist) { bestDist = d; best = e; }
        }
        if (best.period <= 0) { best.period = lastPeriod; best.voiced = false; }
        return best;
    }

private:
    void analyse() noexcept
    {
        // linear copy, oldest first
        const float* src = ring.data() + writePos;
        std::copy (src, src + bufLen, lin.begin());

        // energy gate
        double energy = 0.0;
        for (int i = bufLen - window; i < bufLen; ++i)
            energy += (double) lin[(size_t) i] * lin[(size_t) i];
        const double rms = std::sqrt (energy / window);

        bool found = false;
        double tauEst = 0.0;

        if (rms > 1.0e-3) // about -60 dBFS
        {
            // difference function over the newest window
            const float* x = lin.data() + (bufLen - window - maxTau);
            diff[0] = 0.0f;
            double running = 0.0;
            float bestVal = 1.0e9f; int bestTau = -1;

            for (int tau = 1; tau <= maxTau; ++tau)
            {
                double d = 0.0;
                const float* a = x + maxTau;
                const float* b = x + maxTau - tau;
                for (int j = 0; j < window; ++j)
                {
                    const float v = a[j] - b[j];
                    d += (double) v * v;
                }
                running += d;
                diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
            }

            // absolute threshold: first dip below threshold, then follow to its minimum
            for (int tau = minTau; tau < maxTau; ++tau)
            {
                if (diff[(size_t) tau] < threshold)
                {
                    while (tau + 1 < maxTau && diff[(size_t) tau + 1] < diff[(size_t) tau])
                        ++tau;
                    bestTau = tau; bestVal = diff[(size_t) tau];
                    break;
                }
            }

            if (bestTau > 0 && bestVal < threshold)
            {
                const double s0 = diff[(size_t) bestTau - 1], s1 = diff[(size_t) bestTau], s2 = diff[(size_t) bestTau + 1];
                const double den = s0 + s2 - 2.0 * s1;
                const double shift = std::abs (den) > 1.0e-12 ? 0.5 * (s0 - s2) / den : 0.0;
                tauEst = bestTau + std::clamp (shift, -1.0, 1.0);
                found = true;
            }
        }

        if (found)
        {
            lastPeriod = tauEst * decim;
            voiced = true;
            unvoicedHops = 0;
        }
        else if (++unvoicedHops > 2) // short hysteresis against dropouts
        {
            voiced = false;
        }

        Estimate e;
        e.time = fullTime - (int64_t) ((window / 2 + maxTau / 2) * decim);
        e.period = lastPeriod;
        e.voiced = voiced;
        history[(size_t) histPos] = e;
        histPos = (histPos + 1) % histSize;
    }

    double sr = 44100.0, dsr = 11025.0;
    int decim = 4, maxTau = 160, minTau = 11, window = 160, bufLen = 330;
    static constexpr int hop = 32;          // decimated samples (~3 ms)
    static constexpr float threshold = 0.18f;

    std::vector<float> ring, lin, diff;
    int writePos = 0, decimCounter = 0, hopCounter = 0;
    int64_t fullTime = 0;
    Biquad aa1, aa2, hp;

    static constexpr int histSize = 64;
    Estimate history[histSize];
    int histPos = 0;

    double lastPeriod = 294.0;
    bool voiced = false;
    int unvoicedHops = 0;
};

} // namespace robovox
