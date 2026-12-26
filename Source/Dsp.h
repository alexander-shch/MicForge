#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cstdint>

namespace turdpolish
{

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }
inline float smoothStep (float t) noexcept { t = clampf (t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

//==============================================================================
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    void reset() noexcept { z1 = z2 = 0.0; }

    inline float process (float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    void setIdentity() noexcept { b0 = 1.0; b1 = b2 = a1 = a2 = 0.0; }

    void setHPF (double sr, double f, double q = 0.70710678) noexcept
    {
        f = std::min (f, sr * 0.45);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const double c = std::cos (w0), s = std::sin (w0);
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 + c) * 0.5) / a0;
        b1 = -(1.0 + c) / a0;
        b2 = b0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void setPeak (double sr, double f, double gainDb, double q) noexcept
    {
        f = std::min (f, sr * 0.45);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const double c = std::cos (w0), s = std::sin (w0);
        const double alpha = s / (2.0 * std::max (q, 0.05));
        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * c) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * c) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    void setHighShelf (double sr, double f, double gainDb, double q) noexcept
    {
        f = std::min (f, sr * .45);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const double c = std::cos (w), alpha = std::sin (w) / (2.0 * std::max (.5, q));
        const double beta = 2.0 * std::sqrt (A) * alpha;
        const double a0 = (A + 1) - (A - 1) * c + beta;
        b0 = A * ((A + 1) + (A - 1) * c + beta) / a0;
        b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        b2 = A * ((A + 1) + (A - 1) * c - beta) / a0;
        a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        a2 = ((A + 1) - (A - 1) * c - beta) / a0;
    }
};

