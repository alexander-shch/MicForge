#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include "Parameters.h"
#include "Dsp.h"

namespace turdpolish
{
/** Snapshot of every parameter that drives the processing chain. */
struct ChainParams
{
    float inputGainDb = 0.0f, outputGainDb = 0.0f;

    bool gateEnabled = true;
    float gateThresholdDb = -45.0f, gateCloseOffsetDb = 4.0f, gateRangeDb = 40.0f;
    float gateAttackMs = 15.0f, gateHoldMs = 120.0f, gateReleaseMs = 180.0f;
    float gateLookaheadMs = 20.0f, gateScFreq = 100.0f;

    bool nrEnabled = true;
    float nrStrength = 0.5f;

    bool eqEnabled = true;
    float hpfHz = 80.0f;
    std::array<float, 4> eqFreq { 180.0f, 450.0f, 2800.0f, 8000.0f };
    std::array<float, 4> eqGain { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> eqQ { 1.0f, 1.2f, 1.0f, 0.8f };
    ExtraEqBands extraEq;

    bool compEnabled = true;
    float compThresholdDb = -20.0f, compRatio = 3.0f, compAttackMs = 20.0f;
    float compReleaseMs = 150.0f, compMakeupDb = 0.0f, compKneeDb = 6.0f;
    float compMaxReductionDb = 120.0f;

    bool deessEnabled = true;
    float deessFreq = 6500.0f, deessThresholdDb = -28.0f, deessRatio = 4.0f, deessMaxReductionDb = 6.0f;

    bool reverbEnabled = false;
    float reverbSize = 25.0f, reverbMix = 5.0f;

    bool limiterEnabled = true;
    float limiterCeilingDb = -1.0f;

    bool monitorEnabled = false;
    bool compareMatch = true;

    static ChainParams read (const juce::AudioProcessorValueTreeState& apvts)
    {
        auto get = [&apvts] (const char* id) -> float
        {
            if (auto* v = apvts.getRawParameterValue (id))
            {
                const float value = v->load();
                if (std::isfinite (value)) return value;
                if (auto* p = apvts.getParameter (id))
                    return p->convertFrom0to1 (p->getDefaultValue());
            }
            return 0.0f;
        };

        return readWith (get);
    }

    template <typename Getter>
    static ChainParams readWith (Getter get)
    {
        ChainParams p;
        p.inputGainDb = get (pid::inputGain);
        p.outputGainDb = get (pid::outputGain);

        p.gateEnabled = get (pid::gateEnabled) > 0.5f;
        p.gateThresholdDb = get (pid::gateThreshold);
        p.gateCloseOffsetDb = get (pid::gateCloseOffset);
        p.gateRangeDb = get (pid::gateRange);
        p.gateAttackMs = get (pid::gateAttack);
        p.gateHoldMs = get (pid::gateHold);
        p.gateReleaseMs = get (pid::gateRelease);
        p.gateLookaheadMs = get (pid::gateLookahead);
        p.gateScFreq = get (pid::gateScFreq);

        p.nrEnabled = get (pid::nrEnabled) > 0.5f;
        p.nrStrength = get (pid::nrStrength);

        p.eqEnabled = get (pid::eqEnabled) > 0.5f;
        p.hpfHz = get (pid::eqHpfFreq);
        for (int i = 0; i < 4; ++i)
        {
            p.eqFreq[(size_t) i] = get (pid::eqFreq[i]);
            p.eqGain[(size_t) i] = get (pid::eqGain[i]);
            p.eqQ[(size_t) i] = get (pid::eqQ[i]);
        }
        for (int i = 0; i < 2; ++i)
        {
            p.extraEq.enabled[i] = get (pid::extraEqEnabled[i]) > .5f;
            p.extraEq.freq[i] = get (pid::extraEqFreq[i]);
            p.extraEq.gain[i] = get (pid::extraEqGain[i]);
            p.extraEq.q[i] = get (pid::extraEqQ[i]);
        }

        p.compEnabled = get (pid::compEnabled) > 0.5f;
        p.compThresholdDb = get (pid::compThreshold);
        p.compRatio = get (pid::compRatio);
        p.compAttackMs = get (pid::compAttack);
        p.compReleaseMs = get (pid::compRelease);
        p.compMakeupDb = get (pid::compMakeup);
        p.compKneeDb = get (pid::compKnee);

        p.deessEnabled = get (pid::deessEnabled) > 0.5f;
        p.deessFreq = get (pid::deessFreq);
        p.deessThresholdDb = get (pid::deessThreshold);
        p.deessRatio = get (pid::deessRatio);
        p.deessMaxReductionDb = get (pid::deessMaxReduction);

        p.reverbEnabled = get (pid::reverbEnabled) > 0.5f;
        p.reverbSize = get (pid::reverbSize);
        p.reverbMix = get (pid::reverbMix);
        p.limiterEnabled = get (pid::limiterEnabled) > 0.5f;
        p.limiterCeilingDb = get (pid::limiterCeiling);

        p.monitorEnabled = get (pid::monitorEnabled) > 0.5f;
        p.compareMatch = get (pid::compareMatch) > 0.5f;
        return p;
    }
};

// Keep untrusted host state and imported values out of the DSP.
inline ChainParams safeChainParams (ChainParams p)
{
    const ChainParams d;
    auto safe = [] (float v, float fallback, float lo, float hi)
    { return std::isfinite (v) ? clampf (v, lo, hi) : fallback; };
    p.inputGainDb = safe (p.inputGainDb, d.inputGainDb, -24, 24);
    p.outputGainDb = safe (p.outputGainDb, d.outputGainDb, -12, 12);
    p.gateThresholdDb = safe (p.gateThresholdDb, d.gateThresholdDb, -80, 0);
    p.gateCloseOffsetDb = safe (p.gateCloseOffsetDb, d.gateCloseOffsetDb, 1, 12);
    p.gateRangeDb = safe (p.gateRangeDb, d.gateRangeDb, 0, 80);
    p.gateAttackMs = safe (p.gateAttackMs, d.gateAttackMs, 1, 50);
    p.gateHoldMs = safe (p.gateHoldMs, d.gateHoldMs, 0, 500);
    p.gateReleaseMs = safe (p.gateReleaseMs, d.gateReleaseMs, 10, 1000);
    p.gateLookaheadMs = safe (p.gateLookaheadMs, d.gateLookaheadMs, 0, 50);
    p.gateScFreq = safe (p.gateScFreq, d.gateScFreq, 30, 300);
    p.nrStrength = safe (p.nrStrength, d.nrStrength, 0, 1);
    p.hpfHz = safe (p.hpfHz, d.hpfHz, 20, 200);
    constexpr float lo[] {60,250,1000,4000}, hi[] {350,1500,6000,16000};
    for (int i = 0; i < 4; ++i)
    {
        p.eqFreq[i] = safe (p.eqFreq[i], d.eqFreq[i], lo[i], hi[i]);
        p.eqGain[i] = safe (p.eqGain[i], d.eqGain[i], -12, 12);
        p.eqQ[i] = safe (p.eqQ[i], d.eqQ[i], .3f, 5);
    }
    p.extraEq.freq[0] = safe (p.extraEq.freq[0], d.extraEq.freq[0], 500, 1500);
    p.extraEq.freq[1] = safe (p.extraEq.freq[1], d.extraEq.freq[1], 6000, 16000);
    for (int i = 0; i < 2; ++i) p.extraEq.gain[i] = safe (p.extraEq.gain[i], 0, -12, 12);
    p.extraEq.q[0] = safe (p.extraEq.q[0], 1, .3f, 5);
    p.extraEq.q[1] = safe (p.extraEq.q[1], .707f, .5f, 1.2f);
    p.compThresholdDb = safe (p.compThresholdDb, d.compThresholdDb, -60, 0);
    p.compRatio = safe (p.compRatio, d.compRatio, 1, 10);
    p.compAttackMs = safe (p.compAttackMs, d.compAttackMs, .5f, 100);
    p.compReleaseMs = safe (p.compReleaseMs, d.compReleaseMs, 10, 1000);
    p.compMakeupDb = safe (p.compMakeupDb, d.compMakeupDb, 0, 24);
    p.compKneeDb = safe (p.compKneeDb, d.compKneeDb, 0, 12);
    p.compMaxReductionDb = safe (p.compMaxReductionDb, d.compMaxReductionDb, 0, 120);
    p.deessFreq = safe (p.deessFreq, d.deessFreq, 3000, 10000);
    p.deessThresholdDb = safe (p.deessThresholdDb, d.deessThresholdDb, -60, -5);
    p.deessRatio = safe (p.deessRatio, d.deessRatio, 1, 10);
    p.deessMaxReductionDb = safe (p.deessMaxReductionDb, d.deessMaxReductionDb, 0, 18);
    p.reverbSize = safe (p.reverbSize, d.reverbSize, 0, 100);
    p.reverbMix = safe (p.reverbMix, d.reverbMix, 0, 12);
    p.limiterCeilingDb = safe (p.limiterCeilingDb, d.limiterCeilingDb, -6, 0);
    return p;
}

/** Exact chain latency in samples (gate lookahead + STFT + limiter lookahead).
    Single source of truth for the reported latency, the A/B dry ring and offline renders. */
inline int chainLatencySamples (double sampleRate, float gateLookaheadMs) noexcept
{
    // Same rounding as SpeechGate::setParams and Limiter::prepare.
    const int gateLat = (int) std::round (gateLookaheadMs * 0.001f * (float) sampleRate);
    const int limLat = std::max (8, (int) std::round (sampleRate * 0.005));
    return gateLat + (SpectralDenoiser::fftSize - 1) + limLat;
}

constexpr float maxGateLookaheadMs = 50.0f;

/**
    Offline voice-processing chain for calibration playback and WAV export.
    Shares the same DSP stages as the live processor.
*/
struct Pipeline
{
    SpeechGate gate;
    GateReleaseLink gateReleaseLink;
    SpectralDenoiser denoiser;
    AutoEq eq;
    Compressor compressor;
    DeEsser deEsser;
    RoomReverb reverb;
    Limiter limiter;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> inGain, outGain;

