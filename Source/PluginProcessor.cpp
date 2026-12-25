#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <locale>
#include <sstream>

using namespace turdpolish;

namespace
{
bool parseFiniteNumber (const juce::String& text, double& value)
{
    std::istringstream input (text.trim().toStdString());
    input.imbue (std::locale::classic());
    return (input >> value) && input.eof() && std::isfinite (value);
}

std::optional<CalibrationLevels> readCalibrationLevels (const juce::ValueTree& state)
{
    double noise = 0.0, speech = 0.0, snr = 0.0;
    if (! parseFiniteNumber (state.getProperty ("calNoiseFloorDb").toString(), noise)
        || ! parseFiniteNumber (state.getProperty ("calSpeechLevelDb").toString(), speech)
        || ! parseFiniteNumber (state.getProperty ("calSnrDb").toString(), snr)
        || noise < -200.0 || noise > 24.0 || speech < -200.0 || speech > 24.0 || snr < 0.0 || snr > 224.0)
        return std::nullopt;
    return CalibrationLevels { (float) noise, (float) speech, (float) snr };
}

void applyEdgeFades (std::vector<float>& samples, double sampleRate, float ms = 6.0f)
{
    const int n = (int) samples.size();
    const int fade = std::min (n / 2, (int) std::round (sampleRate * (double) ms * 0.001));
    if (fade <= 0)
        return;
    for (int i = 0; i < fade; ++i)
    {
        const float g = smoothStep ((float) (i + 1) / (float) (fade + 1));
        samples[(size_t) i] *= g;
        samples[(size_t) (n - 1 - i)] *= g;
    }
}

/** Single mapping from calibrated AutoValues to parameter id + value, shared by the live
    parameter write (applyAutoValues) and the offline wet render of the calibration capture. */
template <typename Setter>
void visitAutoValues (const AutoValues& av, Setter&& set)
{
    set (pid::inputGain, av.inputGainDb);

    set (pid::gateEnabled, av.gateEnabled ? 1.0f : 0.0f);
    set (pid::gateThreshold, av.gateThresholdDb);
    set (pid::gateCloseOffset, av.gateCloseOffsetDb);
    set (pid::gateRange, av.gateRangeDb);
    set (pid::gateAttack, av.gateAttackMs);
    set (pid::gateHold, av.gateHoldMs);
    set (pid::gateRelease, av.gateReleaseMs);
    set (pid::gateLookahead, av.gateLookaheadMs);
    set (pid::gateScFreq, av.gateScFreq);

    set (pid::nrEnabled, av.nrEnabled ? 1.0f : 0.0f);
    set (pid::nrStrength, av.nrStrength);

    set (pid::eqEnabled, av.eqEnabled ? 1.0f : 0.0f);
    set (pid::eqHpfFreq, av.hpfHz);
    for (int i = 0; i < 4; ++i)
    {
        set (pid::eqFreq[i], av.eqFreq[(size_t) i]);
        set (pid::eqGain[i], av.eqGain[(size_t) i]);
        set (pid::eqQ[i], av.eqQ[(size_t) i]);
    }

    set (pid::compEnabled, 1.0f);
    set (pid::compThreshold, av.compThresholdDb);
    set (pid::compRatio, av.compRatio);
    set (pid::compAttack, av.compAttackMs);
    set (pid::compRelease, av.compReleaseMs);
    set (pid::compMakeup, av.compMakeupDb);
    set (pid::compKnee, av.compKneeDb);

    set (pid::deessEnabled, av.deessEnabled ? 1.0f : 0.0f);
    set (pid::deessFreq, av.deessFreq);
    set (pid::deessThreshold, av.deessThresholdDb);
    set (pid::deessRatio, av.deessRatio);
    set (pid::deessMaxReduction, av.deessMaxReductionDb);

    set (pid::limiterEnabled, 1.0f);
    set (pid::limiterCeiling, av.limiterCeilingDb);
}

ChainParams paramsWithAutoValues (ChainParams p, const AutoValues& av)
{
    visitAutoValues (av, [&p] (const char* id, float v)
    {
        auto is = [id] (const char* other) { return std::strcmp (id, other) == 0; };
        if (is (pid::inputGain)) p.inputGainDb = v;
        else if (is (pid::gateEnabled)) p.gateEnabled = v > 0.5f;
        else if (is (pid::gateThreshold)) p.gateThresholdDb = v;
        else if (is (pid::gateCloseOffset)) p.gateCloseOffsetDb = v;
        else if (is (pid::gateRange)) p.gateRangeDb = v;
        else if (is (pid::gateAttack)) p.gateAttackMs = v;
        else if (is (pid::gateHold)) p.gateHoldMs = v;
        else if (is (pid::gateRelease)) p.gateReleaseMs = v;
        else if (is (pid::gateLookahead)) p.gateLookaheadMs = v;
        else if (is (pid::gateScFreq)) p.gateScFreq = v;
        else if (is (pid::nrEnabled)) p.nrEnabled = v > 0.5f;
        else if (is (pid::nrStrength)) p.nrStrength = v;
        else if (is (pid::eqEnabled)) p.eqEnabled = v > 0.5f;
        else if (is (pid::eqHpfFreq)) p.hpfHz = v;
        else if (is (pid::compEnabled)) p.compEnabled = v > 0.5f;
        else if (is (pid::compThreshold)) p.compThresholdDb = v;
        else if (is (pid::compRatio)) p.compRatio = v;
        else if (is (pid::compAttack)) p.compAttackMs = v;
        else if (is (pid::compRelease)) p.compReleaseMs = v;
        else if (is (pid::compMakeup)) p.compMakeupDb = v;
        else if (is (pid::compKnee)) p.compKneeDb = v;
        else if (is (pid::deessEnabled)) p.deessEnabled = v > 0.5f;
        else if (is (pid::deessFreq)) p.deessFreq = v;
        else if (is (pid::deessThreshold)) p.deessThresholdDb = v;
        else if (is (pid::deessRatio)) p.deessRatio = v;
        else if (is (pid::deessMaxReduction)) p.deessMaxReductionDb = v;
        else if (is (pid::limiterEnabled)) p.limiterEnabled = v > 0.5f;
        else if (is (pid::limiterCeiling)) p.limiterCeilingDb = v;
        else
        {
            for (int i = 0; i < 4; ++i)
            {
                if (is (pid::eqFreq[i])) { p.eqFreq[(size_t) i] = v; return; }
                if (is (pid::eqGain[i])) { p.eqGain[(size_t) i] = v; return; }
                if (is (pid::eqQ[i])) p.eqQ[(size_t) i] = v;
            }
        }
    });
    return p;
}

/** Offline render of the raw voice through the chain (no smoothing warm-up, latency trimmed). */
std::vector<float> renderWetOffline (const std::vector<float>& dry, double sampleRate, const ChainParams& params,
                                     bool hasNoise, const std::array<float, 513>& noisePsd,
                                     float superstarMix = -1.0f)
{
    const int n = (int) dry.size();
    std::vector<float> wet ((size_t) n, 0.0f);
    if (n <= 0 || sampleRate <= 0.0)
        return wet;

    constexpr int renderBlock = 512;
    Pipeline pipeline;
    pipeline.prepare (sampleRate, 1, renderBlock);
    Superstar superstar;
    if (superstarMix >= 0.0f)
        superstar.prepare (sampleRate);
    if (hasNoise)
        pipeline.setNoiseProfile (noisePsd);
    const int latency = pipeline.getLatencySamples (params);

    const int total = n + latency;
    for (int offset = 0; offset < total; offset += renderBlock)
    {
        const int len = std::min (renderBlock, total - offset);
        juce::AudioBuffer<float> block (1, len);
        for (int i = 0; i < len; ++i)
        {
            const int src = offset + i;
            block.setSample (0, i, src < n ? dry[(size_t) src] : 0.0f);
        }
        pipeline.process (block, len, params, superstarMix >= 0.0f ? &superstar : nullptr, superstarMix);
        for (int i = 0; i < len; ++i)
        {
            const int outIndex = offset + i - latency;
            if (outIndex >= 0 && outIndex < n)
                wet[(size_t) outIndex] = block.getSample (0, i);
        }
    }
    return wet;
}

/** A/B level-match gains. The raw (Before) side is brought to the processed RMS; if that would
    push raw peaks past full scale, both sides are trimmed down together so Before and After stay
    equally loud and neither can clip. */
struct MatchGains
{
    float before = 1.0f;
    float after = 1.0f;
};

MatchGains computeMatchGains (const std::vector<float>& dry, const std::vector<float>& wet)
{
    const size_t n = std::min (dry.size(), wet.size());
    if (n == 0)
        return {};
    double dSq = 0.0, wSq = 0.0;
    float dryPeak = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        dSq += (double) dry[i] * dry[i];
        wSq += (double) wet[i] * wet[i];
        dryPeak = std::max (dryPeak, std::abs (dry[i]));
    }
    if (dSq < 1.0e-12 || wSq < 1.0e-12)
        return {};
    const float g = juce::jlimit (0.25f, 4.0f, (float) std::sqrt (wSq / dSq));
    float trim = 1.0f;
    if (dryPeak > 1.0e-6f && dryPeak * g > 0.99f)
        trim = 0.99f / (dryPeak * g);
    return { g * trim, trim };
}

/** Band-limited windowed-sinc resampler (Hann window, 32 taps). Used once on the message
    thread when a session captured at one sample rate is played at another. */
std::vector<float> resampleWindowedSinc (const std::vector<float>& in, double srIn, double srOut)
{
    if (in.empty() || srIn <= 0.0 || srOut <= 0.0 || std::abs (srIn - srOut) < 1.0e-6)
        return in;
    const double ratio = srOut / srIn;
    const int outN = std::max (1, (int) std::llround ((double) in.size() * ratio));
    const double cutoff = std::min (1.0, ratio) * 0.95;   // anti-alias when downsampling
    constexpr int half = 16;
    const double pi = 3.14159265358979323846;
    std::vector<float> out ((size_t) outN, 0.0f);
    const int inN = (int) in.size();
    for (int i = 0; i < outN; ++i)
    {
        const double pos = (double) i / ratio;
        const int centre = (int) std::floor (pos);
        double acc = 0.0, wsum = 0.0;
        for (int k = centre - half + 1; k <= centre + half; ++k)
        {
            if (k < 0 || k >= inN)
                continue;
            const double x = pos - (double) k;
            const double sx = x * cutoff;
            const double sinc = std::abs (sx) < 1.0e-9 ? 1.0 : std::sin (pi * sx) / (pi * sx);
            const double t = juce::jlimit (-1.0, 1.0, x / (double) half);
            const double w = 0.5 * (1.0 + std::cos (pi * t));
            const double c = sinc * cutoff * w;
            acc += (double) in[(size_t) k] * c;
            wsum += c;
        }
        out[(size_t) i] = (float) (std::abs (wsum) > 1.0e-9 ? acc / wsum : 0.0);
    }
    return out;
}

/** Writes the raw + processed WAV pair into Documents/TurdPolish/Sessions (or TURDPOLISH_SESSION_DIR).
    Free function so the background save thread never touches the processor instance. */
bool writeWavPair (const std::vector<float>& dry, const std::vector<float>& wet, double sampleRate,
                   juce::String* statusMessage)
{
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                      .getChildFile ("TurdPolish").getChildFile ("Sessions");
    const auto overrideDir = juce::SystemStats::getEnvironmentVariable ("TURDPOLISH_SESSION_DIR", {});
    if (overrideDir.isNotEmpty())
        folder = juce::File (overrideDir);
    const auto created = folder.createDirectory();
    if (created.failed())
    {
        if (statusMessage != nullptr)
            *statusMessage = "Could not create " + folder.getFullPathName();
        return false;
    }
    const bool isDefaultFolder = overrideDir.isEmpty();

    // Directory creation is exclusive across processes on the same filesystem.
    // A leftover reservation after a crash only causes the next suffix to be used.
    struct Reservation
    {
        std::filesystem::path path;
        void release() noexcept
        {
            if (path.empty()) return;
            std::error_code ignored;
            std::filesystem::remove (path, ignored);
            path.clear();
        }
        ~Reservation() { release(); }
    } reservation;
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    juce::File dryFile, wetFile;
    int transientReservations = 0;
    for (int suffix = 0; ; ++suffix)
    {
        const auto base = "turdpolish-" + stamp + (suffix == 0 ? juce::String() : "-" + juce::String (suffix));
        dryFile = folder.getChildFile (base + "-raw.wav");
        wetFile = folder.getChildFile (base + "-processed.wav");
        const auto lockFile = folder.getChildFile ("." + base + ".reserve");
        const auto lockPath = std::filesystem::u8path (lockFile.getFullPathName().toRawUTF8());
        std::error_code error;
        if (! std::filesystem::create_directory (lockPath, error))
        {
            if (! error || error == std::errc::file_exists) continue;
            // Windows can report access denied or a missing path while another
            // process removes this reservation. Bound retries for genuine errors.
            if ((error == std::errc::permission_denied || error == std::errc::no_such_file_or_directory)
                && ++transientReservations <= 32) continue;
            if (statusMessage != nullptr) *statusMessage = "Could not reserve a session filename: "
                + juce::String (error.message());
            return false;
        }
        reservation.path = lockPath;
        if (! dryFile.exists() && ! wetFile.exists()) break;
        reservation.release();
    }

    auto writeOne = [sampleRate] (const juce::File& file, const std::vector<float>& samples) -> bool
    {
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        if (stream == nullptr)
            return false;
        juce::WavAudioFormat wav;
        const auto options = juce::AudioFormatWriterOptions()
                                 .withSampleRate (sampleRate)
                                 .withNumChannels (1)
                                 .withBitsPerSample (24);
        auto writer = wav.createWriterFor (stream, options);
        if (writer == nullptr)
            return false;
        juce::AudioBuffer<float> ab (1, (int) samples.size());
        if (! samples.empty())
            std::copy (samples.begin(), samples.end(), ab.getWritePointer (0));
        return writer->writeFromAudioSampleBuffer (ab, 0, (int) samples.size());
    };

    // Keep incomplete writes out of the session list. Publish only after both files are complete.
    juce::TemporaryFile dryTemp (dryFile), wetTemp (wetFile);
    bool ok = writeOne (dryTemp.getFile(), dry) && writeOne (wetTemp.getFile(), wet);
    if (ok)
    {
        ok = dryTemp.overwriteTargetFileWithTemporary();
        if (ok && ! wetTemp.overwriteTargetFileWithTemporary())
        {
            dryFile.deleteFile();
            ok = false;
        }
    }

    if (statusMessage != nullptr)
    {
        *statusMessage = ok
            ? ("Saved " + dryFile.getFileName() + " + " + wetFile.getFileName() + " to "
               + (isDefaultFolder ? juce::String ("Documents/TurdPolish/Sessions") : folder.getFullPathName()))
            : juce::String ("Could not save WAV files.");
    }
    return ok;
}
}

