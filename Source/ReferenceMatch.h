#pragma once
#include "Dsp.h"
#include <numeric>
#include <complex>


namespace turdpolish
{
struct ReferenceSettings
{
    std::array<float, 4> freq {}, q {}, gain {};
    float threshold = -20, ratio = 2, attack = 10, release = 120, makeup = 0;
    float deessThreshold = -28, deessReduction = 3;
    float beforeError = 0, afterError = 0;
    std::array<float, 20> sourceShape {}, targetShape {}, fittedShape {};
    bool hasPlot = false;
    float outputLufs = -120, targetLufs = -120, outputCrest = 0, targetCrest = 0;
    float peakCompReduction = 0, peakDeessReduction = 0;
};

// Atomic snapshot publication. The audio thread never locks or allocates.
class ReferenceSnapshot
{
public:
    unsigned long long getVersion() const noexcept { return version.load(); }
    void publish (const ReferenceSettings* r)
    {
        const std::lock_guard<std::mutex> lock (writer);
        version.fetch_add (1);
        valid.store (r != nullptr);
        if (r != nullptr)
        {
            int n = 0;
            for (float v : r->freq) values[n++].store (v);
            for (float v : r->q) values[n++].store (v);
            for (float v : r->gain) values[n++].store (v);
            for (float v : { r->threshold, r->ratio, r->attack, r->release, r->makeup,
                             r->deessThreshold, r->deessReduction }) values[n++].store (v);
        }
        version.fetch_add (1);
    }
    bool read (ReferenceSettings& r) const noexcept
    {
        const auto v = version.load();
        if ((v & 1u) || ! valid.load()) return false;
        int n = 0;
        for (auto& x : r.freq) x = values[n++].load();
        for (auto& x : r.q) x = values[n++].load();
        for (auto& x : r.gain) x = values[n++].load();
        r.threshold = values[n++].load(); r.ratio = values[n++].load();
        r.attack = values[n++].load(); r.release = values[n++].load(); r.makeup = values[n++].load();
        r.deessThreshold = values[n++].load(); r.deessReduction = values[n++].load();
        return version.load() == v;
    }
private:
    mutable std::mutex writer;
    std::atomic<unsigned long long> version { 0 };
    std::atomic<bool> valid { false };
    std::array<std::atomic<float>, 19> values {};
};

namespace referenceProfile
{
inline juce::String toJson (const ReferenceSettings& r)
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty ("version", 1);
    auto array = [] (const std::array<float, 4>& values)
    {
        juce::Array<juce::var> a;
        for (float v : values) a.add (v);
        return juce::var (a);
    };
    obj->setProperty ("frequency", array (r.freq));
    obj->setProperty ("q", array (r.q));
    obj->setProperty ("gain", array (r.gain));
    obj->setProperty ("threshold", r.threshold);
    obj->setProperty ("ratio", r.ratio);
    obj->setProperty ("attack", r.attack);
    obj->setProperty ("release", r.release);
    obj->setProperty ("makeup", r.makeup);
    obj->setProperty ("deessThreshold", r.deessThreshold);
    obj->setProperty ("deessReduction", r.deessReduction);
    return juce::JSON::toString (juce::var (obj.release()));
}

inline bool fromJson (const juce::String& json, ReferenceSettings& r, juce::String& warning)
{
    const auto parsed = juce::JSON::parse (json);
    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr) { warning = "Invalid reference profile JSON"; return false; }
    const auto version = obj->getProperty ("version");
    if (! version.isInt() || (int) version != 1) { warning = "Unsupported reference profile version"; return false; }
    ReferenceSettings result;
    result.freq = { 180, 450, 2800, 8000 };
    result.q = { 1, 1.2f, 1, .8f };
    bool corrected = false;
    auto read = [&] (const juce::var& v, float fallback, float lo, float hi)
    {
        if (! (v.isDouble() || v.isInt() || v.isInt64()) || ! std::isfinite ((double) v))
        { corrected = true; return fallback; }
        float f = (float) (double) v;
        if (! std::isfinite (f)) { corrected = true; return fallback; }
        float clamped = clampf (f, lo, hi);
        if (clamped != f) corrected = true;
        return clamped;
    };
    constexpr float lo[] { 60,250,1000,4000 }, hi[] { 350,1500,6000,16000 };
    auto readArray = [&] (const char* key, std::array<float,4>& dst, int kind)
    {
        const auto v = obj->getProperty (key);
        auto* a = v.getArray();
        for (int i = 0; i < 4; ++i)
            dst[i] = read (a != nullptr && i < a->size() ? (*a)[i] : juce::var(), dst[i],
                           kind == 0 ? lo[i] : kind == 1 ? .3f : -12.0f,
                           kind == 0 ? hi[i] : kind == 1 ? 5.0f : 12.0f);
    };
    readArray ("frequency", result.freq, 0); readArray ("q", result.q, 1); readArray ("gain", result.gain, 2);
    auto scalar = [&] (const char* key, float def, float loV, float hiV)
    { return read (obj->getProperty (key), def, loV, hiV); };
    result.threshold = scalar ("threshold", -20, -60, 0);
    result.ratio = scalar ("ratio", 2, 1, 4);
    result.attack = scalar ("attack", 10, .5f, 100);
    result.release = scalar ("release", 120, 10, 1000);
    result.makeup = scalar ("makeup", 0, 0, 6);
    result.deessThreshold = scalar ("deessThreshold", -28, -60, -5);
    result.deessReduction = scalar ("deessReduction", 3, 0, 5);
    r = result;
    warning = corrected ? "Missing or invalid values were replaced or clamped" : juce::String();
    return true;
}
}

