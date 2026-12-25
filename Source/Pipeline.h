#pragma once

#include "Superstar.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>
#include "Parameters.h"
#include "Dsp.h"
#include "VoiceDynamics.h"
#include "SpeechEffects.h"
#include "VoiceCreative.h"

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

    SpeechEffectsSettings speech;
    bool pitchEnabled = false, fxEnabled = false;
    float pitchStrength = .7f, fxAmount = .5f;
    int pitchKey = 0, pitchScale = 0, fxMode = 0, noiseMode = 0, chainOrder = 0;
    ModuleOrder modulePositions = defaultModulePositions;

    bool nrEnabled = true;
    float nrStrength = 0.5f;

    bool eqEnabled = true;
    float hpfHz = 80.0f;
    std::array<float, 4> eqFreq { 180.0f, 450.0f, 2800.0f, 8000.0f };
    std::array<float, 4> eqGain { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> eqQ { 1.0f, 1.2f, 1.0f, 0.8f };
    ExtraEqBands extraEq;

    bool dynamicEqEnabled = false;
    float dynamicEqFreq = 350.0f, dynamicEqQ = 1.2f, dynamicEqThreshold = -26.0f, dynamicEqRange = 4.0f;
    bool riderEnabled = false;
    float riderTarget = -18.0f, riderRange = 6.0f, riderResponse = 1.5f, riderFloor = -50.0f;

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
        p.noiseMode = (int) std::round (get (pid::noiseMode));
        p.speech.plosive = get (pid::plosiveEnabled) > .5f;
        p.speech.click = get (pid::clickEnabled) > .5f;
        p.speech.clarity = get (pid::clarityEnabled) > .5f;
        p.speech.echo = get (pid::echoEnabled) > .5f;
        p.speech.plosiveAmount = get (pid::plosiveAmount);
        p.speech.clickAmount = get (pid::clickAmount);
        p.speech.clarityAmount = get (pid::clarityAmount);
        p.speech.echoAmount = get (pid::echoAmount);
        p.pitchEnabled = get (pid::pitchEnabled) > .5f;
        p.pitchStrength = get (pid::pitchStrength);
        p.pitchKey = (int) std::round (get (pid::pitchKey));
        p.pitchScale = (int) std::round (get (pid::pitchScale));
        p.fxEnabled = get (pid::fxEnabled) > .5f;
        p.fxMode = (int) std::round (get (pid::fxMode));
        p.fxAmount = get (pid::fxAmount);
        p.chainOrder = (int) std::round (get (pid::chainOrder));
        for (int i = 0; i < moduleCount; ++i)
            p.modulePositions[(size_t) i] = juce::jlimit (0, moduleCount - 1, (int) std::round (get (modulePositionIds[(size_t) i])));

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

        p.dynamicEqEnabled = get (pid::dynamicEqEnabled) > 0.5f;
        p.dynamicEqFreq = get (pid::dynamicEqFreq);
        p.dynamicEqQ = get (pid::dynamicEqQ);
        p.dynamicEqThreshold = get (pid::dynamicEqThreshold);
        p.dynamicEqRange = get (pid::dynamicEqRange);
        p.riderEnabled = get (pid::riderEnabled) > 0.5f;
        p.riderTarget = get (pid::riderTarget);
        p.riderRange = get (pid::riderRange);
        p.riderResponse = get (pid::riderResponse);
        p.riderFloor = get (pid::riderFloor);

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
    p.noiseMode = std::max (0, std::min (3, p.noiseMode));
    p.speech.plosiveAmount = safe (p.speech.plosiveAmount, .5f, 0, 1);
    p.speech.clickAmount = safe (p.speech.clickAmount, .5f, 0, 1);
    p.speech.clarityAmount = safe (p.speech.clarityAmount, .35f, 0, 1);
    p.speech.echoAmount = safe (p.speech.echoAmount, .4f, 0, 1);
    p.pitchStrength = safe (p.pitchStrength, .7f, 0, 1);
    p.pitchKey = std::max (0, std::min (11, p.pitchKey));
    p.pitchScale = std::max (0, std::min (2, p.pitchScale));
    p.fxMode = std::max (0, std::min (4, p.fxMode));
    p.fxAmount = safe (p.fxAmount, .5f, 0, 1);
    p.chainOrder = std::max (0, std::min (5, p.chainOrder));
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
    p.dynamicEqFreq = safe (p.dynamicEqFreq, d.dynamicEqFreq, 120, 6000);
    p.dynamicEqQ = safe (p.dynamicEqQ, d.dynamicEqQ, .3f, 5);
    p.dynamicEqThreshold = safe (p.dynamicEqThreshold, d.dynamicEqThreshold, -60, 0);
    p.dynamicEqRange = safe (p.dynamicEqRange, d.dynamicEqRange, 0, 12);
    p.riderTarget = safe (p.riderTarget, d.riderTarget, -30, -10);
    p.riderRange = safe (p.riderRange, d.riderRange, 0, 12);
    p.riderResponse = safe (p.riderResponse, d.riderResponse, .25f, 5);
    p.riderFloor = safe (p.riderFloor, d.riderFloor, -70, -30);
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

inline void processSpeechModule (juce::AudioBuffer<float>& b, int n, const ChainParams& p,
                                 std::array<SpeechEffects, 4>& effects, int index)
{
    auto settings = p.speech;
    settings.plosive = index == 0 && p.speech.plosive;
    settings.click = index == 1 && p.speech.click;
    settings.clarity = index == 2 && p.speech.clarity;
    settings.echo = index == 3 && p.speech.echo;
    effects[(size_t) index].process (b, n, settings);
}

inline const std::uint8_t* processInputModules (juce::AudioBuffer<float>& b, int n, const ChainParams& p,
    SpeechGate& gate, GateReleaseLink& link, SpectralDenoiser& denoise, std::array<SpeechEffects, 4>& speech)
{
    const auto order = resolveModuleOrder (p.modulePositions, p.chainOrder);
    const auto gateAt = std::find (order.begin(), order.end(), (int) Module::gate);
    const auto denoiseAt = std::find (order.begin(), order.end(), (int) Module::denoise);
    const std::uint8_t* closing = nullptr;
    for (int i = groupStarts[0]; i < groupStarts[1]; ++i)
        switch ((Module) order[(size_t) i])
        {
            case Module::gate:
                gate.setParams (p.gateThresholdDb, p.gateCloseOffsetDb, p.gateRangeDb, p.gateAttackMs,
                                p.gateHoldMs, p.gateReleaseMs, p.gateLookaheadMs, p.gateScFreq, p.gateEnabled);
                closing = link.processGate (gate, b, n, p.gateEnabled && p.gateRangeDb > 0,
                                            gateAt < denoiseAt ? SpectralDenoiser::fftSize - 1 : 0);
                break;
            case Module::denoise: denoise.setParams (p.nrEnabled, p.nrStrength, p.noiseMode); denoise.process (b, n); break;
            case Module::plosive: processSpeechModule (b, n, p, speech, 0); break;
            case Module::click: processSpeechModule (b, n, p, speech, 1); break;
            default: break;
        }
    return closing;
}

// The tone and dynamics stages can be reordered independently of the other groups.
inline void processOrderedVoice (juce::AudioBuffer<float>& b, int n, const ChainParams& p,
                                 AutoEq& eq, DynamicEq& dyn, Compressor& comp, DeEsser& deess,
                                 const std::uint8_t* gateClosing)
{
    AutoEq::Settings settings;
    settings.enabled = p.eqEnabled; settings.hpfHz = p.hpfHz;
    settings.freq = p.eqFreq; settings.gain = p.eqGain; settings.q = p.eqQ; settings.extra = p.extraEq;
    const auto runEq = [&]
    {
        eq.process (b, n, settings);
    };
    const auto runDynamic = [&]
    { dyn.process (b, n, p.dynamicEqEnabled, p.dynamicEqFreq, p.dynamicEqQ, p.dynamicEqThreshold, p.dynamicEqRange); };
    const auto runComp = [&]
    {
        comp.setParams (p.compEnabled, p.compThresholdDb, p.compRatio, p.compAttackMs,
                        p.compReleaseMs, p.compMakeupDb, p.compKneeDb, p.compMaxReductionDb);
        comp.process (b, n, nullptr, gateClosing);
    };
    const auto runDeess = [&]
    {
        deess.setParams (p.deessEnabled, p.deessFreq, p.deessThresholdDb, p.deessRatio, p.deessMaxReductionDb);
        deess.process (b, n);
    };
    const auto order = resolveModuleOrder (p.modulePositions, p.chainOrder);
    for (int i = groupStarts[1]; i < groupStarts[2]; ++i)
    {
        switch ((Module) order[(size_t) i])
        {
            case Module::eq: runEq(); break;
            case Module::dynamicEq: runDynamic(); break;
            case Module::compressor: runComp(); break;
            case Module::deEsser: runDeess(); break;
            default: break;
        }
    }
}

inline void processFinishingModules (juce::AudioBuffer<float>& b, int n, const ChainParams& p,
    std::array<SpeechEffects, 4>& speech, GainRider& rider, PitchCorrector& pitch, VoiceFx& fx, RoomReverb& reverb)
{
    const auto order = resolveModuleOrder (p.modulePositions, p.chainOrder);
    for (int i = groupStarts[2]; i < groupStarts[4]; ++i)
        switch ((Module) order[(size_t) i])
        {
            case Module::rider: rider.process (b, n, p.riderEnabled, p.riderTarget, p.riderRange, p.riderResponse, p.riderFloor); break;
            case Module::clarity: processSpeechModule (b, n, p, speech, 2); break;
            case Module::echo: processSpeechModule (b, n, p, speech, 3); break;
            case Module::pitch: pitch.process (b, n, p.pitchEnabled, p.pitchStrength, p.pitchKey, p.pitchScale); break;
            case Module::voiceFx: fx.process (b, n, p.fxEnabled ? p.fxMode : 0, p.fxAmount); break;
            case Module::reverb: reverb.process (b, n, p.reverbEnabled, p.reverbSize, p.reverbMix); break;
            default: break;
        }
}

/** Exact chain latency in samples (gate lookahead + STFT + limiter lookahead).
    Single source of truth for the reported latency, the A/B dry ring and offline renders. */
inline int chainLatencySamples (double sampleRate, float gateLookaheadMs, bool pitchEnabled = false) noexcept
{
    // Same rounding as SpeechGate::setParams and Limiter::prepare.
    const int gateLat = (int) std::round (gateLookaheadMs * 0.001f * (float) sampleRate);
    const int limLat = std::max (8, (int) std::round (sampleRate * 0.005));
    return gateLat + (SpectralDenoiser::fftSize - 1) + limLat + (pitchEnabled ? PitchCorrector::latency (sampleRate) : 0);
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
    DynamicEq dynamicEq;
    std::array<SpeechEffects, 4> speech;
    PitchCorrector pitch;
    VoiceFx fx;
    GainRider rider;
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
        dynamicEq.prepare (sr, chans);
        for (auto& effect : speech) effect.prepare (sr);
        pitch.prepare (sr);
        fx.prepare (sr);
        rider.prepare (sr);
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
        dynamicEq.reset();
        for (auto& effect : speech) effect.reset();
        pitch.reset();
        fx.reset();
        rider.reset();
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
        return chainLatencySamples (sr, p.gateLookaheadMs, p.pitchEnabled);
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, const ChainParams& input,
                  Superstar* superstar = nullptr, float superstarMix = 0.0f)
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

        const auto* gateClosing = processInputModules (buffer, numSamples, p, gate, gateReleaseLink, denoiser, speech);

        processOrderedVoice (buffer, numSamples, p, eq, dynamicEq, compressor, deEsser, gateClosing);
        processFinishingModules (buffer, numSamples, p, speech, rider, pitch, fx, reverb);

        outGain.setTargetValue (dbToGain (p.outputGainDb));
        for (int n = 0; n < numSamples; ++n)
        {
            const float g = outGain.getNextValue();
            for (int c = 0; c < nCh; ++c)
                buffer.setSample (c, n, buffer.getSample (c, n) * g);
        }

        if (superstar != nullptr)
            superstar->process (buffer, numSamples, superstarMix);
        limiter.setParams (p.limiterEnabled, p.limiterCeilingDb);
        limiter.process (buffer, numSamples);
    }
};
} // namespace turdpolish