TurdPolishAudioProcessor::TurdPolishAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "TURDPOLISH", createParameterLayout())
{
    auto cache = [this] (const char* id)
    {
        if (rawParameterCount >= (int) rawParameters.size()) return;
        auto* v = apvts.getRawParameterValue (id);
        auto* p = apvts.getParameter (id);
        if (v && p)
        {
            const auto& range = p->getNormalisableRange();
            rawParameters[rawParameterCount++] = { id, v, p->convertFrom0to1 (p->getDefaultValue()), range.start, range.end };
        }
    };
    for (const auto& info : getParamTable()) cache (info.id);
    for (auto* id : modulePositionIds) cache (id);
    for (auto* id : { pid::gateEnabled, pid::nrEnabled, pid::eqEnabled, pid::compEnabled,
                      pid::deessEnabled, pid::limiterEnabled, pid::compareDry, pid::compareMatch,
                      pid::monitorEnabled, pid::referenceAmount, pid::referenceBypass, pid::reverbEnabled,
                      pid::dynamicEqEnabled, pid::riderEnabled, pid::plosiveEnabled, pid::clickEnabled,
                      pid::clarityEnabled, pid::echoEnabled, pid::pitchEnabled, pid::fxEnabled }) cache (id);
    for (int i = 0; i < 2; ++i)
        for (auto* id : { pid::extraEqEnabled[i], pid::extraEqFreq[i], pid::extraEqGain[i], pid::extraEqQ[i] }) cache (id);
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            apvts.addParameterListener (ranged->getParameterID(), this);
    analysisJob = std::make_shared<AnalysisJob>();
}

TurdPolishAudioProcessor::~TurdPolishAudioProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            apvts.removeParameterListener (ranged->getParameterID(), this);
}

bool TurdPolishAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.inputBuses.size() != 1 || layouts.outputBuses.size() != 1)
        return false;
    auto supported = [] (const juce::AudioChannelSet& s)
    {
        return s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo();
    };
    // Accept every mono/stereo combination (mono->stereo and stereo->mono included):
    // microphone plugins are routinely instantiated in asymmetric bus slots by hosts.
    return supported (layouts.getMainInputChannelSet()) && supported (layouts.getMainOutputChannelSet());
}

void TurdPolishAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate.store (sampleRate);
    if (supportsSuperstar()) superstar.prepare (sampleRate);
    // Processing channel count is max(in, out): mono->stereo duplicates the mono input, so the
    // whole chain, the dry ring and the meters run dual-mono on 2 channels.
    const int maxCh = std::max (1, std::min (2, std::max (getTotalNumInputChannels(), getTotalNumOutputChannels())));

    inputGainSmoothed.reset (sampleRate, 0.02);
    outputGainSmoothed.reset (sampleRate, 0.02);
    inputGainSmoothed.setCurrentAndTargetValue (dbToGain (rawValue (pid::inputGain)));
    outputGainSmoothed.setCurrentAndTargetValue (dbToGain (rawValue (pid::outputGain)));

    gate.prepare (sampleRate, maxCh);
    gateReleaseLink.prepare (samplesPerBlock);
    denoiser.prepare (sampleRate);
    if (hasCalibrationProfile)
        denoiser.setNoiseProfile (savedNoisePsd);
    eq.prepare (sampleRate, maxCh);
    dynamicEq.prepare (sampleRate, maxCh);
    rider.prepare (sampleRate);
    for (auto& effect : speechEffects) effect.prepare (sampleRate);
    for (auto& effect : matchedSpeechEffects) effect.prepare (sampleRate);
    loudness.prepare (sampleRate);
    activity.prepare (sampleRate);
    pitch.prepare (sampleRate);
    voiceFx.prepare (sampleRate);
    compressor.prepare (sampleRate);
    deEsser.prepare (sampleRate, maxCh);
    reverb.prepare (sampleRate);
    limiter.prepare (sampleRate, maxCh);
    matchedEq.prepare (sampleRate, maxCh);
    matchedDynamicEq.prepare (sampleRate, maxCh);
    matchedRider.prepare (sampleRate);
    matchedPitch.prepare (sampleRate);
    matchedVoiceFx.prepare (sampleRate);
    matchedCompressor.prepare (sampleRate);
    matchedDeEsser.prepare (sampleRate, maxCh);
    matchedReverb.prepare (sampleRate);
    matchedLimiter.prepare (sampleRate, maxCh);
    matchedBuffer.setSize (maxCh, std::max (1, samplesPerBlock));
    matchedWasActive = false;

    calRecordBuffer.assign ((size_t) std::ceil (sampleRate * manualSpeechLimitSeconds), 0.0f);
    // Stored calibration takes survive a device re-open at the same sample rate; at a
    // different rate they cannot be analysed together, so drop them.
    if ((! calTakes[0].empty() || ! calTakes[1].empty() || ! calTakes[2].empty())
        && std::abs (calTakesSampleRate - sampleRate) > 0.5)
    {
        clearCalibrationTakes();
    }

    // dry comparison ring: long enough for max gate lookahead (50 ms) + STFT + limiter
    maxProcessBlock = std::max (1, samplesPerBlock);
    const int ringSize = chainLatencySamples (sampleRate, maxGateLookaheadMs, true) + maxProcessBlock + 16;
    compareRing.assign ((size_t) maxCh, std::vector<float> ((size_t) ringSize, 0.0f));
    compareDryWritePos = 0;
    baseCompare.mix.reset (sampleRate, 0.015);
    baseCompare.mix.setCurrentAndTargetValue (rawValue (pid::compareDry) > 0.5f ? 1.0f : 0.0f);
    baseCompare.dryMs = 0.0;
    baseCompare.wetMs = 0.0;
    baseCompare.initialized = false;
    baseCompare.dryPeak = 0.0f;
    baseCompare.match.reset (sampleRate, 0.03);
    baseCompare.match.setCurrentAndTargetValue (1.0f);
    baseCompare.trim.reset (sampleRate, 0.03);
    baseCompare.trim.setCurrentAndTargetValue (1.0f);

    // session recorder + audition
    sessionRecordBuffer.assign ((size_t) std::ceil (sampleRate * maxSessionSeconds) + 16, 0.0f);
    sessionRecordWritePos = 0;
    sessionRecording.store (false);
    sessionRequestStart.store (false);
    sessionRequestStop.store (false);
    sessionRecordedSamples.store (0);
    sessionTargetAtomic.store (0);
    sessionSampleRate.store (sampleRate);
    sessionPlayRequest.store (false);
    sessionStopRequest.store (false);
    sessionPlaying.store (false);
    sessionPlayPosition.store (0);
    sessionPlayPosDouble = 0.0;
    sessionMixSmoothed.reset (sampleRate, 0.015);
    sessionMixSmoothed.setCurrentAndTargetValue (rawValue (pid::compareDry) > 0.5f ? 1.0f : 0.0f);
    sessionMatchSmoothed.reset (sampleRate, 0.015);
    sessionMatchSmoothed.setCurrentAndTargetValue (1.0f);
    sessionTrimSmoothed.reset (sampleRate, 0.015);
    sessionTrimSmoothed.setCurrentAndTargetValue (1.0f);
    monitorMixSmoothed.reset (sampleRate, 0.015);
    monitorMixSmoothed.setCurrentAndTargetValue (rawValue (pid::monitorEnabled) > 0.5f ? 1.0f : 0.0f);

    // live input diagnostics: ~2 s of raw input for the idle waveform (atomic: read on the message thread)
    liveInputRingSize = (int) std::ceil (sampleRate * 2.0);
    liveInputRing = std::make_unique<std::atomic<float>[]> ((size_t) liveInputRingSize);
    for (int i = 0; i < liveInputRingSize; ++i)
        liveInputRing[(size_t) i].store (0.0f, std::memory_order_relaxed);
    liveInputWritePos.store (0, std::memory_order_relaxed);
    liveInputFilled.store (0, std::memory_order_relaxed);
    silentSamples = 0;
    inputSilent.store (false);
    dynamicsWritten.store (0, std::memory_order_relaxed);
    dynamicsSampleCount = 0;
    dynamicsFrameSamples = std::max (1, (int) std::round (sampleRate * .02));
    pendingDynamics = {};

    calWritePos = 0;
    calRecording.store (false);
    calAnalysisReady.store (false);
    calNumSamples.store (0);
    calRequestStart.store (false);
    calRequestStop.store (false);
    calPendingTake.store ((int) CalibrationTake::speech);
    calTargetSamples = 0;

    updateReportedLatency();
}

bool TurdPolishAudioProcessor::supportsSuperstar() const noexcept
{
   #if JUCE_WINDOWS
    return wrapperType == wrapperType_Standalone;
   #else
    return false;
   #endif
}

bool TurdPolishAudioProcessor::canEnableSuperstar() const noexcept
{
    return supportsSuperstar();
}

void TurdPolishAudioProcessor::setSuperstarEnabled (bool enabled)
{
    if (enabled && ! canEnableSuperstar()) return;
    if (enabled) requestSessionStopPlayback();
    superstarEnabled.store (enabled);
    parameterRevision.fetch_add (1, std::memory_order_relaxed);
    triggerAsyncUpdate();
}

void TurdPolishAudioProcessor::setSuperstarMix (float mix) noexcept
{
    if (std::isfinite (mix))
    {
        superstarMix.store (juce::jlimit (0.0f, 1.0f, mix));
        parameterRevision.fetch_add (1, std::memory_order_relaxed);
    }
}

void TurdPolishAudioProcessor::releaseResources()
{
    calRecording.store (false);
    if (sessionRecording.load())
    {
        sessionRecordedSamples.store (sessionRecordWritePos);
        sessionRecording.store (false);
    }
    sessionPlaying.store (false);
}

void TurdPolishAudioProcessor::updateReportedLatency()
{
    const double sr = currentSampleRate.load();
    const float laMs = rawValue (pid::gateLookahead);
    const bool pitchActive = rawValue (pid::pitchEnabled) > .5f && (! supportsSuperstar() || superstarEnabled.load());
    const int total = chainLatencySamples (sr, laMs, pitchActive);
    if (total != lastReportedLatency)
    {
        lastReportedLatency = total;
        setLatencySamples (total);
    }
}

void TurdPolishAudioProcessor::handleAsyncUpdate()
{
    updateReportedLatency();
}

void TurdPolishAudioProcessor::publishSessionBuffers (std::shared_ptr<const SessionBuffers> next)
{
    sessionStore.publish (std::move (next));
    if (! sessionStore.collect() && ! isTimerRunning())
        startTimer (250);
}

void TurdPolishAudioProcessor::timerCallback()
{
    if (sessionStore.collect())
        stopTimer();
}

void TurdPolishAudioProcessor::parameterChanged (const juce::String& parameterID, float)
{
    parameterRevision.fetch_add (1, std::memory_order_relaxed);
    // The fit uses raw session audio scaled by input trim. Other automation does
    // not change those inputs and must not cancel an in-flight match.
    if (parameterID == pid::inputGain)
        referenceEpoch->fetch_add (1, std::memory_order_relaxed);
    // Host latency notifications belong on the message thread; AsyncUpdater also cancels
    // safely if the processor is destroyed before the message runs.
    if (parameterID == pid::gateLookahead || parameterID == pid::pitchEnabled)
        triggerAsyncUpdate();
}

void TurdPolishAudioProcessor::setParam (const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }
}

void TurdPolishAudioProcessor::resetToDefaults()
{
    // The reference overlay is separate from the host parameters. Clear it too,
    // otherwise it continues to override the default EQ and dynamics settings.
    referenceEpoch->fetch_add (1);
    referenceSnapshot.publish (nullptr);
    setReferencePlot ({});
    clearRetainedReference();
    clearCalibrationTakes();
    sessionGeneration.fetch_add (1); // Discard any session render using the old settings.
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
        {
            ranged->beginChangeGesture();
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
            ranged->endChangeGesture();
        }
}