    double sr = 48000.0;
    int chans = 1;
    bool primed = false;
    bool hasNoise = false;
    std::array<float, SpectralDenoiser::numBins> noisePsd {};

    void prepare (double sampleRate, int numChannels, int maxBlockSize)
    {
        sr = sampleRate;
        chans = std::max (1, std::min (2, numChannels));
        gate.prepare (sr, chans);
        gateReleaseLink.prepare (maxBlockSize);
        denoiser.prepare (sr);
        eq.prepare (sr, chans);
        compressor.prepare (sr);
        deEsser.prepare (sr, chans);
        reverb.prepare (sr);
        limiter.prepare (sr, chans);
        inGain.reset (sr, 0.02);
        outGain.reset (sr, 0.02);
        primed = false;
        hasNoise = false;
        noisePsd.fill (0.0f);
    }

    void setNoiseProfile (const std::array<float, SpectralDenoiser::numBins>& psd)
    {
        noisePsd = psd;
        hasNoise = true;
        denoiser.setNoiseProfile (psd);
    }

    void reset()
    {
        gate.reset();
        gateReleaseLink.reset();
        denoiser.reset();
        eq.reset();
        compressor.reset();
        deEsser.reset();
        reverb.reset();
        limiter.reset();
        if (hasNoise)
            denoiser.setNoiseProfile (noisePsd);
        primed = false;
    }