namespace reference
{
constexpr int bands = 20;
constexpr std::array<float, bands> centres { 125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000 };
struct Metrics
{
    std::array<float, bands> shape {};
    float rms = -30, crest = 12, spread = 10, sib = -15;
};

inline Metrics dynamics (const std::vector<float>& x, double sr);

struct Quality
{
    bool valid = false;
    bool lowConfidence = false;
    juce::String message;
};

inline Quality checkAudio (const std::vector<float>& x, double sr)
{
    Quality q;
    if (! std::isfinite (sr) || sr < 24000 || x.size() < (size_t) sr)
    { q.message = "Audio must contain at least one second at 24 kHz or higher"; return q; }
    double sum = 0, sq = 0;
    int clipped = 0;
    for (float v : x)
    {
        if (! std::isfinite (v)) { q.message = "Audio contains NaN or infinity"; return q; }
        sum += v; sq += (double) v * v;
        if (std::abs (v) >= .999f) ++clipped;
    }
    const double rms = std::sqrt (sq / x.size()), dc = std::abs (sum / x.size());
    if (rms < .0003) { q.message = "Audio is too quiet for matching"; return q; }
    if (dc > .02 && dc > rms * .1) { q.message = "Audio has excessive DC offset"; return q; }
    if ((double) clipped / x.size() > .001) { q.message = "Audio is clipped; use an unclipped recording"; return q; }
    std::vector<float> levels;
    const size_t frame = (size_t) (sr * .05);
    for (size_t pos = 0; pos + frame <= x.size(); pos += frame)
    {
        double e = 0;
        for (size_t i = 0; i < frame; ++i) e += (double) x[pos+i] * x[pos+i];
        levels.push_back ((float) (10 * std::log10 (e / frame + 1e-12)));
    }
    std::sort (levels.begin(), levels.end());
    const float range = levels[(size_t) (.9 * (levels.size()-1))] - levels[(size_t) (.1 * (levels.size()-1))];
    q.valid = true;
    const float noiseContrast = levels[levels.size()/2] - levels[levels.size()/10];
    const bool steadyBed = levels[levels.size()/10] > -45 && noiseContrast < 10;
    const auto dynamicsInfo = dynamics (x, sr);
    const bool compressed = dynamicsInfo.rms > -45 && dynamicsInfo.crest < 7;
    if (range < 8 || steadyBed || compressed || clipped > 0)
    {
        q.lowConfidence = true;
        q.message = "Low confidence: steady background, music, compression or clipping may affect the match";
    }
    return q;
}

// Gated mono BS.1770 loudness estimate, used only in offline analysis.
inline float loudness (const std::vector<float>& x, double sr)
{
    const int block = (int) (sr * .4), hop = (int) (sr * .1);
    if (block <= 0 || hop <= 0 || x.size() < (size_t) block) return -120;
    auto shelf = juce::dsp::IIR::Coefficients<float>::makeHighShelf (sr, 1681.97f, .7072f, dbToGain (4.0f));
    auto hp = juce::dsp::IIR::Coefficients<float>::makeHighPass (sr, 38.14f, .5003f);
    juce::dsp::IIR::Filter<float> a, b;
    a.coefficients = shelf; b.coefficients = hp;
    std::vector<double> prefix (x.size()+1, 0);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double v = b.processSample (a.processSample (x[i]));
        prefix[i+1] = prefix[i] + v*v;
    }
    std::vector<double> energies;
    double sum = 0;
    for (size_t i = 0; i + block <= x.size(); i += hop)
    {
        double e = (prefix[i+block] - prefix[i]) / block;
        if (-.691 + 10 * std::log10 (e + 1e-15) >= -70) { energies.push_back (e); sum += e; }
    }
    if (energies.empty()) return -120;
    double gate = sum / energies.size() * .1;
    sum = 0; int count = 0;
    for (double e : energies) if (e >= gate) { sum += e; ++count; }
    return count ? (float) (-.691 + 10 * std::log10 (sum / count + 1e-15)) : -120;
}