//==============================================================================
/**
    Anticipative (lookahead) downward gate.

    The detector sees the signal `lookaheadSamples` *before* the audio it controls
    reaches the output, because the audio path is delayed by the same amount.
    When speech crosses the open threshold the gain ramps up with a smoothstep curve
    (zero slope at both ends) and - with lookahead >= attack - is already fully open
    when the first speech sample arrives at the output. No step changes in gain ever
    happen, which is what makes gate opening click/pop free.
*/
class SpeechGate
{
public:
    enum class State { bypassed, closed, open, holding, releasing };

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        chans = std::max (1, std::min (2, numChannels));
        maxDelay = (int) std::ceil (sr * 0.060) + 8;
        ring.assign ((size_t) chans, std::vector<float> ((size_t) maxDelay, 0.0f));
        scHpf.setHPF (sr, 100.0);
        reset();
    }

    void reset() noexcept
    {
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
        writePos = 0;
        scZ1.fill (0.0);
        scZ2.fill (0.0);
        msEnv = 0.0;
        const float mg = rangeDb > 0.0f ? dbToGain (-rangeDb) : 1.0f;
        currentGain = mg;
        rampActive = false;
        rampTarget = mg;
        openState = false;
        holdCounter = 0;
        envDb = -120.0f;
        blockDetectorPeakDb = -120.0f;
        enabled = true;
        configured = false;
    }

    void setParams (float thresholdDbIn, float closeOffsetDbIn, float rangeDbIn,
                    float attackMs, float holdMs, float releaseMs,
                    float lookaheadMs, float scFreqHz, bool isEnabled)
    {
        thresholdDb = thresholdDbIn;
        closeOffsetDb = std::max (0.0f, closeOffsetDbIn);
        rangeDb = std::max (0.0f, rangeDbIn);
        attackSamples = std::max (1, (int) std::round (attackMs * 0.001f * (float) sr));
        holdSamples = std::max (0, (int) std::round (holdMs * 0.001f * (float) sr));
        releaseSamples = std::max (1, (int) std::round (releaseMs * 0.001f * (float) sr));
        delaySamples = std::max (0, std::min (maxDelay - 1, (int) std::round (lookaheadMs * 0.001f * (float) sr)));
        const bool wasEnabled = enabled;
        enabled = isEnabled;
        scHpf.setHPF (sr, std::max (20.0f, std::min (scFreqHz, 500.0f)));
        envCoeff = 1.0 - std::exp (-1.0 / (sr * 0.010));
        if (enabled)
            minGain = rangeDb > 0.0f ? dbToGain (-rangeDb) : 1.0f;
        else
            minGain = 1.0f;

        // The first configuration has no previous audio state to crossfade.
        if (! configured)
        {
            configured = true;
            currentGain = minGain.load();
            rampTarget = currentGain;
            rampActive = false;
            return;
        }

        if (enabled && ! wasEnabled)
        {
            // The bypass path runs at unity. Start the enabled gate at its closed level.
            openState = false;
            holdCounter = 0;
            msEnv = 0.0;
            scZ1.fill (0.0);
            scZ2.fill (0.0);
            envDb = -120.0f;
            startRamp (minGain.load(), transitionSamples());
        }
        else if (! enabled && wasEnabled)
            startRamp (1.0f, transitionSamples());
        if (enabled && ! openState)
        {
            const float floor = minGain.load();
            if (! rampActive && currentGain != floor)
                startRamp (floor, transitionSamples());
            else if (rampTarget != floor)
                startRamp (floor, transitionSamples());
        }
    }

    int getLatencySamples() const noexcept { return delaySamples; }

    /** Process a block, optionally marking an audible hold or closing fade for the compressor. */
    void process (juce::AudioBuffer<float>& buffer, int numSamples, std::uint8_t* closing = nullptr)
    {
        const int nCh = std::min (chans, buffer.getNumChannels());
        blockDetectorPeakDb = -120.0f;

        if (! enabled)
        {
            if (closing != nullptr) std::fill_n (closing, numSamples, std::uint8_t { 0 });
            // keep the delay line filled so toggling on does not produce a stale/blip burst
            openState = false;
            for (int n = 0; n < numSamples; ++n)
            {
                advanceRamp();
                for (int c = 0; c < nCh; ++c)
                {
                    auto* r = ring[(size_t) c].data();
                    r[writePos] = buffer.getSample (c, n);
                    const int readPos = (writePos - delaySamples + maxDelay) % maxDelay;
                    buffer.setSample (c, n, r[readPos] * currentGain);
                }
                writePos = (writePos + 1) % maxDelay;
            }
            return;
        }

        const float closeDb = thresholdDb - closeOffsetDb;
        const float mg = minGain;
        const float quietGain = dbToGain (-18.0f);

        for (int n = 0; n < numSamples; ++n)
        {
            // Filter channels independently before combining energy. Summing audio
            // first would cancel opposite-polarity stereo signals.
            double energy = 0.0;
            for (int c = 0; c < nCh; ++c)
            {
                const double x = buffer.getSample (c, n);
                const double y = scHpf.b0 * x + scZ1[(size_t) c];
                scZ1[(size_t) c] = scHpf.b1 * x - scHpf.a1 * y + scZ2[(size_t) c];
                scZ2[(size_t) c] = scHpf.b2 * x - scHpf.a2 * y;
                energy += y * y;
            }
            energy /= (double) std::max (1, nCh);
            msEnv += envCoeff * (energy - msEnv);
            envDb = 10.0f * std::log10 ((float) msEnv + 1.0e-12f);
            blockDetectorPeakDb = std::max (blockDetectorPeakDb, envDb);

            // --- state machine ---
            if (! openState)
            {
                if (envDb >= thresholdDb)
                {
                    openState = true;
                    holdCounter = 0;
                    startRamp (1.0f, attackSamples);
                }
            }
            else
            {
                if (envDb < closeDb)
                {
                    holdCounter += 1;
                    if (holdCounter >= holdSamples)
                    {
                        openState = false;
                        startRamp (mg, releaseSamples);
                    }
                }
                else
                {
                    holdCounter = 0;
                    if (! rampActive && currentGain < 1.0f)
                        startRamp (1.0f, attackSamples);
                }
            }

            // --- smooth gain ramp ---
            advanceRamp();

            if (closing != nullptr)
                closing[n] = currentGain > quietGain && (openState ? holdCounter > 0 : rampActive);

            // --- delayed audio path ---
            for (int c = 0; c < nCh; ++c)
            {
                auto* r = ring[(size_t) c].data();
                r[writePos] = buffer.getSample (c, n);
                const int readPos = (writePos - delaySamples + maxDelay) % maxDelay;
                buffer.setSample (c, n, r[readPos] * currentGain);
            }
            writePos = (writePos + 1) % maxDelay;
        }
    }

    bool isOpen() const noexcept { return openState; }
    float getCurrentGain() const noexcept { return currentGain; }
    float getEnvelopeDb() const noexcept { return envDb; }
    float getBlockDetectorPeakDb() const noexcept { return blockDetectorPeakDb; }
    State getState() const noexcept
    {
        if (! enabled) return State::bypassed;
        if (openState) return holdCounter > 0 ? State::holding : State::open;
        return rampActive ? State::releasing : State::closed;
    }

