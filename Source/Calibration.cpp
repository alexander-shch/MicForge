#include "Calibration.h"
#include "Dsp.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace turdpolish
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
    if (! (sampleRate >= 16000.0 && sampleRate <= 384000.0))
    {
        r.error = "Unsupported sample rate.";
        return r;
    }
    const float sr = (float) sampleRate;

    if (samples == nullptr || numSamples < (int) (sr * 1.0f))
    {
        r.error = "Recording too short - need at least 1 second.";
        return r;
    }

    // --- copy + remove DC ---
    std::vector<float> x ((size_t) numSamples);
    double mean = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        if (! std::isfinite (samples[i])) { r.error = "Recording contains invalid samples."; return r; }
        mean += samples[i];
    }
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
    r.hasMeasuredLevels = true;
    return r;
}

//==============================================================================
// Guided (instructed) calibration: three independent takes
//==============================================================================
namespace
{
struct TakeSignal
{
    std::vector<float> x;
    float peak = 0.0f;
    float rawPeak = 0.0f;
    bool clipped = false;
    bool finite = true;
};

TakeSignal prepareTake (const float* samples, int numSamples)
{
    TakeSignal s;
    if (samples == nullptr || numSamples <= 0) return s;
    s.x.resize ((size_t) numSamples);
    double mean = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        if (! std::isfinite (samples[i])) { s.finite = false; return s; }
        mean += samples[i];
        s.rawPeak = std::max (s.rawPeak, std::abs (samples[i]));
    }
    mean /= (double) numSamples;
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float v = (float) (samples[i] - mean);
        s.x[(size_t) i] = v;
        peak = std::max (peak, std::abs (v));
    }
    s.peak = peak;
    s.clipped = s.rawPeak >= 0.985f;
    return s;
}

void computeFrames (const std::vector<float>& x, float sr,
                    std::vector<float>& fullDb, std::vector<float>& speechDb)
{
    const int hop = std::max (1, (int) std::round (sr * 0.010f));
    const int nFrames = (int) x.size() / hop;
    fullDb.assign ((size_t) nFrames, -120.0f);
    speechDb.assign ((size_t) nFrames, -120.0f);
    Biquad hpf; hpf.setHPF (sr, 100.0, 0.7071);
    std::vector<float> sp (x.size());
    for (size_t i = 0; i < x.size(); ++i) sp[i] = hpf.process (x[i]);
    for (int f = 0; f < nFrames; ++f)
    {
        double a = 0.0, b = 0.0;
        const size_t s = (size_t) f * (size_t) hop;
        for (int i = 0; i < hop; ++i)
        {
            const float va = x[s + (size_t) i], vb = sp[s + (size_t) i];
            a += (double) va * va;
            b += (double) vb * vb;
        }
        fullDb[(size_t) f] = (float) (10.0 * std::log10 (a / (double) hop + 1.0e-12));
        speechDb[(size_t) f] = (float) (10.0 * std::log10 (b / (double) hop + 1.0e-12));
    }
}

/** Per-bin median of Hann-windowed STFT power (same scaling as the live denoiser). */
std::array<float, 513> computeMedianNoisePsd (const std::vector<float>& x, float sr, int& framesUsed)
{
    constexpr int N = 1024, HOP = 256, NB = 513;
    framesUsed = 0;
    std::array<float, NB> out {};
    if ((int) x.size() < N + HOP * 3) return out;
    juce::dsp::FFT fft (10);
    std::array<float, N> window {};
    for (int i = 0; i < N; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) N);
    std::array<float, 2 * N> fftBuf {};
    const int total = (int) x.size();
    int count = 0;
    for (int s = 0; s + N <= total; s += HOP) ++count;
    if (count <= 0) return out;
    std::vector<float> frames ((size_t) count * NB, 0.0f);
    int fi = 0;
    for (int s = 0; s + N <= total; s += HOP, ++fi)
    {
        fftBuf.fill (0.0f);
        for (int i = 0; i < N; ++i) fftBuf[(size_t) i] = x[(size_t) (s + i)] * window[(size_t) i];
        fft.performRealOnlyForwardTransform (fftBuf.data(), true);
        for (int k = 0; k < NB; ++k)
        {
            const float re = fftBuf[(size_t) (2 * k)];
            const float im = fftBuf[(size_t) (2 * k + 1)];
            frames[(size_t) fi * NB + (size_t) k] = re * re + im * im;
        }
    }
    framesUsed = count;
    std::vector<float> col ((size_t) count);
    for (int k = 0; k < NB; ++k)
    {
        for (int f = 0; f < count; ++f) col[(size_t) f] = frames[(size_t) f * NB + (size_t) k];
        const size_t mid = (size_t) (count / 2);
        std::nth_element (col.begin(), col.begin() + (long) mid, col.end());
        out[(size_t) k] = col[mid];
    }
    (void) sr;
    return out;
}

