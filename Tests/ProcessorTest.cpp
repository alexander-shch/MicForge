#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

using namespace micforge;

static std::vector<float> readWavMono (const juce::File& file)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
    if (reader == nullptr)
        return {};
    const int n = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buf (1, n);
    reader->read (&buf, 0, n, 0, true, false);
    std::vector<float> out ((size_t) n);
    std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.begin());
    return out;
}

static double rmsOf (const std::vector<float>& v, int from = 0, int to = -1)
{
    if (to < 0 || to > (int) v.size()) to = (int) v.size();
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += (double) v[(size_t) i] * v[(size_t) i];
    return std::sqrt (sum / (double) std::max (1, to - from));
}

/** Relative error in dB of a[n] vs b[n] for n in [from, to). */
static double relErrorDb (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
{
    to = std::min (to, std::min ((int) a.size(), (int) b.size()));
    double err = 0.0, sig = 0.0;
    for (int i = from; i < to; ++i)
    {
        const double d = (double) a[(size_t) i] - (double) b[(size_t) i];
        err += d * d;
        sig += (double) b[(size_t) i] * b[(size_t) i];
    }
    return 10.0 * std::log10 (std::max (err, 1.0e-20) / std::max (sig, 1.0e-20));
}

static std::vector<float> makeSyntheticSpeech (double sr)
{
    const int total = (int) (8.0 * sr);
    std::vector<float> x ((size_t) total, 0.0f);
    uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
    static const float bursts[][2] = { {1.0f, 1.9f}, {2.2f, 2.9f}, {3.5f, 4.6f}, {5.0f, 5.6f}, {6.0f, 7.0f} };
    for (int n = 0; n < total; ++n)
    {
        const float noise = rnd() * 0.0012f;
        const double t = (double) n / sr;
        float v = 0.0f;
        int bi = 0;
        for (auto& b : bursts)
        {
            if (t >= b[0] && t < b[1])
            {
                const float tt = (float) (t - b[0]);
                const float env = std::min (1.0f, tt * 60.0f) * std::min (1.0f, (b[1] - b[0] - tt) * 40.0f);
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
                if ((bi == 0 || bi == 2) && tt > (b[1] - b[0] - 0.12f))
                    s += 1.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 6800.0f * (float) t);
                const float level = (bi == 3) ? 0.35f : (0.16f + 0.05f * std::sin (2.0f * juce::MathConstants<float>::pi * 2.0f * (float) t));
                v = s * level * env;
                ++bi;
            }
        }
        x[(size_t) n] = noise + v;
    }
    return x;
}

static bool feedBlock (juce::AudioProcessor& proc, const float* mono, int start, int n)
{
    juce::AudioBuffer<float> buf (2, n);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf.setSample (c, i, mono[start + i]);
    juce::MidiBuffer midi;
    proc.processBlock (buf, midi);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (buf.getSample (c, i)) || std::abs (buf.getSample (c, i)) > 4.0f)
                return false;
    return true;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    int fails = 0;
    const double sr = 48000.0;
    auto speech = makeSyntheticSpeech (sr);

    auto proc = std::make_unique<MicForgeAudioProcessor>();
    proc->setPlayConfigDetails (2, 2, sr, 512);
    proc->prepareToPlay (sr, 512);
    std::printf ("PROC latency=%d samples (%.1f ms) at 48 kHz\n", proc->getLatencySamples(),
                 proc->getLatencySamples() / sr * 1000.0);

    // calibration start + feed 8 s in 512-sample blocks
    const juce::File calDir ("build/cal_session_test");
    calDir.deleteRecursively();
    calDir.createDirectory();
#ifdef _WIN32
    _putenv_s ("MICFORGE_SESSION_DIR", calDir.getFullPathName().toRawUTF8());