private:
    int transitionSamples() const noexcept { return std::max (1, (int) std::round (sr * 0.005)); }

    void advanceRamp() noexcept
    {
        if (! rampActive) return;
        ++rampPos;
        const float t = (float) rampPos / (float) rampLen;
        currentGain = rampStart + (rampTarget - rampStart) * smoothStep (t);
        if (rampPos >= rampLen)
        {
            currentGain = rampTarget;
            rampActive = false;
        }
    }

    void startRamp (float target, int len) noexcept
    {
        if (rampActive && std::abs (rampTarget - target) < 1.0e-6f)
            return;
        rampStart = currentGain;
        rampTarget = target;
        rampLen = std::max (1, len);
        rampPos = 0;
        rampActive = true;
    }

    double sr = 48000.0;
    int chans = 1;
    int maxDelay = 3000;
    std::vector<std::vector<float>> ring;
    int writePos = 0;

    Biquad scHpf;
    std::array<double, 2> scZ1 {}, scZ2 {};
    double msEnv = 0.0, envCoeff = 0.002;
    float envDb = -120.0f;
    float blockDetectorPeakDb = -120.0f;

    float thresholdDb = -40.0f, closeOffsetDb = 4.0f, rangeDb = 40.0f;
    int attackSamples = 720, holdSamples = 5760, releaseSamples = 8640, delaySamples = 960;
    std::atomic<float> minGain { 0.01f };
    bool enabled = true;
    bool configured = false;

    bool openState = false;
    int holdCounter = 0;
    float currentGain = 1.0f;
    bool rampActive = false;
    float rampStart = 1.0f, rampTarget = 1.0f;
    int rampPos = 0, rampLen = 1;
};

//==============================================================================
/**
    STFT spectral subtraction denoiser. Fixed FFT 1024 / hop 256 (75% overlap).
    Latency = 1024 samples. Noise PSD comes from the calibration recording.
*/
class SpectralChannel
{
public:
    static constexpr int fftOrder = 10;
    static constexpr int fftSize = 1 << fftOrder;   // 1024
    static constexpr int hopSize = fftSize / 4;     // 256
    static constexpr int numBins = fftSize / 2 + 1;

    SpectralChannel() : fft (fftOrder) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) fftSize);
        noisePsd.fill (0.0f);
        for (auto& v : pendingPsd) v.store (0.0f);
        pendingVersion.store (0);
        appliedVersion = 0;
        reset();
    }

    void reset()
    {
        history.fill (0.0f);
        ola.fill (0.0f);
        fifo.assign ((size_t) (fftSize * 2), 0.0f);
        fifoWrite = 0; fifoRead = 0; fifoCount = 0;
        histPos = 0; hopCounter = 0; totalIn = 0;
        gainState.fill (1.0f);
        fftData.fill (0.0f);
        profileValid = false;
        for (auto& g : noisePsd) if (g > 0.0f) { profileValid = true; break; }
        adaptiveNoise.fill (0.0f);
        adaptiveFrames = 0;
    }

    void copyStateFrom (const SpectralChannel& other) noexcept
    {
        window = other.window; history = other.history; ola = other.ola;
        if (fifo.size() == other.fifo.size()) std::copy (other.fifo.begin(), other.fifo.end(), fifo.begin());
        fifoWrite = other.fifoWrite; fifoRead = other.fifoRead; fifoCount = other.fifoCount;
        histPos = other.histPos; hopCounter = other.hopCounter; totalIn = other.totalIn;
        gainState = other.gainState; fftData = other.fftData; noisePsd = other.noisePsd;
        adaptiveNoise = other.adaptiveNoise; adaptiveFrames = other.adaptiveFrames;
        profileValid = other.profileValid;
    }

    void setNoiseProfile (const std::array<float, numBins>& psd)
    {
        const std::lock_guard<std::mutex> lock (publishMutex);
        pendingVersion.fetch_add (1);
        for (size_t i = 0; i < psd.size(); ++i) pendingPsd[i].store (psd[i]);
        pendingVersion.fetch_add (1);
    }

    void setParams (bool en, float strength01, int modeIn = 0)
    {
        enabled = en;
        strength = clampf (strength01, 0.0f, 1.0f);
        mode = std::max (0, std::min (3, modeIn));
    }

    int getLatencySamples() const noexcept { return fftSize - 1; }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, int channel)
    {
        const auto version = pendingVersion.load();
        if ((version & 1u) == 0 && version != appliedVersion)
        {
            std::array<float, numBins> snapshot {};
            for (size_t i = 0; i < snapshot.size(); ++i) snapshot[i] = pendingPsd[i].load();
            if (pendingVersion.load() == version)
            {
                noisePsd = snapshot;
                appliedVersion = version;
                adaptiveNoise.fill (0.0f);
                adaptiveFrames = 0;
                profileValid = false;
                for (auto g : noisePsd) if (g > 0.0f) { profileValid = true; break; }
                gainState.fill (1.0f);
            }
        }

        for (int n = 0; n < numSamples; ++n)
        {
            const float mono = buffer.getSample (channel, n);
            history[(size_t) histPos] = mono;
            histPos = (histPos + 1) % fftSize;
            ++totalIn;
            ++hopCounter;

            if (hopCounter >= hopSize)
            {
                hopCounter = 0;
                if (totalIn >= fftSize)
                    processFrame();
            }

            float out = 0.0f;
            if (fifoCount > 0)
            {
                out = fifo[(size_t) fifoRead];
                fifoRead = (fifoRead + 1) % (int) fifo.size();
                --fifoCount;
            }
            buffer.setSample (channel, n, out);
        }
    }