void TurdPolishAudioProcessor::applyAutoValues (const AutoValues& av)
{
    visitAutoValues (av, [this] (const char* id, float v) { setParam (id, v); });
}

void TurdPolishAudioProcessor::setNoiseProfile (const std::array<float, 513>& psd)
{
    savedNoisePsd = psd;
    hasCalibrationProfile = true;
    denoiser.setNoiseProfile (psd);
}

void TurdPolishAudioProcessor::requestCalibrationStart (CalibrationTake take, bool finishSpeechManually)
{
    calibrationGeneration.fetch_add (1);
    referenceEpoch->fetch_add (1);
    calPendingTake.store ((int) take);
    calPendingManualSpeech.store (finishSpeechManually);
    calActiveTake.store ((int) take);
    calRequestStop.store (false);
    calRequestStart.store (true);
}

void TurdPolishAudioProcessor::requestCalibrationStop()
{
    calRequestStop.store (true);
}

float TurdPolishAudioProcessor::getCalibrationTargetSeconds (CalibrationTake take,
                                                          bool finishSpeechManually) const noexcept
{
    if (take == CalibrationTake::speech && finishSpeechManually)
        return manualSpeechLimitSeconds;
    return calibrationTakeTargetSeconds (take, rawValue (pid::calSeconds));
}

bool TurdPolishAudioProcessor::storeCalibrationTake (CalibrationTake take, juce::String* error)
{
    if (error != nullptr) error->clear();
    const int n = std::max (0, std::min (calNumSamples.load(), (int) calRecordBuffer.size()));
    calAnalysisReady.store (false);
    const double sr = currentSampleRate.load();
    const int index = (int) take;
    if (index < 0 || index > 2) return false;
    auto reject = [error] (const juce::String& message)
    {
        if (error != nullptr) *error = message;
        return false;
    };
    if (n <= 0)
        return reject ("No audio was captured - check the input and try again.");
    const double minSec = (double) calibrationTakeMinimumSeconds (take);
    if ((double) n < minSec * sr - 2.0)
    {
        const char* what = take == CalibrationTake::noise ? "Noise take"
                            : take == CalibrationTake::speech ? "Speech take" : "Loud take";
        return reject (juce::String (what) + " is too short ("
                       + juce::String ((double) n / sr, 1) + " s) - record at least "
                       + juce::String (minSec, 1) + " s.");
    }
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const float sample = calRecordBuffer[(size_t) i];
        if (! std::isfinite (sample)) return reject ("The take contains invalid samples. Check the audio device and retake it.");
        mean += sample;
    }
    mean /= (double) n;
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
        peak = std::max (peak, std::abs ((float) (calRecordBuffer[(size_t) i] - mean)));
    if (take == CalibrationTake::noise && peak < 1.0e-5f)
        return reject ("No signal detected in the noise take - check the microphone and interface gain.");
    if (take != CalibrationTake::noise && peak < 1.0e-4f)
        return reject ("No signal detected in the take - check the microphone and interface gain.");
    // Accept loud takes that hit 0 dBFS: lowering hardware gain after Steps 1 & 2 would
    // invalidate the noise and speech takes. Calibration uses it only for dynamics headroom.
    if (calTakesSampleRate > 0.0 && std::abs (calTakesSampleRate - sr) > 0.5)
        clearCalibrationTakes();
    calTakes[(size_t) index].assign (calRecordBuffer.begin(), calRecordBuffer.begin() + n);
    if (calTakesSampleRate <= 0.0) calTakesSampleRate = sr;
    return true;
}

void TurdPolishAudioProcessor::clearCalibrationTake (CalibrationTake take)
{
    const int index = (int) take;
    if (index < 0 || index > 2) return;
    calibrationGeneration.fetch_add (1);
    calTakes[(size_t) index].clear();
    if (calTakes[0].empty() && calTakes[1].empty() && calTakes[2].empty())
        calTakesSampleRate = 0.0;
}

void TurdPolishAudioProcessor::clearCalibrationTakes()
{
    calibrationGeneration.fetch_add (1);
    for (auto& t : calTakes) t.clear();
    calTakesSampleRate = 0.0;
}

bool TurdPolishAudioProcessor::hasCalibrationTake (CalibrationTake take) const noexcept
{
    const int index = (int) take;
    return index >= 0 && index <= 2 && ! calTakes[(size_t) index].empty();
}

float TurdPolishAudioProcessor::getCalibrationTakeSeconds (CalibrationTake take) const noexcept
{
    const int index = (int) take;
    if (index < 0 || index > 2 || calTakesSampleRate <= 0.0) return 0.0f;
    return (float) ((double) calTakes[(size_t) index].size() / calTakesSampleRate);
}

bool TurdPolishAudioProcessor::hasCalibrationTakesForAnalysis() const noexcept
{
    return calTakesSampleRate >= 16000.0 && ! calTakes[0].empty() && ! calTakes[1].empty();
}

float TurdPolishAudioProcessor::getCalibrationProgress() const noexcept
{
    const int target = calTargetAtomic.load();
    if (target <= 0) return 0.0f;
    return std::min (1.0f, (float) calNumSamples.load() / (float) target);
}

std::vector<float> TurdPolishAudioProcessor::getLiveCalibrationSamples (int maxSamples) const
{
    const int n = std::min ({ calNumSamples.load(), (int) calRecordBuffer.size(), maxSamples });
    std::vector<float> out;
    if (n <= 0) return out;
    out.assign (calRecordBuffer.begin(), calRecordBuffer.begin() + n);
    return out;
}

std::vector<float> TurdPolishAudioProcessor::getLiveWaveformMinMax (int buckets) const
{
    std::vector<float> out ((size_t) std::max (0, buckets) * 2, 0.0f);
    const int n = std::min ({ calNumSamples.load(), (int) calRecordBuffer.size() });
    if (n <= 0 || buckets <= 0) return out;
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (calRecordBuffer[(size_t) i]));
    const float invPeak = peak > 1.0e-6f ? 1.0f / peak : 0.0f;
    for (int b = 0; b < buckets; ++b)
    {
        const int s = (int) ((long long) b * n / buckets);
        const int e = std::max (s + 1, (int) ((long long) (b + 1) * n / buckets));
        float mn = 0.0f, mx = 0.0f;
        for (int i = s; i < e && i < n; ++i)
        {
            const float v = calRecordBuffer[(size_t) i] * invPeak;
            mn = std::min (mn, v);
            mx = std::max (mx, v);
        }
        out[(size_t) (b * 2)] = mn;
        out[(size_t) (b * 2 + 1)] = mx;
    }
    return out;
}

void TurdPolishAudioProcessor::commitCalibrationResult (const CalibrationResult& result, std::vector<float> dry,
                                                      std::vector<float> wet, double sampleRate, bool sessionReady,
                                                      bool reapplyReference)
{
    if (result.valid)
    {
        referenceEpoch->fetch_add (1);
        referenceSnapshot.publish (nullptr);
        setReferencePlot ({});
        savedNoisePsd = result.noisePsd;
        hasCalibrationProfile = true;
        savedSummary = juce::String();
        for (const auto& line : result.notes) savedSummary << line << "\n";
        applyAutoValues (result.values);
        setParam (pid::compareDry, 0.0f);
        setParam (pid::compareMatch, 0.0f);
        denoiser.setNoiseProfile (result.noisePsd);

        // The calibration takes double as the first A/B session: the raw noise + speech
        // (+ loud) sequence rendered through the freshly calibrated chain, ready to audition.
        if (sessionReady)
        {
            installSessionBuffers (std::move (dry), std::move (wet), sampleRate);
            if (reapplyReference)
                reapplyRetainedReference (sampleRate);
        }
    }
    {
        const juce::SpinLock::ScopedLockType lock (resultLock);
        latestResult = std::make_shared<CalibrationResult> (result);
        if (result.valid)
            savedLevels = CalibrationLevels { result.noiseFloorDb, result.speechLevelDb, result.snrDb };
    }
    calAnalysisReady.store (false);
}

CalibrationResult TurdPolishAudioProcessor::runCalibrationAnalysis (bool reapplyReference)
{
    const double sr = calTakesSampleRate > 0.0 ? calTakesSampleRate : currentSampleRate.load();
    CalibrationResult result;
    std::vector<float> dry, wet;
    bool sessionReady = false;
    const bool haveTakes = hasCalibrationTakesForAnalysis();
    if (haveTakes)
    {
        const auto& noise = calTakes[0];
        const auto& speech = calTakes[1];
        const auto& loud = calTakes[2];
        const float* loudPtr = loud.empty() ? nullptr : loud.data();
        const int loudCount = loud.empty() ? 0 : (int) loud.size();
        result = analyzeInstructedCalibration (noise.data(), (int) noise.size(),
                                               speech.data(), (int) speech.size(),
                                               loudPtr, loudCount, sr);
        if (result.valid)
        {
            dry = buildInstructedSession (noise.data(), (int) noise.size(),
                                          speech.data(), (int) speech.size(),
                                          loudPtr, loudCount, sr);
            applyEdgeFades (dry, sr);
            // Render with the auto values before they are written to the APVTS, so the first
            // session already reflects the calibrated chain.
            ChainParams base;
            readEffectiveParams (nullptr, &base);
            const auto params = paramsWithAutoValues (base, result.values);
            wet = renderWetOffline (dry, sr, params, true, result.noisePsd, getOfflineSuperstarMix());
            applyEdgeFades (wet, sr);
            sessionReady = true;
        }
    }
    else
    {
        result.error = "Record the room noise and normal speech takes first.";
    }
    commitCalibrationResult (result, std::move (dry), std::move (wet), sr, sessionReady, reapplyReference);
    return result;
}

bool TurdPolishAudioProcessor::startCalibrationAnalysis (bool reapplyReference)
{
    if (analysisJob == nullptr)
        analysisJob = std::make_shared<AnalysisJob>();
    if (analysisJob->running.load())
        return false;
    if (! hasCalibrationTakesForAnalysis())
        return false;

    const auto generation = calibrationGeneration.load();
    const double sr = calTakesSampleRate;
    const auto noise = calTakes[0];
    const auto speech = calTakes[1];
    const auto loud = calTakes[2];
    const auto renderedRevision = parameterRevision.load();
    ChainParams baseParams;
    readEffectiveParams (nullptr, &baseParams);

    // The background thread only touches its own copies and the shared job state; it never
    // dereferences the processor, so it is safe even if the plugin is destroyed meanwhile.
    auto job = analysisJob;
    job->hasResult.store (false, std::memory_order_relaxed);   // previous job is finished (running == false)
    job->reapplyReference = reapplyReference;
    job->generation = generation;
    job->parameterRevision = renderedRevision;
    const float offlineMix = getOfflineSuperstarMix();
    job->running.store (true, std::memory_order_release);
    calAnalysisReady.store (false);

    const bool launched = juce::Thread::launch (
        [job, noise = std::move (noise), speech = std::move (speech), loud = std::move (loud),
         sr, baseParams, offlineMix]() mutable
        {
            const float* loudPtr = loud.empty() ? nullptr : loud.data();
            const int loudCount = loud.empty() ? 0 : (int) loud.size();
            auto result = analyzeInstructedCalibration (noise.data(), (int) noise.size(),
                                                        speech.data(), (int) speech.size(),
                                                        loudPtr, loudCount, sr);
            std::vector<float> dry, wet;
            if (result.valid)
            {
                dry = buildInstructedSession (noise.data(), (int) noise.size(),
                                              speech.data(), (int) speech.size(),
                                              loudPtr, loudCount, sr);
                applyEdgeFades (dry, sr);
                const auto params = paramsWithAutoValues (baseParams, result.values);
                wet = renderWetOffline (dry, sr, params, true, result.noisePsd, offlineMix);
                applyEdgeFades (wet, sr);
            }
            {
                const std::lock_guard<std::mutex> lock (job->mutex);
                job->result = std::move (result);
                job->dry = std::move (dry);
                job->wet = std::move (wet);
                job->sampleRate = sr;
                job->hasResult.store (true, std::memory_order_release);
            }
            job->running.store (false, std::memory_order_release);
        });

    if (! launched)
    {
        job->running.store (false, std::memory_order_release);
        return false;
    }
    return true;
}

