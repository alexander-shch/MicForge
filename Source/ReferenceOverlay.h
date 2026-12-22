#pragma once
#include "Pipeline.h"
#include "ReferenceMatch.h"

namespace micforge
{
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
