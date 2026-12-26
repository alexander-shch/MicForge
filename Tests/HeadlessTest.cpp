#include "Dsp.h"
#include "ModuleOrder.h"
#include "VoiceDynamics.h"
#include "SpeechEffects.h"
#include "VoiceCreative.h"
#include "AudioMeters.h"
#include "Calibration.h"
#include "ReferenceMatch.h"
#include "StandaloneRouting.h"
#include "ReleaseVersion.h"
#include "ReleaseCheck.h"
#include <fstream>
#include <cstdint>

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using namespace turdpolish;

static float sine (double sr, int n, float hz, float amp)
{
    return amp * std::sin (2.0f * juce::MathConstants<float>::pi * hz * (float) n / (float) sr);
}

static int testGate()
{
    const double sr = 48000.0;
    const int total = 48000; // 1 s
    juce::AudioBuffer<float> buf (1, total);
    for (int n = 0; n < total; ++n)
    {
        float v = sine (sr, n, 220.0f, 0.0003f);           // -70 dB room noise
        if (n >= 14400 && n < 28800) v += 0.2f * std::sin (2.0f * juce::MathConstants<float>::pi * 180.0f * (float) n / (float) sr)
                                             + 0.08f * std::sin (2.0f * juce::MathConstants<float>::pi * 540.0f * (float) n / (float) sr);
        buf.setSample (0, n, v);
    }

    SpeechGate gate;
    gate.prepare (sr, 1);
    gate.setParams (-38.0f, 4.0f, 60.0f, 15.0f, 80.0f, 120.0f, 20.0f, 100.0f, true);
    gate.process (buf, total);

    const int lat = gate.getLatencySamples();
    const int onset = 14400 + lat;
    // measure RMS in first 20 ms of arrived speech vs steady-state speech (100 ms after onset)
    auto rms = [&] (int s, int len)
    {
        double sum = 0.0;
        for (int i = s; i < s + len; ++i) sum += (double) buf.getSample (0, i) * buf.getSample (0, i);
        return (float) std::sqrt (sum / len);
    };
    const float first = rms (onset, 480);
    const float steady = rms (onset + 4800, 480);
    const float ratio = first / std::max (steady, 1.0e-9f);
    // check no gain step in the pre-open region: max sample-to-sample delta should stay tiny (noise only)
    float maxPreDelta = 0.0f;
    for (int n = 1; n < onset; ++n)
        maxPreDelta = std::max (maxPreDelta, std::abs (buf.getSample (0, n) - buf.getSample (0, n - 1)));

    std::printf ("GATE: latency=%d first20ms/steady=%.3f (%.2f dB) maxPreDelta=%.6f\n",
                 lat, ratio, 20.0f * std::log10 (std::max (ratio, 1.0e-6f)), maxPreDelta);

    juce::AudioBuffer<float> quiet (1, 512);
    auto fillQuiet = [&]
    {
        for (int n = 0; n < quiet.getNumSamples(); ++n)
            quiet.setSample (0, n, sine (sr, n, 440.0f, 0.001f));
    };
    fillQuiet();
    gate.setParams (-38.0f, 4.0f, 20.0f, 2.0f, 0.0f, 2.0f, 0.0f, 100.0f, false);
    gate.process (quiet, quiet.getNumSamples());
    gate.setParams (-38.0f, 4.0f, 20.0f, 2.0f, 0.0f, 2.0f, 0.0f, 100.0f, true);
    fillQuiet();
    gate.process (quiet, quiet.getNumSamples()); // allow the enable transition to settle
    fillQuiet();
    const float quietPeak = quiet.getMagnitude (0, 0, quiet.getNumSamples());
    gate.process (quiet, quiet.getNumSamples());
    const bool closesAfterEnable = gate.getState() == SpeechGate::State::closed
        && std::abs (quiet.getMagnitude (0, 0, quiet.getNumSamples()) / quietPeak - 0.1f) < 1.0e-5f;

    juce::AudioBuffer<float> burst (1, 9600);
    burst.clear();
    for (int n = 0; n < 320; ++n)
        burst.setSample (0, n, sine (sr, n, 440.0f, 0.4f));
    gate.process (burst, burst.getNumSamples());
    const bool catchesBriefOpening = gate.getBlockDetectorPeakDb() > -38.0f
        && gate.getEnvelopeDb() < -42.0f && gate.getState() == SpeechGate::State::closed;
    std::printf ("GATE diagnostics: attenuates after re-enable=%d captures brief opening=%d\n",
                 (int) closesAfterEnable, (int) catchesBriefOpening);
    return (lat == 960 && ratio > 0.85f && maxPreDelta < 0.01f && closesAfterEnable && catchesBriefOpening) ? 0 : 1;
}

static int testGateRejectsShortClicksBelowThreshold()
{
    constexpr double sr = 48000.0;
    constexpr float threshold = -23.0f;
    constexpr float range = 57.5f;
    juce::AudioBuffer<float> input (1, 9600);
    input.clear();
    for (const int start : { 960, 2400, 3840, 5280, 6720 })
        for (int n = 0; n < 24; ++n)
            input.setSample (0, start + n, sine (sr, n, 3600.0f, 0.45f * std::exp (-0.22f * (float) n)));

    SpeechGate gate;
    gate.prepare (sr, 1);
    gate.setParams (threshold, 4.0f, range, 15.0f, 120.0f, 180.0f, 20.0f, 100.0f, true);
    juce::AudioBuffer<float> output;
    output.makeCopyOf (input);
    gate.process (output, output.getNumSamples());

    const float rawPeak = gainToDb (input.getMagnitude (0, 0, input.getNumSamples()));
    const float detectorPeak = gate.getBlockDetectorPeakDb();
    const float outputPeak = gainToDb (output.getMagnitude (0, 0, output.getNumSamples()));
    std::printf ("GATE clicks: input %.1f dBFS, detector %.1f dBFS, output %.1f dBFS at threshold %.1f dBFS\n",
                 rawPeak, detectorPeak, outputPeak, threshold);
    return rawPeak > threshold && detectorPeak < threshold && gate.getState() == SpeechGate::State::closed
        && std::abs (outputPeak - rawPeak + range) < 0.1f ? 0 : 1;
}

static int testGateFirstInDefaultOrder()
{
    bool first = true;
    for (int legacyOrder = 0; legacyOrder < 6; ++legacyOrder)
    {
        const auto order = resolveModuleOrder (defaultModulePositions, legacyOrder);
        const auto previous = resolveModuleOrder (previousDefaultModulePositions, legacyOrder);
        first = first && order.front() == (int) Module::gate && previous.front() == (int) Module::gate;
    }
    std::printf ("GATE default and legacy order: %s\n", first ? "first" : "FAILED");
    return first ? 0 : 1;
}