bool TurdPolishAudioProcessor::isCalibrationAnalysisRunning() const noexcept
{
    return analysisJob != nullptr && analysisJob->running.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::hasPendingCalibrationResult() const noexcept
{
    if (analysisJob == nullptr || analysisJob->running.load (std::memory_order_acquire))
        return false;
    return analysisJob->hasResult.load (std::memory_order_acquire);
}

std::shared_ptr<const CalibrationResult> TurdPolishAudioProcessor::collectCalibrationAnalysis()
{
    if (analysisJob == nullptr || analysisJob->running.load (std::memory_order_acquire))
        return nullptr;

    CalibrationResult result;
    std::vector<float> dry, wet;
    double sr = 48000.0;
    bool reapply = false;
    unsigned long long generation = 0;
    unsigned long long renderedRevision = 0;
    {
        const std::lock_guard<std::mutex> lock (analysisJob->mutex);
        if (! analysisJob->hasResult.exchange (false, std::memory_order_acq_rel))
            return nullptr;
        result = std::move (analysisJob->result);
        dry = std::move (analysisJob->dry);
        wet = std::move (analysisJob->wet);
        sr = analysisJob->sampleRate;
        reapply = analysisJob->reapplyReference;
        generation = analysisJob->generation;
        renderedRevision = analysisJob->parameterRevision;
    }
    if (generation != calibrationGeneration.load())
    {
        CalibrationResult discarded;
        discarded.error = "Calibration changed while analysis was running. Please try again.";
        return std::make_shared<CalibrationResult> (std::move (discarded));
    }
    const bool sessionReady = result.valid && ! dry.empty() && wet.size() == dry.size();
    const bool refresh = renderedRevision != parameterRevision.load();
    commitCalibrationResult (result, std::move (dry), std::move (wet), sr, sessionReady, reapply);
    if (sessionReady && refresh)
        startSessionRefresh();
    return getLatestResult();
}

std::shared_ptr<const CalibrationResult> TurdPolishAudioProcessor::getLatestResult() const
{
    const juce::SpinLock::ScopedLockType lock (resultLock);
    return latestResult;
}

//==============================================================================
// Session recorder / audition
//==============================================================================
void TurdPolishAudioProcessor::requestSessionStart (double seconds)
{
    referenceEpoch->fetch_add (1);
    sessionRequestedSeconds.store (std::isfinite (seconds) ? juce::jlimit (1.0, maxSessionSeconds, seconds)
                                                            : maxSessionSeconds);
    sessionRequestStop.store (false);
    sessionRequestStart.store (true);
}

void TurdPolishAudioProcessor::requestSessionStop()
{
    sessionRequestStart.store (false);
    sessionRequestStop.store (true);
}

float TurdPolishAudioProcessor::getSessionRecordProgress() const noexcept
{
    const int target = sessionTargetAtomic.load();
    if (target <= 0) return 0.0f;
    return std::min (1.0f, (float) sessionRecordedSamples.load() / (float) target);
}

float TurdPolishAudioProcessor::getSessionDurationSeconds() const
{
    auto s = sessionStore.load();
    if (s == nullptr || s->dry.empty() || s->sampleRate <= 0.0)
        return 0.0f;
    return (float) ((double) s->dry.size() / s->sampleRate);
}

float TurdPolishAudioProcessor::getSessionPositionSeconds() const
{
    auto s = sessionStore.load();
    if (s == nullptr || s->sampleRate <= 0.0)
        return 0.0f;
    return (float) ((double) sessionPlayPosition.load() / s->sampleRate);
}

bool TurdPolishAudioProcessor::hasSession() const
{
    auto s = sessionStore.load();
    return s != nullptr && ! s->dry.empty();
}

bool TurdPolishAudioProcessor::hasReferenceSource() const
{
    const auto session = sessionStore.load();
    return session != nullptr && session->sampleRate >= 24000.0
        && (double) session->dry.size() >= session->sampleRate;
}

bool TurdPolishAudioProcessor::startSessionImport (const juce::File& wav)
{
    return wav.existsAsFile() && wav.hasFileExtension ("wav") && startSessionImportJob (wav, {}, 0.0);
}

bool TurdPolishAudioProcessor::startCapturedSessionImport()
{
    if (isSessionRecording() || isSessionStartPending()) return false;
    const auto count = juce::jlimit (0, (int) sessionRecordBuffer.size(), sessionRecordedSamples.load());
    if (count < getSessionSampleRate()) return false;
    std::vector<float> raw (sessionRecordBuffer.begin(), sessionRecordBuffer.begin() + count);
    return startSessionImportJob ({}, std::move (raw), getSessionSampleRate());
}

bool TurdPolishAudioProcessor::isSessionImportBusy() const noexcept
{
    return sessionImportJob != nullptr;
}

bool TurdPolishAudioProcessor::startSessionImportJob (juce::File wav, std::vector<float> dry, double sampleRate)
{
    if (sessionImportJob != nullptr || isCalRecording() || isCalibrationStartPending()
        || isCalibrationAnalysisRunning() || hasPendingCalibrationResult() || isSessionRecording())
        return false;

    const auto params = readEffectiveParams();
    const float offlineMix = getOfflineSuperstarMix();
    const auto noise = savedNoisePsd;
    const bool hasNoise = hasCalibrationProfile;
    auto job = std::make_shared<SessionImportJob>();
    job->epoch = referenceEpoch->load();
    job->parameterRevision = parameterRevision.load();
    sessionImportJob = job;
    const bool launched = juce::Thread::launch (
        [job, wav = std::move (wav), dry = std::move (dry), sampleRate, params, noise, hasNoise, offlineMix]() mutable
        {
            try
            {
                if (wav != juce::File())
                {
                    juce::WavAudioFormat format;
                    auto stream = wav.createInputStream();
                    std::unique_ptr<juce::AudioFormatReader> reader (
                        stream != nullptr ? format.createReaderFor (stream.release(), true) : nullptr);
                    if (reader == nullptr)
                        job->error = "Could not read the WAV. Choose a raw session WAV.";
                    else
                    {
                        sampleRate = reader->sampleRate;
                        if (! std::isfinite (sampleRate) || sampleRate < 8000 || sampleRate > 192000
                            || reader->numChannels < 1 || reader->numChannels > 2)
                            job->error = "Use a mono or stereo WAV at 8–192 kHz.";
                        else if (reader->lengthInSamples < sampleRate || reader->lengthInSamples > sampleRate * maxSessionSeconds)
                            job->error = "Choose a WAV between 1 and 60 seconds long.";
                        else
                        {
                            const int length = (int) reader->lengthInSamples;
                            juce::AudioBuffer<float> audio ((int) reader->numChannels, length);
                            if (! reader->read (&audio, 0, length, 0, true, true))
                                job->error = "Could not decode the WAV audio.";
                            else
                            {
                                dry.assign (audio.getReadPointer (0), audio.getReadPointer (0) + length);
                                if (reader->numChannels == 2)
                                    for (int n = 0; n < length; ++n)
                                        dry[(size_t) n] = 0.5f * dry[(size_t) n] + 0.5f * audio.getSample (1, n);
                            }
                        }
                    }
                }
                else
                    applyEdgeFades (dry, sampleRate);

                if (job->error.isEmpty())
                {
                    float peak = 0.0f;
                    for (float sample : dry)
                    {
                        if (! std::isfinite (sample) || std::abs (sample) > 1.0f)
                        {
                            job->error = "The audio contains invalid sample values.";
                            break;
                        }
                        peak = std::max (peak, std::abs (sample));
                    }
                    if (job->error.isEmpty() && peak < 0.0001f)
                        job->error = "The recording is silent. Check your mic input or choose another WAV.";
                    if (job->error.isEmpty())
                    {
                        job->sampleRate = sampleRate;
                        job->wet = renderWetOffline (dry, sampleRate, params, hasNoise, noise, offlineMix);
                        applyEdgeFades (job->wet, sampleRate);
                        job->dry = std::move (dry);
                    }
                }
            }
            catch (...)
            {
                job->error = "Could not load the session audio.";
            }
            job->running.store (false, std::memory_order_release);
        });
    if (! launched) sessionImportJob.reset();
    return launched;
}

bool TurdPolishAudioProcessor::collectSessionImport (juce::String& status, bool& ok)
{
    if (sessionImportJob == nullptr || sessionImportJob->running.load (std::memory_order_acquire))
        return false;
    auto job = std::move (sessionImportJob);
    status = job->error;
    if (status.isEmpty() && (job->epoch != referenceEpoch->load()
                             || job->parameterRevision != parameterRevision.load()))
        status = "Settings changed while loading audio. Try again with the current settings.";
    ok = status.isEmpty();
    if (ok)
    {
        requestSessionStopPlayback();
        installSessionBuffers (std::move (job->dry), std::move (job->wet), job->sampleRate);
        status = "Raw session loaded";
    }
    return true;
}

void TurdPolishAudioProcessor::requestSessionPlay()
{
    // A session captured at another sample rate is converted once here (message thread) so
    // the audio thread plays it at its native rate with no fractional stepping / aliasing.
    auto s = sessionStore.load();
    const double hostSr = currentSampleRate.load();
    if (s != nullptr && ! s->dry.empty() && s->sampleRate > 0.0 && hostSr > 0.0
        && std::abs (s->sampleRate - hostSr) > 0.5)
    {
        auto converted = std::make_shared<SessionBuffers>();
        converted->sampleRate = hostSr;
        converted->dry = resampleWindowedSinc (s->dry, s->sampleRate, hostSr);
        applyEdgeFades (converted->dry, hostSr);
        if (s->wet.size() == s->dry.size())
        {
            converted->wet = resampleWindowedSinc (s->wet, s->sampleRate, hostSr);
            applyEdgeFades (converted->wet, hostSr);
        }
        if (converted->wet.size() != converted->dry.size())
        {
            converted->wet = renderSessionWet (converted->dry, hostSr);
            applyEdgeFades (converted->wet, hostSr);
        }
        const auto gains = computeMatchGains (converted->dry, converted->wet);
        converted->matchGain = gains.before;
        converted->matchTrim = gains.after;
        publishSessionBuffers (converted);
        sessionGeneration.fetch_add (1);
        sessionSourceGeneration.fetch_add (1);
        referenceEpoch->fetch_add (1);
    }
    sessionStopRequest.store (false);
    sessionPlayRequest.store (true);
}

void TurdPolishAudioProcessor::requestSessionStopPlayback()
{
    sessionPlayRequest.store (false);
    sessionStopRequest.store (true);
}

void TurdPolishAudioProcessor::performReferenceMatch (const std::shared_ptr<ReferenceJob>& job,
                                                    std::shared_ptr<const SessionBuffers> session,
                                                    double sr, float gain,
                                                    std::shared_ptr<std::atomic<unsigned long long>> epoch,
                                                    unsigned long long expected)
{
    job->ok = false;
    job->status = "Could not read reference audio";
    job->decodedReference.clear();
    job->decodedRate = 0.0;
    try
    {
        std::vector<float> ref;
        bool haveRef = false;
        if (job->fromFile)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (job->file));
            if (! reader) job->status = "Unsupported or unreadable reference file";
            else if (! std::isfinite (reader->sampleRate) || reader->sampleRate < 24000 || reader->sampleRate > 192000)
                job->status = "Invalid reference sample rate";
            else if (std::abs (reader->sampleRate - sr) > .5)
                job->status = "Reference sample rate differs from capture. Convert it to " + juce::String (sr, 0) + " Hz first.";
            else if (reader->numChannels != 1)
                job->status = "Reference must be mono to match the microphone capture. Export a mono WAV first.";
            else if (reader->lengthInSamples < (juce::int64) sr)
                job->status = "Reference must contain at least one second of audio";
            else
            {
                const int frames = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (sr * 20));
                juce::AudioBuffer<float> audio (1, frames);
                if (! reader->read (&audio, 0, frames, 0, true, false))
                    job->status = "Could not decode reference audio";
                else
                {
                    ref.assign (audio.getReadPointer (0), audio.getReadPointer (0) + frames);
                    haveRef = true;
                }
            }
        }
        else
        {
            ref = job->referenceAudio;
            if (std::abs (job->referenceRate - sr) > .5)
                job->status = "Reference sample rate differs from capture.";
            else if ((double) ref.size() < sr)
                job->status = "Reference must contain at least one second of audio";
            else
                haveRef = true;
        }

        if (haveRef)
        {
            auto source = session->dry;
            source.resize (std::min (source.size(), (size_t) (sr * 8)));
            const auto refQuality = reference::checkAudio (ref, sr);
            const auto srcQuality = reference::checkAudio (source, sr);
            if (! refQuality.valid) job->status = "Reference: " + refQuality.message;
            else if (! srcQuality.valid) job->status = "Capture: " + srcQuality.message;
            else if (epoch->load() != expected) job->status = "Reference match cancelled";
            else
            {
                for (auto& v : source) v *= gain;
                job->settings = reference::match (source, ref, sr, epoch.get(), expected);
                if (epoch->load() != expected) job->status = "Reference match cancelled";
                else
                {
                    job->ok = true;
                    job->decodedReference = ref;
                    job->decodedRate = sr;
                    job->status = refQuality.lowConfidence ? refQuality.message
                                : srcQuality.lowConfidence ? "Capture: " + srcQuality.message : juce::String();
                }
            }
        }
    }
    catch (...) { job->ok = false; job->status = "Reference analysis failed"; }
    job->ready.store (true, std::memory_order_release);
    job->running.store (false, std::memory_order_release);
}

bool TurdPolishAudioProcessor::launchReferenceMatch (std::shared_ptr<ReferenceJob> job,
                                                   std::shared_ptr<const SessionBuffers> session, double sr,
                                                   float gain, unsigned long long expected)
{
    auto epoch = referenceEpoch;
    job->ready.store (false);
    job->running.store (true);
    const bool launched = juce::Thread::launch ([job, session, sr, gain, epoch, expected]()
    {
        TurdPolishAudioProcessor::performReferenceMatch (job, session, sr, gain, epoch, expected);
    });
    if (! launched) job->running.store (false);
    return launched;
}

bool TurdPolishAudioProcessor::startReferenceMatch (const juce::File& file)
{
    auto session = sessionStore.load();
    auto job = referenceJob;
    if (! session || session->dry.empty() || job->running.load() || ! file.existsAsFile())
        return false;
    const double sr = session->sampleRate;
    if (sr < 24000 || session->dry.size() < (size_t) sr) return false;
    const float gain = dbToGain (rawValue (pid::inputGain));
    clearRetainedReference();
    job->fromFile = true;
    job->file = file;
    job->referenceAudio.clear();
    job->referenceRate = 0.0;
    job->epoch = referenceEpoch->load();
    job->sourceGeneration = sessionSourceGeneration.load();
    const auto expected = job->epoch;
    return launchReferenceMatch (job, session, sr, gain, expected);
}