#endif
    proc->requestCalibrationStart();
    bool ok = true;
    const int block = 512;
    int pos = 0;
    while (pos + block <= (int) speech.size())
    {
        ok = ok && feedBlock (*proc, speech.data(), pos, block);
        pos += block;
    }
    ok = ok && proc->isAnalysisReady();
    if (! ok) { std::printf ("FAIL: processing or calibration capture failed\n"); ++fails; }

    // Background analysis (the editor's path): start, wait, collect on the message thread.
    const bool analysisStarted = proc->startCalibrationAnalysis();
    if (! analysisStarted)
    {
        std::printf ("FAIL: could not start background calibration analysis\n");
        ++fails;
    }
    int waitedMs = 0;
    while (proc->isCalibrationAnalysisRunning() && waitedMs < 20000)
    {
        juce::Thread::sleep (2);
        waitedMs += 2;
    }
    const bool wasPending = proc->hasPendingCalibrationResult();
    auto collected = proc->collectCalibrationAnalysis();
    const bool secondCollectEmpty = proc->collectCalibrationAnalysis() == nullptr;
    std::printf ("PROC async calibration: started=%d waited=%d ms pending=%d collected=%d secondCollectNull=%d\n",
                 analysisStarted ? 1 : 0, waitedMs, wasPending ? 1 : 0,
                 collected != nullptr ? 1 : 0, secondCollectEmpty ? 1 : 0);
    if (collected == nullptr || ! wasPending || ! secondCollectEmpty)
    {
        std::printf ("FAIL: async calibration result handoff\n");
        ++fails;
    }
    const CalibrationResult res = collected != nullptr ? *collected : CalibrationResult {};
    std::printf ("PROC calibration valid=%d notes=%zu\n", res.valid ? 1 : 0, res.notes.size());
    if (! res.valid) { std::printf ("FAIL: calibration invalid: %s\n", res.error.c_str()); ++fails; }
    for (auto& n : res.notes) std::printf ("  %s\n", n.c_str());

    // The calibration capture doubles as the initial A/B session (no auto-save).
    {
        const bool hasSess = proc->hasSession();
        const float dur = proc->getSessionDurationSeconds();
        const auto wave = proc->getSessionWaveformMinMax (64, false);
        float wavePeak = 0.0f;
        for (float v : wave) wavePeak = std::max (wavePeak, std::abs (v));
        const int autoSaved = calDir.findChildFiles (juce::File::findFiles, false, "*.wav").size();
        std::printf ("PROC calibration session: has=%d dur=%.2fs waveBuckets=%d wavePeak=%.2f autoSaved=%d\n",
                     hasSess ? 1 : 0, dur, (int) wave.size() / 2, wavePeak, autoSaved);
        if (! hasSess || std::abs (dur - 8.0f) > 0.05f || wave.size() != 128 || wavePeak < 0.5f
            || autoSaved != 0)
        {
            std::printf ("FAIL: calibration did not adopt the capture as the session\n");
            ++fails;
        }
    }

    const float thr = proc->getAPVTS().getRawParameterValue (pid::gateThreshold)->load();
    const float la = proc->getAPVTS().getRawParameterValue (pid::gateLookahead)->load();
    const float ga = proc->getAPVTS().getRawParameterValue (pid::gateAttack)->load();
    std::printf ("PROC gate threshold param=%.1f lookahead=%.1f attack=%.1f\n", thr, la, ga);
    if (std::abs (thr - res.values.gateThresholdDb) > 0.2f) { std::printf ("FAIL: params not applied\n"); ++fails; }
    if (la < ga) { std::printf ("FAIL: lookahead < attack\n"); ++fails; }

    // process a speech burst after calibration and check that it comes through
    float outPeak = 0.0f;
    double outSq = 0.0; long outN = 0;
    const int speechStart = (int) (1.3 * sr);
    for (int b = 0; b < 40; ++b)
    {
        juce::AudioBuffer<float> buf (2, block);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const int idx = (speechStart + b * block + i) % (int) speech.size();
                buf.setSample (c, i, speech[(size_t) idx]);
            }
        juce::MidiBuffer midi;
        proc->processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) { std::printf ("FAIL: non-finite output\n"); ++fails; }
                if (c == 0) { outPeak = std::max (outPeak, std::abs (v)); outSq += (double) v * v; ++outN; }
            }
    }
    std::printf ("PROC speech output peak=%.3f (%.1f dBFS) rms=%.1f dBFS latency=%d\n", outPeak, gainToDb (outPeak),
                 (float) (10.0 * std::log10 (outSq / std::max (1L, outN) + 1e-12)), proc->getLatencySamples());
    if (outPeak < 0.05f) { std::printf ("FAIL: speech output too quiet\n"); ++fails; }

    // state save / restore
    juce::MemoryBlock state;
    proc->getStateInformation (state);
    auto proc2 = std::make_unique<MicForgeAudioProcessor>();
    proc2->setPlayConfigDetails (2, 2, sr, 512);
    proc2->prepareToPlay (sr, 512);
    proc2->setStateInformation (state.getData(), (int) state.getSize());
    const float thr2 = proc2->getAPVTS().getRawParameterValue (pid::gateThreshold)->load();
    auto r2 = proc2->getLatestResult();
    std::printf ("STATE bytes=%zu restored threshold=%.1f profile=%d\n", state.getSize(), thr2, r2 != nullptr ? 1 : 0);
    if (std::abs (thr2 - thr) > 0.05f || r2 == nullptr) { std::printf ("FAIL: state restore\n"); ++fails; }

    // A/B compare: dry path must be time-aligned with processed path
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        const int lat = p->getLatencySamples();
        const int total = (int) sr; // 1 s
        std::vector<float> in ((size_t) total), out ((size_t) total, 0.0f);
        for (int n = 0; n < total; ++n)
            in[(size_t) n] = 0.02f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr)
                           + 0.01f * std::sin (2.0f * 3.14159265f * 1750.0f * (float) n / (float) sr);
        auto* cp = p->getAPVTS().getParameter (pid::compareDry);
        cp->setValueNotifyingHost (1.0f);
        // Level matching is tested separately below; disable it so the raw path is compared 1:1.
        if (auto* cm = p->getAPVTS().getParameter (pid::compareMatch))
            cm->setValueNotifyingHost (0.0f);
        juce::MidiBuffer midi;
        for (int pos = 0; pos + block <= total; pos += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i) buf.setSample (c, i, in[(size_t) (pos + i)]);
            p->processBlock (buf, midi);
            for (int i = 0; i < block; ++i) out[(size_t) (pos + i)] = buf.getSample (0, i);
        }
        double err = 0.0, sig = 0.0;
        const int start = lat + 4096; // well after the 15 ms crossfade
        for (int n = start; n < total - block; ++n)
        {
            const double ref = in[(size_t) (n - lat)];
            const double d = out[(size_t) n] - ref;
            err += d * d; sig += ref * ref;
        }
        const float errDb = 10.0f * (float) std::log10 (err / std::max (sig, 1e-20));
        std::printf ("AB compare: latency=%d aligned dry error=%.1f dB\n", lat, errDb);
        if (errDb > -60.0f) { std::printf ("FAIL: A/B dry path not aligned\n"); ++fails; }
    }

    // A/B level match: the Before preview is brought to the processed (After) loudness.
    {
        auto make = [&] (bool before, bool match)
        {
            auto p = std::make_unique<MicForgeAudioProcessor>();
            p->setPlayConfigDetails (2, 2, sr, block);
            p->prepareToPlay (sr, block);
            if (auto* cp = p->getAPVTS().getParameter (pid::compareDry))
                cp->setValueNotifyingHost (before ? 1.0f : 0.0f);
            if (auto* cm = p->getAPVTS().getParameter (pid::compareMatch))
                cm->setValueNotifyingHost (match ? 1.0f : 0.0f);
            // +6 dB makeup makes the wet side clearly louder than raw so the matcher has work to do.
            if (auto* mp = p->getAPVTS().getParameter (pid::compMakeup))
                mp->setValueNotifyingHost (mp->convertTo0to1 (6.0f));
            return p;
        };
        auto render = [&] (MicForgeAudioProcessor& p, int totalSamples) -> std::vector<float>
        {
            std::vector<float> out ((size_t) totalSamples, 0.0f);
            juce::MidiBuffer midi;
            for (int pos = 0; pos + block <= totalSamples; pos += block)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const int n = pos + i;
                    const float v = 0.15f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr)
                                  + 0.06f * std::sin (2.0f * 3.14159265f * 1750.0f * (float) n / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < block; ++i) out[(size_t) (pos + i)] = buf.getSample (0, i);
            }
            return out;
        };
        const int totalSamples = (int) (2.5 * sr);
        auto wetP = make (false, false);
        auto beforeMatchedP = make (true, true);
        auto beforeRawP = make (true, false);
        const auto wetOut = render (*wetP, totalSamples);
        const auto matchedOut = render (*beforeMatchedP, totalSamples);
        const auto rawOut = render (*beforeRawP, totalSamples);
        const int from = (int) (1.5 * sr);
        const double wetR = rmsOf (wetOut, from, totalSamples);
        const double matchR = rmsOf (matchedOut, from, totalSamples);
        const double rawR = rmsOf (rawOut, from, totalSamples);
        const double matchErrDb = 20.0 * std::log10 (std::max (1.0e-9, matchR) / std::max (1.0e-9, wetR));
        const double rawGapDb = 20.0 * std::log10 (std::max (1.0e-9, wetR) / std::max (1.0e-9, rawR));
        std::printf ("AB level match: wet rms=%.4f matched-before rms=%.4f (%.2f dB vs wet) raw=%.4f (wet %+.1f dB vs raw)\n",
                     wetR, matchR, matchErrDb, rawR, rawGapDb);
        if (std::abs (matchErrDb) > 0.75 || rawGapDb < 2.0)
        {
            std::printf ("FAIL: A/B level matching does not track the processed loudness\n");
            ++fails;
        }
    }

    // ---- live input diagnostics: digital silence is detected, signal clears it ----
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        auto feed = [&] (float freq, float amp, int blocksN)
        {
            juce::MidiBuffer midi;
            for (int b = 0; b < blocksN; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const float v = amp * std::sin (2.0f * 3.14159265f * freq * (float) (b * block + i) / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p->processBlock (buf, midi);
            }
        };
        feed (0.0f, 0.0f, (int) std::ceil (2.2 * sr / block));
        const bool silentFlag = p->isInputSilent();
        const auto wfSilent = p->getLiveInputWaveformMinMax (32);
        float silentPeak = 0.0f;
        for (float v : wfSilent) silentPeak = std::max (silentPeak, std::abs (v));
        feed (220.0f, 0.3f, 40);
        const bool clearedFlag = ! p->isInputSilent();
        const auto wfLive = p->getLiveInputWaveformMinMax (32);
        float livePeak = 0.0f;
        for (float v : wfLive) livePeak = std::max (livePeak, std::abs (v));
        std::printf ("INPUT diagnostics: silent=%d wfSilentPeak=%.3f cleared=%d liveBuckets=%d livePeak=%.2f\n",
                     silentFlag ? 1 : 0, silentPeak, clearedFlag ? 1 : 0, (int) wfLive.size() / 2, livePeak);
        if (! silentFlag || silentPeak > 1.0e-4f || ! clearedFlag || wfLive.size() != 64 || livePeak < 0.5f)
        {
            std::printf ("FAIL: live input diagnostics\n");
            ++fails;
        }
    }

    // ---- session recorder: record raw, finalize (auto-save raw + processed WAVs), audition ----
    {
        const juce::File dir ("build/session_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("MICFORGE_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        proc->requestSessionStart();
        const int recSamples = (int) (3.2 * sr);
        bool feedOk = true;
        for (int pos = 0; pos + block <= recSamples; pos += block)
            feedOk = feedBlock (*proc, speech.data(), pos, block) && feedOk;
        proc->requestSessionStop();
        std::vector<float> zeros (block, 0.0f);
        feedBlock (*proc, zeros.data(), 0, block); // applies the stop request at the next block
        juce::String msg;
        const bool finalized = proc->finalizeSession (&msg);
        const float dur = proc->getSessionDurationSeconds();
        std::printf ("SESS capture ok=%d recording=%d finalized=%d has=%d dur=%.2fs msg=%s\n",
                     feedOk ? 1 : 0, proc->isSessionRecording() ? 1 : 0, finalized ? 1 : 0,
                     proc->hasSession() ? 1 : 0, dur, msg.toRawUTF8());
        if (! feedOk || ! finalized || ! proc->hasSession() || proc->isSessionRecording()
            || std::abs (dur - 3.2f) > 0.1f)
        {
            std::printf ("FAIL: session capture/finalize\n");
            ++fails;
        }

        auto rawFiles = dir.findChildFiles (juce::File::findFiles, false, "*-raw.wav");
        auto wetFiles = dir.findChildFiles (juce::File::findFiles, false, "*-processed.wav");
        if (rawFiles.size() != 1 || wetFiles.size() != 1)
        {
            std::printf ("FAIL: expected one raw + one processed WAV, got %d / %d\n", rawFiles.size(), wetFiles.size());
            ++fails;
        }
        auto rawWav = rawFiles.size() > 0 ? readWavMono (rawFiles[0]) : std::vector<float>();
        auto wetWav = wetFiles.size() > 0 ? readWavMono (wetFiles[0]) : std::vector<float>();
        float wetPeak = 0.0f;
        for (float v : wetWav) wetPeak = std::max (wetPeak, std::abs (v));
        const double rawRms = rmsOf (rawWav, 4096, (int) rawWav.size() - 4096);
        const double wetRms = rmsOf (wetWav, 4096, (int) wetWav.size() - 4096);
        double abDiff = 0.0;
        {
            const int n = std::min ((int) rawWav.size(), (int) wetWav.size());
            double s = 0.0;
            for (int i = 4096; i < n - 4096; ++i)
            {
                const double d = (double) wetWav[(size_t) i] - (double) rawWav[(size_t) i];
                s += d * d;
            }
            abDiff = std::sqrt (s / (double) std::max (1, n - 8192));
        }
        std::printf ("SESS wav raw=%zu (rms %.4f) wet=%zu (rms %.4f peak %.3f) raw-vs-wet diff rms %.4f\n",
                     rawWav.size(), rawRms, wetWav.size(), wetRms, wetPeak, abDiff);
        if (rawWav.empty() || wetWav.empty() || wetRms < 0.01 || wetPeak > 0.99f || abDiff < 0.002)
        {
            std::printf ("FAIL: session WAV export looks wrong\n");
            ++fails;
        }
        // raw capture must match the input around the middle (edge fades only affect the first/last 6 ms)
        if (! rawWav.empty())
        {
            double rawErr = 0.0;
            for (int i = 4096; i < recSamples - 4096 && i < (int) rawWav.size(); ++i)
                rawErr = std::max (rawErr, (double) std::abs (rawWav[(size_t) i] - speech[(size_t) i]));
            if (rawErr > 2.0e-4)
            {
                std::printf ("FAIL: raw capture differs from input (max err %.5f)\n", rawErr);
                ++fails;
            }
        }

        auto setCompare = [&] (bool before)
        {
            if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry))
                cp->setValueNotifyingHost (before ? 1.0f : 0.0f);
        };
        auto setMatch = [&] (bool on)
        {
            if (auto* cp = proc->getAPVTS().getParameter (pid::compareMatch))
                cp->setValueNotifyingHost (on ? 1.0f : 0.0f);
        };
        // First check the raw Before path in its original state (level matching off).
        setMatch (false);
        auto playSession = [&] (bool before, bool loop, double maxSeconds) -> std::vector<float>
        {
            setCompare (before);
            proc->setSessionLoop (loop);
            proc->requestSessionPlay();
            std::vector<float> out;
            const int maxBlocks = (int) std::ceil (maxSeconds * sr / block) + 2;
            juce::MidiBuffer midi;
            for (int b = 0; b < maxBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                proc->processBlock (buf, midi);
                for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
                if (b > 1 && ! proc->isSessionPlaying())
                {
                    // finish this block only; playback ended inside it
                    break;
                }
            }
            return out;
        };

        // Play After: output must reproduce the processed WAV throughout.
        auto playAfter = playSession (false, false, 5.0);
        const double afterErr = relErrorDb (playAfter, wetWav, 0, (int) wetWav.size() - 16);
        std::printf ("SESS play After: %zu samples, vs processed WAV error=%.1f dB\n", playAfter.size(), afterErr);
        if (afterErr > -60.0 || playAfter.size() < wetWav.size())
        {
            std::printf ("FAIL: session After playback does not match processed WAV\n");
            ++fails;
        }
        if (proc->isSessionPlaying())
        {
            std::printf ("FAIL: session playback did not stop at end\n");
            ++fails;
        }

        // Play Before: output must reproduce the raw WAV (latency-aligned, no delay).
        auto playBefore = playSession (true, false, 5.0);
        const double beforeErr = relErrorDb (playBefore, rawWav, 0, (int) rawWav.size() - 16);
        std::printf ("SESS play Before: %zu samples, vs raw WAV error=%.1f dB\n", playBefore.size(), beforeErr);
        if (beforeErr > -60.0 || playBefore.size() < rawWav.size())
        {
            std::printf ("FAIL: session Before playback does not match raw WAV\n");
            ++fails;
        }

        // Play Before again with level matching on: raw side RMS-matched to the processed WAV.
        setMatch (true);
        auto playBeforeMatched = playSession (true, false, 5.0);
        {
            const double gain = proc->getSessionMatchGain();
            const double rawR = rmsOf (rawWav, 0, (int) rawWav.size() - 16);
            const double wetR = rmsOf (wetWav, 0, (int) wetWav.size() - 16);
            const double matchedR = rmsOf (playBeforeMatched, 0, (int) rawWav.size() - 16);
            const double levelErrDb = 20.0 * std::log10 (std::max (1.0e-9, matchedR) / std::max (1.0e-9, wetR));
            const double gainErr = std::abs (matchedR / std::max (1.0e-9, rawR) - gain);
            std::printf ("SESS play Before (level matched): gain=%.3f rms raw=%.4f matched=%.4f wet=%.4f (matched vs wet %.2f dB)\n",
                         gain, rawR, matchedR, wetR, levelErrDb);
            if (std::abs (levelErrDb) > 0.25 || gainErr > 0.01)
            {
                std::printf ("FAIL: session Before level matching does not reproduce the processed loudness\n");
                ++fails;
            }
        }
        setMatch (false);

        // Loop keeps playing past the end and wraps back to the speech at the start.
        setCompare (false);
        proc->setSessionLoop (true);
        proc->requestSessionPlay();
        {
            std::vector<float> loopOut;
            const int loopBlocks = (int) std::ceil ((3.2 + 2.0) * sr / block);
            juce::MidiBuffer midi;
            bool stayedPlaying = true;
            for (int b = 0; b < loopBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                proc->processBlock (buf, midi);
                if (! proc->isSessionPlaying()) stayedPlaying = false;
                for (int i = 0; i < block; ++i) loopOut.push_back (buf.getSample (0, i));
            }
            // After the 3.2 s wrap the source is at 1.2..1.8 s, inside the first speech burst.
            const double loopRms = rmsOf (loopOut, (int) ((3.2 + 1.2) * sr), (int) ((3.2 + 1.8) * sr));
            std::printf ("SESS loop: stayedPlaying=%d wrapped-burst rms=%.4f pos=%.2fs\n",
                         stayedPlaying ? 1 : 0, loopRms, proc->getSessionPositionSeconds());
            if (! stayedPlaying || loopRms < 0.005)
            {
                std::printf ("FAIL: loop playback\n");
                ++fails;
            }
        }
        proc->setSessionLoop (false);
        proc->requestSessionStopPlayback();
        {
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> buf (2, block);
            proc->processBlock (buf, midi);
            if (proc->isSessionPlaying())
            {
                std::printf ("FAIL: session playback did not stop on request\n");
                ++fails;
            }
        }

        // Parameter change + refreshSessionProcessing must alter the rendered processed side.
        {
            auto* p = proc->getAPVTS().getParameter (pid::outputGain);
            const double gainDb = -6.0;
            p->setValueNotifyingHost (p->convertTo0to1 ((float) gainDb));
            const bool refreshed = proc->refreshSessionProcessing();
            auto playNew = playSession (false, false, 5.0);
            const double changeDb = relErrorDb (playNew, wetWav, 0, (int) wetWav.size() - 16);
            std::printf ("SESS refresh: ok=%d output gain change=%.1f dB -> processed side moved %.1f dB (rms %.4f -> %.4f)\n",
                         refreshed ? 1 : 0, gainDb, changeDb, rmsOf (wetWav), rmsOf (playNew));
            if (! refreshed || changeDb < -40.0 || std::abs (rmsOf (playNew) / std::max (1.0e-9, rmsOf (wetWav)) - 0.5) > 0.05)
            {
                std::printf ("FAIL: session re-render after parameter change\n");
                ++fails;
            }
        }
        {
            if (auto* p = proc->getAPVTS().getParameter (pid::outputGain))
                p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
        }
        setCompare (false);

        // Background refresh (what the editor uses): start, poll, collect once; refuse overlap.
        {
            auto* p = proc->getAPVTS().getParameter (pid::outputGain);
            p->setValueNotifyingHost (p->convertTo0to1 (-3.0f));
            const int genBefore = proc->getSessionGeneration();
            const bool started = proc->startSessionRefresh();
            const bool whileRunning = proc->startSessionRefresh();
            int waited = 0;
            while (proc->isSessionRefreshRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
            const bool pending = proc->hasPendingSessionRefresh();
            const bool collected = proc->collectSessionRefresh();
            const bool secondCollect = proc->collectSessionRefresh();
            auto playBg = playSession (false, false, 5.0);
            const double ratio = rmsOf (playBg) / (0.5 * std::max (1.0e-9, rmsOf (wetWav)));
            std::printf ("SESS async refresh: started=%d whileRunning=%d waited=%d ms pending=%d collected=%d "
                         "secondCollect=%d gen %d->%d rms ratio=%.3f\n",
                         started ? 1 : 0, whileRunning ? 1 : 0, waited, pending ? 1 : 0, collected ? 1 : 0,
                         secondCollect ? 1 : 0, genBefore, proc->getSessionGeneration(), ratio);
            if (! started || whileRunning || ! pending || ! collected || secondCollect
                || proc->getSessionGeneration() != genBefore + 1
                || std::abs (ratio - std::pow (10.0, 3.0 / 20.0)) > 0.03)
            {
                std::printf ("FAIL: background session refresh\n");
                ++fails;
            }
            p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
            proc->refreshSessionProcessing();
        }

        // Background WAV save (what Save WAVs uses): message-thread result is collected later.
        {
            const juce::File saveDir ("build/session_save_async_test");
            saveDir.deleteRecursively();
            saveDir.createDirectory();
#ifdef _WIN32
            _putenv_s ("MICFORGE_SESSION_DIR", saveDir.getFullPathName().toRawUTF8());
#endif
            const bool started = proc->startSessionSave();
            int waited = 0;
            while (proc->isSessionSaveRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
            const bool pending = proc->hasPendingSessionSave();
            juce::String msg;
            bool ok = false;
            const bool collected = proc->collectSessionSaveResult (msg, ok);
            const bool second = proc->collectSessionSaveResult (msg, ok);
            juce::Array<juce::File> raws, wets;
            saveDir.findChildFiles (raws, juce::File::findFiles, false, "*-raw.wav");
            saveDir.findChildFiles (wets, juce::File::findFiles, false, "*-processed.wav");
            std::printf ("SESS async save: started=%d waited=%d ms pending=%d collected=%d ok=%d second=%d "
                         "raw=%d wet=%d msg=%s\n",
                         started ? 1 : 0, waited, pending ? 1 : 0, collected ? 1 : 0, ok ? 1 : 0,
                         second ? 1 : 0, raws.size(), wets.size(), msg.toRawUTF8());
            if (! started || ! pending || ! collected || ! ok || second || raws.size() != 1 || wets.size() != 1)
            {
                std::printf ("FAIL: background session save\n");
                ++fails;
            }
        }
    }

    // ---- live monitor routing: monitorEnabled=false must mute the live mic to the output ----
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        auto render = [&] (int blocks) -> float
        {
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const int n = b * block + i;
                    const float v = 0.35f * std::sin (2.0f * 3.14159265f * 220.0f * (float) n / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p->processBlock (buf, midi);
                if (b >= blocks - 2)
                    peak = std::max (peak, buf.getMagnitude (0, 0, block));
            }
            return peak;
        };
        const float onPeak = render (60);
        std::printf ("LIVE monitor: on peak=%.3f in/out=%.1f/%.1fdB gateOpen=%d\n",
                     onPeak, p->getInputLevelDb(), p->getOutputLevelDb(), p->isGateOpen() ? 1 : 0);
        auto* mp = p->getAPVTS().getParameter (pid::monitorEnabled);
        if (mp->getValue() < 0.5f)
        {
            std::printf ("FAIL: Live Monitor should default to on\n");
            ++fails;
        }
        mp->setValueNotifyingHost (0.0f);
        render (4); // let the 15 ms fade finish
        const float offPeak = render (30);
        mp->setValueNotifyingHost (1.0f);
        render (4);
        const float backOnPeak = render (30);
        std::printf ("LIVE monitor on peak=%.3f  off peak=%.6f  back-on peak=%.3f\n", onPeak, offPeak, backOnPeak);
        if (onPeak < 0.02f || offPeak > 1.0e-4f || backOnPeak < 0.02f)
        {
            std::printf ("FAIL: Live Monitor mute/restore routing\n");
            ++fails;
        }
    }

    // ---- asymmetric bus layouts: mono -> stereo is processed dual-mono on both outputs ----
    {
        auto mkLayout = [] (int inCh, int outCh)
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (juce::AudioChannelSet::canonicalChannelSet (inCh));
            l.outputBuses.add (juce::AudioChannelSet::canonicalChannelSet (outCh));
            return l;
        };
        auto p = std::make_unique<MicForgeAudioProcessor>();
        const bool s11 = p->checkBusesLayoutSupported (mkLayout (1, 1));
        const bool s12 = p->checkBusesLayoutSupported (mkLayout (1, 2));
        const bool s21 = p->checkBusesLayoutSupported (mkLayout (2, 1));
        const bool s22 = p->checkBusesLayoutSupported (mkLayout (2, 2));
        const bool applied = p->setBusesLayout (mkLayout (1, 2));
        p->prepareToPlay (sr, block);
        const int numIn = p->getTotalNumInputChannels();
        const int numOut = p->getTotalNumOutputChannels();
        juce::MidiBuffer midi;
        bool finite = true;
        double sq0 = 0.0, diff = 0.0, refSq = 0.0;
        int counted = 0;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            buf.clear();
            for (int i = 0; i < block; ++i)
            {
                const int n = b * block + i;
                buf.setSample (0, i, 0.4f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr));
            }
            p->processBlock (buf, midi);
            if (b >= 20)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float a = buf.getSample (0, i);
                    const float c = buf.getSample (1, i);
                    if (! std::isfinite (a) || ! std::isfinite (c)) finite = false;
                    sq0 += (double) a * a;
                    diff += (double) (a - c) * (a - c);
                    refSq += (double) a * a;
                    ++counted;
                }
            }
        }
        const double rmsOut = std::sqrt (sq0 / std::max (1, counted));
        const double chDiffDb = 10.0 * std::log10 (std::max (diff, 1.0e-20) / std::max (refSq, 1.0e-20));
        std::printf ("LAYOUT mono->stereo: supported=%d%d%d%d applied=%d channels=%d->%d rms=%.4f ch0-vs-ch1=%.1f dB\n",
                     s11 ? 1 : 0, s12 ? 1 : 0, s21 ? 1 : 0, s22 ? 1 : 0, applied ? 1 : 0,
                     numIn, numOut, rmsOut, chDiffDb);
        if (! (s11 && s12 && s21 && s22) || ! applied || numIn != 1 || numOut != 2
            || ! finite || rmsOut < 0.02 || chDiffDb > -80.0)
        {
            std::printf ("FAIL: mono->stereo bus layout\n");
            ++fails;
        }
    }

    // ---- session captured at 48 kHz played while the host runs at 44.1 kHz ----
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        const juce::File dir ("build/sr_mismatch_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("MICFORGE_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        if (auto* cp = p->getAPVTS().getParameter (pid::compareMatch)) cp->setValueNotifyingHost (0.0f);
        if (auto* cp = p->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (1.0f);
        juce::MidiBuffer midi;
        p->requestSessionStart();
        const int recLen = (int) (1.6 * sr);
        for (int pos = 0; pos + block <= recLen; pos += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.3f * std::sin (2.0f * 3.14159265f * 440.0f * (float) (pos + i) / (float) sr);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            p->processBlock (buf, midi);
        }
        p->requestSessionStop();
        { juce::AudioBuffer<float> flush (2, block); p->processBlock (flush, midi); }
        juce::String msg;
        p->finalizeSession (&msg);

        const double hostSr = 44100.0;
        p->setPlayConfigDetails (2, 2, hostSr, block);
        p->prepareToPlay (hostSr, block);
        p->requestSessionPlay();
        std::vector<float> out;
        const int maxBlocks = (int) std::ceil (1.6 * hostSr / block) + 6;
        for (int b = 0; b < maxBlocks; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            p->processBlock (buf, midi);
            for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
            if (b > 2 && ! p->isSessionPlaying()) break;
        }
        const int expected = (int) std::llround (1.6 * hostSr);
        const int from = (int) (0.2 * hostSr), to = (int) (1.4 * hostSr);
        double sum = 0.0; int crossings = 0; float prev = 0.0f;
        for (int i = from; i < to && i < (int) out.size(); ++i)
        {
            const float v = out[(size_t) i];
            sum += (double) v * v;
            if (prev <= 0.0f && v > 0.0f) ++crossings;
            prev = v;
        }
        const double rms = std::sqrt (sum / (double) std::max (1, to - from));
        const double expectRms = 0.3 / std::sqrt (2.0);
        const double expectCrossings = 440.0 * (double) (to - from) / hostSr;
        std::printf ("SESS sr mismatch: 48k session @ 44.1k -> %zu samples (expected %d), rms=%.4f (expected %.4f), "
                     "rising 440 Hz crossings=%d (expected %.0f) pos=%.2fs\n",
                     out.size(), expected, rms, expectRms, crossings, expectCrossings, p->getSessionPositionSeconds());
        if (out.size() < (size_t) expected || out.size() > (size_t) (expected + 2 * block)
            || std::abs (rms - expectRms) > 0.02 || std::abs ((double) crossings - expectCrossings) > 2.0)
        {
            std::printf ("FAIL: sample-rate mismatch session playback\n");
            ++fails;
        }
    }

    // ---- session ends mid-block while Live Monitor is off: tail + following blocks silent ----
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        const juce::File dir ("build/midblock_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("MICFORGE_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        if (auto* mp = p->getAPVTS().getParameter (pid::monitorEnabled)) mp->setValueNotifyingHost (0.0f);
        juce::MidiBuffer midi;
        const int halfSec = (int) (0.5 * sr); // 24000 samples = 46.875 blocks -> ends mid-block
        auto fillTone = [&] (juce::AudioBuffer<float>& buf, int startSample, float freq)
        {
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float v = 0.35f * std::sin (2.0f * 3.14159265f * freq * (float) (startSample + i) / (float) sr);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
        };
        p->requestSessionStart();
        for (int pos = 0; pos < halfSec; )
        {
            const int n = std::min (block, halfSec - pos);
            juce::AudioBuffer<float> buf (2, n);
            fillTone (buf, pos, 440.0f);
            p->processBlock (buf, midi);
            pos += n;
        }
        p->requestSessionStop();
        { juce::AudioBuffer<float> flush (2, block); p->processBlock (flush, midi); }
        juce::String msg;
        const bool finalized = p->finalizeSession (&msg);

        // Let the Live Monitor fade complete before starting the session.
        int liveCounter = 0;
        auto feedLive = [&] (int blocksN)
        {
            for (int b = 0; b < blocksN; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                fillTone (buf, liveCounter, 220.0f);
                liveCounter += block;
                p->processBlock (buf, midi);
            }
        };
        feedLive (6);
        p->setSessionLoop (false);
        p->requestSessionPlay();
        int endBlock = -1, tailStart = 0;
        float endTailPeak = 0.0f, lastPlayingPeak = 0.0f, afterPeak = 0.0f;
        const int blocksToRun = (int) std::ceil ((double) halfSec / (double) block) + 8;
        for (int b = 0; b < blocksToRun; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            fillTone (buf, liveCounter, 220.0f);
            liveCounter += block;
            p->processBlock (buf, midi);
            const bool playingNow = p->isSessionPlaying();
            if (playingNow && b > 2)
                lastPlayingPeak = std::max (lastPlayingPeak, buf.getMagnitude (0, 0, block));
            if (! playingNow && endBlock < 0 && b > 1)
            {
                endBlock = b;
                tailStart = halfSec - b * block;
                for (int i = std::max (0, tailStart); i < block; ++i)
                    endTailPeak = std::max (endTailPeak, std::abs (buf.getSample (0, i)));
            }
            else if (endBlock >= 0 && b > endBlock)
            {
                afterPeak = std::max (afterPeak, buf.getMagnitude (0, 0, block));
            }
        }
        std::printf ("SESS mid-block end (monitor off): finalized=%d endBlock=%d tailStart=%d tailPeak=%.6f "
                     "afterPeak=%.6f sessionPeak=%.3f\n",
                     finalized ? 1 : 0, endBlock, tailStart, endTailPeak, afterPeak, lastPlayingPeak);
        if (! finalized || endBlock < 0 || tailStart < 64 || tailStart >= block
            || lastPlayingPeak < 0.02f || endTailPeak > 1.0e-4f || afterPeak > 1.0e-4f)
        {
            std::printf ("FAIL: session end mid-block / monitor-off routing\n");
            ++fails;
        }
    }

    // ---- calibration cancel / failure paths ----
    {
        auto p = std::make_unique<MicForgeAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        std::vector<float> zeros ((size_t) 8 * sr, 0.0f);
        // request start + stop before either is processed -> net no-op, nothing to analyse
        p->requestCalibrationStart();
        p->requestCalibrationStop();
        feedBlock (*p, zeros.data(), 0, block);
        const bool cancelOk = ! p->isCalRecording() && ! p->isAnalysisReady() && ! p->startCalibrationAnalysis();
        std::printf ("CAL cancel: recording=%d ready=%d startRefused=%d\n", p->isCalRecording() ? 1 : 0,
                     p->isAnalysisReady() ? 1 : 0, cancelOk ? 1 : 0);

        // short capture (< 1 s) -> analysis fails and installs no session
        p->requestCalibrationStart();
        for (int b = 0; b < 8; ++b)
            feedBlock (*p, zeros.data(), b * block, block);
        p->requestCalibrationStop();
        feedBlock (*p, zeros.data(), 0, block);
        const bool shortReady = p->isAnalysisReady();
        const bool shortStarted = p->startCalibrationAnalysis();
        int waited = 0;
        while (p->isCalibrationAnalysisRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
        auto shortRes = p->collectCalibrationAnalysis();
        const bool shortInvalid = shortRes != nullptr && ! shortRes->valid && ! p->hasSession();
        std::printf ("CAL short: ready=%d started=%d invalid=%d err=%s\n", shortReady ? 1 : 0, shortStarted ? 1 : 0,
                     shortInvalid ? 1 : 0, shortRes != nullptr ? shortRes->error.c_str() : "(null)");

        // full-length silence -> "No signal detected", no session, latest result invalid
        p->requestCalibrationStart();
        int blocksFed = 0;
        while (! p->isAnalysisReady() && blocksFed < 2000)
        {
            feedBlock (*p, zeros.data(), (blocksFed * block) % (int) zeros.size(), block);
            ++blocksFed;
        }
        const bool silentReady = p->isAnalysisReady();
        const bool silentStarted = p->startCalibrationAnalysis();
        waited = 0;
        while (p->isCalibrationAnalysisRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
        auto silentRes = p->collectCalibrationAnalysis();
        auto latest = p->getLatestResult();
        const bool silentInvalid = silentRes != nullptr && ! silentRes->valid && ! p->hasSession()
                                   && latest != nullptr && ! latest->valid && latest->error == silentRes->error;
        std::printf ("CAL silence: ready=%d started=%d blocks=%d invalid=%d err=%s\n", silentReady ? 1 : 0,
                     silentStarted ? 1 : 0, blocksFed, silentInvalid ? 1 : 0,
                     silentRes != nullptr ? silentRes->error.c_str() : "(null)");
        if (! cancelOk || ! shortReady || ! shortStarted || ! shortInvalid
            || ! silentReady || ! silentStarted || ! silentInvalid)
        {
            std::printf ("FAIL: calibration cancel/failure handling\n");
            ++fails;
        }
    }

    // UI instantiation + offscreen snapshots
    std::unique_ptr<MicForgeAudioProcessorEditor> ed (dynamic_cast<MicForgeAudioProcessorEditor*> (proc->createEditor()));
    if (ed == nullptr) { std::printf ("FAIL: no editor\n"); ++fails; }
    else
    {
        auto saveSnapshot = [&] (const juce::String& name)
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true);
            juce::File outFile ("build/" + name);
            outFile.deleteFile();
            juce::FileOutputStream stream (outFile);
            if (stream.openedOk())
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, stream);
            }
            return img;
        };

        ed->setSize (880, 1040);
        static const char* moduleNames[] = { "Gate", "Denoise", "EQ", "Compressor", "DeEsser", "Limiter", "Global" };
        for (int i = 0; i < 7; ++i)
        {
            ed->selectModule (i);
            auto img = saveSnapshot (juce::String ("ui_") + moduleNames[i] + ".png");
            if (i == 0)
            {
                std::printf ("UI snapshot %dx%d\n", img.getWidth(), img.getHeight());
                if (img.getWidth() != 880 || img.getHeight() != 1040) ++fails;
            }
        }
        ed->selectModule (0);
        ed->setSize (800, 1000);
        auto small = saveSnapshot ("ui_small.png");
        if (small.getWidth() != 800 || small.getHeight() != 1000) ++fails;

        // The session comes only from Calibrate: the component tree must not expose a Record button.
        {
            juce::StringArray buttonTexts;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                if (auto* b = dynamic_cast<juce::Button*> (&c))
                    buttonTexts.add (b->getButtonText());
                for (auto* child : c.getChildren())
                    walk (*child);
            };
            walk (*ed);
            bool hasRecord = false, hasCalibrate = false;
            for (const auto& t : buttonTexts)
            {
                if (t.containsIgnoreCase ("record")) hasRecord = true;
                if (t.equalsIgnoreCase ("Calibrate")) hasCalibrate = true;
            }
            std::printf ("UI buttons (%d): %s\n", buttonTexts.size(),
                         buttonTexts.joinIntoString (" | ").toRawUTF8());
            if (hasRecord || ! hasCalibrate)
            {
                std::printf ("FAIL: editor exposes a Record button or misses Calibrate\n");
                ++fails;
            }
        }
    }

    // Before (bypass preview) snapshot
    {
        if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (1.0f);
        std::unique_ptr<MicForgeAudioProcessorEditor> edBefore (dynamic_cast<MicForgeAudioProcessorEditor*> (proc->createEditor()));
        if (edBefore != nullptr)
        {
            edBefore->setSize (880, 1040);
            auto img = edBefore->createComponentSnapshot (edBefore->getLocalBounds(), true);
            juce::File outFile ("build/ui_before.png");
            outFile.deleteFile();
            juce::FileOutputStream stream (outFile);
            if (stream.openedOk()) { juce::PNGImageFormat png; png.writeImageToStream (img, stream); }
        }
        if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (0.0f);
    }
    std::printf ("UI snapshots saved to build/ui_*.png\n");

    // A reference overlay at zero or bypass must leave the calibrated DSP unchanged.
    {
        ReferenceSettings profile;
        profile.freq = { 180, 450, 2800, 8000 };
        profile.q = { 1, 1.2f, 1, .8f };
        profile.gain = { 4, -3, 2, 1 };
        profile.makeup = 6;
        const auto json = referenceProfile::toJson (profile);
        for (int mode : { 0, 1, 2, 3 })
        {
            MicForgeAudioProcessor baseline, matched;
            baseline.setPlayConfigDetails (2, 2, sr, 512);
            matched.setPlayConfigDetails (2, 2, sr, 512);
            juce::String warning;
            bool ok = matched.importReferenceProfile (json, warning);
            juce::MemoryBlock stateData;
            matched.getStateInformation (stateData);
            MicForgeAudioProcessor restored;
            restored.setStateInformation (stateData.getData(), (int) stateData.getSize());
            ok = ok && restored.exportReferenceProfile() == matched.exportReferenceProfile();
            auto& state = matched.getAPVTS();
            auto set = [&] (const char* id, float value)
            {
                auto* p = state.getParameter (id);
                p->setValueNotifyingHost (p->convertTo0to1 (value));
            };
            set (pid::referenceAmount, mode == 0 ? 0 : 100);
            set (pid::referenceBypass, mode == 1 ? 1 : 0);
            if (mode >= 2)
            {
                set (pid::compareMatch, 1);
                baseline.getAPVTS().getParameter (pid::compareMatch)->setValueNotifyingHost (1);
            }
            baseline.prepareToPlay (sr, 512);
            matched.prepareToPlay (sr, 512);
            juce::MidiBuffer midi;
            for (int block = 0; block < 24; ++block)
            {
                if (mode == 2 && block == 12) set (pid::referenceBypass, 1);
                if (mode == 3 && block == 12) set (pid::referenceAmount, 0);
                juce::AudioBuffer<float> a (2, 512), b (2, 512);
                for (int c = 0; c < 2; ++c)
                    for (int n = 0; n < 512; ++n)
                        a.setSample (c, n, speech[(size_t) (block*512+n)]);
                b.makeCopyOf (a);
                baseline.processBlock (a, midi);
                matched.processBlock (b, midi);
                for (int c = 0; c < 2; ++c)
                    for (int n = 0; n < 512; ++n)
                        if ((mode < 2 || block >= 12) && a.getSample(c,n) != b.getSample(c,n)) ok = false;
            }
            if (! ok) { std::printf ("FAIL: zero/bypass parity\n"); ++fails; }
        }
    }

    // Dynamics history reports the active detector stages and clears disabled ones.
    {
        MicForgeAudioProcessor dynamics;
        dynamics.setPlayConfigDetails (1, 1, sr, 512);
        dynamics.prepareToPlay (sr, 512);
        juce::MidiBuffer midi;
        auto feed = [&]
        {
            for (int block = 0; block < 24; ++block)
            {
                juce::AudioBuffer<float> audio (1, 512);
                for (int n = 0; n < 512; ++n)
                    audio.setSample (0, n, .15f * std::sin (2 * juce::MathConstants<float>::pi * 440 * (block*512+n) / (float) sr));
                dynamics.processBlock (audio, midi);
            }
        };
        feed();
        auto h = dynamics.getDynamicsHistory();
        bool ok = h.count > 0 && h.frames[h.count-1].input > -40
               && h.frames[h.count-1].gate > -60 && h.frames[h.count-1].compressor > -80;
        for (auto* id : { pid::gateEnabled, pid::compEnabled })
            dynamics.getAPVTS().getParameter (id)->setValueNotifyingHost (0);
        feed();
        h = dynamics.getDynamicsHistory();
        ok = ok && h.count > 0 && h.frames[h.count-1].gate == -120 && h.frames[h.count-1].compressor == -120;
        if (! ok) { std::printf ("FAIL: dynamics detector history\n"); ++fails; }
    }

    // Optional manual bands survive host state and remain outside the reference fit.
    {
        MicForgeAudioProcessor extra;
        auto set = [&] (const char* id, float v)
        {
            auto* p = extra.getAPVTS().getParameter (id);
            if (p) p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        set (pid::extraEqEnabled[0], 1); set (pid::extraEqGain[0], 5);
        set (pid::extraEqEnabled[1], 1); set (pid::extraEqGain[1], -4);
        juce::MemoryBlock state;
        extra.getStateInformation (state);
        MicForgeAudioProcessor restored;
        restored.setStateInformation (state.getData(), (int) state.getSize());
        const auto p = restored.getDisplayedChainParams();
        if (! p.extraEq.enabled[0] || ! p.extraEq.enabled[1] || std::abs (p.extraEq.gain[0] - 5) > .01f
            || std::abs (p.extraEq.gain[1] + 4) > .01f)
        { std::printf ("FAIL: optional EQ state round-trip\n"); ++fails; }
    }

    // Editing the visible matched EQ must be audible, and a fresh match must replace
    // those edits while leaving the calibrated chain available for bypass.
    {
        MicForgeAudioProcessor matched;
        ReferenceSettings profile;
        profile.freq = { 180, 450, 2800, 8000 };
        profile.q = { 1, 1.2f, 1, .8f };
        profile.gain = { 2, -3, 1, 0 };
        const auto original = referenceProfile::toJson (profile);
        juce::String warning;
        bool ok = matched.importReferenceProfile (original, warning);
        std::array<float, reference::bands> inputShape {};
        const auto initialCurve = predictReferenceEqShape (inputShape, matched.getDisplayedChainParams(), 48000);
        const auto baseGain = matched.getAPVTS().getRawParameterValue (pid::eqGain[0])->load();
        matched.setDisplayedEqValue (pid::eqGain[0], 9);
        const auto editedCurve = predictReferenceEqShape (inputShape, matched.getDisplayedChainParams(), 48000);
        ok = ok && initialCurve != editedCurve;
        auto disabled = matched.getDisplayedChainParams();
        disabled.eqEnabled = false;
        ok = ok && predictReferenceEqShape (inputShape, disabled, 48000) == inputShape;
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 9) < .001f;
        ok = ok && matched.getAPVTS().getRawParameterValue (pid::eqGain[0])->load() == baseGain;
        const auto edited = matched.exportReferenceProfile();
        MicForgeAudioProcessor restored;
        ok = ok && restored.importReferenceProfile (edited, warning);
        ok = ok && std::abs (restored.getDisplayedChainParams().eqGain[0] - 9) < .001f;
        ok = ok && matched.importReferenceProfile (original, warning);
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 2) < .001f;
        auto* amount = matched.getAPVTS().getParameter (pid::referenceAmount);
        amount->setValueNotifyingHost (amount->convertTo0to1 (50));
        matched.setDisplayedEqValue (pid::eqGain[0], 3);
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 3) < .001f;
        amount->setValueNotifyingHost (0);
        ok = ok && matched.getDisplayedChainParams().eqGain[0] == baseGain;
        if (! ok) { std::printf ("FAIL: matched EQ editing and replacement\n"); ++fails; }
    }

    // Re-selecting the same recording replaces manual edits with the new fit.
    {
        juce::TemporaryFile referenceFile (".wav");
        bool ok = false;
        {
            std::unique_ptr<juce::OutputStream> stream (referenceFile.getFile().createOutputStream().release());
            juce::WavAudioFormat wav;
            auto options = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24);
            auto writer = stream != nullptr ? wav.createWriterFor (stream, options) : nullptr;
            if (writer != nullptr)
            {
                juce::AudioBuffer<float> data (1, (int) (sr * 3));
                data.copyFrom (0, 0, speech.data(), data.getNumSamples());
                ok = writer->writeFromAudioSampleBuffer (data, 0, data.getNumSamples());
            }
        }
        auto runMatch = [&]
        {
            if (! proc->startReferenceMatch (referenceFile.getFile())) return false;
            for (int ms = 0; proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            return proc->collectReferenceMatch (status) && status.startsWith ("Reference matched:");
        };
        ok = ok && runMatch();
        const auto first = proc->getDisplayedChainParams().eqGain;
        proc->setDisplayedEqValue (pid::eqGain[0], first[0] > 0 ? -9.0f : 9.0f);
        ok = ok && std::abs (proc->getDisplayedChainParams().eqGain[0] - first[0]) > 1;
        ok = ok && runMatch();
        const auto second = proc->getDisplayedChainParams().eqGain;
        for (int i = 0; i < 4; ++i) ok = ok && std::abs (first[i] - second[i]) < .001f;
        if (! ok) { std::printf ("FAIL: re-matching did not replace manual EQ\n"); ++fails; }
    }

    {
        const juce::File wrongRate ("Tests/fixtures/reference/clean_reference.wav");
        if (! proc->startReferenceMatch (wrongRate)) ++fails;
        else
        {
            for (int ms = 0; proc->isReferenceMatchRunning() && ms < 10000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            if (! proc->collectReferenceMatch (status) || ! status.contains ("sample rate")) ++fails;
        }
    }

    // Exercise the file reader and background match when the reference fixture exists.
    {
        const juce::File reference ("build/reference/markiplier_take_2_299s.wav");
        if (reference.existsAsFile())
        {
            const bool started = proc->startReferenceMatch (reference);
            for (int ms = 0; started && proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            const bool collected = started && proc->collectReferenceMatch (status);
            std::printf ("REFERENCE file: started=%d collected=%d %s\n", started, collected, status.toRawUTF8());
            if (! collected || ! status.startsWith ("Reference matched:")) ++fails;
            const bool restarted = proc->startReferenceMatch (reference);
            if (restarted)
            {
                if (auto* p = proc->getAPVTS().getParameter (pid::inputGain))
                    p->setValueNotifyingHost (p->getValue() > .5f ? .4f : .6f);
                for (int ms = 0; proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                    juce::Thread::sleep (10);
                juce::String discarded;
                if (! proc->collectReferenceMatch (discarded) || ! discarded.contains ("discarded")) ++fails;
            }
            else ++fails;
        }
    }

    {
        MicForgeAudioProcessor source, restored;
        std::array<float, 513> noise {};
        noise.fill (0.002f);
        source.setNoiseProfile (noise);
        auto* gain = source.getAPVTS().getParameter (pid::inputGain);
        gain->setValueNotifyingHost (gain->convertTo0to1 (7.5f));
        ReferenceSettings reference;
        reference.freq = { 180, 450, 2800, 8000 };
        reference.q = { 1, 1.2f, 1, .8f };
        reference.gain = { 2, -3, 1, 0 };
        juce::String error;
        bool ok = source.importReferenceProfile (referenceProfile::toJson (reference), error);
        auto preset = source.createPresetXml();
        ok = ok && preset != nullptr && restored.restorePresetXml (*preset, error);
        if (ok)
        {
            const auto saved = source.createPresetXml();
            const auto loaded = restored.createPresetXml();
            ok = saved && loaded
                && saved->getFirstChildElement()->getStringAttribute ("noiseProfile")
                    == loaded->getFirstChildElement()->getStringAttribute ("noiseProfile")
                && restored.exportReferenceProfile() == source.exportReferenceProfile()
                && std::abs (restored.getAPVTS().getRawParameterValue (pid::inputGain)->load() - 7.5f) < .01f;
        }
        juce::XmlElement invalid ("MicForgePreset");
        invalid.setAttribute ("version", 999);
        ok = ! restored.restorePresetXml (invalid, error) && ok;
        if (! ok) { std::printf ("FAIL: preset round trip or validation\n"); ++fails; }
    }

    {
        MicForgeAudioProcessor subject, defaults;
        std::array<float, 513> noise {};
        noise.fill (0.002f);
        subject.setNoiseProfile (noise);
        ReferenceSettings reference;
        reference.freq = { 200, 500, 3000, 9000 };
        reference.q = { 1, 1.2f, 1, .8f };
        reference.gain = { 5, -4, 3, 2 };
        juce::String error;
        bool ok = subject.importReferenceProfile (referenceProfile::toJson (reference), error);
        auto* extra = subject.getAPVTS().getParameter (pid::extraEqEnabled[0]);
        extra->setValueNotifyingHost (1);
        ok = ok && subject.isEditingReferenceEq();
        const auto before = subject.createPresetXml();
        subject.resetToDefaults();
        const auto after = subject.createPresetXml();
        const auto actualEq = subject.getDisplayedChainParams();
        const auto defaultEq = defaults.getDisplayedChainParams();
        bool eqMatches = std::abs (actualEq.hpfHz - defaultEq.hpfHz) < .01f;
        for (int i = 0; i < 4; ++i)
            eqMatches = eqMatches && std::abs (actualEq.eqFreq[i] - defaultEq.eqFreq[i]) < .01f
                && std::abs (actualEq.eqGain[i] - defaultEq.eqGain[i]) < .001f
                && std::abs (actualEq.eqQ[i] - defaultEq.eqQ[i]) < .001f;
        ok = ok && subject.exportReferenceProfile().isEmpty() && ! subject.isEditingReferenceEq()
            && ! subject.getReferencePlot().hasPlot
            && eqMatches
            && before && after
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile").isNotEmpty()
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile")
                == after->getFirstChildElement()->getStringAttribute ("noiseProfile");
        for (auto* parameter : subject.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                ok = ok && std::abs (ranged->getValue() - ranged->getDefaultValue()) < .00001f;
        if (! ok) { std::printf ("FAIL: reset with active reference match\n"); ++fails; }
    }

    std::printf ("\n%s (%d failures)\n", fails == 0 ? "PROCESSOR TESTS PASSED" : "PROCESSOR TESTS FAILED", fails);
    return fails;
}