static int testGateStereoAndTransitions()
{
    constexpr double sr = 48000.0;
    constexpr int samples = 24000;
    juce::AudioBuffer<float> mono (1, samples), stereo (2, samples);
    for (int n = 0; n < samples; ++n)
    {
        const float x = sine (sr, n, 440.0f, n >= 4800 && n < 14400 ? 0.3f : 0.0003f);
        mono.setSample (0, n, x);
        stereo.setSample (0, n, x);
        stereo.setSample (1, n, -x);
    }
    SpeechGate a, b;
    a.prepare (sr, 1); b.prepare (sr, 2);
    a.setParams (-38, 4, 40, 15, 80, 120, 20, 100, true);
    b.setParams (-38, 4, 40, 15, 80, 120, 20, 100, true);
    a.process (mono, samples); b.process (stereo, samples);
    float error = 0;
    for (int n = 0; n < samples; ++n)
    {
        error = std::max (error, std::abs (mono.getSample (0, n) - stereo.getSample (0, n)));
        error = std::max (error, std::abs (mono.getSample (0, n) + stereo.getSample (1, n)));
    }
    const bool speechPassed = mono.getMagnitude (0, 8000, 3000) > 0.29f;

    SpeechGate toggle;
    toggle.prepare (sr, 1);
    toggle.setParams (-38, 4, 40, 15, 80, 120, 0, 100, true);
    juce::AudioBuffer<float> quiet (1, 512);
    quiet.clear(); toggle.process (quiet, 512);
    const float closed = toggle.getCurrentGain();
    toggle.setParams (-38, 4, 40, 15, 80, 120, 0, 100, false);
    toggle.process (quiet, 1);
    const float firstBypass = toggle.getCurrentGain();
    for (int i = 0; i < 5; ++i)
    {
        toggle.setParams (-38, 4, 40, 15, 80, 120, 0, 100, false);
        toggle.process (quiet, 512);
    }
    const float bypass = toggle.getCurrentGain();
    toggle.setParams (-38, 4, 40, 15, 80, 120, 0, 100, true);
    toggle.process (quiet, 1);
    const float firstEnable = toggle.getCurrentGain();
    for (int i = 0; i < 5; ++i)
    {
        toggle.setParams (-38, 4, 40, 15, 80, 120, 0, 100, true);
        toggle.process (quiet, 512);
    }
    const bool ok = error < 1.0e-6f && speechPassed && closed < 0.011f
        && firstBypass < 0.02f && bypass == 1.0f && firstEnable > 0.99f
        && toggle.getCurrentGain() < 0.011f;
    std::printf ("GATE stereo/toggle: error=%.8f closed=%.4f bypass first=%.4f enabled first=%.4f %s\n",
                 error, closed, firstBypass, firstEnable, ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}

static int testGateLinkedCompressorRelease()
{
    constexpr double sr = 48000.0;
    constexpr int phraseEnd = 24000;
    constexpr int total = 57600;
    constexpr int latency = 960 + SpectralDenoiser::fftSize - 1;
    const auto render = [=] (int blockSize, bool gateEnabled, bool linkEnabled)
    {
        SpeechGate gate;
        gate.prepare (sr, 1);
        gate.setParams (-33.0f, 4.0f, 48.0f, 10.0f, 120.0f, 180.0f, 20.0f, 100.0f, gateEnabled);
        GateReleaseLink link;
        link.prepare (blockSize);
        SpectralDenoiser denoiser;
        denoiser.prepare (sr);
        denoiser.setParams (false, 0.0f);
        Compressor compressor;
        compressor.prepare (sr);
        compressor.setParams (true, -28.0f, 4.0f, 4.0f, 70.0f, 10.0f, 0.0f);

        std::vector<float> output (total);
        juce::AudioBuffer<float> block (1, blockSize);
        for (int offset = 0; offset < total; offset += blockSize)
        {
            const int count = std::min (blockSize, total - offset);
            for (int n = 0; n < count; ++n)
            {
                const int i = offset + n;
                const float room = sine (sr, i, 2300.0f, 0.003f);
                const float speech = i >= 4800 && i < phraseEnd ? sine (sr, i, 330.0f, 0.42f) : 0.0f;
                block.setSample (0, n, speech + room);
            }
            const auto* closing = link.processGate (gate, block, count, gateEnabled && linkEnabled);
            denoiser.process (block, count);
            compressor.process (block, count, nullptr, closing);
            std::copy_n (block.getReadPointer (0), count, output.begin() + offset);
        }
        return output;
    };

    const auto regular = render (512, true, false);
    const auto linked = render (512, true, true);
    const auto uneven = render (173, true, true);
    const auto tailRms = [=] (const std::vector<float>& audio, int offset)
    {
        constexpr int length = 1680;
        double energy = 0.0;
        for (int n = offset; n < offset + length; ++n)
            energy += audio[(size_t) n] * audio[(size_t) n];
        return (float) std::sqrt (energy / length);
    };
    const int tail = phraseEnd + latency + 3600;
    const float tailDifferenceDb = gainToDb (tailRms (linked, tail)) - gainToDb (tailRms (regular, tail));
    const int closed = phraseEnd + latency + 26400;
    const float closedDifferenceDb = gainToDb (tailRms (linked, closed)) - gainToDb (tailRms (regular, closed));
    const bool speechUnchanged = std::equal (linked.begin(), linked.begin() + phraseEnd + latency, regular.begin());
    const bool sameAtOtherBlockSize = std::equal (linked.begin(), linked.end(), uneven.begin(),
        [] (float a, float b) { return std::abs (a - b) < 1.0e-6f; });
    const bool bypassUnchanged = render (512, false, true) == render (512, false, false);

    std::printf ("GATE/COMP release: pause %.2f dB, after close %.2f dB, speech=%d block parity=%d bypass=%d\n",
                 tailDifferenceDb, closedDifferenceDb, (int) speechUnchanged,
                 (int) sameAtOtherBlockSize, (int) bypassUnchanged);
    return tailDifferenceDb < -1.0f && std::abs (closedDifferenceDb) < 0.15f
        && speechUnchanged && sameAtOtherBlockSize && bypassUnchanged ? 0 : 1;
}

static int testDenoiseReconstruction()
{
    const double sr = 48000.0;
    const int total = 48000;
    juce::AudioBuffer<float> in (1, total), out (1, total);
    for (int n = 0; n < total; ++n) in.setSample (0, n, sine (sr, n, 440.0f, 0.5f));
    out.makeCopyOf (in);

    SpectralDenoiser den;
    den.prepare (sr);
    den.setParams (false, 0.5f);
    den.process (out, total);

    const int lat = den.getLatencySamples();
    double err = 0.0, sig = 0.0, cross = 0.0;
    for (int n = 10000; n < total - 100; ++n)
    {
        const double ref = in.getSample (0, n - lat);
        const double y = out.getSample (0, n);
        err += (ref - y) * (ref - y);
        sig += ref * ref;
        cross += ref * y;
    }
    const float errDb = 10.0f * (float) std::log10 (err / std::max (sig, 1.0e-12));
    const double gain = cross / std::max (sig, 1.0e-12);
    double resid = 0.0;
    for (int n = 10000; n < total - 100; ++n)
    {
        const double ref = in.getSample (0, n - lat);
        const double d = out.getSample (0, n) - gain * ref;
        resid += d * d;
    }
    std::printf ("DENOISE reconstruct: latency=%d error=%.1f dB\n", lat, errDb);
    return errDb < -40.0f ? 0 : 1;
}

static int testStereoDenoise()
{
    constexpr int total = 16000;
    juce::AudioBuffer<float> buffer (2, total);
    for (int n = 0; n < total; ++n)
    {
        const float x = sine (48000.0, n, 440.0f, 0.4f);
        buffer.setSample (0, n, x);
        buffer.setSample (1, n, -x);
    }
    SpectralDenoiser den;
    den.prepare (48000.0);
    den.setParams (false, 0.5f);
    den.process (buffer, total);
    double error = 0.0, energy = 0.0;
    for (int n = 5000; n < total; ++n)
    {
        const float l = buffer.getSample (0, n);
        const float r = buffer.getSample (1, n);
        error += (double) (l + r) * (l + r);
        energy += (double) l * l;
    }
    std::printf ("DENOISE stereo: energy=%.2f phase error=%.8f\n", energy, error);
    return energy > 100.0 && error < 1.0e-6 ? 0 : 1;
}

static int testReferenceMatch()
{
    constexpr int n = 48000 * 2;
    std::vector<float> source (n), target (n);
    for (int i = 0; i < n; ++i)
    {
        source[i] = sine (48000, i, 220, .12f) + sine (48000, i, 1500, .06f)
                    + sine (48000, i, 6000, .025f);
        target[i] = sine (48000, i, 220, .06f) + sine (48000, i, 1500, .09f)
                    + sine (48000, i, 6000, .025f);
    }
    const auto r = reference::match (source, target, 48000);
    std::printf ("REFERENCE fit: %.2f -> %.2f dB\n", r.beforeError, r.afterError);
    return std::isfinite (r.afterError) && r.afterError < r.beforeError
           && r.deessReduction >= 1 && r.deessReduction <= 5 ? 0 : 1;
}

static std::vector<float> readFixture (const char* name)
{
    std::ifstream f (std::string ("Tests/fixtures/reference/") + name + ".wav", std::ios::binary);
    char header[44];
    if (! f.read (header, 44)) return {};
    std::vector<float> out;
    std::int16_t sample;
    while (f.read (reinterpret_cast<char*> (&sample), sizeof (sample))) out.push_back (sample / 32768.0f);
    return out;
}

static int testReferenceFixtures()
{
    int failures = 0;
    for (auto name : { "clean", "game_bed", "compressed", "sibilant" })
    {
        auto source = readFixture ((std::string (name) + "_source").c_str());
        auto target = readFixture ((std::string (name) + "_reference").c_str());
        if (source.empty() || target.empty()) { ++failures; continue; }
        auto quality = reference::checkAudio (target, 24000);
        auto a = reference::match (source, target, 24000);
        auto b = reference::match (source, target, 24000);
        bool ok = quality.valid && a.freq == b.freq && a.q == b.q && a.gain == b.gain
            && a.threshold == b.threshold && a.ratio == b.ratio && a.makeup == b.makeup
            && a.afterError <= a.beforeError + .001f && a.makeup <= 6 && a.ratio <= 4
            && a.peakCompReduction <= 8.01f && a.peakDeessReduction <= 5.01f
            && std::isfinite (a.outputLufs) && std::isfinite (a.outputCrest)
            && std::abs (a.outputLufs - a.targetLufs) < 18
            && std::abs (a.outputCrest - a.targetCrest) < 20;
        if (std::string (name) == "game_bed" || std::string (name) == "compressed") ok = ok && quality.lowConfidence;
        for (float gain : a.gain) ok = ok && std::abs (gain) <= 4.5001f;
        juce::String warning;
        ReferenceSettings restored;
        ok = ok && referenceProfile::fromJson (referenceProfile::toJson (a), restored, warning)
             && warning.isEmpty() && restored.gain == a.gain;
        std::printf ("FIXTURE %s: %s LUFS %.1f/%.1f crest %.1f/%.1f confidence=%d\n",
                     name, ok ? "ok" : "FAIL", a.outputLufs, a.targetLufs,
                     a.outputCrest, a.targetCrest, quality.lowConfidence ? 0 : 1);
        if (! ok) ++failures;
    }
    ReferenceSettings r; juce::String warning;
    if (referenceProfile::fromJson ("{bad", r, warning)) ++failures;
    if (! referenceProfile::fromJson ("{\"version\":1,\"gain\":[999,null]}", r, warning)
        || warning.isEmpty() || r.gain[0] != 12.0f) ++failures;
    std::vector<float> bad (24000, 0);
    if (reference::checkAudio (bad, 24000).valid) ++failures;
    std::fill (bad.begin(), bad.end(), 1.0f);
    if (reference::checkAudio (bad, 24000).valid) ++failures;
    std::fill (bad.begin(), bad.end(), .1f);
    if (reference::checkAudio (bad, 24000).valid) ++failures;
    if (referenceProfile::fromJson ("{\"version\":99}", r, warning)) ++failures;
    std::fill (bad.begin(), bad.end(), std::numeric_limits<float>::quiet_NaN());
    if (reference::checkAudio (bad, 24000).valid) ++failures;
    return failures;
}

static int testLimiter()
{
    const double sr = 48000.0;
    const int total = 24000;
    juce::AudioBuffer<float> buf (1, total);
    for (int n = 0; n < total; ++n) buf.setSample (0, n, sine (sr, n, 200.0f, 1.0f));

    Limiter lim;
    lim.prepare (sr, 1);
    lim.setParams (true, -6.0f);
    lim.process (buf, total);
    float peak = 0.0f;
    for (int n = 0; n < total; ++n) peak = std::max (peak, std::abs (buf.getSample (0, n)));
    const float ceilLin = dbToGain (-6.0f);
    std::printf ("LIMITER: peak=%.4f (%.2f dB) ceiling=%.4f (%.2f dB)\n", peak, gainToDb (peak), ceilLin, -6.0f);
    return peak <= ceilLin * 1.001f ? 0 : 1;
}

static int testExtraEqBands()
{
    auto level = [] (float hz, int band)
    {
        constexpr int count = 48000;
        juce::AudioBuffer<float> audio (1, count);
        for (int i = 0; i < count; ++i) audio.setSample (0, i, sine (48000, i, hz, .1f));
        AutoEq eq;
        eq.prepare (48000, 1);
        AutoEq::Settings settings;
        settings.hpfHz = 20;
        if (band >= 0)
        {
            settings.extra.enabled[band] = true;
            settings.extra.gain[band] = 8;
        }
        eq.process (audio, count, settings);
        double energy = 0;
        for (int i = 4000; i < count; ++i) energy += (double) audio.getSample (0, i) * audio.getSample (0, i);
        return 10 * std::log10 (energy / (count - 4000));
    };
    const double mid = level (850, 0) - level (850, -1);
    const double air = level (16000, 1) - level (16000, -1);
    const double shelfLow = level (1000, 1) - level (1000, -1);
    std::printf ("EXTRA EQ: mid=%.2f dB shelf high=%.2f dB low=%.2f dB\n", mid, air, shelfLow);
    return mid > 7 && air > 5 && std::abs (shelfLow) < 1 ? 0 : 1;
}

static std::vector<float> makeSyntheticSpeech (double sr)
{
    const int total = (int) (8.0 * sr);
    std::vector<float> x ((size_t) total, 0.0f);
    // noise floor around -58 dBFS RMS
    uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
    for (int n = 0; n < total; ++n)
    {
        const float noise = rnd() * 0.0012f;
        // bursts: (start, end) in seconds
        static const float bursts[][2] = {
            {1.0f, 1.9f}, {2.2f, 2.9f}, {3.5f, 4.6f}, {5.0f, 5.6f}, {6.0f, 7.0f}
        };
        float v = 0.0f;
        const double t = (double) n / sr;
        int bi = 0;
        for (auto& b : bursts)
        {
            if (t >= b[0] && t < b[1])
            {
                const float tt = (float) (t - b[0]);
                const float env = std::min (1.0f, tt * 60.0f) * std::min (1.0f, (b[1] - b[0] - tt) * 40.0f);
                // glottal-ish harmonic stack around 140 Hz + formants
                float s = 0.0f;
                for (int h = 1; h <= 24; ++h)
                {
                    const float f = 140.0f * (float) h;
                    float amp = 1.0f / (float) h;
                    if (f > 250.0f && f < 800.0f) amp *= 1.6f;
                    if (f > 1800.0f && f < 3200.0f) amp *= 1.4f;
                    if (f > 5000.0f) amp *= 0.35f;
                    s += amp * std::sin (2.0f * juce::MathConstants<float>::pi * f * (float) t + (float) h * 0.7f);
                }
                // sibilant burst at the end of some phrases
                if ((bi == 0 || bi == 2) && tt > (b[1] - b[0] - 0.12f))
                    s += 1.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 6800.0f * (float) t);
                const float level = (bi == 3) ? 0.35f : (0.16f + 0.05f * std::sin (2.0f * juce::MathConstants<float>::pi * 2.0f * (float) t));
                v = s * level * env;
                ++bi;
            }
        }
        // slow level variation
        x[(size_t) n] = noise + v;
    }
    return x;
}