private:
    void processFrame()
    {
        // copy newest fftSize samples in chronological order
        const int start = histPos; // oldest sample index in circular history
        fftData.fill (0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const float w = window[(size_t) i];
            fftData[(size_t) i] = (float) (history[(size_t) ((start + i) % fftSize)] * w);
        }

        fft.performRealOnlyForwardTransform (fftData.data(), true);

        if (! profileValid)
        {
            // Track a conservative noise floor per bin when no recorded profile exists.
            for (int k = 0; k < numBins; ++k)
            {
                const float re = fftData[(size_t) (2 * k)], im = fftData[(size_t) (2 * k + 1)];
                const float power = re * re + im * im;
                auto& floor = adaptiveNoise[(size_t) k];
                if (adaptiveFrames == 0) floor = power;
                else floor += (power - floor) * (power < floor ? .12f : .0008f);
            }
            adaptiveFrames = std::min (adaptiveFrames + 1, 1000000);
        }
        if (enabled && (profileValid || adaptiveFrames > (int) (sr * .5 / hopSize)))
        {
            const float alpha = 1.0f + 2.0f * strength;           // over-subtraction 1..3
            const float floorGain = dbToGain (-(6.0f + 18.0f * strength));
            const float floorSq = floorGain * floorGain;

            std::array<float, numBins> rawGain {};
            for (int k = 0; k < numBins; ++k)
            {
                const float re = fftData[(size_t) (2 * k)];
                const float im = fftData[(size_t) (2 * k + 1)];
                const float pow = re * re + im * im;
                const float hz = (float) k * (float) sr / (float) fftSize;
                float weight = 1.0f;
                if (mode == 1) weight = .65f + .85f / (1.0f + hz / 500.0f);
                if (mode == 2) weight = .65f + .85f * hz / (hz + 1800.0f);
                if (mode == 3) weight = .7f + .7f / (1.0f + std::abs (hz - 1000.0f) / 1200.0f);
                const float noise = (profileValid ? noisePsd[(size_t) k] : adaptiveNoise[(size_t) k] * .55f) * alpha * weight;
                float g2 = 1.0f;
                if (pow > 1.0e-20f)
                    g2 = 1.0f - noise / std::max (pow, 1.0e-20f);
                g2 = std::max (g2, floorSq);
                rawGain[(size_t) k] = std::sqrt (g2);
            }

            // frequency smoothing (3-bin) + temporal smoothing
            for (int k = 0; k < numBins; ++k)
            {
                const float gl = rawGain[(size_t) std::max (0, k - 1)];
                const float gr = rawGain[(size_t) std::min (numBins - 1, k + 1)];
                const float gFreq = 0.25f * gl + 0.5f * rawGain[(size_t) k] + 0.25f * gr;
                const float g = 0.6f * gainState[(size_t) k] + 0.4f * gFreq;
                gainState[(size_t) k] = g;
                fftData[(size_t) (2 * k)] *= g;
                fftData[(size_t) (2 * k + 1)] *= g;
            }
        }

        fft.performRealOnlyInverseTransform (fftData.data());

        // synthesis window + overlap-add. Hann^2 at 75% overlap sums to 1.5.
        const float norm = 1.0f / 1.5f;
        for (int i = 0; i < fftSize; ++i)
            ola[(size_t) i] += fftData[(size_t) i] * window[(size_t) i] * norm;

        for (int i = 0; i < hopSize; ++i)
        {
            fifo[(size_t) fifoWrite] = ola[(size_t) i];
            fifoWrite = (fifoWrite + 1) % (int) fifo.size();
            ++fifoCount;
        }
        // shift OLA left by hop
        std::move (ola.begin() + hopSize, ola.end(), ola.begin());
        std::fill (ola.end() - hopSize, ola.end(), 0.0f);
    }

    juce::dsp::FFT fft;
    double sr = 48000.0;
    std::array<float, fftSize> window {};
    std::array<float, fftSize> history {};
    std::array<float, fftSize> ola {};
    std::vector<float> fifo;
    int fifoWrite = 0, fifoRead = 0, fifoCount = 0;
    int histPos = 0, hopCounter = 0;
    long long totalIn = 0;
    std::array<float, numBins> gainState {};
    std::array<float, 2 * fftSize> fftData {};
    std::array<float, numBins> noisePsd {};
    std::array<float, numBins> adaptiveNoise {};
    int adaptiveFrames = 0;
    std::array<std::atomic<float>, numBins> pendingPsd {};
    std::mutex publishMutex;
    std::atomic<std::uint64_t> pendingVersion { 0 };
    std::uint64_t appliedVersion = 0;
    bool profileValid = false;
    bool enabled = true;
    float strength = 0.5f;
    int mode = 0;
};

