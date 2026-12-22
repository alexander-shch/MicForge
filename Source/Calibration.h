#pragma once

#include <array>
#include <string>
#include <vector>

namespace micforge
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

struct CalibrationResult
{
    bool valid = false;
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
};

/** Analyze a mono calibration recording (raw microphone input, before any gain). */
CalibrationResult analyzeCalibration (const float* samples, int numSamples, double sampleRate);

} // namespace micforge
