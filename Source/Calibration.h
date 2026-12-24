#pragma once

#include <array>
#include <string>
#include <vector>

namespace turdpolish
{

struct AutoValues
{
    float inputGainDb = 0.0f;

    bool gateEnabled = true;
    float gateThresholdDb = -40.0f;
    float gateCloseOffsetDb = 4.0f;
    float gateRangeDb = 40.0f;
    float gateAttackMs = 15.0f;
    float gateHoldMs = 120.0f;
    float gateReleaseMs = 180.0f;
    float gateLookaheadMs = 20.0f;
    float gateScFreq = 100.0f;

    bool nrEnabled = true;
    float nrStrength = 0.5f;

    bool eqEnabled = true;
    float hpfHz = 80.0f;
    std::array<float, 4> eqFreq { 180.0f, 450.0f, 2800.0f, 8000.0f };
    std::array<float, 4> eqGain { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<float, 4> eqQ { 1.0f, 1.2f, 1.0f, 0.8f };

    bool compEnabled = true;
    float compThresholdDb = -22.0f;
    float compRatio = 3.0f;
    float compAttackMs = 20.0f;
    float compReleaseMs = 150.0f;
    float compMakeupDb = 0.0f;
    float compKneeDb = 6.0f;

    bool deessEnabled = true;
    float deessFreq = 6500.0f;
    float deessThresholdDb = -28.0f;
    float deessRatio = 4.0f;
    float deessMaxReductionDb = 6.0f;

    float limiterCeilingDb = -1.0f;
};

/** Guided calibration records three independent takes. */
enum class CalibrationTake : int
{
    noise = 0,    // open mic, no speech: room noise + keyboard/mouse clicks
    speech = 1,   // normal-pace script reading at the normal mic distance
    loud = 2      // optional shout / cheer / laugh at the same distance
};

/** Per-take diagnostics exposed to the UI and the tests. */
struct TakeMetrics
{
    float durationSec = 0.0f;
    float levelDb = -120.0f;       // usable level (median noise / mean active speech / loud RMS)
    float peakDb = -120.0f;
    float noiseFloorDb = -120.0f;  // noise-take floor or speech-take pause floor
    float clickPeakDb = -120.0f;   // loudest 10 ms gate-band envelope in the noise take
    int clickCount = 0;            // distinct transient events in the noise take
    bool clipped = false;
};

struct CalibrationLevels
{
    float noiseFloorDb, speechLevelDb, snrDb;
};

struct CalibrationResult
{
    bool valid = false;
    bool hasMeasuredLevels = false;
    std::string error;

    // measured metrics
    float noiseFloorDb = -90.0f;
    float speechLevelDb = -18.0f;
    float snrDb = 0.0f;
    float peakDb = -120.0f;
    float dynamicSpreadDb = 0.0f;
    float sibilanceRatioDb = -20.0f;

    AutoValues values;
    std::array<float, 513> noisePsd {};
    std::vector<float> waveMin, waveMax;   // ~720 buckets, normalised -1..1
    std::vector<std::string> notes;

    // guided multi-take diagnostics
    TakeMetrics noiseTake, speechTake, loudTake;
    float pauseFloorDb = -120.0f;    // quietest 10 % of the speech take
    bool usedLoudTake = false;       // closed-loop compressor + limiter fit from the loud take
    float normalSpeechGrDb = 0.0f;   // mean compressor gain reduction on the normal speech take
    float loudLimiterGrDb = 0.0f;    // peak reduction the limiter applies to the loud take
};

/** Analyze a mono calibration recording (raw microphone input, before any gain). Legacy single-take path. */
CalibrationResult analyzeCalibration (const float* samples, int numSamples, double sampleRate);

/** Guided calibration: noise take -> room PSD/gate floor/click check, speech take -> trim/EQ/de-esser/gate,
    optional loud take -> closed-loop compressor + limiter fit (speech-spread heuristic when skipped). */
CalibrationResult analyzeInstructedCalibration (const float* noise, int noiseCount,
                                                const float* speech, int speechCount,
                                                const float* loud, int loudCount,
                                                double sampleRate);

/** Builds the audition session from the stored takes: noise, 250 ms gap, speech, 250 ms gap, loud. */
std::vector<float> buildInstructedSession (const float* noise, int noiseCount,
                                           const float* speech, int speechCount,
                                           const float* loud, int loudCount,
                                           double sampleRate);

/** Target auto-stop length for a take (speech uses the calSeconds parameter). */
float calibrationTakeTargetSeconds (CalibrationTake take, float speechSeconds);
/** Shortest usable captured length for a take. */
float calibrationTakeMinimumSeconds (CalibrationTake take);

} // namespace turdpolish