static int testCalibration()
{
    const double sr = 48000.0;
    auto x = makeSyntheticSpeech (sr);
    auto r = analyzeCalibration (x.data(), (int) x.size(), sr);
    std::printf ("CALIBRATION valid=%d err=%s\n", r.valid ? 1 : 0, r.error.c_str());
    if (! r.valid) return 1;
    std::printf ("  noise=%.1f speech=%.1f snr=%.1f peak=%.1f spread=%.1f sib=%.1f\n",
                 r.noiseFloorDb, r.speechLevelDb, r.snrDb, r.peakDb, r.dynamicSpreadDb, r.sibilanceRatioDb);
    for (auto& n : r.notes) std::printf ("  - %s\n", n.c_str());
    const auto& v = r.values;
    const bool sane = v.gateThresholdDb > -75.0f && v.gateThresholdDb < -5.0f
                   && v.gateLookaheadMs >= v.gateAttackMs
                   && v.compRatio >= 1.0f && v.compMakeupDb >= 0.0f
                   && v.hpfHz >= 60.0f && v.hpfHz <= 140.0f;
    return sane ? 0 : 1;
}

static int testGuidedCalibration()
{
    const double sr = 48000.0;
    int failures = 0;
    auto check = [&] (bool ok, const char* what)
    {
        if (! ok) { std::printf ("  GUIDED FAIL: %s\n", what); ++failures; }
    };

    // Target / minimum lengths: noise 4 s, loud 5 s, speech follows the 5..15 s parameter.
    check (std::abs (calibrationTakeTargetSeconds (CalibrationTake::noise, 8.0f) - 4.0f) < 1e-4f, "noise target 4 s");
    check (std::abs (calibrationTakeTargetSeconds (CalibrationTake::loud, 8.0f) - 5.0f) < 1e-4f, "loud target 5 s");
    check (std::abs (calibrationTakeTargetSeconds (CalibrationTake::speech, 8.0f) - 8.0f) < 1e-4f, "speech target 8 s");
    check (std::abs (calibrationTakeTargetSeconds (CalibrationTake::speech, 2.0f) - 5.0f) < 1e-4f, "speech target min 5 s");
    check (std::abs (calibrationTakeTargetSeconds (CalibrationTake::speech, 30.0f) - 15.0f) < 1e-4f, "speech target max 15 s");
    check (std::abs (calibrationTakeMinimumSeconds (CalibrationTake::noise) - 1.0f) < 1e-4f, "noise min 1 s");
    check (std::abs (calibrationTakeMinimumSeconds (CalibrationTake::speech) - 1.0f) < 1e-4f, "speech min 1 s");
    check (std::abs (calibrationTakeMinimumSeconds (CalibrationTake::loud) - 0.5f) < 1e-4f, "loud min 0.5 s");

    // Room noise take: deterministic noise around -60 dBFS with DC offset and two clicks.
    auto makeNoise = [&] (double seconds, uint32_t seed, bool clicks, float amp)
    {
        const int total = (int) (seconds * sr);
        std::vector<float> x ((size_t) total, 0.0f);
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
        for (int n = 0; n < total; ++n) x[(size_t) n] = 0.004f + rnd() * amp;
        if (clicks)
        {
            for (double at : { 1.2, 2.9 })
            {
                const int c = (int) (at * sr);
                for (int i = 0; i < (int) (0.002 * sr) && c + i < total; ++i)
                    x[(size_t) (c + i)] += 0.05f * std::exp (-(float) i / (0.0005f * (float) sr))
                                            * std::sin (2.0f * 3.14159265f * 2500.0f * (float) i / (float) sr);
            }
        }
        return x;
    };
    const auto noise = makeNoise (4.0, 1234u, true, 0.002f);
    const auto speech = makeSyntheticSpeech (sr);   // 8 s, noise floor + voiced bursts + sibilance
    // Loud take: louder, denser "shouted" bursts, peak-normalised to 0.85 (not clipped).
    std::vector<float> loud ((size_t) (5.0 * sr), 0.0f);
    {
        uint32_t seed = 555u;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
        float peak = 0.0f;
        for (int n = 0; n < (int) loud.size(); ++n)
        {
            const double t = (double) n / sr;
            const float phase = (float) std::fmod (t, 0.7) / 0.7f;
            const float env = std::min (1.0f, phase * 15.0f) * std::min (1.0f, (1.0f - phase) * 12.0f);
            float s = 0.0f;
            for (int h = 1; h <= 18; ++h)
                s += std::sin (2.0f * 3.14159265f * 150.0f * (float) h * (float) t + (float) h) / (float) h;
            float v = s * env * 0.35f + rnd() * 0.0015f;
            loud[(size_t) n] = v;
            peak = std::max (peak, std::abs (v));
        }
        const float g = peak > 1.0e-5f ? 0.85f / peak : 1.0f;
        for (auto& v : loud) v *= g;
    }

    // ---- input validation ----
    {
        auto bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), nullptr, 0, nullptr, 0, sr);
        check (! bad.valid && bad.error.find ("speech") != std::string::npos, "missing speech take rejected");
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) (0.5 * sr), nullptr, 0, sr);
        check (! bad.valid && bad.error.find ("too short") != std::string::npos, "short speech take rejected");
        bad = analyzeInstructedCalibration (nullptr, 0, speech.data(), (int) speech.size(), nullptr, 0, sr);
        check (! bad.valid && bad.error.find ("noise") != std::string::npos, "missing noise take rejected");
        const std::vector<float> silence ((size_t) (4 * sr), 0.0f);
        bad = analyzeInstructedCalibration (silence.data(), (int) silence.size(), speech.data(), (int) speech.size(), nullptr, 0, sr);
        check (! bad.valid && bad.error.find ("No signal") != std::string::npos, "silent noise take rejected");
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), silence.data(), (int) silence.size(), sr);
        check (! bad.valid && bad.error.find ("loud take") != std::string::npos, "silent loud take rejected");
        std::vector<float> clipped = loud;
        clipped[(size_t) (sr * 1.5)] = 0.995f;
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), clipped.data(), (int) clipped.size(), sr);
        check (bad.valid && bad.usedLoudTake && bad.loudTake.clipped, "clipped loud take accepted for dynamics fit");
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), loud.data(), (int) (0.2 * sr), sr);
        check (! bad.valid && bad.error.find ("too short") != std::string::npos, "short loud take rejected");
        auto invalid = noise;
        invalid[100] = std::numeric_limits<float>::quiet_NaN();
        bad = analyzeInstructedCalibration (invalid.data(), (int) invalid.size(), speech.data(), (int) speech.size(), nullptr, 0, sr);
        check (! bad.valid && bad.error.find ("invalid samples") != std::string::npos, "nonfinite noise rejected");
        invalid[100] = std::numeric_limits<float>::infinity();
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), invalid.data(), (int) invalid.size(), nullptr, 0, sr);
        check (! bad.valid, "nonfinite speech rejected");
        bad = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), invalid.data(), (int) invalid.size(), sr);
        check (! bad.valid, "nonfinite loud take rejected");
        check (! analyzeCalibration (invalid.data(), (int) invalid.size(), sr).valid, "legacy nonfinite take rejected");
        check (! analyzeCalibration (noise.data(), (int) noise.size(), 0).valid, "legacy invalid sample rate rejected");
        auto offsetNoise = noise;
        for (auto& sample : offsetNoise) sample += .15f;
        offsetNoise[100] = .99f;
        bad = analyzeInstructedCalibration (offsetNoise.data(), (int) offsetNoise.size(), speech.data(), (int) speech.size(), nullptr, 0, sr);
        check (bad.valid && bad.noiseTake.clipped && bad.noiseTake.peakDb > -.2f,
               "clipping measured before DC removal");
    }

    // ---- without the loud take (skipped): heuristic dynamics fallback ----
    const auto noLoud = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), nullptr, 0, sr);
    std::printf ("GUIDED no-loud: valid=%d noise=%.1f (clicks=%d peak=%.1f) speech=%.1f snr=%.1f spread=%.1f gate=%.1f comp=%.2f:1 @ %.1f mk %.1f\n",
                 noLoud.valid ? 1 : 0, noLoud.noiseFloorDb, noLoud.noiseTake.clickCount, noLoud.noiseTake.clickPeakDb,
                 noLoud.speechLevelDb, noLoud.snrDb, noLoud.dynamicSpreadDb, noLoud.values.gateThresholdDb,
                 noLoud.values.compRatio, noLoud.values.compThresholdDb, noLoud.values.compMakeupDb);
    for (const auto& n : noLoud.notes) std::printf ("  - %s\n", n.c_str());
    check (noLoud.valid, "valid without loud take");
    check (! noLoud.usedLoudTake, "usedLoudTake false when loud skipped");
    check (std::abs (noLoud.noiseTake.durationSec - 4.0f) < 0.01f, "noise take duration 4 s");
    check (std::abs (noLoud.speechTake.durationSec - 8.0f) < 0.01f, "speech take duration 8 s");
    check (noLoud.noiseFloorDb < -50.0f && noLoud.noiseFloorDb > -70.0f, "noise floor near -60 dBFS");
    check (noLoud.noiseTake.clickCount >= 2 && noLoud.noiseTake.clickPeakDb > noLoud.noiseFloorDb + 10.0f,
           "keyboard-style clicks detected in the noise take");
    check (noLoud.pauseFloorDb < noLoud.speechLevelDb - 20.0f, "speech pauses sit well below speech");
    check (noLoud.snrDb > 25.0f, "SNR healthy");
    check (noLoud.dynamicSpreadDb > 1.0f, "speech dynamic spread measured");
    check (noLoud.noisePsd[5] > 0.0f && noLoud.noisePsd[512] > 0.0f, "median noise PSD populated");
    check (noLoud.values.gateThresholdDb > noLoud.noiseFloorDb + 2.0f
           && noLoud.values.gateThresholdDb < noLoud.speechLevelDb, "gate threshold between noise and speech");
    check (noLoud.values.compRatio >= 1.0f && noLoud.values.compRatio <= 4.5f, "fallback compressor ratio in range");
    check (noLoud.values.hpfHz >= 60.0f && noLoud.values.hpfHz <= 140.0f, "HPF in range");
    check (noLoud.values.deessFreq >= 4000.0f && noLoud.values.deessFreq <= 9000.0f, "de-esser frequency in range");

    // ---- loud mechanical keyboard clicks raise the gate instead of being ignored ----
    {
        std::vector<float> loudClicks = makeNoise (4.0, 999u, false, 0.002f);
        for (double at : { 0.8, 1.5, 2.3, 3.1 })
        {
            const int c = (int) (at * sr);
            for (int i = 0; i < (int) (0.006 * sr) && c + i < (int) loudClicks.size(); ++i)
                loudClicks[(size_t) (c + i)] += 0.25f * std::exp (-(float) i / (0.0018f * (float) sr))
                                                * std::sin (2.0f * 3.14159265f * 2200.0f * (float) i / (float) sr);
        }
        const auto clickRes = analyzeInstructedCalibration (loudClicks.data(), (int) loudClicks.size(),
                                                            speech.data(), (int) speech.size(), nullptr, 0, sr);
        std::printf ("GUIDED loud-clicks: valid=%d clicks=%d clickPeak=%.1f gate=%.1f (vs quiet-click gate=%.1f)\n",
                     clickRes.valid ? 1 : 0, clickRes.noiseTake.clickCount, clickRes.noiseTake.clickPeakDb,
                     clickRes.values.gateThresholdDb, noLoud.values.gateThresholdDb);
        check (clickRes.valid && clickRes.values.gateThresholdDb > noLoud.values.gateThresholdDb + 3.0f,
               "loud keyboard clicks raise gate threshold");
        const auto& av = clickRes.values;
        const float estimatedPeakDb = clickRes.noiseTake.peakDb + av.inputGainDb + av.compMakeupDb;
        check (av.gateRangeDb >= std::min (60.0f, estimatedPeakDb + 70.0f) - 0.01f
               && av.gateRangeDb > noLoud.values.gateRangeDb,
               "louder keyboard clicks get more closed-gate attenuation after calibration");
    }

    // ---- with the loud take: dynamics fitted against real speech + loud takes ----
    const auto withLoud = analyzeInstructedCalibration (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(),
                                                        loud.data(), (int) loud.size(), sr);
    std::printf ("GUIDED with-loud: valid=%d usedLoud=%d speechGR=%.2f dB loudLimGR=%.2f dB comp=%.2f:1 @ %.1f att %.0f ms mk %.1f lim %.1f dB\n",
                 withLoud.valid ? 1 : 0, withLoud.usedLoudTake ? 1 : 0, withLoud.normalSpeechGrDb,
                 withLoud.loudLimiterGrDb, withLoud.values.compRatio, withLoud.values.compThresholdDb,
                 withLoud.values.compAttackMs, withLoud.values.compMakeupDb, withLoud.values.limiterCeilingDb);
    check (withLoud.valid && withLoud.usedLoudTake, "loud take used when provided");
    check (std::abs (withLoud.loudTake.durationSec - 5.0f) < 0.01f, "loud take duration 5 s");
    check (withLoud.normalSpeechGrDb > 0.3f && withLoud.normalSpeechGrDb < 12.0f, "normal speech gets gentle compression");
    check (withLoud.loudLimiterGrDb >= 0.0f && withLoud.loudLimiterGrDb < 8.0f, "limiter reduction on loud take in range");
    check (withLoud.values.limiterCeilingDb <= -0.2f && withLoud.values.limiterCeilingDb >= -6.0f, "limiter ceiling in range");
    // The loud take fits dynamics only: EQ, HPF and de-esser must match the speech-only fit.
    bool sameSpectral = std::abs (withLoud.values.hpfHz - noLoud.values.hpfHz) < 0.01f
                        && withLoud.values.deessFreq == noLoud.values.deessFreq
                        && withLoud.values.eqGain == noLoud.values.eqGain
                        && withLoud.values.eqFreq == noLoud.values.eqFreq;
    check (sameSpectral, "loud take does not change EQ / HPF / de-esser");

    // ---- concatenated session layout ----
    {
        const int gap = (int) std::round (0.25 * sr);
        auto s2 = buildInstructedSession (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(), nullptr, 0, sr);
        const size_t expect2 = noise.size() + (size_t) gap + speech.size();
        check (s2.size() == expect2, "no-loud session length = noise + gap + speech");
        bool gapZero = true;
        for (int i = 0; i < gap; ++i)
            if (s2[noise.size() + (size_t) i] != 0.0f) { gapZero = false; break; }
        check (gapZero, "silent gap between noise and speech takes");
        check (std::abs (s2[0]) < 1.0e-4f && std::abs (s2[noise.size() - 1]) < 1.0e-3f, "noise take edges faded");
        check (s2.back() == 0.0f, "session ends at zero");

        auto s3 = buildInstructedSession (noise.data(), (int) noise.size(), speech.data(), (int) speech.size(),
                                          loud.data(), (int) loud.size(), sr);
        const size_t expect3 = noise.size() + (size_t) gap + speech.size() + (size_t) gap + loud.size();
        check (s3.size() == expect3, "loud session length = noise + gap + speech + gap + loud");
        // The speech take lands unmodified (apart from its 5 ms fades) at the expected offset.
        const size_t speechOff = noise.size() + (size_t) gap;
        const int fade = (int) std::round (0.005 * sr) + 4;
        float maxDiff = 0.0f;
        for (int i = fade; i < (int) speech.size() - fade; ++i)
            maxDiff = std::max (maxDiff, std::abs (s3[speechOff + (size_t) i] - speech[(size_t) i]));
        check (maxDiff < 1.0e-6f, "speech take copied unmodified into the session");
    }

    return failures;
}