/** Independent spectral processing preserves stereo channels and their phase. */
class SpectralDenoiser
{
public:
    static constexpr int fftSize = SpectralChannel::fftSize;
    static constexpr int numBins = SpectralChannel::numBins;
    int getLatencySamples() const noexcept { return fftSize - 1; }
    void prepare (double sr) { for (auto& channel : channels) channel.prepare (sr); }
    void reset() { for (auto& channel : channels) channel.reset(); }
    void copyStateFrom (const SpectralDenoiser& other) noexcept
    { for (size_t i = 0; i < channels.size(); ++i) channels[i].copyStateFrom (other.channels[i]); }
    void setNoiseProfile (const std::array<float, numBins>& psd)
    { for (auto& channel : channels) channel.setNoiseProfile (psd); }
    void setParams (bool enabled, float strength, int mode = 0)
    { for (auto& channel : channels) channel.setParams (enabled, strength, mode); }
    void process (juce::AudioBuffer<float>& buffer, int numSamples)
    {
        for (int c = 0; c < std::min (2, buffer.getNumChannels()); ++c)
            channels[(size_t) c].process (buffer, numSamples, c);
    }
private:
    std::array<SpectralChannel, 2> channels;
};

/** Aligns gate timing with the audio that reaches the compressor. The gate writes
    flags alongside its already delayed audio; only the denoiser's delay remains. */
class GateReleaseLink
{
public:
    void prepare (int maxBlockSize, int maxDelay = SpectralDenoiser::fftSize - 1)
    {
        block.resize ((size_t) std::max (1, maxBlockSize));
        delay.resize ((size_t) std::max (1, maxDelay));
        reset();
    }

    void reset() noexcept
    {
        std::fill (delay.begin(), delay.end(), std::uint8_t { 0 });
        writePosition = 0;
        activeDelay = -1;
        wasActive = false;
    }

    void copyStateFrom (const GateReleaseLink& other) noexcept
    {
        if (delay.size() != other.delay.size()) return;
        std::copy (other.delay.begin(), other.delay.end(), delay.begin());
        writePosition = other.writePosition; activeDelay = other.activeDelay; wasActive = other.wasActive;
    }

    const std::uint8_t* processGate (SpeechGate& gate, juce::AudioBuffer<float>& buffer,
                                     int numSamples, bool active, int downstreamDelay = SpectralDenoiser::fftSize - 1)
    {
        if (! active || (size_t) numSamples > block.size())
        {
            if (wasActive) reset();
            gate.process (buffer, numSamples);
            return nullptr;
        }

        downstreamDelay = std::max (0, std::min (downstreamDelay, (int) delay.size()));
        if (activeDelay != downstreamDelay) { reset(); activeDelay = downstreamDelay; }
        wasActive = true;
        gate.process (buffer, numSamples, block.data());
        if (downstreamDelay == 0) return block.data();
        for (int n = 0; n < numSamples; ++n)
        {
            std::swap (block[(size_t) n], delay[writePosition]);
            if (++writePosition == (size_t) downstreamDelay) writePosition = 0;
        }
        return block.data();
    }

private:
    std::vector<std::uint8_t> delay;
    std::vector<std::uint8_t> block;
    size_t writePosition = 0;
    int activeDelay = -1;
    bool wasActive = false;
};

//==============================================================================
struct ExtraEqBands
{
    std::array<bool, 2> enabled { false, false };
    std::array<float, 2> freq { 850, 10000 }, gain { 0, 0 }, q { 1, .707f };
};