void buildWaveEnvelope (const std::vector<float>& x, CalibrationResult& r)
{
    constexpr int kBuckets = 720;
    r.waveMin.assign (kBuckets, 0.0f);
    r.waveMax.assign (kBuckets, 0.0f);
    const int numSamples = (int) x.size();
    if (numSamples <= 0) return;
    float peak = 0.0f;
    for (float v : x) peak = std::max (peak, std::abs (v));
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
}

struct CompRun
{
    float meanActiveGrDb = 0.0f;
    float outRmsDb = -120.0f;
    float outPeakDb = -120.0f;
    std::vector<float> out;
};

/** Runs the real Compressor in 10 ms blocks on a trimmed mono take. */
CompRun runCompressor (const std::vector<float>& x, float sr, float trimDb, float activeThreshRawDb,
                       float thresholdDb, float ratio, float attackMs, float releaseMs,
                       float makeupDb, float kneeDb, bool keepOutput)
{
    CompRun res;
    if (x.empty()) return res;
    const float trimLin = dbToGain (trimDb);
    const float activePeakDb = activeThreshRawDb + trimDb;
    const int chunk = std::max (1, (int) std::round (sr * 0.010f));
    juce::AudioBuffer<float> buf (1, chunk);
    Compressor comp;
    comp.prepare (sr);
    comp.setParams (true, thresholdDb, ratio, attackMs, releaseMs, makeupDb, kneeDb);
    if (keepOutput) res.out.resize (x.size());
    double grSum = 0.0, activeSamples = 0.0, outSq = 0.0;
    float outPeak = 0.0f;
    for (size_t pos = 0; pos < x.size(); pos += (size_t) chunk)
    {
        const int len = std::min ((int) (x.size() - pos), chunk);
        float inPeak = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const float v = x[pos + (size_t) i] * trimLin;
            buf.setSample (0, i, v);
            inPeak = std::max (inPeak, std::abs (v));
        }
        comp.process (buf, len);
        if (inPeak > 0.0f && gainToDb (inPeak) >= activePeakDb)
        {
            grSum += (double) comp.getGainReductionDb() * len;
            activeSamples += len;
        }
        for (int i = 0; i < len; ++i)
        {
            const float v = buf.getSample (0, i);
            outPeak = std::max (outPeak, std::abs (v));
            outSq += (double) v * v;
            if (keepOutput) res.out[pos + (size_t) i] = v;
        }
    }
    res.meanActiveGrDb = activeSamples > 0.0 ? (float) (grSum / activeSamples) : 0.0f;
    res.outPeakDb = gainToDb (outPeak);
    res.outRmsDb = (float) (10.0 * std::log10 (outSq / (double) std::max<size_t> (1, x.size()) + 1.0e-12));
    return res;
}

struct LimiterRun { float inputPeakDb = -120.0f, outputPeakDb = -120.0f, reductionDb = 0.0f; };

LimiterRun runLimiterPeak (const std::vector<float>& x, float sr, float ceilingDb)
{
    LimiterRun res;
    if (x.empty()) return res;
    const int chunk = std::max (1, (int) std::round (sr * 0.010f));
    Limiter lim;
    lim.prepare (sr, 1);
    lim.setParams (true, ceilingDb);
    juce::AudioBuffer<float> buf (1, chunk);
    float inPeak = 0.0f, outPeak = 0.0f;
    for (size_t pos = 0; pos < x.size(); pos += (size_t) chunk)
    {
        const int len = std::min ((int) (x.size() - pos), chunk);
        for (int i = 0; i < len; ++i)
        {
            const float v = x[pos + (size_t) i];
            inPeak = std::max (inPeak, std::abs (v));
            buf.setSample (0, i, v);
        }
        lim.process (buf, len);
        for (int i = 0; i < len; ++i) outPeak = std::max (outPeak, std::abs (buf.getSample (0, i)));
    }
    res.inputPeakDb = gainToDb (inPeak);
    res.outputPeakDb = gainToDb (outPeak);
    res.reductionDb = std::max (0.0f, res.inputPeakDb - res.outputPeakDb);
    return res;
}