static int testNewVoiceTools()
{
    int failures = 0;
    auto check = [&] (bool ok, const char* name)
    {
        if (! ok) { std::printf ("NEW TOOLS FAILED: %s\n", name); ++failures; }
    };
    constexpr int n = 48000;
    constexpr double sr = 48000;
    juce::AudioBuffer<float> dry (2, n), wet (2, n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) dry.setSample (c, i, sine (sr, i, 350, .15f));
    auto difference = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        double sum = 0;
        for (int i = 0; i < n; ++i)
        {
            const double d = a.getSample (0, i) - b.getSample (0, i);
            sum += d * d;
        }
        return sum / n;
    };
    SpeechEffects speech;
    speech.prepare (sr);
    wet.makeCopyOf (dry);
    speech.process (wet, n, {});
    check (difference (dry, wet) == 0, "speech bypass is exact");
    for (int mode = 0; mode < 4; ++mode)
    {
        SpeechEffectsSettings settings;
        if (mode == 0) settings.plosive = true;
        if (mode == 1) settings.click = true;
        if (mode == 2) settings.clarity = true;
        if (mode == 3) settings.echo = true;
        wet.makeCopyOf (dry);
        if (mode == 1) wet.setSample (0, 1000, 1.0f);
        speech.reset();
        speech.process (wet, n, settings);
        if (mode == 1) check (std::abs (wet.getSample (0, 1000)) < .5f, "click removed");
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) check (std::isfinite (wet.getSample (c, i)), "finite speech");
        if (mode == 2) check (difference (dry, wet) > 1e-7, "clarity changes signal");
    }
    PitchCorrector pitch;
    pitch.prepare (sr);
    wet.makeCopyOf (dry);
    pitch.process (wet, n, true, 0, 0, 0);
    const int latency = PitchCorrector::latency (sr);
    float maxError = 0;
    for (int i = latency; i < n; ++i)
        maxError = std::max (maxError, std::abs (wet.getSample (0, i) - dry.getSample (0, i - latency)));
    check (maxError < 1e-6f, "pitch zero strength has exact reported delay");
    check (std::abs (PitchCorrector::correction (440, 1, 0, 0) - 1) < 1e-5f, "in tune pitch");
    check (PitchCorrector::correction (430, 1, 0, 0) > 1, "flat pitch corrected up");
    check (PitchCorrector::correction (440, 1, 0, 1) > 0, "major scale correction finite");
    for (int mode = 0; mode <= 4; ++mode)
    {
        VoiceFx fx; fx.prepare (sr); wet.makeCopyOf (dry);
        fx.process (wet, n, mode, .75f);
        check (mode == 0 ? difference (dry, wet) == 0 : difference (dry, wet) > 1e-7, "voice effect modes");
    }
    LoudnessMeter meter;
    meter.prepare (sr);
    meter.process (dry, n);
    check (meter.integrated() > -25 && meter.integrated() < -16, "loudness in expected range");
    check (meter.truePeak() > -17 && meter.truePeak() < -15, "true peak near sine peak");
    meter.requestReset(); wet.clear(); meter.process (wet, n);
    check (meter.integrated() == -120 && meter.truePeak() <= -119, "meter reset and silence");
    ActivityHistory activity; activity.prepare (sr);
    activity.process (dry, n, -30);
    auto history = activity.snapshot();
    check (history.back() == 1, "activity speech");
    wet.clear(); wet.setSample (0, 0, 1.0f);
    activity.process (wet, n, -30); history = activity.snapshot();
    check (history[(size_t) (ActivityHistory::size - 4)] == 2, "activity clipping");
    std::printf ("NEW TOOLS: %d failures\n", failures);
    return failures;
}

