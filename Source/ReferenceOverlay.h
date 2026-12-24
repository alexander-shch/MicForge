#pragma once
#include "Pipeline.h"
#include "ReferenceMatch.h"

namespace turdpolish
{
// Predict the current EQ's contribution to the captured spectrum. This is a
// frequency-response preview, so it deliberately excludes dynamics processing.
inline std::array<float, reference::bands> predictReferenceEqShape (
    const std::array<float, reference::bands>& input, const ChainParams& p, double sr)
{
    auto result = input;
    if (! p.eqEnabled || ! std::isfinite (sr) || sr < 24000) return result;
    std::array<Biquad, 7> filters;
    filters[0].setHPF (sr, p.hpfHz);
    for (int i = 0; i < 4; ++i)
        filters[i+1].setPeak (sr, p.eqFreq[i], p.eqGain[i], p.eqQ[i]);
    if (p.extraEq.enabled[0]) filters[5].setPeak (sr, p.extraEq.freq[0], p.extraEq.gain[0], p.extraEq.q[0]);
    if (p.extraEq.enabled[1]) filters[6].setHighShelf (sr, p.extraEq.freq[1], p.extraEq.gain[1], p.extraEq.q[1]);
    float mean = 0;
    for (int b = 0; b < reference::bands; ++b)
    {
        const auto z = std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * reference::centres[b] / sr);
        double magnitude = 1;
        for (const auto& f : filters)
            magnitude *= std::abs ((f.b0 + f.b1*z + f.b2*z*z) / (1.0 + f.a1*z + f.a2*z*z));
        const float delta = (float) (20 * std::log10 (std::max (1.0e-12, magnitude)));
        result[b] += delta;
        if (reference::centres[b] >= 315 && reference::centres[b] <= 4000) mean += delta / 12;
    }
    for (auto& v : result) v -= mean;
    return result;
}

// A published match is an overlay on the user's calibrated parameters.
inline void applyReference (ChainParams& p, const ReferenceSettings& r, float amount)
{
    if (! std::isfinite (amount) || amount <= 0) return;
    const float a = clampf (amount, 0, 1);
    auto blend = [a] (float x, float y) { return x + a * (y - x); };
    if (p.eqEnabled)
        for (int i = 0; i < 4; ++i)
        {
            p.eqFreq[i] = std::exp (blend (std::log (p.eqFreq[i]), std::log (r.freq[i])));
            p.eqQ[i] = blend (p.eqQ[i], r.q[i]);
            p.eqGain[i] = blend (p.eqGain[i], r.gain[i]);
        }
    if (p.compEnabled)
    {
        p.compMaxReductionDb = 8;
        p.compThresholdDb = blend (p.compThresholdDb, r.threshold);
        p.compRatio = blend (p.compRatio, r.ratio);
        p.compAttackMs = blend (p.compAttackMs, r.attack);
        p.compReleaseMs = blend (p.compReleaseMs, r.release);
        p.compMakeupDb = std::min (6.0f, blend (p.compMakeupDb, r.makeup));
    }
    if (p.deessEnabled)
    {
        p.deessThresholdDb = blend (p.deessThresholdDb, r.deessThreshold);
        p.deessMaxReductionDb = std::min (5.0f, blend (p.deessMaxReductionDb, r.deessReduction));
    }
}

}