float countTransientEvents (const std::vector<float>& speechDb, float noiseMedianDb)
{
    int events = 0;
    bool inEvent = false;
    for (float v : speechDb)
    {
        const bool over = v > noiseMedianDb + 8.0f;
        if (over && ! inEvent) ++events;
        inEvent = over;
    }
    return (float) events;
}
} // namespace

float calibrationTakeTargetSeconds (CalibrationTake take, float speechSeconds)
{
    switch (take)
    {
        case CalibrationTake::noise:  return 4.0f;
        case CalibrationTake::loud:   return 5.0f;
        case CalibrationTake::speech:
        default:                      return clampf (speechSeconds, 5.0f, 15.0f);
    }
}

float calibrationTakeMinimumSeconds (CalibrationTake take)
{
    switch (take)
    {
        case CalibrationTake::noise:  return 1.0f;
        case CalibrationTake::loud:   return 0.5f;
        case CalibrationTake::speech:
        default:                      return 1.0f;
    }
}

std::vector<float> buildInstructedSession (const float* noise, int noiseCount,
                                           const float* speech, int speechCount,
                                           const float* loud, int loudCount,
                                           double sampleRate)
{
    std::vector<float> session;
    if (sampleRate <= 0.0) sampleRate = 48000.0;
    const int gapSamples = (int) std::round (0.25 * sampleRate);
    const int fadeSamples = std::max (1, (int) std::round (0.005 * sampleRate));
    auto append = [&] (const float* src, int count)
    {
        if (src == nullptr || count <= 0) return;
        const size_t start = session.size();
        session.resize (start + (size_t) count);
        const int fade = std::min (fadeSamples, std::max (1, count / 2));
        for (int i = 0; i < count; ++i)
        {
            float g = 1.0f;
            if (i < fade) g = (float) i / (float) fade;
            else if (i >= count - fade) g = (float) (count - 1 - i) / (float) fade;
            session[start + (size_t) i] = src[i] * g;
        }
    };
    auto addGap = [&]
    {
        if (! session.empty()) session.resize (session.size() + (size_t) gapSamples, 0.0f);
    };
    append (noise, noiseCount);
    if (speech != nullptr && speechCount > 0) { addGap(); append (speech, speechCount); }
    if (loud != nullptr && loudCount > 0) { addGap(); append (loud, loudCount); }
    if (! session.empty()) session.back() = 0.0f;
    return session;
}

