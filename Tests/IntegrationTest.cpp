// End-to-end integration test against a real microphone recording
// (clipper/voices/Recording (76).wav): calibrate, process, record a session,
// export raw/processed WAVs, and verify Before/After audition.

#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace turdpolish;

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;

int failures = 0;

void check (bool condition, const char* what)
{
    if (! condition)
    {
        std::printf ("  FAIL: %s\n", what);
        ++failures;
    }
    else
    {
        std::printf ("  ok:   %s\n", what);
    }
}

struct Fixture
{
    std::vector<float> mono;
    double sampleRate = 0.0;
    juce::String path;
};

bool loadRecording (Fixture& out, const juce::String& arg)
{
    juce::Array<juce::File> candidates;
    if (arg.isNotEmpty())
        candidates.add (juce::File (arg));
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    candidates.add (cwd.getChildFile ("..").getChildFile ("clipper").getChildFile ("voices").getChildFile ("Recording (76).wav"));
    candidates.add (cwd.getParentDirectory().getChildFile ("clipper").getChildFile ("voices").getChildFile ("Recording (76).wav"));
    candidates.add (juce::File ("C:\\Users\\alexa\\Documents\\projects\\clipper\\voices\\Recording (76).wav"));

    for (const auto& f : candidates)
    {
        if (! f.existsAsFile())
            continue;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (f.createInputStream().release(), true));
        if (reader == nullptr || reader->numChannels == 0 || reader->lengthInSamples <= 0)
            continue;
        const int n = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> buf ((int) reader->numChannels, n);
        reader->read (&buf, 0, n, 0, true, true);
        out.mono.assign ((size_t) n, 0.0f);
        for (int c = 0; c < buf.getNumChannels(); ++c)
            for (int i = 0; i < n; ++i)
                out.mono[(size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
        out.sampleRate = reader->sampleRate;
        out.path = f.getFullPathName();
        return true;
    }
    return false;
}

std::vector<float> readWavMono (const juce::File& file)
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

double rmsDb (const std::vector<float>& v, int from, int to)
{
    from = std::max (0, from);
    to = std::min ((int) v.size(), to);
    if (to <= from) return -120.0;
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += (double) v[(size_t) i] * v[(size_t) i];
    return 10.0 * std::log10 (sum / (double) (to - from) + 1.0e-15);
}

float windowPeakDb (const std::vector<float>& v, int from, int to)
{
    float peak = 0.0f;
    for (int i = std::max (0, from); i < std::min ((int) v.size(), to); ++i) peak = std::max (peak, std::abs (v[(size_t) i]));
    return gainToDb (peak);
}

/** Windowed active/pause classification from the raw signal (50 ms windows). */
struct WindowStats
{
    int activeCount = 0, pauseCount = 0;
    int activeDropped = 0;
    double activeRawSum = 0.0, activeWetSum = 0.0; // mean-square sums
    int pauseSamples = 0;
    double pauseRawSq = 0.0, pauseWetSq = 0.0;
    double dot = 0.0, rawSq = 0.0, wetSq = 0.0;
    float wetPeak = 0.0f;
};

WindowStats analyse (const std::vector<float>& dry, const std::vector<float>& wet)
{
    const int n = std::min ((int) dry.size(), (int) wet.size());
    const int win = (int) (0.05 * kSampleRate);
    WindowStats s;
    std::vector<double> activeWetDb;

    for (int i = 0; i < n; ++i)
    {
        s.wetPeak = std::max (s.wetPeak, std::abs (wet[(size_t) i]));
        s.dot += (double) dry[(size_t) i] * wet[(size_t) i];
        s.rawSq += (double) dry[(size_t) i] * dry[(size_t) i];
        s.wetSq += (double) wet[(size_t) i] * wet[(size_t) i];
    }

    for (int start = win; start + win <= n; start += win)
    {
        const double rawDb = rmsDb (dry, start, start + win);
        const double wetDb = rmsDb (wet, start, start + win);
        if (rawDb > -35.0)
        {
            ++s.activeCount;
            s.activeRawSum += rawDb;
            s.activeWetSum += wetDb;
            activeWetDb.push_back (wetDb);
        }
        else if (rawDb < -50.0)
        {
            ++s.pauseCount;
            s.pauseRawSq += (double) rmsDb (dry, start, start + win);
            s.pauseWetSq += (double) wetDb;
        }
    }

    if (! activeWetDb.empty())
    {
        std::vector<double> sorted = activeWetDb;
        std::sort (sorted.begin(), sorted.end());
        const double median = sorted[sorted.size() / 2];
        for (double d : activeWetDb)
            if (d < median - 15.0) ++s.activeDropped;
    }
    return s;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    Fixture rec;
    const juce::String arg = argc > 1 ? juce::String (argv[1]) : juce::String();
    if (! loadRecording (rec, arg))
    {
        std::printf ("INTEGRATION SKIPPED: real voice fixture not found "
                     "(pass the WAV path as the first argument)\n");
        return 0;
    }
    const int total = (int) rec.mono.size();
    std::printf ("INTEGRATION fixture: %s\n", rec.path.toRawUTF8());
    std::printf ("  %.2f s, %.1f kHz, peak %.1f dBFS, rms %.1f dBFS\n",
                 (double) total / rec.sampleRate, rec.sampleRate / 1000.0,
                 windowPeakDb (rec.mono, 0, total), rmsDb (rec.mono, 0, total));

    if (std::abs (rec.sampleRate - kSampleRate) > 1.0)
    {
        std::printf ("INTEGRATION FAILED: fixture must be 48 kHz (got %.0f)\n", rec.sampleRate);
        return 1;
    }

    // Windows chosen from the recording's level profile:
    //  - calibration 21.5..29.5 s: speech plus a couple of pauses, including a deep one (25.2..26.0 s)
    //  - session    40.0..50.0 s: continuous speech with a deep pause around 48.0..49.3 s
    const int calStart = (int) (21.5 * kSampleRate);
    const int calLen = (int) (8.0 * kSampleRate);
    const int sesStart = (int) (40.0 * kSampleRate);
    const int sesLen = (int) (10.0 * kSampleRate);
    if (calStart + calLen > total || sesStart + sesLen > total)
    {
        std::printf ("INTEGRATION FAILED: fixture shorter than expected\n");
        return 1;
    }

    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    proc->setPlayConfigDetails (2, 2, kSampleRate, kBlock);
    proc->prepareToPlay (kSampleRate, kBlock);

    auto feedRange = [&] (int start, int length) -> bool
    {
        bool ok = true;
        juce::MidiBuffer midi;
        for (int pos = 0; pos < length; pos += kBlock)
        {
            const int n = std::min (kBlock, length - pos);
            juce::AudioBuffer<float> buf (2, n);
            for (int i = 0; i < n; ++i)
            {
                const float v = rec.mono[(size_t) (start + pos + i)];
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            proc->processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float y = buf.getSample (c, i);
                    if (! std::isfinite (y) || std::abs (y) > 4.0f) ok = false;
                }
        }
        return ok;
    };

    // ---- 1. Guided calibration from real speech ----
    // The guided flow records three independent takes: room noise (open mic, real pauses from
    // the same recording), normal speech (real speech 21.5..29.5 s), and an optional loud take
    // (real speech 21.5..26.5 s amplified to a loud, unclipped level).
    std::printf ("\n[1] Guided calibration on real speech (noise + 21.5..29.5 s + loud)\n");
    auto grab = [&] (double from, double to)
    {
        std::vector<float> out;
        const int a = (int) (from * kSampleRate);
        const int b = std::min ((int) rec.mono.size(), (int) (to * kSampleRate));
        for (int i = a; i < b; ++i) out.push_back (rec.mono[(size_t) i]);
        return out;
    };
    std::vector<float> noiseTake;
    {
        static const std::pair<double, double> quiet[] = {
            { 48.04, 49.60 }, { 25.20, 26.18 }, { 50.14, 50.84 }, { 64.26, 64.86 }, { 0.00, 0.48 }
        };
        const int fade = (int) (0.005 * kSampleRate);
        for (const auto& q : quiet)
        {
            auto seg = grab (q.first, q.second);
            for (int i = 0; i < fade && i < (int) seg.size(); ++i)
            {
                const float g = (float) i / (float) fade;
                seg[(size_t) i] *= g;
                seg[(size_t) (seg.size() - 1 - (size_t) i)] *= g;
            }
            noiseTake.insert (noiseTake.end(), seg.begin(), seg.end());
        }
        noiseTake.resize ((size_t) (4.0 * kSampleRate));
    }
    std::vector<float> speechTake;
    for (int i = 0; i < calLen; ++i) speechTake.push_back (rec.mono[(size_t) (calStart + i)]);
    std::vector<float> loudTake = grab (21.5, 26.5);
    {
        float pk = 0.0f;
        for (float v : loudTake) pk = std::max (pk, std::abs (v));
        const float g = pk > 1.0e-5f ? 0.8f / pk : 1.0f;
        for (auto& v : loudTake) v *= g;
    }

    auto feedBuffer = [&] (const std::vector<float>& data) -> bool
    {
        bool ok = true;
        juce::MidiBuffer midi;
        for (int pos = 0; pos < (int) data.size(); pos += kBlock)
        {
            const int n = std::min (kBlock, (int) data.size() - pos);
            juce::AudioBuffer<float> buf (2, n);
            for (int i = 0; i < n; ++i)
            {
                buf.setSample (0, i, data[(size_t) (pos + i)]);
                buf.setSample (1, i, data[(size_t) (pos + i)]);
            }
            proc->processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float y = buf.getSample (c, i);
                    if (! std::isfinite (y) || std::abs (y) > 4.0f) ok = false;
                }
        }
        return ok;
    };
    auto captureTake = [&] (CalibrationTake take, const std::vector<float>& data)
    {
        proc->requestCalibrationStart (take);
        const bool okFeed = feedBuffer (data);
        return okFeed && ! proc->isCalRecording() && proc->isAnalysisReady()
               && proc->storeCalibrationTake (take);
    };
    const bool tookNoise = captureTake (CalibrationTake::noise, noiseTake);
    const bool tookSpeech = captureTake (CalibrationTake::speech, speechTake);
    const bool tookLoud = captureTake (CalibrationTake::loud, loudTake);
    std::printf ("  takes: noise=%d(%.2fs) speech=%d(%.2fs) loud=%d(%.2fs)\n",
                 tookNoise ? 1 : 0, proc->getCalibrationTakeSeconds (CalibrationTake::noise),
                 tookSpeech ? 1 : 0, proc->getCalibrationTakeSeconds (CalibrationTake::speech),
                 tookLoud ? 1 : 0, proc->getCalibrationTakeSeconds (CalibrationTake::loud));
    check (tookNoise && tookSpeech && tookLoud, "all three guided takes captured and stored");
    const auto result = proc->runCalibrationAnalysis();
    for (const auto& note : result.notes)
        std::printf ("  note: %s\n", note.c_str());
    std::printf ("  measured: noise=%.1f dBFS speech=%.1f dBFS SNR=%.1f dB peak=%.1f dBFS spread=%.1f dB sibilance=%.1f dB\n",
                 result.noiseFloorDb, result.speechLevelDb, result.snrDb, result.peakDb,
                 result.dynamicSpreadDb, result.sibilanceRatioDb);
    std::printf ("  loud fit: usedLoud=%d normalGR=%.2f dB loudLimiterGR=%.2f dB\n",
                 result.usedLoudTake ? 1 : 0, result.normalSpeechGrDb, result.loudLimiterGrDb);
    std::printf ("  auto: inputTrim=%+.1f dB gate=%.1f dB (range %.0f, lookahead %.0f ms, attack %.0f ms) "
                 "comp=%.1f:1 @ %.1f dB makeup %+.1f dB de-ess %.0f Hz @ %.1f dB (ratio %.1f) limiter %.1f dB\n",
                 result.values.inputGainDb, result.values.gateThresholdDb, result.values.gateRangeDb,
                 result.values.gateLookaheadMs, result.values.gateAttackMs,
                 result.values.compRatio, result.values.compThresholdDb, result.values.compMakeupDb,
                 result.values.deessFreq, result.values.deessThresholdDb, result.values.deessRatio,
                 result.values.limiterCeilingDb);

    check (result.valid, "calibration result is valid");
    check (result.usedLoudTake, "loud take was used to fit compressor and limiter");
    check (result.noiseFloorDb < -40.0f && result.noiseFloorDb > -80.0f, "noise floor is a plausible microphone noise level");
    check (result.speechLevelDb > -40.0f && result.speechLevelDb < -10.0f, "speech level is plausible");
    check (result.snrDb > 15.0f, "SNR is healthy (real speech well above noise)");
    const auto& av = result.values;
    check (av.gateThresholdDb > result.noiseFloorDb + 3.0f && av.gateThresholdDb < result.speechLevelDb - 2.0f,
           "gate threshold sits between noise floor and speech level");
    check (av.gateLookaheadMs >= av.gateAttackMs, "gate lookahead covers the attack time");
    check (av.deessFreq >= 4000.0f && av.deessFreq <= 9000.0f, "de-esser frequency in the sibilance band");
    check (av.inputGainDb >= -18.0f && av.inputGainDb <= 24.0f, "input trim within range");
    check (std::abs (proc->getAPVTS().getRawParameterValue (pid::gateThreshold)->load() - av.gateThresholdDb) < 0.2f,
           "calibration values were applied to the live parameters");
    check (proc->getLatestResult() != nullptr, "calibration result is queryable for the UI");
    // Session = noise 4 s + 250 ms gap + speech 8 s + 250 ms gap + loud 5 s.
    check (proc->hasSession() && std::abs (proc->getSessionDurationSeconds() - 17.5f) < 0.05f,
           "guided takes become the concatenated audition session right away");
    {
        const auto wf = proc->getSessionWaveformMinMax (64, false);
        float pk = 0.0f;
        for (float v : wf) pk = std::max (pk, std::abs (v));
        check (wf.size() == 128 && pk > 0.5f, "calibration session has a drawable waveform");
    }

    // ---- 2. Record a session with the real voice ----
    std::printf ("\n[2] Session record + offline render + WAV export\n");
    const juce::File outDir ("build/integration_sessions");
    outDir.deleteRecursively();
    outDir.createDirectory();
#ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", outDir.getFullPathName().toRawUTF8());
#endif
    proc->requestSessionStart();
    check (feedRange (sesStart, sesLen), "live processing stays finite while recording session");
    proc->requestSessionStop();
    {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> flush (2, kBlock);
        proc->processBlock (flush, midi);
    }
    juce::String saveMsg;
    const bool finalized = proc->finalizeSession (&saveMsg);
    std::printf ("  %s\n", saveMsg.toRawUTF8());
    check (finalized && proc->hasSession(), "session finalized");
    check (std::abs (proc->getSessionDurationSeconds() - 10.0f) < 0.05f, "session duration is ~10 s");

    auto rawFiles = outDir.findChildFiles (juce::File::findFiles, false, "*-raw.wav");
    auto wetFiles = outDir.findChildFiles (juce::File::findFiles, false, "*-processed.wav");
    check (rawFiles.size() == 1 && wetFiles.size() == 1, "one raw + one processed WAV written");
    if (rawFiles.size() != 1 || wetFiles.size() != 1)
    {
        std::printf ("\nINTEGRATION TESTS FAILED (%d failures)\n", failures);
        return 1;
    }
    const auto raw = readWavMono (rawFiles[0]);
    const auto wet = readWavMono (wetFiles[0]);
    check (! raw.empty() && raw.size() == wet.size(), "exported WAVs are non-empty and equal length");
    if (raw.empty() || raw.size() != wet.size())
    {
        std::printf ("\nINTEGRATION TESTS FAILED (%d failures)\n", failures);
        return 1;
    }

    // Raw side must be the untouched microphone signal in this window. Only the 6 ms
    // edge fades (click protection) may differ at the very start/end.
    {
        const int fade = (int) std::ceil (kSampleRate * 0.006) + 2;
        double maxErr = 0.0;
        for (int i = fade; i < sesLen - fade && i < (int) raw.size(); ++i)
            maxErr = std::max (maxErr, (double) std::abs (raw[(size_t) i] - rec.mono[(size_t) (sesStart + i)]));
        const double edgePeak = std::max ((double) std::abs (raw.front()), (double) std::abs (raw.back()));
        std::printf ("  raw WAV vs fixture: interior max error %.2e, edge fade peak %.2e\n", maxErr, edgePeak);
        check (maxErr < 2.0e-4, "raw side matches the real recording (24-bit rounding only)");
        check (edgePeak < 1.0e-3, "raw side has click-free edge fades");
    }

    const auto stats = analyse (raw, wet);
    const double rawPeakDb = windowPeakDb (raw, 0, (int) raw.size());
    const double wetPeakDb = windowPeakDb (wet, 0, (int) wet.size());
    const double rawRmsDb = rmsDb (raw, 0, (int) raw.size());
    const double wetRmsDb = rmsDb (wet, 0, (int) wet.size());
    const double avgActiveRawDb = stats.activeRawSum / std::max (1, stats.activeCount);
    const double avgActiveWetDb = stats.activeWetSum / std::max (1, stats.activeCount);
    const double avgPauseRawDb = stats.pauseRawSq / std::max (1, stats.pauseCount);
    const double avgPauseWetDb = stats.pauseWetSq / std::max (1, stats.pauseCount);
    const double corr = stats.dot / std::sqrt (std::max (1.0e-20, stats.rawSq * stats.wetSq));

    std::printf ("  peak: raw %.1f dBFS -> wet %.1f dBFS (ceiling %.1f dBFS)\n", rawPeakDb, wetPeakDb, av.limiterCeilingDb);
    std::printf ("  overall rms: raw %.1f dBFS -> wet %.1f dBFS\n", rawRmsDb, wetRmsDb);
    std::printf ("  active windows (%d): raw %.1f dBFS -> wet %.1f dBFS; dropped below median-15 dB: %d\n",
                 stats.activeCount, avgActiveRawDb, avgActiveWetDb, stats.activeDropped);
    // Steady deep pause in the window (session 8.50..9.25 s = fixture 48.50..49.25 s).
    const int steadyP0 = (int) (8.50 * kSampleRate), steadyP1 = (int) (9.25 * kSampleRate);
    const double steadyRawDb = rmsDb (raw, steadyP0, steadyP1);
    const double steadyWetDb = rmsDb (wet, steadyP0, steadyP1);
    std::printf ("  steady deep pause (8.50..9.25 s): raw %.1f dBFS -> wet %.1f dBFS (%.1f dB reduction)\n",
                 steadyRawDb, steadyWetDb, steadyRawDb - steadyWetDb);
    std::printf ("  pause windows (%d): raw %.1f dBFS -> wet %.1f dBFS (%.1f dB reduction; includes release tails)\n",
                 stats.pauseCount, avgPauseRawDb, avgPauseWetDb, avgPauseRawDb - avgPauseWetDb);
    std::printf ("  raw/wet active correlation: %.3f\n", corr);

    check (stats.wetPeak <= dbToGain (av.limiterCeilingDb) * 1.03f, "limiter ceiling respected");
    check (wetPeakDb > -12.0, "processed voice is not collapsing into the limiter");
    check (corr > 0.5, "processed voice stays coherent with the raw voice (no dropouts / polarity flip)");
    check (avgActiveWetDb > avgActiveRawDb + 1.0, "calibrated input trim raises speech toward the target level");
    check (avgActiveWetDb > -26.0 && avgActiveWetDb < -11.0, "processed speech sits at a sensible level");
    check (stats.activeDropped <= std::max (1, stats.activeCount / 50), "gate does not chop active speech");
    check (stats.pauseCount >= 5, "window contains enough pauses to judge noise handling");
    check (steadyRawDb < -55.0, "reference pause is genuinely quiet in the raw recording");
    check (steadyWetDb < steadyRawDb - 15.0 && steadyWetDb < -75.0, "steady pause noise is removed (gate + denoiser, >= 15 dB)");
    check (avgPauseWetDb < avgPauseRawDb - 5.0, "all pause windows (incl. release tails) are quieter than raw");
    check (avgPauseWetDb - avgActiveWetDb < -20.0, "processed speech-to-pause separation is clean");

    // ---- 3. Before/After audition from the session buffer ----
    std::printf ("\n[3] Session audition: Before vs After\n");
    if (auto* cm = proc->getAPVTS().getParameter (pid::compareMatch))
        cm->setValueNotifyingHost (0.0f); // raw checks first, level matching off
    auto setMatch = [&] (bool on)
    {
        if (auto* cm = proc->getAPVTS().getParameter (pid::compareMatch))
            cm->setValueNotifyingHost (on ? 1.0f : 0.0f);
    };
    auto playSession = [&] (bool before) -> std::vector<float>
    {
        if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry))
            cp->setValueNotifyingHost (before ? 1.0f : 0.0f);
        proc->setSessionLoop (false);
        proc->requestSessionPlay();
        std::vector<float> out;
        out.reserve (wet.size() + kBlock * 2);
        juce::MidiBuffer midi;
        const int maxBlocks = (int) std::ceil ((double) wet.size() / (double) kBlock) + 4;
        for (int b = 0; b < maxBlocks; ++b)
        {
            juce::AudioBuffer<float> buf (2, kBlock);
            proc->processBlock (buf, midi);
            for (int i = 0; i < kBlock; ++i) out.push_back (buf.getSample (0, i));
            if (b > 1 && ! proc->isSessionPlaying()) break;
        }
        return out;
    };

    const auto afterOut = playSession (false);
    const auto beforeOut = playSession (true);
    const int cmpLen = (int) wet.size() - kBlock;
    check (afterOut.size() >= wet.size(), "After playback returns the whole session");
    if (afterOut.size() >= wet.size() && beforeOut.size() >= raw.size())
    {
        const auto relErrDb = [] (const std::vector<float>& a, const std::vector<float>& b, int n)
        {
            double err = 0.0, sig = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double d = (double) a[(size_t) i] - (double) b[(size_t) i];
                err += d * d; sig += (double) b[(size_t) i] * b[(size_t) i];
            }
            return 10.0 * std::log10 (std::max (err, 1.0e-20) / std::max (sig, 1.0e-20));
        };
        const double afterVsWet = relErrDb (afterOut, wet, cmpLen);
        const double beforeVsRaw = relErrDb (beforeOut, raw, cmpLen);
        const double beforeVsWet = relErrDb (beforeOut, wet, cmpLen);
        std::printf ("  play After vs processed WAV: %.1f dB error; play Before vs raw WAV: %.1f dB; Before vs processed: %.1f dB\n",
                     afterVsWet, beforeVsRaw, beforeVsWet);
        check (afterVsWet < -60.0, "After audition reproduces the processed session (latency-aligned)");
        check (beforeVsRaw < -60.0, "Before audition reproduces the raw microphone (latency-aligned)");
        check (beforeVsWet > -20.0, "Before and After are clearly different (audible A/B)");

        // Level match: both sides play at the same loudness, no side clips, so volume cannot bias the A/B.
        setMatch (true);
        const auto afterMatched = playSession (false);
        const auto beforeMatched = playSession (true);
        const int mN = std::min ({ (int) beforeMatched.size(), (int) afterMatched.size(), (int) wet.size() }) - kBlock;
        const double wetR = rmsDb (wet, 0, mN);
        const double afterMatchedR = rmsDb (afterMatched, 0, mN);
        const double beforeMatchedR = rmsDb (beforeMatched, 0, mN);
        const double rawR = rmsDb (raw, 0, mN);
        const double gain = proc->getSessionMatchGain();
        const double trim = proc->getSessionMatchTrim();
        std::printf ("  level matched: Before gain=%.3f (%+.1f dB), After trim=%.3f (%+.1f dB) -> Before %.2f dBFS, After %.2f dBFS (raw %.2f, processed %.2f)\n",
                     gain, 20.0 * std::log10 (gain), trim, 20.0 * std::log10 (trim),
                     beforeMatchedR, afterMatchedR, rawR, wetR);
        check (std::abs (beforeMatchedR - afterMatchedR) < 0.15, "level-matched Before and After play at equal loudness");
        check (beforeMatchedR - rawR > 2.0, "level matching raises the raw side toward processed loudness");
        check (wetR - afterMatchedR > 0.5, "level matching trims the louder processed side so raw can fit without clipping");
        setMatch (false);
    }

    if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry))
        cp->setValueNotifyingHost (0.0f);

    // ---- 4. Session waveform for the UI ----
    const auto wave = proc->getSessionWaveformMinMax (160, false);
    float waveMin = 0.0f, waveMax = 0.0f;
    for (int i = 0; i < (int) wave.size(); i += 2)
    {
        waveMin = std::min (waveMin, wave[(size_t) i]);
        waveMax = std::max (waveMax, wave[(size_t) (i + 1)]);
    }
    std::printf ("\n[4] Session waveform buckets: %zu, range %.2f..%.2f\n", wave.size() / 2, waveMin, waveMax);
    check (wave.size() == 320 && waveMax > 0.5f && waveMin < -0.5f, "session waveform is populated and normalised");

    std::printf ("\n%s (%d failures)\n", failures == 0 ? "INTEGRATION TESTS PASSED" : "INTEGRATION TESTS FAILED", failures);
    return failures;
}
