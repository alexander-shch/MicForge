#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "Parameters.h"
#include "Dsp.h"
#include "Calibration.h"
#include "Pipeline.h"
#include "AudioMeters.h"
#include "ReferenceOverlay.h"
#include "RealtimeSessionStore.h"
#include "StandaloneMonitorControl.h"
#include "Superstar.h"

class TurdPolishAudioProcessor : public juce::AudioProcessor,
                               public StandaloneMonitorControl,
                               private juce::AudioProcessorValueTreeState::Listener,
                               private juce::AsyncUpdater,
                               private juce::Timer
{
public:
    TurdPolishAudioProcessor();
    ~TurdPolishAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TurdPolish"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override
    {
        return rawValue (turdpolish::pid::reverbEnabled) > 0.5f && rawValue (turdpolish::pid::reverbMix) > 0.0f
            ? turdpolish::RoomReverb::tailSeconds : 0.0;
    }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // User presets include the complete plugin state, including the learned noise profile.
    std::unique_ptr<juce::XmlElement> createPresetXml();
    bool restorePresetXml (const juce::XmlElement&, juce::String& error);
    bool applyFactoryPreset (int index);
    void resetToDefaults(); // Message thread. Keeps the calibrated noise profile.

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }

    // Standalone-only local playback mirror. The callback is owned by StandaloneApp and
    // only called from the message thread when the UI toggle changes.
    void setLocalMonitorHandler (std::function<bool (bool)> handler) override
    {
        localMonitorHandler = std::move (handler);
    }
    bool setLocalMonitorEnabled (bool enabled) override
    {
        if (localMonitorEnabled == enabled) return true;
        if (localMonitorHandler && ! localMonitorHandler (enabled)) return false;
        localMonitorEnabled = enabled;
        return true;
    }
    bool isLocalMonitorEnabled() const noexcept override { return localMonitorEnabled; }
    void setSessionPreviewHandler (std::function<bool (bool)> handler) override
    {
        sessionPreviewHandler = std::move (handler);
    }
    void setSessionPreviewBlockHandler (SessionPreviewBlockHandler handler) override
    {
        sessionPreviewBlockHandler = std::move (handler);
    }
    bool setPrivateSessionPreviewEnabled (bool enabled) override
    {
        if (wrapperType != juce::AudioProcessor::wrapperType_Standalone)
            return true;
        if (privateSessionPreviewEnabled.load (std::memory_order_acquire) == enabled)
            return true;
        if (enabled)
        {
            if (! sessionPreviewHandler || ! sessionPreviewHandler (true))
                return false;
            privateSessionPreviewEnabled.store (true, std::memory_order_release);
            return true;
        }
        privateSessionPreviewEnabled.store (false, std::memory_order_release);
        if (sessionPreviewHandler) sessionPreviewHandler (false);
        return true;
    }
    void setShortcutMenuHandler (std::function<void (juce::Component&)> handler) override
    {
        shortcutMenuHandler = std::move (handler);
    }
    void showShortcutMenu (juce::Component& anchor)
    {
        if (shortcutMenuHandler) shortcutMenuHandler (anchor);
    }
    void setSignalCheckHandler (std::function<void (juce::Component&)> handler) override
    {
        signalCheckHandler = std::move (handler);
    }
    void showSignalCheck (juce::Component& anchor)
    {
        if (signalCheckHandler) signalCheckHandler (anchor);
    }
    void setMicStatusHandlers (std::function<StandaloneMicStatus()> read,
                               std::function<void (juce::Component&)> recover) override
    {
        micStatusReader = std::move (read);
        micRecoveryHandler = std::move (recover);
    }
    StandaloneMicStatus getStandaloneMicStatus() const
    {
        return micStatusReader ? micStatusReader() : StandaloneMicStatus {};
    }
    void recoverStandaloneMic (juce::Component& anchor)
    {
        if (micRecoveryHandler) micRecoveryHandler (anchor);
    }

    bool supportsSuperstar() const noexcept;
    bool canEnableSuperstar() const noexcept;
    bool isSuperstarEnabled() const noexcept { return superstarEnabled.load(); }
    void setSuperstarEnabled (bool enabled);
    float getSuperstarMix() const noexcept { return superstarMix.load(); }
    float getOfflineSuperstarMix() const noexcept
    {
        return supportsSuperstar() && superstarEnabled.load() ? superstarMix.load() : -1.0f;
    }
    void setSuperstarMix (float mix) noexcept;

    // ---- calibration API (message thread) ----
    // Guided calibration records independent takes: room noise (open mic), normal speech
    // (reading the on-screen script), and an optional loud/shout take. Each take can be
    // re-recorded on its own; Recalibrate re-runs analysis from the stored takes only.
    static constexpr float manualSpeechLimitSeconds = 30.0f;
    void requestCalibrationStart (turdpolish::CalibrationTake take = turdpolish::CalibrationTake::speech,
                                  bool finishSpeechManually = false);
    void requestCalibrationStop();
    bool isCalRecording() const noexcept { return calRecording.load(); }
    /** True between requestCalibrationStart() and the audio thread picking the request up. */
    bool isCalibrationStartPending() const noexcept { return calRequestStart.load(); }
    /** Take that is recording, or was recorded last. */
    turdpolish::CalibrationTake getActiveCalibrationTake() const noexcept
    {
        return (turdpolish::CalibrationTake) calActiveTake.load();
    }
    bool isAnalysisReady() const noexcept { return calAnalysisReady.load(); }
    float getCalibrationProgress() const noexcept;
    /** Capture limit in seconds. Timed speech takes use the saved Cal Length parameter. */
    float getCalibrationTargetSeconds (turdpolish::CalibrationTake take,
                                       bool finishSpeechManually = false) const noexcept;
    std::vector<float> getLiveCalibrationSamples (int maxSamples) const;
    /** Returns 2*buckets interleaved min/max values, normalised to the current peak. */
    std::vector<float> getLiveWaveformMinMax (int buckets) const;

    /** Stores the finished capture as `take` and consumes the pending-capture flag.
        Rejects too-short, silent or clipped (loud) takes with a user-facing reason. */
    bool storeCalibrationTake (turdpolish::CalibrationTake take, juce::String* error = nullptr);
    void clearCalibrationTake (turdpolish::CalibrationTake take);
    void clearCalibrationTakes();
    bool hasCalibrationTake (turdpolish::CalibrationTake take) const noexcept;
    float getCalibrationTakeSeconds (turdpolish::CalibrationTake take) const noexcept;
    /** True when the stored takes are complete enough to run (or re-run) calibration. */
    bool hasCalibrationTakesForAnalysis() const noexcept;
    bool hasSavedCalibration() const noexcept { return hasCalibrationProfile; }

    turdpolish::CalibrationResult runCalibrationAnalysis (bool reapplyReference = false); // blocking, message thread
    /** Background calibration analysis used by the editor: the heavy STFT analysis and the
        first wet render happen off the message thread. Uses the stored takes. When
        reapplyReference is true and a reference match sample is retained, the reference
        match is re-run against the freshly installed session. Call collectCalibrationAnalysis()
        from the message thread once isCalibrationAnalysisRunning() is false. */
    bool startCalibrationAnalysis (bool reapplyReference = false);   // false if busy / takes missing
    bool isCalibrationAnalysisRunning() const noexcept;
    /** True when a finished background analysis is waiting to be collected on the message thread. */
    bool hasPendingCalibrationResult() const noexcept;
    std::shared_ptr<const turdpolish::CalibrationResult> collectCalibrationAnalysis();
    std::shared_ptr<const turdpolish::CalibrationResult> getLatestResult() const;
    void applyAutoValues (const turdpolish::AutoValues& av);
    void setNoiseProfile (const std::array<float, 513>& psd);

    bool startReferenceMatch (const juce::File& referenceFile);
    bool hasRetainedReference() const noexcept { return ! retainedReference.empty(); }
    bool hasReferenceMatch() const noexcept;
    void clearReferenceMatch();
    void clearRetainedReference();
    bool isReferenceMatchRunning() const noexcept;
    bool collectReferenceMatch (juce::String& status);
    turdpolish::ReferenceSettings getReferencePlot() const
    {
        const std::lock_guard<std::mutex> lock (plotMutex);
        return referencePlot;
    }
    juce::String exportReferenceProfile() const;
    bool importReferenceProfile (const juce::String&, juce::String& warning);
    unsigned long long getReferenceRevision() const noexcept { return referenceSnapshot.getVersion(); }
    turdpolish::ChainParams getDisplayedChainParams() const { return readEffectiveParams(); }
    bool isEditingReferenceEq() const;
    void setDisplayedEqValue (const char* id, float value);

    // ---- session recorder / audition (record raw input, compare raw vs processed) ----
    static constexpr double maxSessionSeconds = 60.0;

    void requestSessionStart (double seconds = maxSessionSeconds);
    void requestSessionStop();
    bool isSessionRecording() const noexcept { return sessionRecording.load(); }
    int getSessionRecordedSamples() const noexcept { return sessionRecordedSamples.load(); }
    double getSessionSampleRate() const noexcept { return sessionSampleRate.load(); }
    float getSessionRecordProgress() const noexcept;
    float getSessionDurationSeconds() const;
    float getSessionPositionSeconds() const;
    bool hasSession() const;
    bool hasReferenceSource() const;
    bool startSessionImport (const juce::File& wav);
    bool startCapturedSessionImport();
    bool isSessionImportBusy() const noexcept;
    bool collectSessionImport (juce::String& status, bool& ok);
    bool isSessionPlaying() const noexcept { return sessionPlaying.load(); }
    bool isSessionPlayPending() const noexcept { return sessionPlayRequest.load(); }
    void requestSessionPlay();
    void requestSessionStopPlayback();
    void setSessionLoop (bool shouldLoop) noexcept { sessionLoop.store (shouldLoop); }
    bool isSessionLoop() const noexcept { return sessionLoop.load(); }
    bool isSessionStartPending() const noexcept { return sessionRequestStart.load(); }

    /** Renders the captured raw session through the current chain, saves raw + processed WAVs. */
    bool finalizeSession (juce::String* statusMessage = nullptr);
    /** Re-renders the processed side after parameter changes (keeps raw side). */
    bool refreshSessionProcessing();
    /** Background variants used by the editor so offline renders and WAV writes never block the
        message thread. Call the matching collect*() from the message thread once running is false. */
    bool startSessionRefresh();
    bool isSessionRefreshRunning() const noexcept;
    bool hasPendingSessionRefresh() const noexcept;
    bool collectSessionRefresh();
    /** Writes (or rewrites) the raw and processed WAV pair for the current session. */
    bool saveSessionWavs (juce::String* statusMessage = nullptr);
    bool startSessionSave();
    bool isSessionSaveRunning() const noexcept;
    bool hasPendingSessionSave() const noexcept;
    bool collectSessionSaveResult (juce::String& statusMessage, bool& wasOk);
    /** 2*buckets interleaved min/max of the session (raw or processed). */
    std::vector<float> getSessionWaveformMinMax (int buckets, bool processed) const;
    std::vector<float> getLiveSessionWaveformMinMax (int buckets) const;
    /** Bumped whenever the session buffers are replaced or re-rendered (UI cache key). */
    int getSessionGeneration() const noexcept { return sessionGeneration.load(); }
    /** Gain applied to the raw (Before) side when A/B level matching is on (RMS-matched to wet). */
    float getSessionMatchGain() const;
    /** Gain applied to the processed (After) side when A/B level matching is on (trim shared with Before). */
    float getSessionMatchTrim() const;

    // ---- live input diagnostics (pre-processing, raw microphone) ----
    /** True when the raw input has been digital silence for ~2 s (muted device / standalone mute). */
    bool isInputSilent() const noexcept { return inputSilent.load(); }
    /** 2*buckets interleaved min/max of the most recent ~2 s of raw input, normalised. */
    std::vector<float> getLiveInputWaveformMinMax (int buckets) const;

    static constexpr int dynamicsHistorySize = 256;
    struct DynamicsFrame { float input = -120, gate = -120, compressor = -120; };
    struct DynamicsHistory
    {
        std::array<DynamicsFrame, dynamicsHistorySize> frames {};
        int count = 0;
    };
    DynamicsHistory getDynamicsHistory() const noexcept;

    // ---- meters ----
    float getInputLevelDb() const noexcept { return inputLevelDb.load(); }
    float getOutputLevelDb() const noexcept { return outputLevelDb.load(); }
    bool isGateOpen() const noexcept { return gateOpen.load(); }
    turdpolish::SpeechGate::State getGateState() const noexcept { return gateState.load(); }
    float getGateReductionDb() const noexcept { return gateReductionDb.load(); }
    float getCompGrDb() const noexcept { return compGrDb.load(); }
    float getDeEssGrDb() const noexcept { return deessGrDb.load(); }
    float getLimiterGrDb() const noexcept { return limiterGrDb.load(); }
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }
    float getIntegratedLoudness() const noexcept { return loudness.integrated(); }
    float getTruePeak() const noexcept { return loudness.truePeak(); }
    void resetLoudness() noexcept { loudness.requestReset(); }
    auto getActivityHistory() const noexcept { return activity.snapshot(); }

