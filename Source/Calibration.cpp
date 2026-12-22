#include "Calibration.h"
#include "Dsp.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace micforge
{

namespace
{
float percentile (std::vector<float> v, float p)
{
    if (v.empty()) return 0.0f;
    std::sort (v.begin(), v.end());
    const int idx = juce::jlimit (0, (int) v.size() - 1, (int) std::round (p * (float) (v.size() - 1)));
    return v[(size_t) idx];
}

float powerMeanDb (const std::vector<float>& db, const std::vector<int>& indices)
{
    if (indices.empty()) return -120.0f;
    double sum = 0.0;
    for (int i : indices) sum += std::pow (10.0, (double) db[(size_t) i] * 0.1);
    return (float) (10.0 * std::log10 (sum / (double) indices.size() + 1.0e-12));
}

struct BandTarget { float f; float db; };
constexpr BandTarget kTarget[] = {
    { 50.0f, -18.0f }, { 63.0f, -14.0f }, { 80.0f, -11.0f }, { 100.0f, -8.5f },
    { 125.0f, -6.5f }, { 160.0f, -4.5f }, { 200.0f, -3.0f }, { 250.0f, -1.8f },
    { 315.0f, -1.0f }, { 400.0f, -0.5f }, { 500.0f, -0.2f }, { 630.0f, 0.0f },
    { 800.0f, 0.0f }, { 1000.0f, 0.0f }, { 1250.0f, 0.0f }, { 1600.0f, -0.3f },
    { 2000.0f, -0.2f }, { 2500.0f, 0.3f }, { 3150.0f, 0.8f }, { 4000.0f, 0.8f },
    { 5000.0f, 0.0f }, { 6300.0f, -1.2f }, { 8000.0f, -3.5f }, { 10000.0f, -6.5f },
    { 12500.0f, -10.0f }, { 16000.0f, -14.0f }
};
constexpr int kNumBands = (int) (sizeof (kTarget) / sizeof (kTarget[0]));

int nearestBandIndex (float freq)
{
    int best = 0; float bestDist = 1.0e9f;
    for (int i = 0; i < kNumBands; ++i)
    {
        const float d = std::abs (std::log (freq / kTarget[i].f));
        if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

struct EqBandSuggestion { float freq; float gain; float q; };

EqBandSuggestion suggestBand (const std::array<float, kNumBands>& dev,
                              float loHz, float hiHz, float factor,
                              float maxCut, float maxBoost)
{
    EqBandSuggestion out { std::sqrt (loHz * hiHz), 0.0f, 1.0f };
    int posIdx = -1, negIdx = -1;
    float maxPos = 0.0f, minNeg = 0.0f;
    for (int i = 0; i < kNumBands; ++i)
    {
        const float f = kTarget[i].f;
        if (f < loHz || f > hiHz) continue;
        if (dev[(size_t) i] > maxPos) { maxPos = dev[(size_t) i]; posIdx = i; }
        if (dev[(size_t) i] < minNeg) { minNeg = dev[(size_t) i]; negIdx = i; }
    }
    int idx = (std::abs (maxPos) >= std::abs (minNeg)) ? posIdx : negIdx;
    if (idx < 0) return out;
    float gain = clampf (-dev[(size_t) idx] * factor, -maxCut, maxBoost);
    if (std::abs (gain) < 0.7f) { gain = 0.0f; return out; }

    float neighbourAvg = dev[(size_t) idx];
    int n = 0;
    if (idx > 0) { neighbourAvg += dev[(size_t) (idx - 1)]; ++n; }
    if (idx < kNumBands - 1) { neighbourAvg += dev[(size_t) (idx + 1)]; ++n; }
    neighbourAvg /= (float) (n + 1);
    const float sharp = dev[(size_t) idx] - (neighbourAvg * (float) (n + 1) - dev[(size_t) idx]) / (float) std::max (1, n);
    const float q = (std::abs (sharp) > 1.8f) ? 2.2f : 1.0f;
    out.freq = kTarget[idx].f;
    out.gain = gain;
    out.q = q;
    return out;
}
} // namespace

CalibrationResult analyzeCalibration (const float* samples, int numSamples, double sampleRate)
{
    CalibrationResult r;
    const float sr = (float) sampleRate;

    if (samples == nullptr || numSamples < (int) (sr * 1.0f))
    {
        r.error = "Recording too short - need at least 1 second.";
        return r;
    }

    // --- copy + remove DC ---
    std::vector<float> x ((size_t) numSamples);
    double mean = 0.0;
    for (int i = 0; i < numSamples; ++i) mean += samples[i];
    mean /= (double) numSamples;
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        x[(size_t) i] = (float) (samples[i] - mean);
        peak = std::max (peak, std::abs (x[(size_t) i]));
    }
    r.peakDb = gainToDb (peak);
    if (r.peakDb < -70.0f)
    {
        r.error = "No signal detected in the recording.";
        return r;
    }

    // --- 10 ms full-band frames ---
    const int hop = std::max (1, (int) std::round (sr * 0.010f));
    const int nFrames = numSamples / hop;
    std::vector<float> frameDb ((size_t) nFrames);

    // speech-band (HPF 100 Hz) copy for gate metrics
    std::vector<float> speechBand ((size_t) numSamples);
    {
        Biquad hpf; hpf.setHPF (sr, 100.0, 0.7071);
        for (int i = 0; i < numSamples; ++i) speechBand[(size_t) i] = hpf.process (x[(size_t) i]);
    }
    std::vector<float> frameSpeechDb ((size_t) nFrames);

    for (int f = 0; f < nFrames; ++f)
    {
        double sum = 0.0, sumSp = 0.0;
        const int s = f * hop;
        for (int i = 0; i < hop; ++i)
        {
            const float a = x[(size_t) (s + i)];
            const float b = speechBand[(size_t) (s + i)];
            sum += (double) a * a;
            sumSp += (double) b * b;
        }
        frameDb[(size_t) f] = (float) (10.0 * std::log10 (sum / (double) hop + 1.0e-12));
        frameSpeechDb[(size_t) f] = (float) (10.0 * std::log10 (sumSp / (double) hop + 1.0e-12));
    }

    const float nfDb = percentile (frameDb, 0.10f);
    const float sp80Db = percentile (frameDb, 0.80f);
    const float snr = std::max (0.0f, sp80Db - nfDb);

    const float activeThresh = nfDb + clampf (0.35f * snr, 5.0f, 14.0f);
    std::vector<int> activeIdx, noiseIdx;
    for (int f = 0; f < nFrames; ++f)
    {
        if (frameDb[(size_t) f] >= activeThresh) activeIdx.push_back (f);
        if (frameDb[(size_t) f] <= nfDb + 3.0f) noiseIdx.push_back (f);
    }
    if (activeIdx.empty())
    {
        // fall back to the loudest 30 % of frames
        std::vector<int> order ((size_t) nFrames);
        std::iota (order.begin(), order.end(), 0);
        std::sort (order.begin(), order.end(), [&] (int a, int b) { return frameDb[(size_t) a] > frameDb[(size_t) b]; });
        const int take = std::max (1, nFrames * 3 / 10);
        activeIdx.assign (order.begin(), order.begin() + take);
    }

    r.noiseFloorDb = nfDb;
    r.speechLevelDb = powerMeanDb (frameDb, activeIdx);
    r.snrDb = snr;
    {
        std::vector<float> activeDb;
        activeDb.reserve (activeIdx.size());
        for (int i : activeIdx) activeDb.push_back (frameDb[(size_t) i]);
        r.dynamicSpreadDb = percentile (activeDb, 0.95f) - percentile (activeDb, 0.15f);
    }

    // --- STFT: noise PSD + speech LTAS ---
    juce::dsp::FFT fft (10);
    constexpr int N = 1024, HOP = 256, NB = N / 2 + 1;
    std::array<float, N> window {};
    for (int i = 0; i < N; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) N);
    std::array<float, 2 * N> fftBuf {};
    std::vector<double> noiseAccum (NB, 0.0), speechAccum (NB, 0.0);
    int noiseCount = 0, speechCount = 0;
    std::vector<float> sibRatios;

    for (int s = 0; s + N <= numSamples; s += HOP)
    {
        double sq = 0.0;
        for (int i = 0; i < N; ++i) { const float v = x[(size_t) (s + i)]; sq += (double) v * v; }
        const float frDb = (float) (10.0 * std::log10 (sq / (double) N + 1.0e-12));
        const bool isNoise = frDb <= nfDb + 3.0f;
        const bool isSpeech = frDb >= activeThresh;
        if (! isNoise && ! isSpeech) continue;

        std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
        for (int i = 0; i < N; ++i) fftBuf[(size_t) i] = x[(size_t) (s + i)] * window[(size_t) i];
        fft.performRealOnlyForwardTransform (fftBuf.data(), true);

        double high = 0.0, total = 0.0;
        for (int k = 0; k < NB; ++k)
        {
            const float re = fftBuf[(size_t) (2 * k)];
            const float im = fftBuf[(size_t) (2 * k + 1)];
            const double p = (double) re * re + (double) im * im;
            total += p;
            const float hz = (float) k * sr / (float) N;
            if (hz >= 5000.0f && hz <= 11000.0f) high += p;
            if (isNoise) noiseAccum[(size_t) k] += p;
            if (isSpeech) speechAccum[(size_t) k] += p;
        }
        if (isNoise) ++noiseCount;
        if (isSpeech)
        {
            ++speechCount;
            sibRatios.push_back ((float) (10.0 * std::log10 (high / (total + 1.0e-20) + 1.0e-9)));
        }
    }

    const bool haveNoiseProfile = noiseCount >= 4;
    std::array<float, NB> noisePsd {};
    if (haveNoiseProfile)
        for (int k = 0; k < NB; ++k)
            noisePsd[(size_t) k] = (float) (noiseAccum[(size_t) k] / (double) noiseCount);
    r.noisePsd = noisePsd;

    if (speechCount < 1) speechCount = 1;
    std::array<double, NB> speechPsd {};
    for (int k = 0; k < NB; ++k) speechPsd[(size_t) k] = speechAccum[(size_t) k] / (double) speechCount;

    // --- frequency bands ---
    std::array<float, kNumBands> bandDb {};
    for (int i = 0; i < kNumBands; ++i)
    {
        const float f = kTarget[i].f;
        const float fLo = f / 1.122462f, fHi = f * 1.122462f;
        double sum = 0.0;
        for (int k = 1; k < NB; ++k)
        {
            const float hz = (float) k * sr / (float) N;
            if (hz >= fLo && hz < fHi) sum += speechPsd[(size_t) k];
        }
        bandDb[(size_t) i] = (float) (10.0 * std::log10 (sum + 1.0e-20));
    }

    // align measured curve to target around 500-1000 Hz
    double offsetSum = 0.0; int offsetN = 0;
    for (int i = 0; i < kNumBands; ++i)
        if (kTarget[i].f >= 500.0f && kTarget[i].f <= 1000.0f)
        {
            offsetSum += (double) (bandDb[(size_t) i] - kTarget[i].db);
            ++offsetN;
        }
    const float offset = (float) (offsetSum / std::max (1, offsetN));
    std::array<float, kNumBands> dev {};
    for (int i = 0; i < kNumBands; ++i)
        dev[(size_t) i] = bandDb[(size_t) i] - offset - kTarget[i].db;
    // light smoothing across neighbouring bands
    std::array<float, kNumBands> devS = dev;
    for (int i = 1; i < kNumBands - 1; ++i)
        devS[(size_t) i] = 0.25f * dev[(size_t) (i - 1)] + 0.5f * dev[(size_t) i] + 0.25f * dev[(size_t) (i + 1)];

    AutoValues av;

    // --- input trim: aim for -18 dBFS speech RMS pre-compressor ---
    av.inputGainDb = clampf (-18.0f - r.speechLevelDb, -18.0f, 24.0f);
    const float trim = av.inputGainDb;

    // --- gate (speech-band metrics) ---
    float noiseSpeechDb = -120.0f, softSpeechGate = -60.0f, medianSpeechGate = -60.0f;
    {
        std::vector<float> nv, avv;
        for (int f : noiseIdx) nv.push_back (frameSpeechDb[(size_t) f]);
        for (int f : activeIdx) avv.push_back (frameSpeechDb[(size_t) f]);
        noiseSpeechDb = nv.empty() ? percentile (frameSpeechDb, 0.10f) : percentile (nv, 0.5f);
        softSpeechGate = percentile (avv, 0.15f);
        medianSpeechGate = percentile (avv, 0.5f);
    }
    const float gateSnr = std::max (0.0f, medianSpeechGate - noiseSpeechDb);
    float gateThrRaw = noiseSpeechDb + clampf (0.45f * gateSnr, 6.0f, 18.0f);
    gateThrRaw = std::min (gateThrRaw, softSpeechGate - 3.0f);
    gateThrRaw = std::max (gateThrRaw, noiseSpeechDb + 2.5f);

    av.gateEnabled = true;
    av.gateThresholdDb = clampf (gateThrRaw + trim, -75.0f, -3.0f);
    av.gateCloseOffsetDb = clampf (0.15f * gateSnr + 2.0f, 3.0f, 8.0f);
    av.gateRangeDb = clampf (0.75f * gateSnr, 12.0f, 60.0f);
    av.gateAttackMs = 15.0f;
    av.gateHoldMs = 120.0f;
    av.gateReleaseMs = 180.0f;
    av.gateLookaheadMs = 20.0f;
    av.gateScFreq = 100.0f;

    // --- denoiser ---
    av.nrEnabled = haveNoiseProfile && snr < 38.0f;
    av.nrStrength = clampf ((35.0f - snr) / 35.0f, 0.15f, 0.9f);

    // --- compressor ---
    const float speechAfterTrim = r.speechLevelDb + trim;
    av.compEnabled = true;
    av.compThresholdDb = clampf (speechAfterTrim - 4.0f, -50.0f, -6.0f);
    const float spread = r.dynamicSpreadDb;
    av.compRatio = spread < 5.0f ? 1.8f : spread < 9.0f ? 2.2f : spread < 13.0f ? 2.8f : spread < 18.0f ? 3.5f : 4.2f;
    av.compAttackMs = 20.0f;
    av.compReleaseMs = 150.0f;
    av.compKneeDb = 6.0f;
    {
        double wSum = 0.0, grSum = 0.0;
        for (int f : activeIdx)
        {
            const float level = frameDb[(size_t) f] + trim;
            const float over = level - av.compThresholdDb;
            const float gr = over > 0.0f ? (1.0f - 1.0f / av.compRatio) * over : 0.0f;
            const double w = std::pow (10.0, (double) level * 0.1);
            wSum += w; grSum += w * gr;
        }
        av.compMakeupDb = clampf ((float) (grSum / std::max (1.0e-9, wSum)), 0.0f, 18.0f);
    }

    // --- de-esser ---
    {
        const float sibP95 = percentile (sibRatios, 0.95f);
        r.sibilanceRatioDb = sibP95;
        float peakFreq = 6500.0f; double peakPow = 0.0;
        for (int k = 1; k < NB - 1; ++k)
        {
            const float hz = (float) k * sr / (float) N;
            if (hz < 4500.0f || hz > 11000.0f) continue;
            const double p = 0.25 * speechPsd[(size_t) (k - 1)] + 0.5 * speechPsd[(size_t) k] + 0.25 * speechPsd[(size_t) (k + 1)];
            if (p > peakPow) { peakPow = p; peakFreq = hz; }
        }
        av.deessFreq = clampf (peakFreq, 4500.0f, 10000.0f);
        av.deessEnabled = sibP95 > -14.0f;
        av.deessRatio = clampf (1.0f + std::max (0.0f, sibP95 + 13.0f) / 3.0f, 2.0f, 6.0f);
        av.deessThresholdDb = clampf (-18.0f + sibP95 + 3.0f, -50.0f, -8.0f);
        av.deessMaxReductionDb = clampf (2.0f + (sibP95 + 12.0f) * 0.6f, 2.0f, 9.0f);
    }

    // --- EQ ---
    {
        av.eqEnabled = true;
        float hpf = 80.0f;
        const int i63 = nearestBandIndex (63.0f);
        const int i80 = nearestBandIndex (80.0f);
        if (devS[(size_t) i63] > 4.0f || devS[(size_t) i80] > 5.0f) hpf = 100.0f;
        if (devS[(size_t) i63] > 8.0f) hpf = 120.0f;
        if (devS[(size_t) nearestBandIndex (100.0f)] < -3.0f) hpf = 70.0f;
        if (haveNoiseProfile)
        {
            double low = 0.0, mid = 0.0;
            for (int k = 1; k < NB; ++k)
            {
                const float hz = (float) k * sr / (float) N;
                if (hz >= 20.0f && hz <= 100.0f) low += noisePsd[(size_t) k];
                if (hz >= 150.0f && hz <= 500.0f) mid += noisePsd[(size_t) k];
            }
            if (low > mid * 0.6) hpf = std::max (hpf, 100.0f);
        }
        av.hpfHz = clampf (hpf, 60.0f, 140.0f);

        const auto b1 = suggestBand (devS, 80.0f, 250.0f, 0.65f, 6.0f, 3.0f);
        const auto b2 = suggestBand (devS, 315.0f, 1250.0f, 0.70f, 5.5f, 2.5f);
        const auto b3 = suggestBand (devS, 1600.0f, 5000.0f, 0.70f, 5.0f, 3.5f);
        const auto b4 = suggestBand (devS, 6300.0f, 12500.0f, 0.60f, 4.0f, 3.0f);
        av.eqFreq = { b1.freq, b2.freq, b3.freq, b4.freq };
        av.eqGain = { b1.gain, b2.gain, b3.gain, b4.gain };
        av.eqQ = { b1.q, b2.q, b3.q, b4.q };
    }

    av.limiterCeilingDb = -1.0f;
    r.values = av;

    // --- notes ---
    {
        char buf[256];
        std::snprintf (buf, sizeof (buf), "Noise floor %.1f dBFS | speech %.1f dBFS | SNR %.1f dB",
                       r.noiseFloorDb, r.speechLevelDb, r.snrDb);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "Input trim %+.1f dB | gate threshold %.1f dBFS | gate range %.1f dB",
                       av.inputGainDb, av.gateThresholdDb, av.gateRangeDb);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "Compressor %.1f:1, threshold %.1f dBFS, makeup +%.1f dB | dynamics spread %.1f dB",
                       av.compRatio, av.compThresholdDb, av.compMakeupDb, r.dynamicSpreadDb);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "EQ: HPF %.0f Hz | %.0f Hz %+.1f dB | %.0f Hz %+.1f dB | %.0f Hz %+.1f dB | %.0f Hz %+.1f dB",
                       av.hpfHz,
                       av.eqFreq[0], av.eqGain[0], av.eqFreq[1], av.eqGain[1],
                       av.eqFreq[2], av.eqGain[2], av.eqFreq[3], av.eqGain[3]);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "De-esser %s at %.0f Hz (sibilance %.1f dB, ratio %.1f:1)",
                       av.deessEnabled ? "on" : "not needed", av.deessFreq, r.sibilanceRatioDb, av.deessRatio);
        r.notes.emplace_back (buf);
    }
    if (r.peakDb > -0.5f)
        r.notes.emplace_back ("WARNING: input peaked near 0 dBFS - clipping is not recoverable; lower interface gain.");
    if (! haveNoiseProfile)
        r.notes.emplace_back ("Not enough quiet pauses - record 2-3 s of silence for noise reduction and accurate gating.");
    if (snr < 12.0f)
        r.notes.emplace_back ("Low SNR - consider moving closer to the microphone or reducing room noise.");
    if (gateSnr < 6.0f)
        r.notes.emplace_back ("Speech barely rises above noise in the gate band - gate is set gently to avoid chopping words.");
    if (r.dynamicSpreadDb > 18.0f)
        r.notes.emplace_back ("Large level swings detected - compressor is doing heavy lifting; speak more evenly or use manual gain.");

    // --- waveform envelope for UI ---
    constexpr int kBuckets = 720;
    r.waveMin.assign (kBuckets, 0.0f);
    r.waveMax.assign (kBuckets, 0.0f);
    const int bucketLen = std::max (1, numSamples / kBuckets);
    const float invPeak = peak > 1.0e-6f ? 1.0f / peak : 1.0f;
    for (int b = 0; b < kBuckets; ++b)
    {
        const int s = b * bucketLen;
        const int e = std::min (numSamples, s + bucketLen);
        float mn = 0.0f, mx = 0.0f;
        for (int i = s; i < e; ++i)
        {
            mn = std::min (mn, x[(size_t) i]);
            mx = std::max (mx, x[(size_t) i]);
        }
        r.waveMin[(size_t) b] = clampf (mn * invPeak, -1.0f, 1.0f);
        r.waveMax[(size_t) b] = clampf (mx * invPeak, -1.0f, 1.0f);
    }

    r.valid = true;
    return r;
}

} // namespace micforge