static int testUncalibratedDenoiseAndRadio()
{
    constexpr double sr = 48000;
    constexpr int n = 48000 * 3;
    auto radioLevel = [sr] (float hz)
    {
        juce::AudioBuffer<float> b (1, 12000);
        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, sine (sr, i, hz, .15f));
        VoiceFx fx; fx.prepare (sr); fx.process (b, b.getNumSamples(), 1, 1);
        double sum = 0;
        for (int i = 4000; i < b.getNumSamples(); ++i) sum += (double) b.getSample (0, i) * b.getSample (0, i);
        return std::sqrt (sum / (b.getNumSamples() - 4000));
    };
    const auto low = radioLevel (100), mid = radioLevel (1000), high = radioLevel (9000);
    juce::AudioBuffer<float> dry (1, n), wet (1, n);
    unsigned seed = 12091;
    for (int i = 0; i < n; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const float x = ((float) (seed >> 8) / 8388608.0f - 1) * .02f;
        dry.setSample (0, i, x); wet.setSample (0, i, x);
    }
    SpectralDenoiser bypass, adaptive;
    bypass.prepare (sr); adaptive.prepare (sr);
    bypass.setParams (false, .8f); adaptive.setParams (true, .8f);
    bypass.process (dry, n); adaptive.process (wet, n);
    double dryEnergy = 0, wetEnergy = 0;
    for (int i = n / 2; i < n; ++i)
    {
        dryEnergy += (double) dry.getSample (0, i) * dry.getSample (0, i);
        wetEnergy += (double) wet.getSample (0, i) * wet.getSample (0, i);
    }
    const bool ok = mid > low * 1.8 && mid > high * 1.6 && wetEnergy < dryEnergy * .9;
    std::printf ("RADIO/ADAPTIVE: %.3f %.3f %.3f noise ratio %.3f (%s)\n", low, mid, high,
                 wetEnergy / dryEnergy, ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int testVoiceDynamics()
{
    constexpr double sr = 48000.0;
    constexpr int length = 144000;
    auto tone = [sr] (juce::AudioBuffer<float>& b, float hz, float amplitude)
    {
        for (int n = 0; n < b.getNumSamples(); ++n)
            for (int c = 0; c < b.getNumChannels(); ++c)
                b.setSample (c, n, sine (sr, n, hz, amplitude));
    };
    auto rmsTail = [] (const juce::AudioBuffer<float>& b)
    {
        double sum = 0.0;
        const int start = b.getNumSamples() - 4800;
        for (int n = start; n < b.getNumSamples(); ++n)
        {
            const double x = b.getSample (0, n);
            sum += x * x;
        }
        return (float) std::sqrt (sum / 4800.0);
    };

    juce::AudioBuffer<float> center (2, length), outside (2, length), bypass (2, length);
    tone (center, 350.0f, .2f);
    tone (outside, 3000.0f, .2f);
    tone (bypass, 350.0f, .2f);
    const float original = rmsTail (bypass);
    DynamicEq eq;
    eq.prepare (sr, 2);
    eq.process (center, length, true, 350, 1.2f, -30, 6);
    const float centerDb = gainToDb (rmsTail (center) / original);
    eq.reset();
    eq.process (outside, length, true, 350, 1.2f, -30, 6);
    const float outsideDb = gainToDb (rmsTail (outside) / original);
    eq.reset();
    eq.process (bypass, length, false, 350, 1.2f, -30, 6);
    const bool eqOk = centerDb < -5.0f && std::abs (outsideDb) < 1.0f
        && std::abs (rmsTail (bypass) - original) < 1.0e-6f;

    GainRider rider;
    rider.prepare (sr);
    juce::AudioBuffer<float> quiet (2, length), loud (2, length), noise (2, length);
    tone (quiet, 440, .03f);
    tone (loud, 440, .5f);
    tone (noise, 440, .0001f);
    rider.process (quiet, length, true, -18, 6, .25f, -50);
    const float boost = rider.getGainDb();
    rider.reset();
    rider.process (loud, length, true, -18, 6, .25f, -50);
    const float cut = rider.getGainDb();
    rider.reset();
    rider.process (noise, length, true, -18, 6, .25f, -50);
    const bool riderOk = boost > 5.5f && boost <= 6.001f && cut < -5.5f && cut >= -6.001f
        && std::abs (rider.getGainDb()) < 0.001f;
    std::printf ("VOICE DYNAMICS: EQ center %.2f dB, off-band %.2f dB, rider %.2f / %.2f dB, noise %.3f dB (%s)\n",
                 centerDb, outsideDb, boost, cut, rider.getGainDb(), eqOk && riderOk ? "ok" : "failed");
    return eqOk && riderOk ? 0 : 1;
}

static int testStandaloneRouting()
{
    using namespace turdpolish::routing;
    const juce::String mic ("Microphone (GXT 256 Microphone)");
    const juce::String cable ("CABLE Output (VB-Audio Virtual Cable)");
    const juce::String renamed ("TurdPolish Microphone (VB-Audio Virtual Cable)");
    const bool ok = isVbCablePlayback ("CABLE Input (VB-Audio Virtual Cable)")
        && shouldRestorePlaybackDefault ("CABLE Input (VB-Audio Virtual Cable)", "Speakers", true)
        && ! shouldRestorePlaybackDefault ("Speakers", "Headphones", true)
        && ! shouldRestorePlaybackDefault ("CABLE Input (VB-Audio Virtual Cable)", "Speakers", false)
        && ! shouldRestorePlaybackDefault ("CABLE Input (VB-Audio Virtual Cable)", "CABLE Input (VB-Audio Virtual Cable)", true)
        && ! shouldRestorePlaybackDefault ("CABLE Input (VB-Audio Virtual Cable)", {}, true)
        && ! isVbCablePlayback (cable)
        && chooseMicrophone (mic, { mic, cable }) == mic
        && chooseMicrophone (cable, { cable, renamed, mic }) == mic
        && chooseMicrophone (cable, { cable, renamed }).isEmpty()
        && chooseMicrophone (cable, { mic, "USB Microphone", cable }).isEmpty()
        && shouldMaintainVirtualRoute (false, false, {})
        && shouldMaintainVirtualRoute (true, true, "Speakers")
        && shouldMaintainVirtualRoute (true, false, "CABLE Input (VB-Audio Virtual Cable)")
        && ! shouldMaintainVirtualRoute (true, false, "Speakers")
        && hasSavedMicrophone ({}, { mic })
        && hasSavedMicrophone (mic, { cable, mic })
        && ! hasSavedMicrophone (mic, { cable, "USB Microphone" });
    std::printf ("STANDALONE routing: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int testReleaseVersions()
{
    using turdpolish::updates::parseReleaseVersion;
    const auto current = parseReleaseVersion ("0.10.2");
    const auto next = parseReleaseVersion ("v0.10.10");
    const bool ok = current && next && *next > *current
        && parseReleaseVersion ("v1.0.0") > next
        && ! parseReleaseVersion ("v0.10.3-beta")
        && ! parseReleaseVersion ("v0.10")
        && ! parseReleaseVersion ("v0.010.3")
        && ! parseReleaseVersion ("v0.10.3.4")
        && ! parseReleaseVersion ("v9999999999.0.0")
        && ! parseReleaseVersion ("");
    std::printf ("RELEASE versions: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    if (argc == 2 && juce::String (argv[1]) == "--gate-only")
    {
        int fails = testGateFirstInDefaultOrder();
        fails += testGate();
        fails += testGateRejectsShortClicksBelowThreshold();
        fails += testGateStereoAndTransitions();
        std::printf ("%s (%d failures)\n", fails == 0 ? "GATE TESTS PASSED" : "GATE TESTS FAILED", fails);
        return fails == 0 ? 0 : 1;
    }
    if (argc == 2 && juce::String (argv[1]) == "--check-updates")
    {
        const auto result = turdpolish::updates::fetchLatestRelease();
        const bool valid = result.status == 200 && turdpolish::updates::parseReleaseVersion (result.tag.toStdString()).has_value();
        std::printf ("UPDATE CHECK: HTTP %d, tag %s (%s)\n", result.status, result.tag.toRawUTF8(), valid ? "ok" : "failed");
        return valid ? 0 : 1;
    }
    int fails = 0;
    fails += testNewVoiceTools();
    fails += testUncalibratedDenoiseAndRadio();
    fails += testVoiceDynamics();
    fails += testStandaloneRouting();
    fails += testReleaseVersions();
    fails += testGate();
    fails += testGateRejectsShortClicksBelowThreshold();
    fails += testGateLinkedCompressorRelease();
    fails += testDenoiseReconstruction();
    fails += testStereoDenoise();
    fails += testReferenceMatch();
    fails += testReferenceFixtures();
    fails += testLimiter();
    fails += testExtraEqBands();
    fails += testCalibration();
    fails += testGuidedCalibration();
    std::printf ("\n%s (%d failures)\n", fails == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", fails);
    return fails;
}