    int getLatencySamples (const ChainParams& p) const noexcept
    {
        return chainLatencySamples (sr, p.gateLookaheadMs);
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, const ChainParams& input)
    {
        const auto p = safeChainParams (input);
        if (numSamples <= 0)
            return;
        if (! primed)
        {
            inGain.setCurrentAndTargetValue (dbToGain (p.inputGainDb));
            outGain.setCurrentAndTargetValue (dbToGain (p.outputGainDb));
            primed = true;
        }
        const int nCh = std::min (chans, buffer.getNumChannels());

        inGain.setTargetValue (dbToGain (p.inputGainDb));
        for (int n = 0; n < numSamples; ++n)
        {
            const float g = inGain.getNextValue();
            for (int c = 0; c < nCh; ++c)
                buffer.setSample (c, n, buffer.getSample (c, n) * g);
        }

        gate.setParams (p.gateThresholdDb, p.gateCloseOffsetDb, p.gateRangeDb,
                        p.gateAttackMs, p.gateHoldMs, p.gateReleaseMs,
                        p.gateLookaheadMs, p.gateScFreq, p.gateEnabled);
        const auto* gateClosing = gateReleaseLink.processGate (gate, buffer, numSamples,
                                                               p.gateEnabled && p.gateRangeDb > 0.0f);

        denoiser.setParams (p.nrEnabled, p.nrStrength);
        denoiser.process (buffer, numSamples);

        AutoEq::Settings eqs;
        eqs.enabled = p.eqEnabled;
        eqs.hpfHz = p.hpfHz;
        eqs.freq = p.eqFreq;
        eqs.gain = p.eqGain;
        eqs.q = p.eqQ;
        eqs.extra = p.extraEq;
        eq.process (buffer, numSamples, eqs);

        compressor.setParams (p.compEnabled, p.compThresholdDb, p.compRatio,
                              p.compAttackMs, p.compReleaseMs, p.compMakeupDb, p.compKneeDb, p.compMaxReductionDb);
        compressor.process (buffer, numSamples, nullptr, gateClosing);

        deEsser.setParams (p.deessEnabled, p.deessFreq, p.deessThresholdDb,
                           p.deessRatio, p.deessMaxReductionDb);
        deEsser.process (buffer, numSamples);

        outGain.setTargetValue (dbToGain (p.outputGainDb));
        for (int n = 0; n < numSamples; ++n)
        {
            const float g = outGain.getNextValue();
            for (int c = 0; c < nCh; ++c)
                buffer.setSample (c, n, buffer.getSample (c, n) * g);
        }

        reverb.process (buffer, numSamples, p.reverbEnabled, p.reverbSize, p.reverbMix);
        limiter.setParams (p.limiterEnabled, p.limiterCeilingDb);
        limiter.process (buffer, numSamples);
    }
};
} // namespace turdpolish