CalibrationResult analyzeInstructedCalibration (const float* noise, int noiseCount,
                                                const float* speech, int speechCount,
                                                const float* loud, int loudCount,
                                                double sampleRate)
{
    CalibrationResult r;
    if (! (sampleRate >= 16000.0 && sampleRate <= 384000.0))
    {
        r.error = "Unsupported sample rate.";
        return r;
    }
    const float sr = (float) sampleRate;
    if (speech == nullptr || speechCount <= 0)
    {
        r.error = "Record the normal speech take first.";
        return r;
    }
    if (speechCount < (int) std::round (sr * 1.0f))
    {
        r.error = "Normal speech take is too short - need at least 1 second.";
        return r;
    }
    if (noise == nullptr || noiseCount <= 0)
    {
        r.error = "Record the room noise take first.";
        return r;
    }
    if (noiseCount < (int) std::round (sr * 1.0f))
    {
        r.error = "Noise take is too short - need at least 1 second of room noise.";
        return r;
    }

    // ---- prepare takes ----
    const auto noiseSig = prepareTake (noise, noiseCount);
    const auto speechSig = prepareTake (speech, speechCount);
    const bool haveLoudInput = loud != nullptr && loudCount > 0;
    TakeSignal loudSig;
    if (haveLoudInput) loudSig = prepareTake (loud, loudCount);
    if (! noiseSig.finite || ! speechSig.finite || ! loudSig.finite)
    {
        r.error = "A calibration take contains invalid samples. Retake it and check the audio device.";
        return r;
    }

    auto signalDb = [] (float peak) { return gainToDb (peak); };

    r.noiseTake.durationSec = (float) noiseCount / sr;
    r.noiseTake.peakDb = signalDb (noiseSig.rawPeak);
    r.noiseTake.clipped = noiseSig.clipped;
    if (noiseSig.peak < 1.0e-5f)
    {
        r.error = "No signal detected in the noise take - check the microphone.";
        return r;
    }

    r.speechTake.durationSec = (float) speechCount / sr;
    r.speechTake.peakDb = signalDb (speechSig.rawPeak);
    r.speechTake.clipped = speechSig.clipped;
    if (speechSig.peak < 1.0e-4f)
    {
        r.error = "No signal detected in the speech take.";
        return r;
    }

    if (haveLoudInput)
    {
        r.loudTake.durationSec = (float) loudCount / sr;
        r.loudTake.peakDb = signalDb (loudSig.rawPeak);
        r.loudTake.clipped = loudSig.clipped;
        if (loudSig.peak < 1.0e-4f)
        {
            r.error = "No signal detected in the loud take - retake it or skip it.";
            return r;
        }
        if (loudCount < (int) std::round (sr * 0.5f))
        {
            r.error = "Loud take is too short - record 3-5 seconds or skip it.";
            return r;
        }
        // Do NOT reject a loud take that hits 0 dBFS: shouting at normal interface gain
        // (set for Steps 1 & 2) commonly peaks at full scale, and asking the user to lower
        // hardware gain would invalidate the noise and speech takes they just recorded.
        // We keep loudSig.clipped for diagnostics and still fit compressor/limiter headroom.
    }

    // ---- noise take: gate-band floor, click envelope, median PSD ----
    std::vector<float> noiseFullDb, noiseSpeechDb;
    computeFrames (noiseSig.x, sr, noiseFullDb, noiseSpeechDb);
    if (noiseFullDb.empty())
    {
        r.error = "Noise take is too short - need at least 1 second of room noise.";
        return r;
    }
    const float noiseFloorDb = percentile (noiseFullDb, 0.5f);
    const float noiseSpeechFloorDb = percentile (noiseSpeechDb, 0.5f);
    float noiseClickPeakDb = noiseSpeechFloorDb;
    for (float v : noiseSpeechDb) noiseClickPeakDb = std::max (noiseClickPeakDb, v);
    const float clickEvents = countTransientEvents (noiseSpeechDb, noiseSpeechFloorDb);
    r.noiseFloorDb = noiseFloorDb;
    r.noiseTake.noiseFloorDb = noiseFloorDb;
    r.noiseTake.levelDb = noiseFloorDb;
    r.noiseTake.clickPeakDb = noiseClickPeakDb;
    r.noiseTake.clickCount = (int) clickEvents;

    int noisePsdFrames = 0;
    const auto noisePsd = computeMedianNoisePsd (noiseSig.x, sr, noisePsdFrames);
    bool haveNoiseProfile = noisePsdFrames >= 4;
    if (haveNoiseProfile)
        for (float v : noisePsd) if (! (v > 0.0f)) { haveNoiseProfile = false; break; }
    r.noisePsd = haveNoiseProfile ? noisePsd : std::array<float, 513> {};

    // ---- speech take: envelopes, active frames ----
    std::vector<float> speechFullDb, speechSpeechDb;
    computeFrames (speechSig.x, sr, speechFullDb, speechSpeechDb);
    const int nFrames = (int) speechFullDb.size();
    if (nFrames <= 0)
    {
        r.error = "Normal speech take is too short - need at least 1 second.";
        return r;
    }
    const float pauseFloorDb = percentile (speechFullDb, 0.10f);
    const float sp80Db = percentile (speechFullDb, 0.80f);
    const float snrEstimate = std::max (0.0f, sp80Db - noiseFloorDb);
    const float activeThresh = noiseFloorDb + clampf (0.35f * snrEstimate, 5.0f, 14.0f);
    std::vector<int> activeIdx;
    activeIdx.reserve ((size_t) nFrames);
    for (int f = 0; f < nFrames; ++f)
        if (speechFullDb[(size_t) f] >= activeThresh) activeIdx.push_back (f);
    if (activeIdx.empty())
    {
        std::vector<int> order ((size_t) nFrames);
        std::iota (order.begin(), order.end(), 0);
        std::sort (order.begin(), order.end(), [&] (int a, int b) { return speechFullDb[(size_t) a] > speechFullDb[(size_t) b]; });
        const int take = std::max (1, nFrames * 3 / 10);
        activeIdx.assign (order.begin(), order.begin() + take);
    }

    const float speechLevelDb = powerMeanDb (speechFullDb, activeIdx);
    r.pauseFloorDb = pauseFloorDb;
    r.speechLevelDb = speechLevelDb;
    r.snrDb = std::max (0.0f, speechLevelDb - noiseFloorDb);
    r.speechTake.levelDb = speechLevelDb;
    r.speechTake.noiseFloorDb = pauseFloorDb;
    {
        std::vector<float> activeDb;
        activeDb.reserve (activeIdx.size());
        for (int i : activeIdx) activeDb.push_back (speechFullDb[(size_t) i]);
        r.dynamicSpreadDb = percentile (activeDb, 0.95f) - percentile (activeDb, 0.15f);
    }

    // ---- speech take STFT: LTAS (active frames only) + sibilance ----
    juce::dsp::FFT fft (10);
    constexpr int N = 1024, HOP = 256, NB = 513;
    std::array<float, N> window {};
    for (int i = 0; i < N; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) N);
    std::array<float, 2 * N> fftBuf {};
    std::array<double, NB> speechAccum {};
    int speechCountFrames = 0;
    std::vector<float> sibRatios;
    for (int s = 0; s + N <= speechCount; s += HOP)
    {
        double sq = 0.0;
        for (int i = 0; i < N; ++i) { const float v = speechSig.x[(size_t) (s + i)]; sq += (double) v * v; }
        const float frDb = (float) (10.0 * std::log10 (sq / (double) N + 1.0e-12));
        if (frDb < activeThresh) continue;
        fftBuf.fill (0.0f);
        for (int i = 0; i < N; ++i) fftBuf[(size_t) i] = speechSig.x[(size_t) (s + i)] * window[(size_t) i];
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
            speechAccum[(size_t) k] += p;
        }
        ++speechCountFrames;
        sibRatios.push_back ((float) (10.0 * std::log10 (high / (total + 1.0e-20) + 1.0e-9)));
    }
    if (speechCountFrames < 1)
    {
        // Extremely quiet / gated speech: fall back to every frame above the noise floor.
        for (int s = 0; s + N <= speechCount; s += HOP)
        {
            double sq = 0.0;
            for (int i = 0; i < N; ++i) { const float v = speechSig.x[(size_t) (s + i)]; sq += (double) v * v; }
            const float frDb = (float) (10.0 * std::log10 (sq / (double) N + 1.0e-12));
            if (frDb < noiseFloorDb + 6.0f) continue;
            fftBuf.fill (0.0f);
            for (int i = 0; i < N; ++i) fftBuf[(size_t) i] = speechSig.x[(size_t) (s + i)] * window[(size_t) i];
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
                speechAccum[(size_t) k] += p;
            }
            ++speechCountFrames;
            sibRatios.push_back ((float) (10.0 * std::log10 (high / (total + 1.0e-20) + 1.0e-9)));
        }
    }
    if (speechCountFrames < 1) speechCountFrames = 1;
    std::array<double, NB> speechPsd {};
    for (int k = 0; k < NB; ++k) speechPsd[(size_t) k] = speechAccum[(size_t) k] / (double) speechCountFrames;

    // ---- 25-band LTAS deviation against the TurdPolish voice target ----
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
    double offsetSum = 0.0; int offsetN = 0;
    for (int i = 0; i < kNumBands; ++i)
        if (kTarget[i].f >= 500.0f && kTarget[i].f <= 1000.0f)
        {
            offsetSum += (double) (bandDb[(size_t) i] - kTarget[i].db);
            ++offsetN;
        }
    const float offset = (float) (offsetSum / std::max (1, offsetN));
    std::array<float, kNumBands> dev {};
    for (int i = 0; i < kNumBands; ++i) dev[(size_t) i] = bandDb[(size_t) i] - offset - kTarget[i].db;
    std::array<float, kNumBands> devS = dev;
    for (int i = 1; i < kNumBands - 1; ++i)
        devS[(size_t) i] = 0.25f * dev[(size_t) (i - 1)] + 0.5f * dev[(size_t) i] + 0.25f * dev[(size_t) (i + 1)];

    AutoValues av;
    const float trim = clampf (-18.0f - speechLevelDb, -18.0f, 24.0f);
    av.inputGainDb = trim;

    // ---- gate: noise-take floor + click envelope vs softest speech ----
    std::vector<float> activeSpeechBand;
    activeSpeechBand.reserve (activeIdx.size());
    for (int f : activeIdx) activeSpeechBand.push_back (speechSpeechDb[(size_t) f]);
    const float softSpeechGate = percentile (activeSpeechBand, 0.15f);
    const float medianSpeechGate = percentile (activeSpeechBand, 0.50f);
    const float gateSnr = std::max (0.0f, medianSpeechGate - noiseSpeechFloorDb);
    float gateThrRaw = noiseSpeechFloorDb + clampf (0.45f * gateSnr, 6.0f, 18.0f);
    gateThrRaw = std::min (gateThrRaw, softSpeechGate - 3.0f);
    gateThrRaw = std::max (gateThrRaw, noiseSpeechFloorDb + 2.5f);
    bool clickAboveSpeech = false;
    if (r.noiseTake.clickCount > 0)
    {
        const float clickGate = noiseClickPeakDb + 3.0f;
        const float maxSafeGate = std::max (softSpeechGate - 3.0f, medianSpeechGate - 3.0f);
        // Never discard click rejection just because mechanical keys exceed the softest 15%
        // of speech frames: raise the gate up to clear the clicks, capped below median speech.
        gateThrRaw = std::max (gateThrRaw, std::min (clickGate, maxSafeGate));
        gateThrRaw = std::max (gateThrRaw, noiseSpeechFloorDb + 2.5f);
        if (clickGate > maxSafeGate)
            clickAboveSpeech = true;
    }
    av.gateEnabled = true;
    av.gateThresholdDb = clampf (gateThrRaw + trim, -75.0f, -3.0f);
    av.gateCloseOffsetDb = clampf (0.15f * gateSnr + 2.0f, 3.0f, 8.0f);
    av.gateRangeDb = clampf (0.75f * gateSnr, 12.0f, 60.0f);
    av.gateAttackMs = 15.0f;
    av.gateHoldMs = 120.0f;
    av.gateReleaseMs = 180.0f;
    av.gateLookaheadMs = 20.0f;
    av.gateScFreq = 100.0f;

    // ---- denoiser ----
    av.nrEnabled = haveNoiseProfile && r.snrDb < 38.0f;
    av.nrStrength = clampf ((35.0f - r.snrDb) / 35.0f, 0.15f, 0.9f);

    // ---- de-esser ----
    {
        const float sibP95 = sibRatios.empty() ? -40.0f : percentile (sibRatios, 0.95f);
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

    // ---- EQ (speech-take LTAS; P/B plosive weight sits in the low bands, K bursts in 1.6-5 kHz) ----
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

    // ---- dynamics ----
    const float speechAfterTrim = speechLevelDb + trim;
    av.limiterCeilingDb = -1.0f;
    av.compEnabled = true;
    av.compKneeDb = 6.0f;
    av.compReleaseMs = 150.0f;
    bool loudRejectedSoft = false;
    if (haveLoudInput)
    {
        // Loud take level: power mean of frames clearly above the room floor.
        std::vector<float> loudFullDb, loudSpeechDb;
        computeFrames (loudSig.x, sr, loudFullDb, loudSpeechDb);
        std::vector<int> loudActive;
        for (int f = 0; f < (int) loudFullDb.size(); ++f)
            if (loudFullDb[(size_t) f] >= noiseFloorDb + 10.0f) loudActive.push_back (f);
        if (loudActive.empty())
        {
            loudActive.resize (loudFullDb.size());
            std::iota (loudActive.begin(), loudActive.end(), 0);
        }
        r.loudTake.levelDb = powerMeanDb (loudFullDb, loudActive);

        struct DynChoice
        {
            float thresholdDb = -22.0f, ratio = 2.5f, attackMs = 10.0f, makeupDb = 0.0f;
            float speechGrDb = 0.0f, speechOutPeakDb = -120.0f, speechOutRmsDb = -120.0f, limiterGrDb = 0.0f;
            float cost = 1.0e30f;
        } best;
        const float ceilingDb = av.limiterCeilingDb;
        auto sq = [] (float v) { return v * v; };
        static const float kRatios[]  { 2.0f, 2.5f, 3.0f, 3.5f, 4.0f };
        static const float kOffsets[] { -2.0f, -4.0f, -6.0f, -8.0f, -10.0f };
        static const float kAttacks[] { 10.0f, 20.0f };
        for (float ratio : kRatios)
            for (float off : kOffsets)
                for (float attack : kAttacks)
                {
                    const float thr = clampf (speechAfterTrim + off, -50.0f, -6.0f);
                    const auto sp0 = runCompressor (speechSig.x, sr, trim, activeThresh, thr, ratio, attack, 150.0f, 0.0f, 6.0f, false);
                    const auto loud0 = runCompressor (loudSig.x, sr, trim, noiseFloorDb + 10.0f, thr, ratio, attack, 150.0f, 0.0f, 6.0f, true);
                    // Makeup: aim for the limiter to shave ~2.5 dB off the loud take, without
                    // pushing normal-speech peaks into the limiter (keep 1 dB headroom below ceiling).
                    const float makeupForLoud = ceilingDb + 2.5f - loud0.outPeakDb;
                    const float makeupSpeechCap = ceilingDb - 1.0f - sp0.outPeakDb;
                    const float makeup = clampf (std::min (makeupForLoud, makeupSpeechCap), 0.0f, 24.0f);
                    std::vector<float> loudOut = loud0.out;
                    const float makeupLin = dbToGain (makeup);
                    for (float& v : loudOut) v *= makeupLin;
                    const auto lim = runLimiterPeak (loudOut, sr, ceilingDb);
                    const float spOutPeak = sp0.outPeakDb + makeup;
                    const float spOutRms = sp0.outRmsDb + makeup;
                    const float gr = sp0.meanActiveGrDb;
                    float cost = 0.0f;
                    cost += 0.30f * sq (gr - 2.5f) + 3.0f * sq (std::max (0.0f, gr - 3.2f)) + 3.0f * sq (std::max (0.0f, 1.8f - gr));
                    cost += 0.35f * sq (lim.reductionDb - 2.5f) + 3.0f * sq (std::max (0.0f, lim.reductionDb - 3.4f))
                          + 3.0f * sq (std::max (0.0f, 1.6f - lim.reductionDb));
                    cost += 2.0f * sq (std::max (0.0f, spOutPeak - (ceilingDb - 1.0f)));
                    cost += 0.08f * sq (spOutRms - (-18.0f));
                    if (cost < best.cost)
                    {
                        best.thresholdDb = thr; best.ratio = ratio; best.attackMs = attack;
                        best.makeupDb = makeup; best.speechGrDb = gr;
                        best.speechOutPeakDb = spOutPeak; best.speechOutRmsDb = spOutRms;
                        best.limiterGrDb = lim.reductionDb; best.cost = cost;
                    }
                }
        av.compThresholdDb = best.thresholdDb;
        av.compRatio = best.ratio;
        av.compAttackMs = best.attackMs;
        av.compMakeupDb = best.makeupDb;
        r.usedLoudTake = true;
        r.normalSpeechGrDb = best.speechGrDb;
        r.loudLimiterGrDb = best.limiterGrDb;
        (void) loudRejectedSoft;
    }
    else
    {
        // Loud take skipped: legacy speech-spread heuristic.
        av.compThresholdDb = clampf (speechAfterTrim - 4.0f, -50.0f, -6.0f);
        const float spread = r.dynamicSpreadDb;
        av.compRatio = spread < 5.0f ? 1.8f : spread < 9.0f ? 2.2f : spread < 13.0f ? 2.8f : spread < 18.0f ? 3.5f : 4.2f;
        av.compAttackMs = 20.0f;
        double wSum = 0.0, grSum = 0.0;
        for (int f : activeIdx)
        {
            const float level = speechFullDb[(size_t) f] + trim;
            const float over = level - av.compThresholdDb;
            const float gr = over > 0.0f ? (1.0f - 1.0f / av.compRatio) * over : 0.0f;
            const double w = std::pow (10.0, (double) level * 0.1);
            wSum += w; grSum += w * gr;
        }
        av.compMakeupDb = clampf ((float) (grSum / std::max (1.0e-9, wSum)), 0.0f, 18.0f);
    }
    if (r.noiseTake.clickCount > 0)
    {
        // Threshold keeps clicks from opening the gate. Range also has to suppress the
        // clicks that pass through its closed gain, even after input trim and makeup.
        constexpr float closedClickPeakTargetDb = -70.0f;
        const float estimatedClickPeakDb = r.noiseTake.peakDb + trim + av.compMakeupDb;
        av.gateRangeDb = std::max (av.gateRangeDb,
                                  clampf (estimatedClickPeakDb - closedClickPeakTargetDb, 0.0f, 60.0f));
    }
    r.values = av;

    // ---- notes ----
    {
        char buf[320];
        std::snprintf (buf, sizeof (buf), "Noise take %.1f s: floor %.1f dBFS, %d click%s, loudest 10 ms %.1f dBFS",
                       r.noiseTake.durationSec, r.noiseFloorDb, r.noiseTake.clickCount,
                       r.noiseTake.clickCount == 1 ? "" : "s", r.noiseTake.clickPeakDb);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "Speech take %.1f s: active speech %.1f dBFS, peak %.1f dBFS, pauses %.1f dBFS | SNR %.1f dB",
                       r.speechTake.durationSec, r.speechLevelDb, r.speechTake.peakDb, r.pauseFloorDb, r.snrDb);
        r.notes.emplace_back (buf);
        std::snprintf (buf, sizeof (buf), "Input trim %+.1f dB | gate threshold %.1f dBFS | gate range %.1f dB",
                       av.inputGainDb, av.gateThresholdDb, av.gateRangeDb);
        r.notes.emplace_back (buf);
        if (r.usedLoudTake)
        {
            std::snprintf (buf, sizeof (buf), "Loud take %.1f s: %.1f dBFS, peak %.1f dBFS | comp %.1f:1 @ %.1f dBFS, attack %.0f ms, makeup %+.1f dB | speech GR %.1f dB, loud limiter GR %.1f dB",
                           r.loudTake.durationSec, r.loudTake.levelDb, r.loudTake.peakDb,
                           av.compRatio, av.compThresholdDb, av.compAttackMs, av.compMakeupDb,
                           r.normalSpeechGrDb, r.loudLimiterGrDb);
        }
        else
        {
            std::snprintf (buf, sizeof (buf), "Loud take skipped - comp %.1f:1 @ %.1f dBFS, makeup %+.1f dB from speech spread %.1f dB",
                           av.compRatio, av.compThresholdDb, av.compMakeupDb, r.dynamicSpreadDb);
        }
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
    if (haveLoudInput && loudSig.clipped)
        r.notes.emplace_back ("Loud take hit 0 dBFS - compressor and limiter fitted for max headroom without changing Steps 1-2.");
    if (speechSig.clipped)
        r.notes.emplace_back ("WARNING: speech take peaked near 0 dBFS - clipping is not recoverable; lower interface gain.");
    if (noiseSig.clipped)
        r.notes.emplace_back ("WARNING: noise take peaked near 0 dBFS - check the interface gain.");
    if (! haveNoiseProfile)
        r.notes.emplace_back ("Noise take too short for a stable noise profile - record at least 2 s of room noise.");
    if (clickAboveSpeech)
        r.notes.emplace_back ("WARNING: noise-take clicks/transients are louder than the softest speech - redo the noise take without touching the mic or keyboard.");
    if (std::abs (pauseFloorDb - noiseFloorDb) > 6.0f)
    {
        char buf[256];
        std::snprintf (buf, sizeof (buf), "WARNING: room noise differs between takes (noise take %.1f dBFS vs speech pauses %.1f dBFS) - keep the mic distance and interface gain unchanged.",
                       noiseFloorDb, pauseFloorDb);
        r.notes.emplace_back (buf);
    }
    if (r.snrDb < 12.0f)
        r.notes.emplace_back ("Low SNR - consider moving closer to the microphone or reducing room noise.");
    if (gateSnr < 6.0f)
        r.notes.emplace_back ("Speech barely rises above noise in the gate band - gate is set gently to avoid chopping words.");
    if (! r.usedLoudTake && r.dynamicSpreadDb > 18.0f)
        r.notes.emplace_back ("Large level swings detected - compressor is doing heavy lifting; record a loud take for a tighter fit or use manual gain.");

    // ---- waveform for the UI: the same concatenated session the processor auditions ----
    const auto session = buildInstructedSession (noise, noiseCount, speech, speechCount,
                                                 haveLoudInput ? loud : nullptr, haveLoudInput ? loudCount : 0, sampleRate);
    buildWaveEnvelope (session, r);
    float sessionPeak = speechSig.rawPeak;
    if (haveLoudInput) sessionPeak = std::max (sessionPeak, loudSig.rawPeak);
    sessionPeak = std::max (sessionPeak, noiseSig.rawPeak);
    r.peakDb = gainToDb (sessionPeak);

    r.valid = true;
    r.hasMeasuredLevels = true;
    return r;
}

} // namespace turdpolish
