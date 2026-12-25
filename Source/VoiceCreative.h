#pragma once
#include "Dsp.h"

namespace turdpolish
{
/** Monophonic pitch correction using normalized autocorrelation and a two-head delay shifter.
    Enabled processing has a fixed 40 ms nominal delay. */
class PitchCorrector
{
public:
    static int latency (double sr) noexcept { return std::max (1, (int) std::round (sr * .040)); }

    void prepare (double rate)
    {
        sr = std::max (8000.0, rate);
        delay = latency (sr);
        grain = std::max (8, (int) std::round (sr * .030));
        down = std::max (1, (int) std::round (sr / 12000.0));
        analysisRate = sr / down;
        for (auto& ch : history) ch.assign ((size_t) (delay + grain + 8), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        for (auto& ch : history) std::fill (ch.begin(), ch.end(), 0.0f);
        analysis.fill (0); write = analysisWrite = count = downCount = sinceAnalysis = 0;
        phase = 0; ratio = 1; shiftMix = 0; wanted = 1;
    }

    void copyStateFrom (const PitchCorrector& other) noexcept
    {
        for (size_t c = 0; c < history.size(); ++c)
            if (history[c].size() == other.history[c].size())
                std::copy (other.history[c].begin(), other.history[c].end(), history[c].begin());
        analysis = other.analysis;
        write = other.write; analysisWrite = other.analysisWrite; count = other.count;
        downCount = other.downCount; phase = other.phase; ratio = other.ratio;
        shiftMix = other.shiftMix; wanted = other.wanted; wasEnabled = other.wasEnabled;
    }

    void process (juce::AudioBuffer<float>& b, int samples, bool enabled, float strength, int key, int scale)
    {
        if (! enabled) { if (wasEnabled) reset(); wasEnabled = false; return; }
        if (! wasEnabled) reset();
        wasEnabled = true;
        const int length = (int) history[0].size();
        if (length == 0) return;
        const int channels = std::min (2, b.getNumChannels());
        const float slew = (float) (1.0 - std::exp (-1.0 / (sr * .030)));
        const int interval = std::max (1, (int) (sr * .030 / down));
        for (int n = 0; n < samples; ++n)
        {
            float mono = 0;
            for (int c = 0; c < channels; ++c)
            {
                const float x = b.getSample (c, n);
                history[(size_t) c][(size_t) write] = x;
                mono += x / (float) std::max (1, channels);
            }
            if (++downCount >= down)
            {
                downCount = 0;
                analysis[(size_t) analysisWrite] = mono;
                analysisWrite = (analysisWrite + 1) % (int) analysis.size();
                if (count < (int) analysis.size()) ++count;
                if (++sinceAnalysis >= interval)
                {
                    sinceAnalysis = 0;
                    const float hz = detect();
                    wanted = hz > 0 ? correction (hz, strength, key, scale) : 1.0f;
                }
            }
            ratio += slew * (wanted - ratio);
            const float mixTarget = clampf (std::abs (ratio - 1.0f) * 35.0f, 0, 1);
            shiftMix += slew * (mixTarget - shiftMix);
            phase += (1.0f - ratio) / (float) grain;
            phase -= std::floor (phase);
            const float phase2 = phase < .5f ? phase + .5f : phase - .5f;
            const float w = .5f - .5f * std::cos (2.0f * juce::MathConstants<float>::pi * phase);
            auto tap = [&] (int c, float distance)
            {
                const int d = (int) distance;
                const float f = distance - (float) d;
                const int a = (write - d + length) % length;
                const int z = (a - 1 + length) % length;
                return history[(size_t) c][(size_t) a] * (1 - f) + history[(size_t) c][(size_t) z] * f;
            };
            for (int c = 0; c < channels; ++c)
            {
                const float dry = tap (c, (float) delay);
                const float shifted = w * tap (c, (float) (delay - grain / 2) + phase * grain)
                                    + (1 - w) * tap (c, (float) (delay - grain / 2) + phase2 * grain);
                b.setSample (c, n, dry + shiftMix * (shifted - dry));
            }
            if (++write == length) write = 0;
        }
    }

    static float correction (float hz, float strength, int key, int scale) noexcept
    {
        if (hz <= 0 || ! std::isfinite (hz)) return 1;
        const float midi = 69.0f + 12.0f * std::log2 (hz / 440.0f);
        constexpr std::array<int, 7> major { 0, 2, 4, 5, 7, 9, 11 };
        constexpr std::array<int, 7> minor { 0, 2, 3, 5, 7, 8, 10 };
        int best = (int) std::round (midi);
        if (scale != 0)
        {
            float dist = 100;
            for (int note = (int) std::floor (midi) - 6; note <= (int) std::ceil (midi) + 6; ++note)
                for (int degree : (scale == 1 ? major : minor))
                    if (((note - key) % 12 + 12) % 12 == degree && std::abs (midi - note) < dist)
                    { best = note; dist = std::abs (midi - note); }
        }
        const float semitones = clampf ((float) best - midi, -2, 2) * clampf (strength, 0, 1);
        return std::pow (2.0f, semitones / 12.0f);
    }

private:
    float detect() const noexcept
    {
        constexpr int window = 384;
        if (count < window + 180) return 0;
        const int size = (int) analysis.size();
        const int lo = std::max (2, (int) (analysisRate / 1000));
        const int hi = std::min (180, (int) (analysisRate / 70));
        std::array<float, 181> corr {};
        float maxCorr = 0;
        for (int lag = lo; lag <= hi; ++lag)
        {
            double xy = 0, xx = 0, yy = 0;
            for (int i = 0; i < window; ++i)
            {
                const float x = analysis[(size_t) ((analysisWrite - 1 - i + size) % size)];
                const float y = analysis[(size_t) ((analysisWrite - 1 - i - lag + size) % size)];
                xy += x * y; xx += x * x; yy += y * y;
            }
            corr[(size_t) lag] = (float) (xy / std::sqrt (std::max (1e-16, xx * yy)));
            maxCorr = std::max (maxCorr, corr[(size_t) lag]);
        }
        if (maxCorr < .75f) return 0;
        for (int lag = lo + 1; lag < hi; ++lag)
            if (corr[(size_t) lag] >= .92f * maxCorr && corr[(size_t) lag] >= corr[(size_t) lag - 1]
                && corr[(size_t) lag] >= corr[(size_t) lag + 1])
            {
                const float a = corr[(size_t) lag - 1], v = corr[(size_t) lag], z = corr[(size_t) lag + 1];
                const float denom = a - 2 * v + z;
                const float delta = std::abs (denom) > 1e-6f ? clampf (.5f * (a - z) / denom, -.5f, .5f) : 0;
                return (float) (analysisRate / (lag + delta));
            }
        return 0;
    }

    double sr = 48000, analysisRate = 12000;
    int delay = 1920, grain = 1440, down = 4, write = 0, analysisWrite = 0;
    int count = 0, downCount = 0, sinceAnalysis = 0;
    float phase = 0, ratio = 1, wanted = 1, shiftMix = 0;
    bool wasEnabled = false;
    std::array<std::vector<float>, 2> history;
    std::array<float, 1024> analysis {};
};

/** Character effects with a bounded wet blend. */
class VoiceFx
{
public:
    void prepare (double rate)
    {
        sr = std::max (8000.0, rate);
        echo.assign ((size_t) std::ceil (sr * .09) + 2, {});
        lp = (float) (1 - std::exp (-2 * juce::MathConstants<double>::pi * 1800 / sr));
        hp = (float) (1 - std::exp (-2 * juce::MathConstants<double>::pi * 300 / sr));
        radioLp = (float) (1 - std::exp (-2 * juce::MathConstants<double>::pi * 3400 / sr));
        radioHp = (float) (1 - std::exp (-2 * juce::MathConstants<double>::pi * 350 / sr));
        reset();
    }
    void reset() noexcept { low = bass = radioLow = radioBass = {}; pos = 0; phase = 0; }
    void copyStateFrom (const VoiceFx& other) noexcept
    {
        if (echo.size() == other.echo.size()) std::copy (other.echo.begin(), other.echo.end(), echo.begin());
        low = other.low; bass = other.bass; radioLow = other.radioLow; radioBass = other.radioBass;
        pos = other.pos; phase = other.phase;
    }
    void process (juce::AudioBuffer<float>& b, int samples, int mode, float amount)
    {
        if (mode == 0 || amount <= 0 || echo.empty()) return;
        const int length = (int) echo.size();
        for (int n = 0; n < samples; ++n)
        {
            const float osc = (float) std::sin (phase);
            phase += 2 * juce::MathConstants<double>::pi * (mode == 3 ? 70.0 : 43.0) / sr;
            if (phase >= 2 * juce::MathConstants<double>::pi) phase -= 2 * juce::MathConstants<double>::pi;
            for (int c = 0; c < std::min (2, b.getNumChannels()); ++c)
            {
                const auto ch = (size_t) c;
                const float x = b.getSample (c, n);
                low[ch] += lp * (x - low[ch]); bass[ch] += hp * (x - bass[ch]);
                float wet = x;
                if (mode == 1)
                {
                    radioLow[ch] += radioLp * (x - radioLow[ch]);
                    radioBass[ch] += radioHp * (radioLow[ch] - radioBass[ch]);
                    wet = .8f * std::tanh (3.2f * (radioLow[ch] - radioBass[ch]));
                }
                if (mode == 2) wet = low[ch] - bass[ch];
                if (mode == 3) wet = x * (.25f + .75f * osc);
                if (mode == 4)
                {
                    const auto& delayed = echo[(size_t) ((pos - (int) (sr * .085) + length) % length)];
                    wet = std::tanh (1.4f * (x + .25f * bass[ch])) * .75f + .28f * delayed[ch];
                }
                echo[(size_t) pos][ch] = x;
                b.setSample (c, n, x + clampf (amount, 0, 1) * (wet - x));
            }
            if (++pos == length) pos = 0;
        }
    }
private:
    double sr = 48000, phase = 0;
    float lp = 0, hp = 0, radioLp = 0, radioHp = 0;
    int pos = 0;
    std::array<float, 2> low {}, bass {}, radioLow {}, radioBass {};
    std::vector<std::array<float, 2>> echo;
};
} // namespace turdpolish