/** Four peaking bands, HPF, and optional mid bell and high shelf. */
class AutoEq
{
public:
    struct Settings
    {
        bool enabled = true;
        float hpfHz = 80.0f;
        std::array<float, 4> freq { 180.0f, 400.0f, 2500.0f, 8000.0f };
        std::array<float, 4> gain { 0.0f, 0.0f, 0.0f, 0.0f };
        std::array<float, 4> q { 1.0f, 1.2f, 1.0f, 0.8f };
        ExtraEqBands extra;
    };

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        chans = std::max (1, std::min (2, numChannels));
        for (auto& c : filters) for (auto& f : c) f.reset();
        last = Settings();
        last.enabled = false;
    }

    void reset()
    {
        for (auto& c : filters) for (auto& f : c) f.reset();
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, const Settings& s)
    {
        const int nCh = std::min (chans, buffer.getNumChannels());
        if (s.enabled)
        {
            if (! last.enabled || s.hpfHz != last.hpfHz)
                for (int c = 0; c < nCh; ++c) filters[(size_t) c][0].setHPF (sr, s.hpfHz);
            for (int b = 0; b < 4; ++b)
            {
                if (! last.enabled || s.freq[(size_t) b] != last.freq[(size_t) b]
                    || s.gain[(size_t) b] != last.gain[(size_t) b] || s.q[(size_t) b] != last.q[(size_t) b])
                    for (int c = 0; c < nCh; ++c)
                        filters[(size_t) c][(size_t) (b + 1)].setPeak (sr, s.freq[(size_t) b], s.gain[(size_t) b], s.q[(size_t) b]);
            }
            for (int b = 0; b < 2; ++b)
            {
                if (! s.extra.enabled[b]) continue;
                if (! last.enabled || ! last.extra.enabled[b] || s.extra.freq[b] != last.extra.freq[b]
                    || s.extra.gain[b] != last.extra.gain[b] || s.extra.q[b] != last.extra.q[b])
                    for (int c = 0; c < nCh; ++c)
                    {
                        auto& f = filters[c][b+5];
                        if (! last.enabled || ! last.extra.enabled[b]) f.reset();
                        if (b == 0) f.setPeak (sr, s.extra.freq[b], s.extra.gain[b], s.extra.q[b]);
                        else f.setHighShelf (sr, s.extra.freq[b], s.extra.gain[b], s.extra.q[b]);
                    }
            }
        }
        last = s;

        if (! s.enabled)
            return;

        for (int c = 0; c < nCh; ++c)
        {
            auto* d = buffer.getWritePointer (c);
            auto& f = filters[(size_t) c];
            for (int n = 0; n < numSamples; ++n)
            {
                float x = d[n];
                x = f[0].process (x);
                x = f[1].process (x);
                x = f[2].process (x);
                x = f[3].process (x);
                x = f[4].process (x);
                if (s.extra.enabled[0]) x = f[5].process (x);
                if (s.extra.enabled[1]) x = f[6].process (x);
                d[n] = x;
            }
        }
    }

private:
    double sr = 48000.0;
    int chans = 1;
    std::array<std::array<Biquad, 7>, 2> filters;
    Settings last;
};

//==============================================================================
class Compressor
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        reset();
    }

    void reset() noexcept { grDb = 0.0f; inputPeakDb = -120.0f; }

    static float targetReductionDb (float over, float slope, float kneeDb, float maxReduction) noexcept
    {
        const float halfKnee = kneeDb * 0.5f;
        if (kneeDb > 0.0f && over > -halfKnee && over < halfKnee)
        {
            const float x = over + halfKnee;
            return std::min (slope * (x * x) / (2.0f * kneeDb), maxReduction);
        }
        return over >= halfKnee ? std::min (slope * over, maxReduction) : 0.0f;
    }

    void setParams (bool en, float thrDb, float ratioIn, float attackMs, float releaseMs,
                    float makeupDb, float kneeDbIn, float maxReductionDb = 120.0f)
    {
        enabled = en;
        thresholdDb = thrDb;
        ratio = std::max (1.0f, ratioIn);
        makeup = makeupDb;
        maxReduction = std::max (0.0f, maxReductionDb);
        kneeDb = std::max (0.0f, kneeDbIn);
        attackCoeff = 1.0f - std::exp (-1.0f / (float) (std::max (0.05, (double) attackMs) * 0.001 * sr));
        const double release = std::max (1.0, (double) releaseMs);
        releaseCoeff = 1.0f - std::exp (-1.0f / (float) (release * 0.001 * sr));
        const double closingRelease = release + std::min (2.0 * release, 300.0);
        closingReleaseCoeff = 1.0f - std::exp (-1.0f / (float) (closingRelease * 0.001 * sr));
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, float* observedPeak = nullptr,
                  const std::uint8_t* gateClosing = nullptr)
    {
        if (! enabled)
        {
            grDb = 0.0f;
            inputPeakDb = -120.0f;
            return;
        }
        const int nCh = buffer.getNumChannels();
        float blockPeak = 0;
        const float slope = 1.0f - 1.0f / ratio;
        const float makeupLin = dbToGain (makeup);

        for (int n = 0; n < numSamples; ++n)
        {
            float peak = 0.0f;
            for (int c = 0; c < nCh; ++c)
                peak = std::max (peak, std::abs (buffer.getSample (c, n)));
            blockPeak = std::max (blockPeak, peak);
            const float levelDb = gainToDb (peak);
            const float targetGr = targetReductionDb (levelDb - thresholdDb, slope, kneeDb, maxReduction);
            const float recovery = gateClosing != nullptr && gateClosing[n] != 0
                ? closingReleaseCoeff : releaseCoeff;
            grDb += (targetGr - grDb) * (targetGr > grDb ? attackCoeff : recovery);

            if (observedPeak) *observedPeak = std::max (*observedPeak, grDb);
            const float g = dbToGain (-grDb) * makeupLin;
            for (int c = 0; c < nCh; ++c)
                buffer.setSample (c, n, buffer.getSample (c, n) * g);
        }
        inputPeakDb = gainToDb (blockPeak);
    }

    float getGainReductionDb() const noexcept { return grDb; }
    float getInputPeakDb() const noexcept { return inputPeakDb; }