inline Metrics measure (const std::vector<float>& x, double sr)
{
    Metrics m;
    constexpr int N = 2048;
    if (x.size() < N || sr < 24000) return m;
    juce::dsp::FFT fft (11);
    std::array<float, 2 * N> data {};
    std::array<double, bands> power {};
    std::vector<float> levels;
    float peak = 0;
    for (float v : x) peak = std::max (peak, std::abs (v));
    const float floor = std::max (1.0e-5f, peak * 0.025f);
    double sum = 0;
    int count = 0;
    for (size_t pos = 0; pos + N <= x.size(); pos += N / 2)
    {
        double e = 0;
        for (int i = 0; i < N; ++i) e += (double) x[pos + i] * x[pos + i];
        float rms = (float) std::sqrt (e / N);
        if (rms < floor) continue;
        levels.push_back (gainToDb (rms));
        sum += e / N;
        ++count;
        data.fill (0);
        for (int i = 0; i < N; ++i)
            data[i] = x[pos + i] * (0.5f - 0.5f * std::cos (2 * juce::MathConstants<float>::pi * i / N));
        fft.performRealOnlyForwardTransform (data.data(), true);
        for (int k = 1; k <= N / 2; ++k)
        {
            float hz = (float) (k * sr / N);
            if (hz < 100 || hz > 11225) continue;
            int b = 0;
            float best = 1.0e9f;
            for (int j = 0; j < bands; ++j)
            {
                float d = std::abs (std::log (hz / centres[j]));
                if (d < best) { best = d; b = j; }
            }
            power[b] += (double) data[2*k] * data[2*k] + (double) data[2*k+1] * data[2*k+1];
        }
    }
    if (! count) return m;
    m.rms = (float) (10 * std::log10 (sum / count + 1e-12));
    m.crest = gainToDb (peak) - m.rms;
    std::sort (levels.begin(), levels.end());
    m.spread = levels[(size_t) (0.9 * (count-1))] - levels[(size_t) (0.1 * (count-1))];
    float norm = 0;
    for (int b = 0; b < bands; ++b)
    {
        m.shape[b] = (float) (10 * std::log10 (power[b] + 1e-12));
        if (centres[b] >= 315 && centres[b] <= 4000) norm += m.shape[b] / 12.0f;
    }
    for (auto& v : m.shape) v -= norm;
    double hi = 0, body = 0;
    for (int b = 0; b < bands; ++b)
    {
        if (centres[b] >= 5000 && centres[b] <= 8000) hi += power[b];
        if (centres[b] >= 1000 && centres[b] <= 4000) body += power[b];
    }
    m.sib = (float) (10 * std::log10 ((hi + 1e-12) / (body + 1e-12)));
    return m;
}

