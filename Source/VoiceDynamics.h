#pragma once

#include "Dsp.h"

namespace turdpolish
{
/** A single downward dynamic bell, with a band-limited, stereo-linked detector. */
class DynamicEq
{
public:
    void prepare (double sampleRate, int numChannels)
    {
        sr = std::max (8000.0, sampleRate);
        chans = std::max (1, std::min (2, numChannels));
        envelopeAttack = coefficient (0.012);
        envelopeRelease = coefficient (0.120);
        gainAttack = coefficient (0.010);
        gainRelease = coefficient (0.100);
        reset();
    }

    void reset() noexcept
    {
        for (auto& f : detectors) { f.reset(); f.setIdentity(); }
        for (auto& f : bells) { f.reset(); f.setIdentity(); }
        power = gainDb = 0.0f;
        lastFreq = lastQ = -1.0f;
        bellFreq = bellQ = bellGain = -1000.0f;
        tick = 0;
    }

    void process (juce::AudioBuffer<float>& buffer, int samples, bool enabled,
                  float freq, float q, float thresholdDb, float maxCutDb)
    {
        if (! enabled && gainDb > -0.001f)
        {
            if (lastFreq > 0.0f) reset();
            return;
        }

        const int channels = std::min (chans, buffer.getNumChannels());
        for (int n = 0; n < samples; ++n)
        {
            if (tick == 0)
            {
                if (enabled && (freq != lastFreq || q != lastQ))
                {
                    const double f = std::min ((double) freq, sr * 0.45);
                    const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
                    const double alpha = std::sin (w) / (2.0 * std::max (0.3f, q));
                    const double a0 = 1.0 + alpha;
                    for (int c = 0; c < chans; ++c)
                    {
                        auto& d = detectors[(size_t) c];
                        d.b0 = alpha / a0; d.b1 = 0; d.b2 = -alpha / a0;
                        d.a1 = -2.0 * std::cos (w) / a0; d.a2 = (1.0 - alpha) / a0;
                    }
                    lastFreq = freq; lastQ = q;
                }
                const float f = enabled ? freq : std::max (20.0f, lastFreq);
                const float width = enabled ? q : std::max (0.3f, lastQ);
                if (f != bellFreq || width != bellQ || std::abs (gainDb - bellGain) > 0.0005f)
                {
                    for (int c = 0; c < chans; ++c)
                        bells[(size_t) c].setPeak (sr, f, gainDb, width);
                    bellFreq = f; bellQ = width; bellGain = gainDb;
                }
            }

            float detectorPower = 0.0f;
            for (int c = 0; c < channels; ++c)
            {
                const float x = buffer.getSample (c, n);
                const float side = enabled ? detectors[(size_t) c].process (x) : 0.0f;
                detectorPower = std::max (detectorPower, side * side);
                buffer.setSample (c, n, bells[(size_t) c].process (x));
            }
            power += (detectorPower - power) * (detectorPower > power ? envelopeAttack : envelopeRelease);
            const float level = 10.0f * std::log10 (std::max (power, 1.0e-12f));
            const float target = enabled ? -clampf (level - thresholdDb, 0.0f, maxCutDb) : 0.0f;
            gainDb += (target - gainDb) * (target < gainDb ? gainAttack : gainRelease);
            tick = (tick + 1) & 31;
        }
    }

    float getReductionDb() const noexcept { return -gainDb; }

private:
    float coefficient (double seconds) const noexcept
    { return (float) (1.0 - std::exp (-1.0 / (sr * seconds))); }

    double sr = 48000.0;
    int chans = 1, tick = 0;
    std::array<Biquad, 2> detectors, bells;
    float power = 0.0f, gainDb = 0.0f, lastFreq = -1.0f, lastQ = -1.0f;
    float envelopeAttack = 0, envelopeRelease = 0, gainAttack = 0, gainRelease = 0;
    float bellFreq = -1000, bellQ = -1000, bellGain = -1000;
};

/** Slow speech-level control. Holds its gain through short pauses and returns to unity in silence. */
class GainRider
{
public:
    void prepare (double sampleRate)
    {
        sr = std::max (8000.0, sampleRate);
        detectorCoeff = (float) (1.0 - std::exp (-1.0 / (sr * 0.080)));
        bypassCoeff = (float) (1.0 - std::exp (-1.0 / (sr * 0.030)));
        reset();
    }

    void reset() noexcept { power = gainDb = 0.0f; quietSamples = 0; }

    void process (juce::AudioBuffer<float>& buffer, int samples, bool enabled, float targetDb,
                  float maxGainDb, float responseSeconds, float floorDb)
    {
        if (! enabled && std::abs (gainDb) < 0.001f)
        {
            reset();
            return;
        }
        const float rise = (float) (1.0 - std::exp (-1.0 / (sr * responseSeconds)));
        const float fall = (float) (1.0 - std::exp (-1.0 / (sr * responseSeconds * 0.35)));
        const float idle = (float) (1.0 - std::exp (-1.0 / (sr * 3.0)));
        const int hold = (int) (sr * 0.6);
        for (int n = 0; n < samples; ++n)
        {
            float peakPower = 0.0f;
            for (int c = 0; c < buffer.getNumChannels(); ++c)
            {
                const float x = buffer.getSample (c, n);
                peakPower = std::max (peakPower, x * x);
            }
            power += (peakPower - power) * detectorCoeff;
            const float level = 10.0f * std::log10 (std::max (power, 1.0e-12f));
            float target = gainDb, coeff = 0.0f;
            if (! enabled) { target = 0.0f; coeff = bypassCoeff; }
            else if (level >= floorDb)
            {
                quietSamples = 0;
                target = clampf (targetDb - level, -maxGainDb, maxGainDb);
                coeff = target < gainDb ? fall : rise;
            }
            else if (quietSamples < hold) ++quietSamples;
            else { target = 0.0f; coeff = idle; }
            gainDb += (target - gainDb) * coeff;
            const float gain = dbToGain (gainDb);
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.setSample (c, n, buffer.getSample (c, n) * gain);
        }
    }

    float getGainDb() const noexcept { return gainDb; }

private:
    double sr = 48000.0;
    float power = 0.0f, gainDb = 0.0f, detectorCoeff = 0.0f, bypassCoeff = 0.0f;
    int quietSamples = 0;
};
} // namespace turdpolish
