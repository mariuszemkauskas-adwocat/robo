#pragma once

#include "PitchDetector.h"

namespace robovox
{

//==============================================================================
/**
    LPC "talk box". The voice's spectral envelope is estimated with linear
    prediction (autocorrelation + Levinson-Durbin) every hop and imposed on the
    carrier with a time-varying all-pole lattice filter. Reflection
    coefficients are interpolated per sample, which is always stable.

    Formant shift: the analysis frame is read from the voice history with a
    stride equal to the formant factor, which scales the envelope in frequency.
*/
class TalkBox
{
public:
    static constexpr int maxOrder = 48;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        order = std::clamp ((int) (sr / 2000.0) + 12, 16, maxOrder);
        frameLen = (int) std::lround (0.024 * sr);
        hop = std::max (32, frameLen / 4);

        int size = 1;
        while (size < frameLen * 3 + 8) size <<= 1;
        histMask = size - 1;
        history.assign ((size_t) size, 0.0f);
        frame.assign ((size_t) frameLen, 0.0f);
        window.resize ((size_t) frameLen);
        windowPower = 0.0;
        for (int i = 0; i < frameLen; ++i)
        {
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * M_PI * (i + 0.5) / frameLen));
            windowPower += (double) window[(size_t) i] * window[(size_t) i];
        }

        rmsCoeff = (float) std::exp (-1.0 / (0.012 * sr));
        reset();
    }

    void reset()
    {
        std::fill (history.begin(), history.end(), 0.0f);
        histPos = 0; hopCounter = 0;
        std::fill (std::begin (kCur), std::end (kCur), 0.0);
        std::fill (std::begin (kStep), std::end (kStep), 0.0);
        std::fill (std::begin (state), std::end (state), 0.0);
        gain = gainStep = 0.0;
        carPrev = 0.0f; carRms = 0.0f; deemph = 0.0;
    }

    void setFormantFactor (double f) noexcept { formant = std::clamp (f, 0.5, 2.0); }

    inline float process (float mod, float car) noexcept
    {
        history[(size_t) (histPos & histMask)] = mod;
        ++histPos;

        if (++hopCounter >= hop)
        {
            hopCounter = 0;
            analyse();
        }

        // whiten-ish and normalise the carrier: pre-emphasis + RMS normalisation
        const float pe = car - preEmph * carPrev;
        carPrev = car;
        carRms = pe * pe + rmsCoeff * (carRms - pe * pe);
        const float carNorm = pe / std::sqrt (carRms + 1.0e-6f);

        // interpolate coefficients and run the all-pole lattice
        for (int i = 0; i < order; ++i) kCur[i] += kStep[i];
        gain += gainStep;

        // all-pole lattice: state[j] holds b_j[n-1]; kCur[j] is reflection coefficient k_(j+1)
        double f = carNorm * gain;
        for (int j = order - 1; j >= 0; --j)
        {
            f -= kCur[j] * state[j];
            if (j + 1 < order)
                state[j + 1] = state[j] + kCur[j] * f;
        }
        state[0] = f;

        if (! std::isfinite (f) || std::abs (f) > 50.0)
        {
            std::fill (std::begin (state), std::end (state), 0.0);
            f = 0.0;
        }

        // de-emphasis restores the natural spectral tilt of the voice
        deemph = f + preEmph * deemph;
        return (float) deemph * outputTrim;
    }

private:
    void analyse() noexcept
    {
        // gather a frame (optionally resampled for formant shifting), newest sample last
        const double stride = formant;
        const double start = (double) (histPos - 1) - stride * (frameLen - 1);
        float prev = 0.0f;
        for (int i = 0; i < frameLen; ++i)
        {
            const double pos = start + stride * i;
            const double fl = std::floor (pos);
            const float frac = (float) (pos - fl);
            const int64_t idx = (int64_t) fl;
            const float a = history[(size_t) (idx & histMask)];
            const float b = history[(size_t) ((idx + 1) & histMask)];
            const float x = a + frac * (b - a);
            frame[(size_t) i] = (x - preEmph * prev) * window[(size_t) i];
            prev = x;
        }

        double r[maxOrder + 1];
        for (int lag = 0; lag <= order; ++lag)
        {
            double acc = 0.0;
            for (int i = lag; i < frameLen; ++i)
                acc += (double) frame[(size_t) i] * frame[(size_t) (i - lag)];
            // lag window (mild bandwidth expansion) for smoother, more stable envelopes
            const double lw = std::exp (-0.5 * std::pow (2.0 * M_PI * 40.0 * lag / sr, 2.0));
            r[lag] = acc * lw;
        }

        double kNew[maxOrder] {};
        double gNew = 0.0;

        if (r[0] > 1.0e-9)
        {
            r[0] *= 1.0 + 1.0e-4; // white-noise correction
            double a[maxOrder + 1] {}, tmp[maxOrder + 1] {};
            a[0] = 1.0;
            double err = r[0];
            for (int i = 1; i <= order; ++i)
            {
                double acc = r[i];
                for (int j = 1; j < i; ++j) acc += a[j] * r[i - j];
                double k = -acc / err;
                k = std::clamp (k, -0.995, 0.995);
                kNew[i - 1] = k;
                for (int j = 1; j < i; ++j) tmp[j] = a[j] + k * a[i - j];
                for (int j = 1; j < i; ++j) a[j] = tmp[j];
                a[i] = k;
                err *= (1.0 - k * k);
                if (err <= 0.0) break;
            }
            gNew = std::sqrt (std::max (0.0, err) / windowPower);
        }

        // start interpolating from wherever we are now towards the new frame
        const double inv = 1.0 / hop;
        for (int i = 0; i < order; ++i)
            kStep[i] = (kNew[i] - kCur[i]) * inv;
        gainStep = (gNew - gain) * inv;
    }

    double sr = 44100.0;
    int order = 34, frameLen = 1058, hop = 264;
    std::vector<float> history, frame, window;
    double windowPower = 1.0;
    int64_t histPos = 0, histMask = 0;
    int hopCounter = 0;

    double kCur[maxOrder] {}, kStep[maxOrder] {};
    double state[maxOrder + 1] {};
    double gain = 0, gainStep = 0;

    static constexpr float preEmph = 0.95f;
    float carPrev = 0.0f, carRms = 0.0f, rmsCoeff = 0.999f;
    double deemph = 0.0;
    double formant = 1.0;
    static constexpr float outputTrim = 0.38f; // level-match to the dry voice
};

} // namespace robovox
