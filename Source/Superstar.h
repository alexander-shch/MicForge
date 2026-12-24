#pragma once

#include "Dsp.h"

namespace turdpolish
{
/** Fixed vocal colour, short modulated doubling and a voice-ducked echo. */
class Superstar
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        echoSamples = (int) std::round (0.23 * sr);
        history.assign ((size_t) echoSamples + 2, {});
        toneCoeff = coefficient (0.00006);
        attack = coefficient (0.008);
        release = coefficient (0.19);
        blend.reset (sr, 0.035);
        reset();
    }

    void process (juce::AudioBuffer<float>& audio, int samples, float wet)
    {
        const int channels = std::min (2, audio.getNumChannels());
        const int length = (int) history.size();
        if (length == 0 || channels == 0) return;

        blend.setTargetValue (wet);
        if (wet == 0.0f && ! blend.isSmoothing())
        {
            if (filled != 0) reset();
            return;
        }

        for (int n = 0; n < samples; ++n)
        {
            std::array<float, 2> dry { audio.getSample (0, n), audio.getSample (0, n) };
            if (channels == 2) dry[1] = audio.getSample (1, n);

            const float peak = std::max (std::abs (dry[0]), std::abs (dry[1]));
            envelope += (peak > envelope ? attack : release) * (peak - envelope);
            const float duck = 1.0f / (1.0f + 32.0f * envelope);
            const float mod = (float) std::sin (phase);
            phase += 2.0 * juce::MathConstants<double>::pi * 0.8 / sr;
            if (phase >= 2.0 * juce::MathConstants<double>::pi)
                phase -= 2.0 * juce::MathConstants<double>::pi;
            const float mix = blend.getNextValue();

            for (int c = 0; c < channels; ++c)
            {
                const auto ch = (size_t) c;
                const float voice = dry[ch];
                tone[ch] += toneCoeff * (voice - tone[ch]);
                const float round = 0.78f * voice + 0.22f * tone[ch];
                const float coloured = 0.65f * round + 0.35f * (std::tanh (1.8f * round) / 1.45f);
                const float first = tap (ch, (0.019f + 0.0025f * mod) * (float) sr);
                const float second = tap (ch, (0.031f - 0.0020f * mod) * (float) sr);
                const float doubled = c == 0 && channels == 2 ? 0.16f * first + 0.06f * second
                                    : c == 1 ? 0.06f * first + 0.16f * second
                                             : 0.11f * (first + second);
                const float echo = tap (ch, (float) echoSamples, true);
                echoTone[ch] += toneCoeff * (echo - echoTone[ch]);
                const float processed = juce::jlimit (-0.98f, 0.98f,
                    0.86f * coloured + doubled + 0.24f * duck * echoTone[ch]);
                audio.setSample (c, n, voice + mix * (processed - voice));
                history[(size_t) write].voice[ch] = coloured;
                history[(size_t) write].echo[ch] = coloured + 0.24f * echoTone[ch];
            }

            if (++write == length) write = 0;
            if (filled < length) ++filled;
        }
    }

private:
    struct Frame { std::array<float, 2> voice {}, echo {}; };

    float coefficient (double seconds) const noexcept
    {
        return (float) (1.0 - std::exp (-1.0 / (sr * seconds)));
    }

    float tap (size_t channel, float delay, bool echo = false) const noexcept
    {
        const int offset = (int) delay;
        const auto read = [&] (int distance)
        {
            if (distance > filled) return 0.0f;
            const auto& frame = history[(size_t) ((write - distance + (int) history.size()) % (int) history.size())];
            return echo ? frame.echo[channel] : frame.voice[channel];
        };
        const float a = read (offset);
        return a + (delay - (float) offset) * (read (offset + 1) - a);
    }

    void reset() noexcept
    {
        write = filled = 0;
        envelope = 0.0f;
        tone = echoTone = {};
        phase = 0.0;
        blend.setCurrentAndTargetValue (0.0f);
    }

    std::vector<Frame> history;
    std::array<float, 2> tone {}, echoTone {};
    juce::SmoothedValue<float> blend;
    double sr = 48000.0, phase = 0.0;
    float toneCoeff = 0.0f, attack = 0.0f, release = 0.0f, envelope = 0.0f;
    int echoSamples = 0, write = 0, filled = 0;
};
}
