#pragma once
#include "Dsp.h"

namespace turdpolish
{
struct SpeechEffectsSettings
{
    bool plosive = false, click = false, clarity = false, echo = false;
    float plosiveAmount = 0.5f, clickAmount = 0.5f, clarityAmount = 0.35f, echoAmount = 0.4f;
};

/** Optional, bounded speech processors. No added lookahead. */
class SpeechEffects
{
public:
    void prepare (double rate) noexcept
    {
        sr = std::max (8000.0, rate);
        lowCoeff = coeff (0.0013);
        presenceCoeff = coeff (0.000075);
        fastCoeff = coeff (0.012);
        slowCoeff = coeff (0.180);
        releaseCoeff = coeff (0.090);
        smoothCoeff = coeff (0.020);
        reset();
    }

    void reset() noexcept
    {
        low = presence = prev = prev2 = {};
        lowPower = fullPower = fast = slow = plosiveGain = echoGain = clarityGain = 0.0f;
    }

    void process (juce::AudioBuffer<float>& b, int samples, const SpeechEffectsSettings& s)
    {
        const int channels = std::min (2, b.getNumChannels());
        if (! s.plosive && ! s.click && ! s.clarity && ! s.echo
            && std::abs (plosiveGain) + std::abs (echoGain) + std::abs (clarityGain) < 0.0001f)
        {
            reset();
            return;
        }
        for (int n = 0; n < samples; ++n)
        {
            float lp = 0, fp = 0, peak = 0;
            std::array<float, 2> x {}, lows {}, highs {};
            for (int c = 0; c < channels; ++c)
            {
                const auto ch = (size_t) c;
                float v = b.getSample (c, n);
                // Replace a single abrupt outlier when its two predecessors agree.
                if (s.click)
                {
                    const float baseline = 0.5f * (prev[ch] + prev2[ch]);
                    const float tolerance = 0.025f + (1.0f - s.clickAmount) * 0.14f;
                    if (std::abs (prev[ch] - prev2[ch]) < tolerance * 0.45f
                        && std::abs (v - baseline) > tolerance * 2.0f)
                        v = baseline;
                }
                prev2[ch] = prev[ch]; prev[ch] = v;
                low[ch] += lowCoeff * (v - low[ch]);
                presence[ch] += presenceCoeff * (v - presence[ch]);
                x[ch] = v; lows[ch] = low[ch]; highs[ch] = v - presence[ch];
                lp = std::max (lp, low[ch] * low[ch]);
                fp = std::max (fp, v * v);
                peak = std::max (peak, std::abs (v));
            }
            lowPower += fastCoeff * (lp - lowPower);
            fullPower += fastCoeff * (fp - fullPower);
            fast += (peak > fast ? fastCoeff : releaseCoeff) * (peak - fast);
            slow += (peak > slow ? fastCoeff : slowCoeff) * (peak - slow);
            const float plosiveTarget = s.plosive && lowPower > 0.0003f
                ? -s.plosiveAmount * 15.0f * clampf ((lowPower / std::max (fullPower, 1e-10f) - .35f) * 2.0f, 0, 1) : 0;
            const float echoTarget = s.echo && slow > 0.008f
                ? -s.echoAmount * 10.0f * clampf ((1.0f - fast / std::max (slow, 1e-6f)) * 1.8f, 0, 1) : 0;
            const float clarityTarget = s.clarity ? s.clarityAmount * 4.0f : 0.0f;
            plosiveGain += (plosiveTarget - plosiveGain) * (plosiveTarget < plosiveGain ? fastCoeff : releaseCoeff);
            echoGain += (echoTarget - echoGain) * smoothCoeff;
            clarityGain += (clarityTarget - clarityGain) * smoothCoeff;
            const float lowGain = dbToGain (plosiveGain), echoLin = dbToGain (echoGain);
            const float presenceGain = dbToGain (clarityGain) - 1.0f;
            for (int c = 0; c < channels; ++c)
            {
                const auto ch = (size_t) c;
                b.setSample (c, n, (x[ch] + lows[ch] * (lowGain - 1.0f) + highs[ch] * presenceGain) * echoLin);
            }
        }
    }

private:
    float coeff (double seconds) const noexcept { return (float) (1.0 - std::exp (-1.0 / (sr * seconds))); }
    double sr = 48000;
    float lowCoeff = 0, presenceCoeff = 0, fastCoeff = 0, slowCoeff = 0, releaseCoeff = 0, smoothCoeff = 0;
    float lowPower = 0, fullPower = 0, fast = 0, slow = 0, plosiveGain = 0, echoGain = 0, clarityGain = 0;
    std::array<float, 2> low {}, presence {}, prev {}, prev2 {};
};
} // namespace turdpolish
