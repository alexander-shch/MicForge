#pragma once
#include "Dsp.h"

namespace turdpolish
{
/** K-weighted, gated loudness and a four-times oversampled peak estimate. */
class LoudnessMeter
{
public:
    void prepare (double rate)
    {
        sr = std::max (8000.0, rate);
        window.assign ((size_t) std::round (sr * .4), 0.0f);
        hop = std::max (1, (int) std::round (sr * .1));
        for (auto& f : shelf) f.setHighShelf (sr, 1681.97, 3.9998, .707);
        for (auto& f : highpass) f.setHPF (sr, 38.135, .5003);
        for (int phase = 1; phase < 4; ++phase)
        {
            double kernelSum = 0;
            for (int k = 0; k < taps; ++k)
            {
                const double x = k - (taps / 2 - 1) + phase * .25;
                const double sinc = std::abs (x) < 1e-9 ? 1 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
                const double win = .5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * k / (taps - 1));
                kernel[(size_t) (phase - 1)][(size_t) k] = (float) (sinc * win);
                kernelSum += sinc * win;
            }
            for (auto& v : kernel[(size_t) (phase - 1)]) v /= (float) kernelSum;
        }
        reset();
    }

    void requestReset() noexcept { resetRequested.store (true); }
    float integrated() const noexcept { return integratedDb.load(); }
    float momentary() const noexcept { return momentaryDb.load(); }
    float truePeak() const noexcept { return peakDb.load(); }

    void process (const juce::AudioBuffer<float>& b, int samples) noexcept
    {
        if (resetRequested.exchange (false)) reset();
        if (window.empty()) return;
        const int channels = std::min (2, b.getNumChannels());
        for (int n = 0; n < samples; ++n)
        {
            float energy = 0;
            for (int c = 0; c < channels; ++c)
            {
                const auto ch = (size_t) c;
                const float x = b.getSample (c, n);
                const float y = highpass[ch].process (shelf[ch].process (x));
                energy += y * y;
                peak = std::max (peak, std::abs (x));
                auto& h = peakHistory[ch];
                h[(size_t) peakPos] = x;
                for (int phase = 0; phase < 3; ++phase)
                {
                    float interp = 0;
                    for (int k = 0; k < taps; ++k)
                        interp += kernel[(size_t) phase][(size_t) k] * h[(size_t) ((peakPos - k + taps) % taps)];
                    peak = std::max (peak, std::abs (interp));
                }
            }
            if (++peakPos == taps) peakPos = 0;
            sum += energy - window[pos];
            window[pos] = energy;
            if (++pos == window.size()) pos = 0;
            if (filled < window.size()) ++filled;
            if (++sinceHop >= hop)
            {
                sinceHop = 0;
                if (filled == window.size()) updateLoudness();
            }
        }
        peakDb.store (gainToDb (peak));
    }

private:
    static constexpr int taps = 16, bins = 801;
    static float toLufs (double energy) noexcept
    { return energy > 1e-12 ? (float) (-.691 + 10 * std::log10 (energy)) : -120.0f; }

    void reset() noexcept
    {
        std::fill (window.begin(), window.end(), 0.0f);
        for (auto& f : shelf) f.reset();
        for (auto& f : highpass) f.reset();
        peakHistory = {}; counts = {}; energies = {};
        pos = filled = 0; peakPos = sinceHop = 0; sum = 0; peak = 0;
        integratedDb.store (-120); momentaryDb.store (-120); peakDb.store (-120);
    }

    void updateLoudness() noexcept
    {
        const double e = std::max (0.0, sum / (double) window.size());
        const float l = toLufs (e);
        momentaryDb.store (l);
        if (l >= -70)
        {
            const int bin = std::max (0, std::min (bins - 1, (int) ((l + 70) * 10)));
            counts[(size_t) bin] += 1;
            energies[(size_t) bin] += e;
        }
        double total = 0, count = 0;
        for (int i = 0; i < bins; ++i) { total += energies[(size_t) i]; count += counts[(size_t) i]; }
        if (count == 0) return;
        const float gate = std::max (-70.0f, toLufs (total / count) - 10.0f);
        total = count = 0;
        const int first = std::max (0, (int) ((gate + 70) * 10));
        for (int i = first; i < bins; ++i) { total += energies[(size_t) i]; count += counts[(size_t) i]; }
        if (count > 0) integratedDb.store (toLufs (total / count));
    }

    double sr = 48000, sum = 0;
    int hop = 4800, sinceHop = 0, peakPos = 0;
    size_t pos = 0, filled = 0;
    float peak = 0;
    std::vector<float> window;
    std::array<Biquad, 2> shelf, highpass;
    std::array<std::array<float, taps>, 2> peakHistory {};
    std::array<std::array<float, taps>, 3> kernel {};
    std::array<double, bins> counts {}, energies {};
    std::atomic<float> integratedDb { -120 }, momentaryDb { -120 }, peakDb { -120 };
    std::atomic<bool> resetRequested { false };
};

/** Thirty seconds of input activity in quarter-second bins. */
class ActivityHistory
{
public:
    static constexpr int size = 120;
    void prepare (double rate) noexcept
    {
        binSamples = std::max (1, (int) std::round (rate * .25));
        for (auto& v : bins) v.store (0);
        write.store (0); accumulated = 0; peak = 0; power = 0;
    }

    void process (const juce::AudioBuffer<float>& b, int samples, float threshold) noexcept
    {
        for (int n = 0; n < samples; ++n)
        {
            float x = 0;
            for (int c = 0; c < std::min (2, b.getNumChannels()); ++c) x = std::max (x, std::abs (b.getSample (c, n)));
            peak = std::max (peak, x); power += (double) x * x;
            if (++accumulated == binSamples)
            {
                const float rms = gainToDb ((float) std::sqrt (power / binSamples));
                // 0 is quiet, 1 is active, 2 is clipping.
                bins[(size_t) write.load()] .store (peak >= .985f ? 2 : rms >= threshold ? 1 : 0);
                write.store ((write.load() + 1) % size);
                accumulated = 0; peak = 0; power = 0;
            }
        }
    }

    std::array<int, size> snapshot() const noexcept
    {
        std::array<int, size> out {};
        const int start = write.load();
        for (int i = 0; i < size; ++i) out[(size_t) i] = bins[(size_t) ((start + i) % size)].load();
        return out;
    }
private:
    std::array<std::atomic<int>, size> bins {};
    std::atomic<int> write { 0 };
    int binSamples = 12000, accumulated = 0;
    float peak = 0;
    double power = 0;
};
} // namespace turdpolish