inline Metrics dynamics (const std::vector<float>& x, double sr)
{
    Metrics m;
    const int n = (int) (sr * .05);
    if (n <= 0 || x.size() < (size_t) n) return m;
    std::vector<float> levels;
    float peak = 0;
    double sum = 0;
    for (size_t pos = 0; pos + n <= x.size(); pos += n)
    {
        double e = 0;
        for (int i = 0; i < n; ++i) { e += (double) x[pos+i] * x[pos+i]; peak = std::max (peak, std::abs (x[pos+i])); }
        float rms = (float) std::sqrt (e / n);
        if (rms > 1e-4f) { levels.push_back (gainToDb (rms)); sum += e / n; }
    }
    if (levels.empty()) return m;
    m.rms = (float) (10 * std::log10 (sum / levels.size() + 1e-12));
    m.crest = gainToDb (peak) - m.rms;
    std::sort (levels.begin(), levels.end());
    m.spread = levels[(size_t) (.9 * (levels.size()-1))] - levels[(size_t) (.1 * (levels.size()-1))];
    return m;
}

inline float response (float hz, float fc, float q, float gain, double sr)
{
    const double A = std::pow (10.0, gain / 40.0);
    const double w = 2 * juce::MathConstants<double>::pi * std::min ((double) fc, sr * .45) / sr;
    const double a = std::sin (w) / (2 * q), c = -2 * std::cos (w);
    const std::complex<double> z = std::polar (1.0, -2 * juce::MathConstants<double>::pi * hz / sr);
    auto h = (1.0 + a*A + c*z + (1.0-a*A)*z*z) / (1.0+a/A+c*z+(1.0-a/A)*z*z);
    return (float) (20 * std::log10 (std::abs (h) + 1e-12));
}

