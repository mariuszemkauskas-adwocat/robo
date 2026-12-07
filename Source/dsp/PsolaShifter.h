#pragma once

#include "PitchDetector.h"

namespace robovox
{

//==============================================================================
/**
    Real-time TD-PSOLA pitch shifter with independent formant control.

    Pitch-synchronous grains (two periods long, Hann windowed) are taken
    around analysis marks spaced one input period apart and re-spaced at the
    target period. Formants are moved by resampling each grain, which
    changes the spectral envelope without changing the grain spacing (pitch).

    The decision of *which* output period to use is delegated to a mapper
    object, so the same engine does auto-tune, robot monotone, transposition
    and MIDI-controlled pitch.

    Constant latency: getLatency() samples.
*/
class PsolaShifter
{
public:
    struct Mapper
    {
        virtual ~Mapper() = default;
        /** Return the output period (samples) for a grain whose input period is
            inPeriod. dt = time since the previous grain (samples). */
        virtual double mapPeriod (double inPeriod, bool voiced, double dt) = 0;
    };

    static constexpr double minFormant = 0.5, maxFormant = 2.0;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        maxPeriod = sr / PitchDetector::minFreq;
        unvoicedPeriod = sr / 200.0;
        latency = (int) std::ceil (maxPeriod / minFormant + 1.5 * maxPeriod) + 16;

        int size = 1;
        while (size < latency * 4 + 4096) size <<= 1;
        mask = size - 1;
        inBuf.assign ((size_t) size, 0.0f);
        outBuf.assign ((size_t) size, 0.0f);
        reset();
    }

    void reset()
    {
        std::fill (inBuf.begin(), inBuf.end(), 0.0f);
        std::fill (outBuf.begin(), outBuf.end(), 0.0f);
        n = (int64_t) mask + 1;               // start well above zero
        lastMark = (double) n;
        lastMarkPeriod = unvoicedPeriod;
        lastMarkVoiced = false;
        numMarks = 0;
        nextSynth = (double) (n - latency);
        lastGrainTime = nextSynth;
    }

    int getLatency() const noexcept { return latency; }
    void setFormantFactor (double f) noexcept { formant = std::clamp (f, minFormant, maxFormant); }

    /** The input time (in the detector's clock) that the current output corresponds to. */
    int64_t getOutputTime() const noexcept { return n - latency; }

    inline float process (float x, const PitchDetector& detector, Mapper& mapper) noexcept
    {
        inBuf[(size_t) (n & mask)] = x;

        // 1) analysis marks, spaced one local period apart, kept up to n - maxPeriod
        const int64_t detOffset = detector.getTime() - n; // align our clock to the detector's
        while (lastMark + lastMarkPeriod <= (double) n - maxPeriod)
        {
            const double t = lastMark + lastMarkPeriod;
            const auto est = detector.getEstimateAt ((int64_t) t + detOffset);
            lastMark = t;
            lastMarkVoiced = est.voiced;
            lastMarkPeriod = est.voiced ? std::clamp (est.period, 16.0, maxPeriod) : unvoicedPeriod;
            addMark (t, lastMarkPeriod, lastMarkVoiced);
        }

        // 2) synthesis grains: place any grain whose left edge is about to be read
        const double outTime = (double) (n - latency);
        for (int guard = 0; guard < 8; ++guard)
        {
            const Mark* m = closestMark (nextSynth);
            if (m == nullptr) break;

            const double halfOut = m->period / formant;
            if (nextSynth - halfOut > outTime + 1.0) break;

            const double dt = nextSynth - lastGrainTime;
            const double outPeriod = std::clamp (mapper.mapPeriod (m->period, m->voiced, dt), 12.0, maxPeriod * 2.0);
            addGrain (*m, nextSynth, halfOut, outPeriod);
            lastGrainTime = nextSynth;
            nextSynth += outPeriod;
        }

        // 3) read output
        const size_t idx = (size_t) ((n - latency) & mask);
        const float y = outBuf[idx];
        outBuf[idx] = 0.0f;
        ++n;
        return y;
    }

private:
    struct Mark { double time, period; bool voiced; };

    void addMark (double t, double p, bool v) noexcept
    {
        marks[(size_t) markWrite] = { t, p, v };
        markWrite = (markWrite + 1) % maxMarks;
        numMarks = std::min (numMarks + 1, maxMarks);
    }

    const Mark* closestMark (double t) const noexcept
    {
        const Mark* best = nullptr;
        double bestDist = 1.0e18;
        for (int i = 0; i < numMarks; ++i)
        {
            const auto& m = marks[(size_t) ((markWrite - 1 - i + maxMarks) % maxMarks)];
            // the grain must be fully available in the input buffer
            if (m.time + m.period > (double) n) continue;
            const double d = std::abs (m.time - t);
            if (d < bestDist) { bestDist = d; best = &m; }
            else if (m.time < t) break; // marks are time ordered, newest first
        }
        return best;
    }

    inline float readInput (double pos) const noexcept
    {
        const double fl = std::floor (pos);
        const float frac = (float) (pos - fl);
        const int64_t i = (int64_t) fl;
        const float xm1 = inBuf[(size_t) ((i - 1) & mask)];
        const float x0  = inBuf[(size_t) (i & mask)];
        const float x1  = inBuf[(size_t) ((i + 1) & mask)];
        const float x2  = inBuf[(size_t) ((i + 2) & mask)];
        // 4-point Hermite
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * frac + c2) * frac + c1) * frac + x0;
    }

    void addGrain (const Mark& m, double centre, double halfOut, double hopOut) noexcept
    {
        // keep overlap-add gain near unity: overlapping grains are scaled down; when grains
        // are spaced further apart than their width (pitch down), compensate the lost energy
        const double ratio = hopOut / halfOut;
        const float scale = (float) (ratio < 1.0 ? ratio : std::min (2.0, std::sqrt (ratio)));
        const int64_t start = (int64_t) std::ceil (centre - halfOut);
        const int64_t end   = (int64_t) std::floor (centre + halfOut);
        const double invHalf = 1.0 / halfOut;
        const int64_t minWrite = n - latency; // never write into already-played samples

        for (int64_t j = std::max (start, minWrite); j <= end; ++j)
        {
            const double d = (double) j - centre;
            const float w = (float) (0.5 + 0.5 * std::cos (M_PI * d * invHalf));
            const float s = readInput (m.time + d * formant);
            outBuf[(size_t) (j & mask)] += w * s * scale;
        }
    }

    double sr = 44100.0, maxPeriod = 630.0, unvoicedPeriod = 220.0;
    int latency = 2048;
    int64_t mask = 0, n = 0;
    std::vector<float> inBuf, outBuf;

    static constexpr int maxMarks = 64;
    Mark marks[maxMarks] {};
    int markWrite = 0, numMarks = 0;
    double lastMark = 0, lastMarkPeriod = 220;
    bool lastMarkVoiced = false;

    double nextSynth = 0, lastGrainTime = 0;
    double formant = 1.0;
};

} // namespace robovox