private:
    struct SessionBuffers;
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void updateReportedLatency();
    void setParam (const char* id, float value);

    struct ReferenceJob
    {
        std::atomic<bool> running { false }, ready { false };
        bool ok = false;
        juce::String status;
        turdpolish::ReferenceSettings settings;
        unsigned long long epoch = 0;
        unsigned long long sourceGeneration = 0;
        bool fromFile = false;
        juce::File file;
        std::vector<float> referenceAudio;    // input for retained-sample jobs
        double referenceRate = 0.0;
        std::vector<float> decodedReference;  // output saved on success
        double decodedRate = 0.0;
    };
    std::shared_ptr<ReferenceJob> referenceJob = std::make_shared<ReferenceJob>();
    std::shared_ptr<std::atomic<unsigned long long>> referenceEpoch = std::make_shared<std::atomic<unsigned long long>> (0);
    turdpolish::ReferenceSnapshot referenceSnapshot;
    static void performReferenceMatch (const std::shared_ptr<ReferenceJob>& job,
                                       std::shared_ptr<const SessionBuffers> session,
                                       double sr, float gain,
                                       std::shared_ptr<std::atomic<unsigned long long>> epoch,
                                       unsigned long long expected);
    bool launchReferenceMatch (std::shared_ptr<ReferenceJob> job,
                               std::shared_ptr<const SessionBuffers> session, double sr,
                               float gain, unsigned long long expected);
    bool startRetainedReferenceMatch();
    bool reapplyRetainedReference (double sessionRate);
    std::vector<float> retainedReference;   // decoded mono sample kept for Recalibrate
    double retainedReferenceRate = 0.0;
    turdpolish::ChainParams readEffectiveParams (bool* active = nullptr, turdpolish::ChainParams* base = nullptr) const;
    struct RawParameter
    {
        const char* id = nullptr;
        std::atomic<float>* value = nullptr;
        float fallback = 0, minimum = 0, maximum = 1;
    };
    std::array<RawParameter, 192> rawParameters {};
    int rawParameterCount = 0;
    float rawValue (const char* id) const noexcept
    {
        for (int i = 0; i < rawParameterCount; ++i)
            if (rawParameters[i].id == id || std::strcmp (rawParameters[i].id, id) == 0)
            {
                const float v = rawParameters[i].value->load (std::memory_order_relaxed);
                return std::isfinite (v) ? std::min (rawParameters[i].maximum, std::max (rawParameters[i].minimum, v))
                                        : rawParameters[i].fallback;
            }
        return 0;
    }

    // Accessed on the message thread after collecting a match.
    mutable std::mutex plotMutex;
    turdpolish::ReferenceSettings referencePlot;
    void setReferencePlot (const turdpolish::ReferenceSettings& r)
    {
        const std::lock_guard<std::mutex> lock (plotMutex);
        referencePlot = r;
    }

    struct SessionBuffers
    {
        std::vector<float> dry;
        std::vector<float> wet;
        double sampleRate = 48000.0;
        float matchGain = 1.0f;   // raw (Before) gain: RMS(wet)/RMS(dry), trimmed so it cannot clip
        float matchTrim = 1.0f;   // common trim: >1 gain on Before also turns the After side down to stay equal
    };
    std::vector<float> renderSessionWet (const std::vector<float>& dry, double sampleRate) const;
    bool writeSessionFiles (const SessionBuffers& buffers, juce::String* statusMessage) const;
    bool installSession (std::vector<float> dry, double sampleRate,
                         juce::String* statusMessage, bool writeFiles);
    void installSessionBuffers (std::vector<float> dry, std::vector<float> wet, double sampleRate);
    void publishSessionBuffers (std::shared_ptr<const SessionBuffers>);
    bool startSessionImportJob (juce::File wav, std::vector<float> dry, double sampleRate);

    struct SessionImportJob
    {
        std::atomic<bool> running { true };
        std::vector<float> dry, wet;
        double sampleRate = 0.0;
        unsigned long long epoch = 0;
        unsigned long long parameterRevision = 0;
        juce::String error;
    };
    std::shared_ptr<SessionImportJob> sessionImportJob;

    // Shared with the detached analysis thread; outlives the processor if a job is still finishing.
    struct AnalysisJob
    {
        std::mutex mutex;
        std::atomic<bool> running { false };
        std::atomic<bool> hasResult { false };
        turdpolish::CalibrationResult result;
        std::vector<float> dry;
        std::vector<float> wet;
        double sampleRate = 48000.0;
        bool reapplyReference = false;
        unsigned long long generation = 0;
        unsigned long long parameterRevision = 0;
    };
    void commitCalibrationResult (const turdpolish::CalibrationResult& result, std::vector<float> dry,
                                  std::vector<float> wet, double sampleRate, bool sessionReady,
                                  bool reapplyReference = false);
    std::shared_ptr<AnalysisJob> analysisJob;
    std::atomic<unsigned long long> calibrationGeneration { 0 };
    std::atomic<unsigned long long> parameterRevision { 0 };

    // Background session re-render (parameter edits) and WAV save; shared with detached threads.
    struct SessionRefreshJob
    {
        mutable std::mutex mutex;
        std::atomic<bool> running { false };
        std::atomic<bool> hasResult { false };
        std::vector<float> wet;
        double sampleRate = 48000.0;
        float matchGain = 1.0f;
        float matchTrim = 1.0f;
        int baseGeneration = 0;
    };
    struct SessionSaveJob
    {
        mutable std::mutex mutex;
        std::atomic<bool> running { false };
        std::atomic<bool> hasStatus { false };
        bool ok = false;
        juce::String message;
    };
    std::shared_ptr<SessionRefreshJob> sessionRefreshJob;
    std::shared_ptr<SessionSaveJob> sessionSaveJob;

    juce::AudioProcessorValueTreeState apvts;
    turdpolish::Superstar superstar;
    std::atomic<bool> superstarEnabled { false };
    std::atomic<float> superstarMix { 0.55f };
    std::function<bool (bool)> localMonitorHandler;
    std::function<bool (bool)> sessionPreviewHandler;
    SessionPreviewBlockHandler sessionPreviewBlockHandler;
    std::function<void (juce::Component&)> shortcutMenuHandler;
    std::function<void (juce::Component&)> signalCheckHandler;
    std::function<StandaloneMicStatus()> micStatusReader;
    std::function<void (juce::Component&)> micRecoveryHandler;
    bool localMonitorEnabled = false;
    std::atomic<bool> privateSessionPreviewEnabled { false };
    turdpolish::SpeechGate gate;
    turdpolish::GateReleaseLink gateReleaseLink;
    turdpolish::SpectralDenoiser denoiser;
    turdpolish::AutoEq eq;
    turdpolish::DynamicEq dynamicEq;
    turdpolish::GainRider rider;
    std::array<turdpolish::SpeechEffects, 4> speechEffects, matchedSpeechEffects;
    turdpolish::LoudnessMeter loudness;
    turdpolish::ActivityHistory activity;
    turdpolish::PitchCorrector pitch;
    turdpolish::VoiceFx voiceFx;
    turdpolish::Compressor compressor;
    turdpolish::DeEsser deEsser;
    turdpolish::RoomReverb reverb;
    turdpolish::Limiter limiter;
    turdpolish::AutoEq matchedEq;
    turdpolish::DynamicEq matchedDynamicEq;
    turdpolish::GainRider matchedRider;
    turdpolish::PitchCorrector matchedPitch;
    turdpolish::VoiceFx matchedVoiceFx;
    turdpolish::Compressor matchedCompressor;
    turdpolish::DeEsser matchedDeEsser;
    turdpolish::RoomReverb matchedReverb;
    turdpolish::Limiter matchedLimiter;
    juce::AudioBuffer<float> matchedBuffer;
    bool matchedWasActive = false;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> inputGainSmoothed, outputGainSmoothed;

    // calibration capture
    std::vector<float> calRecordBuffer;
    int calWritePos = 0;
    int calTargetSamples = 0;
    std::atomic<int> calPendingTake { (int) turdpolish::CalibrationTake::speech };
    std::atomic<bool> calPendingManualSpeech { false };
    std::atomic<int> calActiveTake { (int) turdpolish::CalibrationTake::speech };
    std::atomic<bool> calRequestStart { false };
    std::atomic<bool> calRequestStop { false };
    std::atomic<bool> calRecording { false };
    std::atomic<bool> calAnalysisReady { false };
    std::atomic<int> calNumSamples { 0 };
    std::atomic<int> calTargetAtomic { 0 };
    std::atomic<double> currentSampleRate { 48000.0 };
    // Stored takes (message thread): noise, speech, loud; captured at calTakesSampleRate.
    std::array<std::vector<float>, 3> calTakes;
    double calTakesSampleRate = 0.0;

    mutable juce::SpinLock resultLock;
    std::shared_ptr<const turdpolish::CalibrationResult> latestResult;
    std::optional<turdpolish::CalibrationLevels> savedLevels;
    juce::String savedSummary;
    std::array<float, 513> savedNoisePsd {};
    bool hasCalibrationProfile = false;

    // Live bypass: latency-aligned raw input and crossfade
    std::vector<std::vector<float>> compareRing;
    int compareDryWritePos = 0;
    int maxProcessBlock = 1;
    juce::SmoothedValue<float> baseCompare, matchedCompare;

    // session recorder (raw input, mono)
    std::vector<float> sessionRecordBuffer;
    int sessionRecordWritePos = 0;
    std::atomic<bool> sessionRequestStart { false };
    std::atomic<double> sessionRequestedSeconds { maxSessionSeconds };
    std::atomic<bool> sessionRequestStop { false };
    std::atomic<bool> sessionRecording { false };
    std::atomic<int> sessionRecordedSamples { 0 };
    std::atomic<int> sessionTargetAtomic { 0 };
    std::atomic<double> sessionSampleRate { 48000.0 };

    // session audition/playback
    turdpolish::RealtimeSessionStore<SessionBuffers> sessionStore;
    std::atomic<bool> sessionPlayRequest { false };
    std::atomic<bool> sessionStopRequest { false };
    std::atomic<bool> sessionPlaying { false };
    std::atomic<bool> sessionLoop { false };
    std::atomic<int> sessionPlayPosition { 0 };
    double sessionPlayPosDouble = 0.0;
    std::atomic<int> sessionGeneration { 0 };
    std::atomic<unsigned long long> sessionSourceGeneration { 0 };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> sessionMixSmoothed;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> sessionMatchSmoothed;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> sessionTrimSmoothed;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> monitorMixSmoothed;

    // live input waveform + silence detector (raw input, pre-processing)
    // Atomically accessed: the audio thread writes, the message thread reads for the idle waveform.
    std::unique_ptr<std::atomic<float>[]> liveInputRing;
    int liveInputRingSize = 0;
    std::atomic<int> liveInputWritePos { 0 };
    std::atomic<int> liveInputFilled { 0 };
    int silentSamples = 0;
    std::atomic<bool> inputSilent { false };

    // Audio-thread writer, message-thread reader. One frame per 20 ms.
    struct AtomicDynamicsFrame
    {
        std::atomic<float> input { -120 }, gate { -120 }, compressor { -120 };
    };
    std::array<AtomicDynamicsFrame, dynamicsHistorySize> dynamicsFrames;
    std::atomic<unsigned long long> dynamicsWritten { 0 };
    int dynamicsSampleCount = 0, dynamicsFrameSamples = 960;
    DynamicsFrame pendingDynamics;

    // meters
    std::atomic<float> inputLevelDb { -120.0f }, outputLevelDb { -120.0f };
    std::atomic<float> compGrDb { 0.0f }, deessGrDb { 0.0f }, limiterGrDb { 0.0f };
    std::atomic<bool> gateOpen { false };
    std::atomic<turdpolish::SpeechGate::State> gateState { turdpolish::SpeechGate::State::bypassed };
    std::atomic<float> gateReductionDb { 0.0f };

    int lastReportedLatency = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TurdPolishAudioProcessor)
};