inline ReferenceSettings match (const std::vector<float>& source, const std::vector<float>& target, double sr,
                                const std::atomic<unsigned long long>* epoch = nullptr, unsigned long long expected = 0)
{
    auto cancelled = [&] { return epoch != nullptr && epoch->load (std::memory_order_relaxed) != expected; };
    if (cancelled()) return {};
    auto s = measure (source, sr), t = measure (target, sr);
    auto dt = dynamics (target, sr);
    t.crest = dt.crest; t.spread = dt.spread; t.rms = dt.rms;
    ReferenceSettings r;
    constexpr float lo[] { 60,250,1000,4000 }, hi[] { 350,1500,6000,16000 };
    r.freq = { 180,450,2800,8000 };
    r.q = { 1,1.2f,1,.8f };
    auto error = [&]()
    {
        float e = 0, mean = 0;
        std::array<float, bands> d {};
        for (int b = 0; b < bands; ++b)
        {
            float g = 0;
            for (int j = 0; j < 4; ++j) g += response (centres[b], r.freq[j], r.q[j], r.gain[j], sr);
            d[b] = s.shape[b] + g - t.shape[b];
            if (centres[b] >= 315 && centres[b] <= 4000) mean += d[b] / 12.0f;
        }
        for (auto v : d) e += (v - mean) * (v - mean);
        return e / bands;
    };
    r.beforeError = std::sqrt (error());
    for (int pass = 0; pass < 5; ++pass)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 3; ++k)
            {
                if (cancelled()) return {};
                float* value = k == 0 ? &r.freq[j] : k == 1 ? &r.q[j] : &r.gain[j];
                float original = *value, bestValue = original, best = error();
                for (int n = -2; n <= 2; ++n)
                {
                    float v = k == 0 ? original * std::pow (1.35f, n / (1.0f + pass))
                            : k == 1 ? original + n * .5f / (1 + pass)
                                     : original + n * 2.0f / (1 + pass);
                    *value = k == 0 ? clampf (v, lo[j], std::min (hi[j], (float) sr * .45f))
                           : k == 1 ? clampf (v, .5f, 4) : clampf (v, -4.5f, 4.5f);
                    float e = error();
                    if (e < best) { best = e; bestValue = *value; }
                }
                *value = bestValue;
            }
    r.afterError = std::sqrt (error());
    r.sourceShape = s.shape;
    r.targetShape = t.shape;
    r.hasPlot = true;
    float plotMean = 0;
    for (int b = 0; b < bands; ++b)
    {
        r.fittedShape[b] = s.shape[b];
        for (int j = 0; j < 4; ++j)
            r.fittedShape[b] += response (centres[b], r.freq[j], r.q[j], r.gain[j], sr);
        if (centres[b] >= 315 && centres[b] <= 4000) plotMean += (r.fittedShape[b] - s.shape[b]) / 12;
    }
    for (auto& v : r.fittedShape) v -= plotMean;
    // Run the actual compressor on the fitted source for a small parameter search.
    auto eqSource = source;
    for (int j = 0; j < 4; ++j)
    {
        Biquad f; f.setPeak (sr, r.freq[j], r.gain[j], r.q[j]);
        for (auto& v : eqSource) v = f.process (v);
    }
    r.ratio = 1; r.makeup = 0;
    float best = 1e9f;
    for (float ratio : { 1.5f, 2.0f, 3.0f, 4.0f })
        for (float attack : { 2.0f, 10.0f, 20.0f })
            for (float threshold : { -28.0f, -22.0f, -16.0f })
            {
                if (cancelled()) return {};
                juce::AudioBuffer<float> buf (1, (int) eqSource.size());
                std::copy (eqSource.begin(), eqSource.end(), buf.getWritePointer (0));
                Compressor comp; comp.prepare (sr);
                comp.setParams (true, threshold, ratio, attack, 120, 0, 6);
                float maxReduction = 0;
                for (int offset = 0; offset < buf.getNumSamples(); offset += 256)
                {
                    const int len = std::min (256, buf.getNumSamples() - offset);
                    float* ptr = buf.getWritePointer (0, offset);
                    juce::AudioBuffer<float> part (&ptr, 1, len);
                    comp.process (part, len, &maxReduction);
                }
                if (maxReduction > 8.0f) continue;
                std::vector<float> out (buf.getReadPointer (0), buf.getReadPointer (0) + eqSource.size());
                auto v = dynamics (out, sr);
                float e = (v.crest-t.crest)*(v.crest-t.crest) + (v.spread-t.spread)*(v.spread-t.spread);
                if (e < best)
                {
                    best = e; r.threshold = threshold; r.ratio = ratio;
                    r.attack = attack; r.release = 120;
                    r.makeup = clampf (t.rms - v.rms, 0, 6);
                }
            }
    r.deessReduction = clampf ((s.sib - t.sib) * .5f + 2, 1, 5);
    r.deessThreshold = clampf (s.rms + s.sib - 3, -55, -10);
    // Verify the selected dynamics and de-esser on the rendered source.
    juce::AudioBuffer<float> verify (1, (int) eqSource.size());
    std::copy (eqSource.begin(), eqSource.end(), verify.getWritePointer (0));
    Compressor comp; comp.prepare (sr);
    comp.setParams (true, r.threshold, r.ratio, r.attack, r.release, r.makeup, 6);
    DeEsser deess; deess.prepare (sr, 1);
    deess.setParams (true, 6500, r.deessThreshold, 2.5f, r.deessReduction);
    for (int offset = 0; offset < verify.getNumSamples(); offset += 256)
    {
        const int len = std::min (256, verify.getNumSamples() - offset);
        float* ptr = verify.getWritePointer (0, offset);
        juce::AudioBuffer<float> part (&ptr, 1, len);
        comp.process (part, len, &r.peakCompReduction);
        deess.process (part, len, &r.peakDeessReduction);
    }
    std::vector<float> rendered (verify.getReadPointer (0), verify.getReadPointer (0) + verify.getNumSamples());
    r.outputLufs = loudness (rendered, sr); r.targetLufs = loudness (target, sr);
    r.outputCrest = dynamics (rendered, sr).crest; r.targetCrest = dt.crest;
    return r;
}
}
}