private:
    double sr = 48000.0;
    bool enabled = true;
    float thresholdDb = -20.0f, ratio = 3.0f, makeup = 0.0f, kneeDb = 6.0f;
    float attackCoeff = 0.01f, releaseCoeff = 0.001f, closingReleaseCoeff = 0.001f;
    float grDb = 0.0f, maxReduction = 120.0f, inputPeakDb = -120.0f;
};

//==============================================================================
/** Split-band de-esser: dynamic attenuation of the band above deessFreq. */
class DeEsser
{
public:
    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        chans = std::max (1, std::min (2, numChannels));
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) hpf[(size_t) c].reset();
        env = 0.0f; grDb = 0.0f; lastFreq = -1.0f;
    }

    void setParams (bool en, float freqHzIn, float thrDb, float ratioIn, float maxReductionDbIn)
    {
        enabled = en;
        freqHz = freqHzIn;
        thresholdDb = thrDb;
        ratio = std::max (1.0f, ratioIn);
        maxReductionDb = std::max (0.0f, maxReductionDbIn);
        if (freqHz != lastFreq)
        {
            for (int c = 0; c < 2; ++c) hpf[(size_t) c].setHPF (sr, freqHz, 0.7071);
            lastFreq = freqHz;
        }
        attackCoeff = 1.0f - std::exp (-1.0f / (float) (0.001 * sr));   // 1 ms
        releaseCoeff = 1.0f - std::exp (-1.0f / (float) (0.030 * sr));  // 30 ms
        grAttackCoeff = 1.0f - std::exp (-1.0f / (float) (0.003 * sr));
        grReleaseCoeff = 1.0f - std::exp (-1.0f / (float) (0.060 * sr));
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples, float* observedPeak = nullptr)
    {
        if (! enabled)
        {
            grDb = 0.0f; env = 0.0f;
            return;
        }
        const int nCh = std::min (chans, buffer.getNumChannels());
        for (int n = 0; n < numSamples; ++n)
        {
            float hiAbs = 0.0f;
            std::array<float, 2> hi {};
            for (int c = 0; c < nCh; ++c)
            {
                hi[(size_t) c] = hpf[(size_t) c].process (buffer.getSample (c, n));
                hiAbs = std::max (hiAbs, std::abs (hi[(size_t) c]));
            }
            const float coef = hiAbs > env ? attackCoeff : releaseCoeff;
            env += (hiAbs - env) * coef;
            const float envDb = gainToDb (env);
            const float over = envDb - thresholdDb;
            float targetGr = 0.0f;
            if (over > 0.0f) targetGr = std::min (maxReductionDb, over * (1.0f - 1.0f / ratio));
            grDb += (targetGr - grDb) * (targetGr > grDb ? grAttackCoeff : grReleaseCoeff);
            if (observedPeak) *observedPeak = std::max (*observedPeak, grDb);
            const float g = dbToGain (-grDb);
            for (int c = 0; c < nCh; ++c)
            {
                const float x = buffer.getSample (c, n);
                buffer.setSample (c, n, (x - hi[(size_t) c]) + hi[(size_t) c] * g);
            }
        }
    }

    float getGainReductionDb() const noexcept { return grDb; }

private:
    double sr = 48000.0;
    int chans = 1;
    std::array<Biquad, 2> hpf;
    float lastFreq = -1.0f;
    bool enabled = true;
    float freqHz = 6500.0f, thresholdDb = -30.0f, ratio = 4.0f, maxReductionDb = 8.0f;
    float env = 0.0f, grDb = 0.0f;
    float attackCoeff = 0.02f, releaseCoeff = 0.0007f;
    float grAttackCoeff = 0.007f, grReleaseCoeff = 0.00035f;
};

//==============================================================================
/** Short, damped room ambience for speech. */
class RoomReverb
{
public:
    static constexpr double tailSeconds = 2.0;