bool TurdPolishAudioProcessor::startRetainedReferenceMatch()
{
    if (retainedReference.empty() || retainedReferenceRate <= 0.0) return false;
    auto session = sessionStore.load();
    auto job = referenceJob;
    if (! session || session->dry.empty() || job->running.load()) return false;
    const double sr = session->sampleRate;
    if (sr < 24000 || session->dry.size() < (size_t) sr) return false;
    if (std::abs (retainedReferenceRate - sr) > .5) return false;
    const float gain = dbToGain (rawValue (pid::inputGain));
    job->fromFile = false;
    job->file = juce::File();
    job->referenceAudio = retainedReference;
    job->referenceRate = retainedReferenceRate;
    job->epoch = referenceEpoch->load();
    job->sourceGeneration = sessionSourceGeneration.load();
    const auto expected = job->epoch;
    return launchReferenceMatch (job, session, sr, gain, expected);
}

bool TurdPolishAudioProcessor::reapplyRetainedReference (double sessionRate)
{
    if (retainedReference.empty() || retainedReferenceRate <= 0.0) return false;
    if (std::abs (retainedReferenceRate - sessionRate) > 0.5) return false;
    // An invalidated worker may still be winding down. Give the new fit its own
    // job state so recalibration can reapply immediately without sharing mutable data.
    if (referenceJob->running.load() || referenceJob->ready.load())
        referenceJob = std::make_shared<ReferenceJob>();
    return startRetainedReferenceMatch();
}

void TurdPolishAudioProcessor::clearRetainedReference()
{
    retainedReference.clear();
    retainedReferenceRate = 0.0;
}

bool TurdPolishAudioProcessor::hasReferenceMatch() const noexcept
{
    ReferenceSettings settings;
    return referenceJob->running.load (std::memory_order_acquire)
        || ! retainedReference.empty()
        || referenceSnapshot.read (settings);
}

void TurdPolishAudioProcessor::clearReferenceMatch()
{
    // Invalidate any in-flight fit so it cannot restore the cleared overlay.
    referenceEpoch->fetch_add (1, std::memory_order_acq_rel);
    clearRetainedReference();
    referenceSnapshot.publish (nullptr);
    setReferencePlot ({});
    setParam (pid::referenceAmount, 0.0f);
    setParam (pid::referenceBypass, 0.0f);
}