    void prepare (double sampleRate)
    {
        reverb.setParameters (makeParameters (25.0f, 0.0f));
        reverb.setSampleRate (sampleRate);
        reset();
    }

    void reset() noexcept
    {
        reverb.reset();
        active = false;
    }

    void process (juce::AudioBuffer<float>& buffer, int numSamples,
                  bool enabled, float size, float mix) noexcept
    {
        if (! enabled || mix <= 0.0f)
        {
            if (active) reset();
            return;
        }

        active = true;
        reverb.setParameters (makeParameters (size, mix * 0.01f));
        if (buffer.getNumChannels() == 1)
            reverb.processMono (buffer.getWritePointer (0), numSamples);
        else
            reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
    }

private:
    static juce::Reverb::Parameters makeParameters (float size, float wet) noexcept
    {
        juce::Reverb::Parameters params;
        params.roomSize = 0.05f + 0.004f * size;
        params.damping = 0.85f;
        params.width = 0.35f;
        // JUCE scales the dry and wet gains internally by two and three respectively.
        params.dryLevel = (1.0f - wet) * 0.5f;
        params.wetLevel = wet / 3.0f;
        return params;
    }

    juce::Reverb reverb;
    bool active = false;
};

/** Lookahead brickwall-ish limiter, 5 ms latency, soft attack + safety clamp. */
class Limiter
{
public:
    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        chans = std::max (1, std::min (2, numChannels));
        lookahead = std::max (8, (int) std::round (sr * 0.005));
        attackCoeff = 1.0f - std::exp (-1.0f / (float) (lookahead / 5)); // ~99% in lookahead time
        releaseCoeff = 1.0f - std::exp (-1.0f / (float) (0.060 * sr));
        ring.assign ((size_t) chans, std::vector<float> ((size_t) lookahead + 2, 0.0f));
        reset();
    }

    void reset() noexcept
    {
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
        writePos = 0; grDb = 0.0f;
    }

    void setParams (bool en, float ceilingDb)
    {
        enabled = en;
        ceiling = dbToGain (std::min (-0.01f, ceilingDb));
    }

    // Both limiters are prepared with identical layouts before this is called.
    void copyStateFrom (const Limiter& other) noexcept
    {
        if (ring.size() != other.ring.size()) return;
        for (size_t c = 0; c < ring.size(); ++c)
        {
            if (ring[c].size() != other.ring[c].size()) return;
            std::copy (other.ring[c].begin(), other.ring[c].end(), ring[c].begin());
        }
        writePos = other.writePos;
        grDb = other.grDb;
    }

    int getLatencySamples() const noexcept { return lookahead; }

    void process (juce::AudioBuffer<float>& buffer, int numSamples)
    {
        const int nCh = std::min (chans, buffer.getNumChannels());
        const int ringSize = (int) ring[0].size();
        if (! enabled)
        {
            grDb = 0.0f;
            for (int n = 0; n < numSamples; ++n)
            {
                for (int c = 0; c < nCh; ++c)
                {
                    auto* r = ring[(size_t) c].data();
                    r[writePos] = buffer.getSample (c, n);
                    const int readPos = (writePos - lookahead + ringSize) % ringSize;
                    buffer.setSample (c, n, r[readPos]);
                }
                writePos = (writePos + 1) % ringSize;
            }
            return;
        }

        for (int n = 0; n < numSamples; ++n)
        {
            float peak = 0.0f;
            for (int c = 0; c < nCh; ++c) peak = std::max (peak, std::abs (buffer.getSample (c, n)));
            const float peakDb = gainToDb (peak);
            const float ceilDb = gainToDb (ceiling);
            const float targetGr = std::max (0.0f, peakDb - ceilDb);
            const float coef = targetGr > grDb ? attackCoeff : releaseCoeff;
            grDb += (targetGr - grDb) * coef;

            const float g = dbToGain (-grDb);
            for (int c = 0; c < nCh; ++c)
            {
                auto* r = ring[(size_t) c].data();
                r[writePos] = buffer.getSample (c, n);
                const int readPos = (writePos - lookahead + ringSize) % ringSize;
                float y = r[readPos] * g;
                y = clampf (y, -ceiling, ceiling); // safety clamp for the residual overshoot
                buffer.setSample (c, n, y);
            }
            writePos = (writePos + 1) % ringSize;
        }
    }

    float getGainReductionDb() const noexcept { return grDb; }

private:
    double sr = 48000.0;
    int chans = 1, lookahead = 240;
    std::vector<std::vector<float>> ring;
    int writePos = 0;
    bool enabled = true;
    float ceiling = 0.89f;
    float attackCoeff = 0.1f, releaseCoeff = 0.0003f;
    float grDb = 0.0f;
};

} // namespace turdpolish