bool TurdPolishAudioProcessor::isReferenceMatchRunning() const noexcept
{
    return referenceJob->running.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::collectReferenceMatch (juce::String& status)
{
    auto job = referenceJob;
    if (job->running.load (std::memory_order_acquire) || ! job->ready.exchange (false)) return false;
    if (job->epoch != referenceEpoch->load() || job->sourceGeneration != sessionSourceGeneration.load())
    {
        status = "Reference match discarded because the chain or session changed";
        return true;
    }
    status = job->status;
    if (! job->ok) return true;
    if (! job->decodedReference.empty())
    {
        // Keep the decoded mono reference so Recalibrate can re-apply the match to the
        // freshly calibrated session without asking for the file again.
        retainedReference = std::move (job->decodedReference);
        retainedReferenceRate = job->decodedRate;
        job->decodedRate = 0.0;
    }
    const auto& r = job->settings;
    setReferencePlot (r);
    referenceSnapshot.publish (&r);
    status = "Reference matched: EQ error " + juce::String (r.beforeError, 1)
             + " to " + juce::String (r.afterError, 1) + " dB";
    if (job->status.isNotEmpty()) status += " | " + job->status;
    return true;
}

juce::String TurdPolishAudioProcessor::exportReferenceProfile() const
{
    ReferenceSettings r;
    return referenceSnapshot.read (r) ? referenceProfile::toJson (r) : juce::String();
}

bool TurdPolishAudioProcessor::importReferenceProfile (const juce::String& json, juce::String& warning)
{
    ReferenceSettings r;
    if (! referenceProfile::fromJson (json, r, warning)) return false;
    referenceEpoch->fetch_add (1);
    setReferencePlot (r);
    referenceSnapshot.publish (&r);
    return true;
}

bool TurdPolishAudioProcessor::isEditingReferenceEq() const
{
    ReferenceSettings r;
    return rawValue (pid::eqEnabled) > .5f && rawValue (pid::referenceBypass) <= .5f
        && rawValue (pid::referenceAmount) > 0 && referenceSnapshot.read (r);
}

void TurdPolishAudioProcessor::setDisplayedEqValue (const char* id, float value)
{
    if (! std::isfinite (value)) return;
    auto* parameter = apvts.getParameter (id);
    if (parameter == nullptr) return;

    ReferenceSettings live;
    const float amount = clampf (rawValue (pid::referenceAmount) * .01f, 0, 1);
    if (amount > 0 && rawValue (pid::eqEnabled) > .5f && rawValue (pid::referenceBypass) <= .5f
        && referenceSnapshot.read (live))
    {
        auto r = getReferencePlot();
        r.freq = live.freq; r.q = live.q; r.gain = live.gain;
        bool edited = false;
        constexpr float lo[] { 60, 250, 1000, 4000 }, hi[] { 350, 1500, 6000, 16000 };
        for (int i = 0; i < 4; ++i)
        {
            if (std::strcmp (id, pid::eqFreq[i]) == 0)
            {
                const float base = rawValue (pid::eqFreq[i]);
                const float desired = std::log (std::max (value, 1.0f));
                const float target = (desired - (1 - amount) * std::log (base)) / amount;
                r.freq[i] = std::exp (clampf (target, std::log (lo[i]), std::log (hi[i])));
                edited = true;
            }
            else if (std::strcmp (id, pid::eqGain[i]) == 0)
            {
                const float base = rawValue (pid::eqGain[i]);
                r.gain[i] = clampf ((value - (1 - amount) * base) / amount, -12, 12);
                edited = true;
            }
            else if (std::strcmp (id, pid::eqQ[i]) == 0)
            {
                const float base = rawValue (pid::eqQ[i]);
                r.q[i] = clampf ((value - (1 - amount) * base) / amount, .3f, 5);
                edited = true;
            }
        }
        if (edited)
        {
            referenceEpoch->fetch_add (1);
            setReferencePlot (r);
            referenceSnapshot.publish (&r);
            return;
        }
    }
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    parameter->endChangeGesture();
}

ChainParams TurdPolishAudioProcessor::readEffectiveParams (bool* active, ChainParams* base) const
{
    auto p = safeChainParams (ChainParams::readWith ([this] (const char* id) { return rawValue (id); }));
    if (supportsSuperstar() && ! superstarEnabled.load())
    {
        p.pitchEnabled = false;
        p.fxEnabled = false;
        p.reverbEnabled = false;
    }
    if (base) *base = p;
    ReferenceSettings r;
    const float amount = rawValue (pid::referenceAmount) * .01f;
    const bool use = rawValue (pid::referenceBypass) <= .5f && amount > 0 && referenceSnapshot.read (r);
    if (active) *active = use;
    if (use) applyReference (p, r, amount);
    return safeChainParams (p);
}

std::vector<float> TurdPolishAudioProcessor::renderSessionWet (const std::vector<float>& dry, double sampleRate) const
{
    return renderWetOffline (dry, sampleRate, readEffectiveParams(), hasCalibrationProfile, savedNoisePsd,
                             getOfflineSuperstarMix());
}

bool TurdPolishAudioProcessor::writeSessionFiles (const SessionBuffers& buffers, juce::String* statusMessage) const
{
    return writeWavPair (buffers.dry, buffers.wet, buffers.sampleRate, statusMessage);
}

void TurdPolishAudioProcessor::installSessionBuffers (std::vector<float> dry, std::vector<float> wet, double sampleRate)
{
    if (dry.empty())
        return;

    auto sb = std::make_shared<SessionBuffers>();
    sb->sampleRate = sampleRate > 0.0 ? sampleRate : currentSampleRate.load();
    sb->dry = std::move (dry);
    if (wet.size() != sb->dry.size())
    {
        wet = renderSessionWet (sb->dry, sb->sampleRate);
        applyEdgeFades (wet, sb->sampleRate);
    }
    sb->wet = std::move (wet);
    const auto gains = computeMatchGains (sb->dry, sb->wet);
    sb->matchGain = gains.before;
    sb->matchTrim = gains.after;

    publishSessionBuffers (sb);
    sessionGeneration.fetch_add (1);
    sessionSourceGeneration.fetch_add (1);
    referenceEpoch->fetch_add (1);
    sessionPlayPosition.store (0);
    sessionPlaying.store (false);
}

bool TurdPolishAudioProcessor::installSession (std::vector<float> dry, double sampleRate,
                                             juce::String* statusMessage, bool writeFiles)
{
    if (dry.empty())
    {
        if (statusMessage != nullptr)
            *statusMessage = "No audio was captured.";
        return false;
    }

    const double sr = sampleRate > 0.0 ? sampleRate : currentSampleRate.load();
    applyEdgeFades (dry, sr);
    auto wet = renderSessionWet (dry, sr);
    applyEdgeFades (wet, sr);
    installSessionBuffers (std::move (dry), std::move (wet), sr);

    if (writeFiles)
    {
        auto sb = sessionStore.load();
        return sb != nullptr && writeSessionFiles (*sb, statusMessage);
    }
    return true;
}

float TurdPolishAudioProcessor::getSessionMatchGain() const
{
    auto s = sessionStore.load();
    return s != nullptr && s->matchGain > 0.0f ? s->matchGain : 1.0f;
}

float TurdPolishAudioProcessor::getSessionMatchTrim() const
{
    auto s = sessionStore.load();
    return s != nullptr && s->matchTrim > 0.0f ? s->matchTrim : 1.0f;
}

bool TurdPolishAudioProcessor::finalizeSession (juce::String* statusMessage)
{
    const int n = std::min (sessionRecordedSamples.load(), (int) sessionRecordBuffer.size());
    if (n <= 0)
    {
        if (statusMessage != nullptr)
            *statusMessage = "No audio was captured.";
        return false;
    }

    std::vector<float> dry (sessionRecordBuffer.begin(), sessionRecordBuffer.begin() + n);
    return installSession (std::move (dry), sessionSampleRate.load(), statusMessage, true);
}

bool TurdPolishAudioProcessor::refreshSessionProcessing()
{
    auto current = sessionStore.load();
    if (current == nullptr || current->dry.empty())
        return false;

    auto updated = std::make_shared<SessionBuffers>();
    updated->sampleRate = current->sampleRate;
    updated->dry = current->dry;
    updated->wet = renderSessionWet (updated->dry, updated->sampleRate);
    applyEdgeFades (updated->wet, updated->sampleRate);
    const auto gains = computeMatchGains (updated->dry, updated->wet);
    updated->matchGain = gains.before;
    updated->matchTrim = gains.after;
    publishSessionBuffers (updated);
    sessionGeneration.fetch_add (1);
    return true;
}

bool TurdPolishAudioProcessor::saveSessionWavs (juce::String* statusMessage)
{
    auto current = sessionStore.load();
    if (current == nullptr || current->dry.empty())
    {
        if (statusMessage != nullptr)
            *statusMessage = "No session to save yet.";
        return false;
    }
    return writeSessionFiles (*current, statusMessage);
}

bool TurdPolishAudioProcessor::startSessionRefresh()
{
    if (sessionRefreshJob == nullptr)
        sessionRefreshJob = std::make_shared<SessionRefreshJob>();
    if (sessionRefreshJob->running.load())
        return false;
    auto current = sessionStore.load();
    if (current == nullptr || current->dry.empty())
        return false;

    auto job = sessionRefreshJob;
    const ChainParams params = readEffectiveParams();
    const bool hasNoise = hasCalibrationProfile;
    const std::array<float, 513> noisePsd = savedNoisePsd;
    const double sr = current->sampleRate;
    const int baseGen = sessionGeneration.load();
    const float offlineMix = getOfflineSuperstarMix();
    auto dry = current->dry;
    job->hasResult.store (false, std::memory_order_relaxed);
    job->running.store (true, std::memory_order_release);

    // The background thread works on snapshots only and never dereferences the processor.
    const bool launched = juce::Thread::launch (
        [job, dry = std::move (dry), sr, params, hasNoise, noisePsd, baseGen, offlineMix]() mutable
        {
            auto wet = renderWetOffline (dry, sr, params, hasNoise, noisePsd, offlineMix);
            applyEdgeFades (wet, sr);
            const auto gains = computeMatchGains (dry, wet);
            {
                const std::lock_guard<std::mutex> lock (job->mutex);
                job->wet = std::move (wet);
                job->sampleRate = sr;
                job->matchGain = gains.before;
                job->matchTrim = gains.after;
                job->baseGeneration = baseGen;
                job->hasResult.store (true, std::memory_order_release);
            }
            job->running.store (false, std::memory_order_release);
        });
    if (! launched)
    {
        job->running.store (false, std::memory_order_release);
        return false;
    }
    return true;
}

bool TurdPolishAudioProcessor::isSessionRefreshRunning() const noexcept
{
    return sessionRefreshJob != nullptr && sessionRefreshJob->running.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::hasPendingSessionRefresh() const noexcept
{
    if (sessionRefreshJob == nullptr || sessionRefreshJob->running.load (std::memory_order_acquire))
        return false;
    return sessionRefreshJob->hasResult.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::collectSessionRefresh()
{
    auto job = sessionRefreshJob;
    if (job == nullptr || job->running.load (std::memory_order_acquire))
        return false;

    std::vector<float> wet;
    double sr = 0.0;
    float gain = 1.0f, trim = 1.0f;
    int baseGen = 0;
    {
        const std::lock_guard<std::mutex> lock (job->mutex);
        if (! job->hasResult.exchange (false, std::memory_order_acq_rel))
            return false;
        wet = std::move (job->wet);
        sr = job->sampleRate;
        gain = job->matchGain;
        trim = job->matchTrim;
        baseGen = job->baseGeneration;
    }

    auto current = sessionStore.load();
    if (current == nullptr || current->dry.empty() || wet.size() != current->dry.size()
        || sessionGeneration.load() != baseGen || std::abs (sr - current->sampleRate) > 0.5)
        return false;   // the session was replaced or re-rendered while this job ran; drop stale output

    auto updated = std::make_shared<SessionBuffers>();
    updated->sampleRate = current->sampleRate;
    updated->dry = current->dry;
    updated->wet = std::move (wet);
    updated->matchGain = gain;
    updated->matchTrim = trim;
    publishSessionBuffers (updated);
    sessionGeneration.fetch_add (1);
    return true;
}

bool TurdPolishAudioProcessor::startSessionSave()
{
    if (sessionSaveJob == nullptr)
        sessionSaveJob = std::make_shared<SessionSaveJob>();
    if (sessionSaveJob->running.load())
        return false;
    auto current = sessionStore.load();
    if (current == nullptr || current->dry.empty())
        return false;

    auto job = sessionSaveJob;
    job->hasStatus.store (false, std::memory_order_relaxed);
    job->running.store (true, std::memory_order_release);

    // Keep the immutable session snapshot alive; the thread never dereferences the processor.
    const bool launched = juce::Thread::launch (
        [job, current]()
        {
            juce::String msg;
            const bool ok = writeWavPair (current->dry, current->wet, current->sampleRate, &msg);
            {
                const std::lock_guard<std::mutex> lock (job->mutex);
                job->message = msg;
                job->ok = ok;
                job->hasStatus.store (true, std::memory_order_release);
            }
            job->running.store (false, std::memory_order_release);
        });
    if (! launched)
    {
        job->running.store (false, std::memory_order_release);
        return false;
    }
    return true;
}

bool TurdPolishAudioProcessor::isSessionSaveRunning() const noexcept
{
    return sessionSaveJob != nullptr && sessionSaveJob->running.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::hasPendingSessionSave() const noexcept
{
    if (sessionSaveJob == nullptr || sessionSaveJob->running.load (std::memory_order_acquire))
        return false;
    return sessionSaveJob->hasStatus.load (std::memory_order_acquire);
}

bool TurdPolishAudioProcessor::collectSessionSaveResult (juce::String& statusMessage, bool& wasOk)
{
    auto job = sessionSaveJob;
    if (job == nullptr || job->running.load (std::memory_order_acquire))
        return false;
    const std::lock_guard<std::mutex> lock (job->mutex);
    if (! job->hasStatus.exchange (false, std::memory_order_acq_rel))
        return false;
    statusMessage = job->message;
    wasOk = job->ok;
    return true;
}

std::vector<float> TurdPolishAudioProcessor::getSessionWaveformMinMax (int buckets, bool processed) const
{
    std::vector<float> out ((size_t) std::max (0, buckets) * 2, 0.0f);
    auto s = sessionStore.load();
    if (s == nullptr || buckets <= 0 || s->dry.empty())
        return out;
    const auto& source = (processed && ! s->wet.empty()) ? s->wet : s->dry;
    const int n = (int) source.size();
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (source[(size_t) i]));
    const float invPeak = peak > 1.0e-6f ? 1.0f / peak : 0.0f;
    for (int b = 0; b < buckets; ++b)
    {
        const int s0 = (int) ((long long) b * n / buckets);
        const int e0 = std::max (s0 + 1, (int) ((long long) (b + 1) * n / buckets));
        float mn = 0.0f, mx = 0.0f;
        for (int i = s0; i < e0 && i < n; ++i)
        {
            const float v = source[(size_t) i] * invPeak;
            mn = std::min (mn, v);
            mx = std::max (mx, v);
        }
        out[(size_t) (b * 2)] = mn;
        out[(size_t) (b * 2 + 1)] = mx;
    }
    return out;
}

std::vector<float> TurdPolishAudioProcessor::getLiveSessionWaveformMinMax (int buckets) const
{
    std::vector<float> out ((size_t) std::max (0, buckets) * 2, 0.0f);
    const int n = std::min (sessionRecordedSamples.load(), (int) sessionRecordBuffer.size());
    if (n <= 0 || buckets <= 0)
        return out;
    float peak = 0.0f;
    for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (sessionRecordBuffer[(size_t) i]));
    const float invPeak = peak > 1.0e-6f ? 1.0f / peak : 0.0f;
    for (int b = 0; b < buckets; ++b)
    {
        const int s0 = (int) ((long long) b * n / buckets);
        const int e0 = std::max (s0 + 1, (int) ((long long) (b + 1) * n / buckets));
        float mn = 0.0f, mx = 0.0f;
        for (int i = s0; i < e0 && i < n; ++i)
        {
            const float v = sessionRecordBuffer[(size_t) i] * invPeak;
            mn = std::min (mn, v);
            mx = std::max (mx, v);
        }
        out[(size_t) (b * 2)] = mn;
        out[(size_t) (b * 2 + 1)] = mx;
    }
    return out;
}

TurdPolishAudioProcessor::DynamicsHistory TurdPolishAudioProcessor::getDynamicsHistory() const noexcept
{
    DynamicsHistory history;
    const auto written = dynamicsWritten.load (std::memory_order_acquire);
    history.count = (int) std::min<unsigned long long> (written, dynamicsHistorySize);
    const auto first = written - (unsigned long long) history.count;
    for (int i = 0; i < history.count; ++i)
    {
        const auto& frame = dynamicsFrames[(first + (unsigned long long) i) % dynamicsHistorySize];
        history.frames[i] = { frame.input.load (std::memory_order_relaxed),
                              frame.gate.load (std::memory_order_relaxed),
                              frame.compressor.load (std::memory_order_relaxed) };
    }
    return history;
}

std::vector<float> TurdPolishAudioProcessor::getLiveInputWaveformMinMax (int buckets) const
{
    std::vector<float> out ((size_t) std::max (0, buckets) * 2, 0.0f);
    const int ringN = liveInputRingSize;
    if (liveInputRing == nullptr || ringN <= 0 || buckets <= 0)
        return out;
    const int filled = std::min (liveInputFilled.load (std::memory_order_acquire), ringN);
    const int writePos = liveInputWritePos.load (std::memory_order_acquire);
    if (filled <= 0)
        return out;
    const int start = ((writePos - filled) % ringN + ringN) % ringN;
    auto ringAt = [this, ringN] (int i)
    {
        return liveInputRing[(size_t) (((i % ringN) + ringN) % ringN)].load (std::memory_order_relaxed);
    };
    float peak = 0.0f;
    for (int i = 0; i < filled; ++i)
        peak = std::max (peak, std::abs (ringAt (start + i)));
    const float invPeak = peak > 1.0e-6f ? 1.0f / peak : 0.0f;
    for (int b = 0; b < buckets; ++b)
    {
        const int s0 = (int) ((long long) b * filled / buckets);
        const int e0 = std::max (s0 + 1, (int) ((long long) (b + 1) * filled / buckets));
        float mn = 0.0f, mx = 0.0f;
        for (int i = s0; i < e0 && i < filled; ++i)
        {
            const float v = ringAt (start + i) * invPeak;
            mn = std::min (mn, v);
            mx = std::max (mx, v);
        }
        out[(size_t) (b * 2)] = mn;
        out[(size_t) (b * 2 + 1)] = mx;
    }
    return out;
}

void TurdPolishAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused (midi);

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    // Hosts may exceed the block size advertised at preparation. Split oversized
    // blocks so the A/B history cannot be overwritten before it is read.
    if (numSamples > maxProcessBlock && numCh <= 2)
    {
        for (int offset = 0; offset < numSamples; offset += maxProcessBlock)
        {
            const int len = std::min (maxProcessBlock, numSamples - offset);
            std::array<float*, 2> pointers {};
            for (int c = 0; c < numCh; ++c) pointers[(size_t) c] = buffer.getWritePointer (c, offset);
            juce::AudioBuffer<float> part (pointers.data(), numCh, len);
            processBlock (part, midi);
        }
        return;
    }

    // Mono input feeding a stereo output buffer: mirror the mono input into channel 1 so the
    // whole chain, the A/B dry ring and the meters run dual-mono and both outputs are filled.
    if (getTotalNumInputChannels() == 1 && numCh >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
    else if (getTotalNumInputChannels() == 2 && getTotalNumOutputChannels() == 1 && numCh >= 2)
    {
        // JUCE exposes both input channels in the process buffer. The host reads channel 0
        // for mono output, so fold down before detection and processing.
        for (int n = 0; n < numSamples; ++n)
        {
            const float mono = 0.5f * (buffer.getSample (0, n) + buffer.getSample (1, n));
            buffer.setSample (0, n, mono);
            buffer.setSample (1, n, mono);
        }
    }

    const double sr = currentSampleRate.load();

    // ---- capture raw input for latency-aligned A/B compare ----
    int dryWriteStart = compareDryWritePos;
    const int compareChans = std::min (numCh, (int) compareRing.size());
    if (! compareRing.empty() && (int) compareRing[0].size() > 0)
    {
        const int ringSize = (int) compareRing[0].size();
        dryWriteStart = compareDryWritePos;
        for (int n = 0; n < numSamples; ++n)
        {
            for (int c = 0; c < compareChans; ++c)
                compareRing[(size_t) c][(size_t) compareDryWritePos] = buffer.getSample (c, n);
            compareDryWritePos = (compareDryWritePos + 1) % ringSize;
        }
    }

    // ---- input meter (raw) ----
    float inPeak = 0.0f;
    for (int c = 0; c < numCh; ++c)
        inPeak = std::max (inPeak, buffer.getMagnitude (c, 0, numSamples));
    inputLevelDb.store (gainToDb (inPeak));
    activity.process (buffer, numSamples, rawValue (pid::gateThreshold) - rawValue (pid::inputGain));

    // ---- live input waveform + digital-silence detector (raw input, pre-processing) ----
    if (liveInputRing != nullptr && liveInputRingSize > 0)
    {
        const int ringN = liveInputRingSize;
        const float invCh = 1.0f / (float) numCh;
        int wp = liveInputWritePos.load (std::memory_order_relaxed);
        for (int n = 0; n < numSamples; ++n)
        {
            float mono = 0.0f;
            for (int c = 0; c < numCh; ++c) mono += buffer.getSample (c, n);
            liveInputRing[(size_t) wp].store (mono * invCh, std::memory_order_relaxed);
            wp = (wp + 1) % ringN;
        }
        liveInputWritePos.store (wp, std::memory_order_relaxed);
        const int oldFilled = liveInputFilled.load (std::memory_order_relaxed);
        liveInputFilled.store (std::min (ringN, oldFilled + numSamples), std::memory_order_release);
    }
    // A real microphone never produces bit-exact zeros: this catches a muted input device
    // (e.g. the JUCE standalone's "Mute input" feedback guard) or a host sending silence.
    if (inPeak < 1.0e-5f)
    {
        silentSamples = std::min (silentSamples + numSamples, (int) std::ceil (sr * 10.0));
        if (silentSamples >= (int) std::round (sr * 2.0))
            inputSilent.store (true);
    }
    else
    {
        silentSamples = 0;
        inputSilent.store (false);
    }

    // ---- calibration capture (raw input, mono mix) ----
    if (calRequestStart.exchange (false))
    {
        calWritePos = 0;
        const auto take = (CalibrationTake) calPendingTake.load (std::memory_order_relaxed);
        calActiveTake.store ((int) take, std::memory_order_relaxed);
        const float secs = getCalibrationTargetSeconds (take, calPendingManualSpeech.load());
        calTargetSamples = std::min ((int) calRecordBuffer.size(), (int) std::round (secs * sr));
        calNumSamples.store (0);
        calTargetAtomic.store (calTargetSamples);
        calAnalysisReady.store (false);
        calRecording.store (true);
    }
    if (calRequestStop.exchange (false) && calRecording.load())
    {
        calRecording.store (false);
        calAnalysisReady.store (calNumSamples.load() > 0);
    }
    if (calRecording.load())
    {
        const float invCh = 1.0f / (float) numCh;
        for (int n = 0; n < numSamples && calWritePos < calTargetSamples; ++n)
        {
            float mono = 0.0f;
            for (int c = 0; c < numCh; ++c) mono += buffer.getSample (c, n);
            calRecordBuffer[(size_t) calWritePos++] = mono * invCh;
        }
        calNumSamples.store (calWritePos);
        if (calWritePos >= calTargetSamples)
        {
            calRecording.store (false);
            calAnalysisReady.store (true);
        }
    }

    // ---- session recorder (raw input, mono mix) ----
    if (sessionRequestStart.exchange (false))
    {
        sessionPlayRequest.store (false);
        sessionStopRequest.store (false);
        sessionPlaying.store (false);
        sessionRecordWritePos = 0;
        const int target = std::min ((int) sessionRecordBuffer.size(),
                                     (int) std::round (sr * sessionRequestedSeconds.load()));
        sessionTargetAtomic.store (target);
        sessionRecordedSamples.store (0);
        sessionSampleRate.store (sr);
        sessionRecording.store (true);
    }
    if (sessionRequestStop.exchange (false) && sessionRecording.load())
    {
        sessionRecordedSamples.store (sessionRecordWritePos);
        sessionRecording.store (false);
    }
    if (sessionRecording.load())
    {
        const int target = sessionTargetAtomic.load();
        const float invCh = 1.0f / (float) numCh;
        for (int n = 0; n < numSamples && sessionRecordWritePos < target
                                && sessionRecordWritePos < (int) sessionRecordBuffer.size(); ++n)
        {
            float mono = 0.0f;
            for (int c = 0; c < numCh; ++c) mono += buffer.getSample (c, n);
            sessionRecordBuffer[(size_t) sessionRecordWritePos++] = mono * invCh;
        }
        sessionRecordedSamples.store (sessionRecordWritePos);
        if (sessionRecordWritePos >= target)
            sessionRecording.store (false);
    }

    bool referenceActive = false;
    ChainParams base;
    const auto effective = readEffectiveParams (&referenceActive, &base);
    // ---- input trim ----
    const float inTrim = dbToGain (effective.inputGainDb);
    inputGainSmoothed.setTargetValue (inTrim);
    for (int n = 0; n < numSamples; ++n)
    {
        const float g = inputGainSmoothed.getNextValue();
        for (int c = 0; c < numCh; ++c)
            buffer.setSample (c, n, buffer.getSample (c, n) * g);
    }

    const auto* gateClosing = processInputModules (buffer, numSamples, effective,
                                                   gate, gateReleaseLink, denoiser, speechEffects);

    // Keep the calibrated chain running independently, even during a match.
    // Its filter, compressor and limiter histories remain untouched by the overlay.
    juce::AudioBuffer<float> matchedView;
    if (referenceActive)
    {
        if (! matchedWasActive)
        {
            matchedEq = eq;
            matchedDynamicEq = dynamicEq;
            matchedRider = rider;
            matchedPitch.copyStateFrom (pitch);
            matchedVoiceFx.copyStateFrom (voiceFx);
            matchedSpeechEffects = speechEffects;
            matchedCompressor = compressor;
            matchedDeEsser = deEsser;
            matchedReverb.reset();
            matchedLimiter.copyStateFrom (limiter);
            matchedCompare = baseCompare;
        }
        for (int c = 0; c < numCh; ++c)
            matchedBuffer.copyFrom (c, 0, buffer, c, 0, numSamples);
        matchedView.setDataToReferTo (matchedBuffer.getArrayOfWritePointers(), numCh, numSamples);
    }
    matchedWasActive = referenceActive;
    auto processVoice = [numSamples, gateClosing] (juce::AudioBuffer<float>& audio, const ChainParams& p,
                                                    AutoEq& e, DynamicEq& dyn, Compressor& c, DeEsser& d,
                                                    GainRider& r, PitchCorrector& pc, VoiceFx& fx,
                                                    std::array<SpeechEffects, 4>& speech, RoomReverb& room)
    {
        processOrderedVoice (audio, numSamples, p, e, dyn, c, d, gateClosing);
        processFinishingModules (audio, numSamples, p, speech, r, pc, fx, room);
    };
    processVoice (buffer, base, eq, dynamicEq, compressor, deEsser, rider, pitch, voiceFx, speechEffects, reverb);
    if (referenceActive)
        processVoice (matchedView, effective, matchedEq, matchedDynamicEq, matchedCompressor, matchedDeEsser,
                      matchedRider, matchedPitch, matchedVoiceFx, matchedSpeechEffects, matchedReverb);

    // ---- output trim ----
    const float outTrim = dbToGain (effective.outputGainDb);
    outputGainSmoothed.setTargetValue (outTrim);
    if (std::abs (outTrim - 1.0f) > 1.0e-5f || outputGainSmoothed.isSmoothing())
    {
        for (int n = 0; n < numSamples; ++n)
        {
            const float g = outputGainSmoothed.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                buffer.setSample (c, n, buffer.getSample (c, n) * g);
                if (referenceActive) matchedView.setSample (c, n, matchedView.getSample (c, n) * g);
            }
        }
    }

    // Apply the singing preset to the same After path the listener hears.
    const bool singing = superstarEnabled.load();
    if (supportsSuperstar())
        superstar.process (referenceActive ? matchedView : buffer, numSamples,
                           singing ? superstarMix.load() : 0.0f);

    // ---- limiter ----
    limiter.setParams (effective.limiterEnabled, effective.limiterCeilingDb);
    limiter.process (buffer, numSamples);
    if (referenceActive)
    {
        matchedLimiter.setParams (effective.limiterEnabled, effective.limiterCeilingDb);
        matchedLimiter.process (matchedView, numSamples);
    }

    // ---- A/B compare: blend live chain to latency-aligned raw input (optionally level-matched) ----
    auto processCompare = [&] (juce::AudioBuffer<float>& audio, CompareState& ab)
    {
        const bool compareOn = ! singing && rawValue (pid::compareDry) > 0.5f;
        const bool matchOn = ! singing && rawValue (pid::compareMatch) > 0.5f;
        ab.mix.setTargetValue (compareOn ? 1.0f : 0.0f);
        const int ringSize = compareRing.empty() ? 0 : (int) compareRing[0].size();
        if (ringSize > 0 && compareChans > 0)
        {
            const int totalLat = chainLatencySamples (sr, rawValue (pid::gateLookahead), effective.pitchEnabled);
            if (matchOn)
            {
                // Learn the wet/dry RMS ratio on speech-active blocks only: in pauses the
                // processed side is gated/denoised to silence and would drag the ratio to zero.
                double drySq = 0.0, wetSq = 0.0, dryPeak = 0.0;
                for (int n = 0; n < numSamples; ++n)
                {
                    int idx = (dryWriteStart + n - totalLat) % ringSize;
                    if (idx < 0) idx += ringSize;
                    const double d = compareRing[0][(size_t) idx];
                    const double w = audio.getSample (0, n);
                    drySq += d * d;
                    wetSq += w * w;
                    dryPeak = std::max (dryPeak, std::abs (d));
                }
                drySq /= (double) numSamples;
                wetSq /= (double) numSamples;
                const double blockSecs = (double) numSamples / std::max (1.0, sr);
                if (wetSq > 1.0e-6 && drySq > 1.0e-12)   // processed speech above ~-60 dBFS RMS
                {
                    const double a = 1.0 - std::exp (-blockSecs / 0.25);
                    if (! ab.initialized)
                    {
                        ab.dryMs = drySq;
                        ab.wetMs = wetSq;
                        ab.initialized = true;
                    }
                    else
                    {
                        ab.dryMs += a * (drySq - ab.dryMs);
                        ab.wetMs += a * (wetSq - ab.wetMs);
                    }
                }
                // Peak hold with slow release so the After trim does not flutter on each loud block.
                ab.dryPeak *= (float) std::exp (-blockSecs / 0.5);
                ab.dryPeak = std::max (ab.dryPeak, (float) dryPeak);

                float beforeGain = 1.0f;
                if (ab.initialized && ab.dryMs > 1.0e-12)
                    beforeGain = juce::jlimit (0.25f, 4.0f, (float) std::sqrt (ab.wetMs / ab.dryMs));
                // If the raw side would clip at the matched level, trim both sides together.
                float trim = 1.0f;
                if (ab.dryPeak > 1.0e-6f && ab.dryPeak * beforeGain > 0.99f)
                    trim = 0.99f / (ab.dryPeak * beforeGain);
                ab.match.setTargetValue (beforeGain * trim);
                ab.trim.setTargetValue (trim);
            }
            else
            {
                ab.dryPeak = 0.0f;
                ab.match.setTargetValue (1.0f);
                ab.trim.setTargetValue (1.0f);
            }

            if (compareOn || matchOn || ab.mix.isSmoothing() || ab.mix.getCurrentValue() > 1.0e-4f
                || ab.match.isSmoothing() || ab.trim.isSmoothing())
            {
                for (int n = 0; n < numSamples; ++n)
                {
                    const float m = ab.mix.getNextValue();
                    const float beforeGain = ab.match.getNextValue();
                    const float afterGain = ab.trim.getNextValue();
                    int idx = (dryWriteStart + n - totalLat) % ringSize;
                    if (idx < 0) idx += ringSize;
                    for (int c = 0; c < compareChans; ++c)
                    {
                        const float dry = compareRing[(size_t) c][(size_t) idx] * beforeGain;
                        const float wet = audio.getSample (c, n) * afterGain;
                        audio.setSample (c, n, wet + (dry - wet) * m);
                    }
                }
            }
        }
    };
    processCompare (buffer, baseCompare);
    if (referenceActive)
    {
        processCompare (matchedView, matchedCompare);
        for (int c = 0; c < numCh; ++c)
            buffer.copyFrom (c, 0, matchedView, c, 0, numSamples);
    }

    // ---- live monitor gate: when off, live input is muted to the output ----
    // Applied to the live chain before session playback overwrites the block, so a session
    // that ends mid-block never leaks the remaining live samples while monitoring is off.
    {
        const bool monitorOn = rawValue (pid::monitorEnabled) > 0.5f;
        monitorMixSmoothed.setTargetValue (monitorOn ? 1.0f : 0.0f);
        if (! monitorOn || monitorMixSmoothed.isSmoothing() || monitorMixSmoothed.getCurrentValue() < 0.9999f)
        {
            for (int n = 0; n < numSamples; ++n)
            {
                const float g = monitorMixSmoothed.getNextValue();
                for (int c = 0; c < numCh; ++c)
                    buffer.setSample (c, n, buffer.getSample (c, n) * g);
            }
        }
    }

    // ---- session audition playback: replaces output while playing ----
    {
        // The audio thread borrows the snapshot without owning or freeing its buffers.
        const auto session = sessionStore.readForAudio();
        const auto* s = session.get();
        if (sessionPlayRequest.exchange (false) && ! sessionRecording.load())
        {
            const auto* pending = s;
            if (pending != nullptr && ! pending->dry.empty())
            {
                sessionStopRequest.store (false);
                sessionPlayPosDouble = 0.0;
                sessionPlayPosition.store (0);
                sessionMixSmoothed.setCurrentAndTargetValue (
                    rawValue (pid::compareDry) > 0.5f ? 1.0f : 0.0f);
                const bool matchOn = rawValue (pid::compareMatch) > 0.5f;
                sessionMatchSmoothed.setCurrentAndTargetValue (matchOn ? pending->matchGain : 1.0f);
                sessionTrimSmoothed.setCurrentAndTargetValue (matchOn ? pending->matchTrim : 1.0f);
                sessionPlaying.store (true);
            }
        }
        if (sessionStopRequest.exchange (false))
        {
            sessionPlaying.store (false);
            sessionPlayRequest.store (false);
        }

        if (sessionPlaying.load() && s != nullptr && ! s->dry.empty())
        {
            const bool before = rawValue (pid::compareDry) > 0.5f;
            const bool matchOn = rawValue (pid::compareMatch) > 0.5f;

            sessionMixSmoothed.setTargetValue (before ? 1.0f : 0.0f);
            sessionMatchSmoothed.setTargetValue (matchOn ? s->matchGain : 1.0f);
            sessionTrimSmoothed.setTargetValue (matchOn ? s->matchTrim : 1.0f);

            const double bufferSr = s->sampleRate > 0.0 ? s->sampleRate : sr;
            const double step = bufferSr / sr;
            const int len = (int) s->dry.size();
            const bool loop = sessionLoop.load();
            const bool hasWet = ! s->wet.empty() && (int) s->wet.size() == len;

            for (int n = 0; n < numSamples; ++n)
            {
                if (sessionPlayPosDouble >= (double) len)
                {
                    if (loop)
                    {
                        sessionPlayPosDouble = 0.0;
                    }
                    else
                    {
                        sessionPlaying.store (false);
                        for (int c = 0; c < numCh; ++c)
                            buffer.setSample (c, n, 0.0f);
                        continue;
                    }
                }
                const int i0 = (int) sessionPlayPosDouble;
                const int i1 = std::min (i0 + 1, len - 1);
                const float frac = (float) (sessionPlayPosDouble - (double) i0);
                const float d0 = s->dry[(size_t) i0], d1 = s->dry[(size_t) i1];
                const float dry = d0 + (d1 - d0) * frac;
                float wet = dry;
                if (hasWet)
                {
                    const float w0 = s->wet[(size_t) i0], w1 = s->wet[(size_t) i1];
                    wet = w0 + (w1 - w0) * frac;
                }
                const float m = sessionMixSmoothed.getNextValue();
                const float beforeGain = sessionMatchSmoothed.getNextValue();
                const float afterGain = sessionTrimSmoothed.getNextValue();
                const float wetOut = wet * afterGain;
                const float out = wetOut + (dry * beforeGain - wetOut) * m;
                for (int c = 0; c < numCh; ++c)
                    buffer.setSample (c, n, out);
                sessionPlayPosDouble += step;
            }
            const int posNow = (int) std::min ((double) len, sessionPlayPosDouble);
            sessionPlayPosition.store (posNow);
            if (sessionPlayPosDouble >= (double) len && ! loop)
                sessionPlaying.store (false);
        }
    }

    // Downsample detector readings for the UI. No allocation or locking on the audio thread.
    pendingDynamics.input = std::max (pendingDynamics.input, gainToDb (inPeak));
    if (effective.gateEnabled) pendingDynamics.gate = std::max (pendingDynamics.gate, gate.getBlockDetectorPeakDb());
    if (effective.compEnabled)
        pendingDynamics.compressor = std::max (pendingDynamics.compressor,
            referenceActive ? matchedCompressor.getInputPeakDb() : compressor.getInputPeakDb());
    dynamicsSampleCount += numSamples;
    if (dynamicsSampleCount >= dynamicsFrameSamples)
    {
        while (dynamicsSampleCount >= dynamicsFrameSamples)
        {
            const auto index = dynamicsWritten.load (std::memory_order_relaxed);
            auto& frame = dynamicsFrames[index % dynamicsHistorySize];
            frame.input.store (pendingDynamics.input, std::memory_order_relaxed);
            frame.gate.store (pendingDynamics.gate, std::memory_order_relaxed);
            frame.compressor.store (pendingDynamics.compressor, std::memory_order_relaxed);
            dynamicsWritten.store (index + 1, std::memory_order_release);
            dynamicsSampleCount -= dynamicsFrameSamples;
        }
        pendingDynamics = {};
    }

    // ---- meters ----
    float outPeak = 0.0f;
    for (int c = 0; c < numCh; ++c)
        outPeak = std::max (outPeak, buffer.getMagnitude (c, 0, numSamples));
    outputLevelDb.store (gainToDb (outPeak));
    loudness.process (buffer, numSamples);
    gateOpen.store (gate.isOpen());
    gateState.store (gate.getState());
    gateReductionDb.store (std::max (0.0f, -gainToDb (gate.getCurrentGain())));
    compGrDb.store (referenceActive ? matchedCompressor.getGainReductionDb() : compressor.getGainReductionDb());
    deessGrDb.store (deEsser.getGainReductionDb());
    limiterGrDb.store (limiter.getGainReductionDb());
}

void TurdPolishAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    juce::MemoryBlock psdBlock (savedNoisePsd.data(), sizeof (float) * savedNoisePsd.size());
    if (hasCalibrationProfile)
        state.setProperty ("noiseProfile", psdBlock.toBase64Encoding(), nullptr);
    else
        state.setProperty ("noiseProfile", "", nullptr);
    state.setProperty ("calSummary", savedSummary, nullptr);
    std::optional<CalibrationLevels> levels;
    {
        const juce::SpinLock::ScopedLockType lock (resultLock);
        levels = savedLevels;
    }
    if (hasCalibrationProfile && levels)
    {
        state.setProperty ("calNoiseFloorDb", (double) levels->noiseFloorDb, nullptr);
        state.setProperty ("calSpeechLevelDb", (double) levels->speechLevelDb, nullptr);
        state.setProperty ("calSnrDb", (double) levels->snrDb, nullptr);
    }
    else
    {
        state.removeProperty ("calNoiseFloorDb", nullptr);
        state.removeProperty ("calSpeechLevelDb", nullptr);
        state.removeProperty ("calSnrDb", nullptr);
    }
    state.setProperty ("referenceProfile", exportReferenceProfile(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

bool TurdPolishAudioProcessor::applyFactoryPreset (int index)
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size() || calRequestStart.load() || isCalRecording()
        || isAnalysisReady() || isCalibrationAnalysisRunning() || hasPendingCalibrationResult() || isSessionRecording()) return false;
    const auto& preset = presets[(size_t) index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    };
    // Preserve the input trim, gate and learned noise profile from calibration.
    for (const auto& info : getParamTable())
    {
        const juce::String group (info.group);
        if (group == "EQ" || group == "Compressor" || group == "De-Esser" || group == "Dynamic EQ"
            || group == "Gain Rider" || group == "Plosive Filter" || group == "De-Click"
            || group == "Clarity" || group == "Room Echo Reduction" || group == "Pitch Correction" || group == "Voice FX"
            || group == "Reverb" || group == "Limiter")
            if (auto* p = apvts.getParameter (info.id)) set (info.id, p->convertFrom0to1 (p->getDefaultValue()));
    }
    for (auto* id : { pid::extraEqEnabled[0], pid::extraEqEnabled[1], pid::plosiveEnabled, pid::clickEnabled,
                      pid::echoEnabled, pid::fxEnabled, pid::pitchEnabled, pid::reverbEnabled,
                      pid::riderEnabled, pid::dynamicEqEnabled }) set (id, 0);
    for (int i = 0; i < 2; ++i)
        for (auto* id : { pid::extraEqFreq[i], pid::extraEqGain[i], pid::extraEqQ[i] })
            if (auto* p = apvts.getParameter (id)) set (id, p->convertFrom0to1 (p->getDefaultValue()));
    set (pid::eqEnabled, 1); set (pid::compEnabled, 1); set (pid::deessEnabled, 1);
    set (pid::limiterEnabled, 1); set (pid::outputGain, 0);
    // A/B is a listening mode. A newly selected preset should be audible immediately.
    set (pid::compareDry, 0); set (pid::compareMatch, 0);
    set (pid::referenceBypass, 1); set (pid::chainOrder, 0);
    for (int i = 0; i < moduleCount; ++i)
        set (modulePositionIds[(size_t) i], (float) defaultModulePositions[(size_t) i]);
    set (pid::eqGain[1], preset.lowMid); set (pid::eqGain[2], preset.presence); set (pid::eqGain[3], preset.air);
    set (pid::compThreshold, preset.compThreshold); set (pid::compRatio, preset.compRatio);
    set (pid::compMakeup, preset.makeup); set (pid::deessThreshold, preset.deessThreshold);
    set (pid::riderEnabled, preset.rider ? 1.0f : 0.0f); set (pid::riderTarget, preset.riderTarget);
    set (pid::riderRange, preset.riderRange); set (pid::dynamicEqEnabled, preset.dynamic ? 1.0f : 0.0f);
    set (pid::clarityEnabled, preset.clarity > 0 ? 1.0f : 0.0f); set (pid::clarityAmount, preset.clarity);
    set (pid::pitchEnabled, preset.pitch ? 1.0f : 0.0f); set (pid::fxMode, (float) preset.fx);
    set (pid::fxEnabled, preset.fx > 0 ? 1.0f : 0.0f);
    return true;
}

std::unique_ptr<juce::XmlElement> TurdPolishAudioProcessor::createPresetXml()
{
    juce::MemoryBlock data;
    getStateInformation (data);
    auto state = getXmlFromBinary (data.getData(), (int) data.getSize());
    if (state == nullptr) return {};
    for (auto* p : getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto& id = parameter->getParameterID();
            auto* element = state->getChildByAttribute ("id", id);
            if (element == nullptr)
            {
                element = state->createNewChildElement ("PARAM");
                element->setAttribute ("id", id);
            }
            if (! element->hasAttribute ("value"))
                element->setAttribute ("value", (double) parameter->convertFrom0to1 (parameter->getValue()));
        }
    auto preset = std::make_unique<juce::XmlElement> ("TurdPolishPreset");
    preset->setAttribute ("version", 1);
    preset->addChildElement (state.release());
    return preset;
}

bool TurdPolishAudioProcessor::restorePresetXml (const juce::XmlElement& preset, juce::String& error)
{
    error.clear();
    if (calRequestStart.load() || isCalRecording() || isAnalysisReady()
        || isCalibrationAnalysisRunning() || hasPendingCalibrationResult() || isSessionRecording())
    {
        error = "Finish calibration or recording before loading a preset.";
        return false;
    }
    const auto* child = preset.getFirstChildElement();
    if (! preset.hasTagName ("TurdPolishPreset") || preset.getIntAttribute ("version") != 1
        || child == nullptr || ! child->hasTagName (apvts.state.getType().toString()))
    {
        error = "This is not a supported TurdPolish preset.";
        return false;
    }
    juce::XmlElement state (*child);
    // Validate before changing any live settings.
    const auto noise = state.getStringAttribute ("noiseProfile");
    if (noise.isNotEmpty())
    {
        juce::MemoryBlock block;
        std::array<float, 513> psd {};
        if (! block.fromBase64Encoding (noise) || block.getSize() != sizeof (psd))
        {
            error = "The preset's noise profile is invalid.";
            return false;
        }
        std::memcpy (psd.data(), block.getData(), sizeof (psd));
        if (! std::all_of (psd.begin(), psd.end(), [] (float v) { return std::isfinite (v) && v >= 0; }))
        {
            error = "The preset's noise profile is invalid.";
            return false;
        }
    }
    const auto referenceJson = state.getStringAttribute ("referenceProfile");
    if (referenceJson.isNotEmpty())
    {
        ReferenceSettings settings;
        juce::String warning;
        if (! referenceProfile::fromJson (referenceJson, settings, warning))
        {
            error = "The preset's reference profile is invalid.";
            return false;
        }
    }
    for (auto* element : state.getChildIterator())
    {
        auto* parameter = apvts.getParameter (element->getStringAttribute ("id"));
        if (parameter == nullptr) continue;
        double value = parameter->convertFrom0to1 (parameter->getDefaultValue());
        if (element->hasAttribute ("value"))
        {
            if (! parseFiniteNumber (element->getStringAttribute ("value"), value))
            {
                error = "The preset contains an invalid value for " + parameter->getName (80) + ".";
                return false;
            }
        }
        const auto& range = parameter->getNormalisableRange();
        element->setAttribute ("value", (double) range.snapToLegalValue (
            (float) juce::jlimit ((double) range.start, (double) range.end, value)));
    }
    // Older presets may predate a parameter entirely. Restore its default as well.
    for (auto* p : getParameters())
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto& id = parameter->getParameterID();
            if (state.getChildByAttribute ("id", id) != nullptr) continue;
            auto* element = state.createNewChildElement ("PARAM");
            element->setAttribute ("id", id);
            element->setAttribute ("value", (double) parameter->convertFrom0to1 (parameter->getDefaultValue()));
        }
    juce::MemoryBlock data;
    copyXmlToBinary (state, data);
    sessionGeneration.fetch_add (1);
    setStateInformation (data.getData(), (int) data.getSize());
    return true;
}

void TurdPolishAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr)
        return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.isValid())
        return;

    setSuperstarEnabled (false);
    const juce::String profileB64 = state.getProperty ("noiseProfile", "").toString();
    const juce::String summary = state.getProperty ("calSummary", "").toString();

    referenceEpoch->fetch_add (1);
    referenceSnapshot.publish (nullptr);
    setReferencePlot ({});
    clearRetainedReference();
    clearCalibrationTakes();
    juce::String profileWarning;
    const auto referenceJson = state.getProperty ("referenceProfile").toString();
    if (referenceJson.isNotEmpty()) importReferenceProfile (referenceJson, profileWarning);
    // Older sessions have no position parameters. Restore their defaults before
    // replacing state so a previously loaded custom order cannot leak into them.
    for (int i = 0; i < moduleCount; ++i)
    {
        const auto* id = modulePositionIds[(size_t) i];
        if (! state.getChildWithProperty ("id", id).isValid())
        {
            juce::ValueTree parameter ("PARAM");
            parameter.setProperty ("id", id, nullptr);
            parameter.setProperty ("value", (float) defaultModulePositions[(size_t) i], nullptr);
            state.appendChild (parameter, nullptr);
        }
    }
    apvts.replaceState (state);

    // A missing or malformed profile must also clear the live denoiser.
    savedNoisePsd.fill (0.0f);
    hasCalibrationProfile = false;
    savedSummary = {};
    denoiser.setNoiseProfile (savedNoisePsd);
    {
        const juce::SpinLock::ScopedLockType lock (resultLock);
        latestResult.reset();
        savedLevels.reset();
    }

    if (profileB64.isNotEmpty())
    {
        juce::MemoryBlock block;
        if (block.fromBase64Encoding (profileB64) && block.getSize() == sizeof (float) * 513)
        {
            std::array<float, 513> restored {};
            std::memcpy (restored.data(), block.getData(), sizeof (float) * 513);
            if (! std::all_of (restored.begin(), restored.end(), [] (float v) { return std::isfinite (v) && v >= 0.0f; }))
                return;
            savedNoisePsd = restored;
            hasCalibrationProfile = true;
            savedSummary = summary;
            denoiser.setNoiseProfile (savedNoisePsd);

            auto rr = std::make_shared<CalibrationResult>();
            rr->valid = true;
            rr->noisePsd = savedNoisePsd;
            const auto levels = readCalibrationLevels (state);
            if (levels)
            {
                rr->hasMeasuredLevels = true;
                rr->noiseFloorDb = levels->noiseFloorDb;
                rr->speechLevelDb = levels->speechLevelDb;
                rr->snrDb = levels->snrDb;
            }
            rr->notes.emplace_back ("Calibration profile restored from session state.");
            juce::StringArray lines;
            lines.addLines (summary);
            for (const auto& line : lines)
                if (line.trim().isNotEmpty()) rr->notes.push_back (line.trim().toStdString());
            const juce::SpinLock::ScopedLockType lock (resultLock);
            latestResult = rr;
            savedLevels = levels;
        }
    }
}

juce::AudioProcessorEditor* TurdPolishAudioProcessor::createEditor()
{
    return new TurdPolishAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TurdPolishAudioProcessor();
}
