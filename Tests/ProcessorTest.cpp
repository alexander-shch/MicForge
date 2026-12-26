#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "MicProfiles.h"
#include "FactoryPresets.h"
#include "SessionPreviewQueue.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

using namespace turdpolish;

static std::vector<float> readWavMono (const juce::File& file)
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

static double rmsOf (const std::vector<float>& v, int from = 0, int to = -1)
{
    if (to < 0 || to > (int) v.size()) to = (int) v.size();
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += (double) v[(size_t) i] * v[(size_t) i];
    return std::sqrt (sum / (double) std::max (1, to - from));
}

/** Relative error in dB of a[n] vs b[n] for n in [from, to). */
static double relErrorDb (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
{
    to = std::min (to, std::min ((int) a.size(), (int) b.size()));
    double err = 0.0, sig = 0.0;
    for (int i = from; i < to; ++i)
    {
        const double d = (double) a[(size_t) i] - (double) b[(size_t) i];
        err += d * d;
        sig += (double) b[(size_t) i] * b[(size_t) i];
    }
    return 10.0 * std::log10 (std::max (err, 1.0e-20) / std::max (sig, 1.0e-20));
}

static std::vector<float> makeSyntheticSpeech (double sr)
{
    const int total = (int) (8.0 * sr);
    std::vector<float> x ((size_t) total, 0.0f);
    uint32_t seed = 12345;
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
    static const float bursts[][2] = { {1.0f, 1.9f}, {2.2f, 2.9f}, {3.5f, 4.6f}, {5.0f, 5.6f}, {6.0f, 7.0f} };
    for (int n = 0; n < total; ++n)
    {
        const float noise = rnd() * 0.0012f;
        const double t = (double) n / sr;
        float v = 0.0f;
        int bi = 0;
        for (auto& b : bursts)
        {
            if (t >= b[0] && t < b[1])
            {
                const float tt = (float) (t - b[0]);
                const float env = std::min (1.0f, tt * 60.0f) * std::min (1.0f, (b[1] - b[0] - tt) * 40.0f);
                float s = 0.0f;
                for (int h = 1; h <= 24; ++h)
                {
                    const float f = 140.0f * (float) h;
                    float amp = 1.0f / (float) h;
                    if (f > 250.0f && f < 800.0f) amp *= 1.6f;
                    if (f > 1800.0f && f < 3200.0f) amp *= 1.4f;
                    if (f > 5000.0f) amp *= 0.35f;
                    s += amp * std::sin (2.0f * juce::MathConstants<float>::pi * f * (float) t + (float) h * 0.7f);
                }
                if ((bi == 0 || bi == 2) && tt > (b[1] - b[0] - 0.12f))
                    s += 1.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 6800.0f * (float) t);
                const float level = (bi == 3) ? 0.35f : (0.16f + 0.05f * std::sin (2.0f * juce::MathConstants<float>::pi * 2.0f * (float) t));
                v = s * level * env;
                ++bi;
            }
        }
        x[(size_t) n] = noise + v;
    }
    return x;
}

static bool feedBlock (juce::AudioProcessor& proc, const float* mono, int start, int n)
{
    juce::AudioBuffer<float> buf (2, n);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            buf.setSample (c, i, mono[start + i]);
    juce::MidiBuffer midi;
    proc.processBlock (buf, midi);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (buf.getSample (c, i)) || std::abs (buf.getSample (c, i)) > 4.0f)
                return false;
    return true;
}

static int testVoiceDynamicsIntegration()
{
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    auto sourceOwner = std::make_unique<TurdPolishAudioProcessor>();
    auto& source = *sourceOwner;
    auto& state = source.getAPVTS();
    auto set = [&] (const char* id, float value)
    {
        if (auto* p = state.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    for (auto* id : { pid::gateEnabled, pid::nrEnabled, pid::eqEnabled, pid::compEnabled,
                      pid::deessEnabled, pid::limiterEnabled }) set (id, 0);
    set (pid::dynamicEqEnabled, 1);
    set (pid::dynamicEqThreshold, -35);
    set (pid::dynamicEqRange, 3);
    set (pid::riderEnabled, 1);
    set (pid::riderResponse, .25f);

    juce::MemoryBlock saved;
    source.getStateInformation (saved);
    auto liveOwner = std::make_unique<TurdPolishAudioProcessor>();
    auto& live = *liveOwner;
    live.setStateInformation (saved.getData(), (int) saved.getSize());
    const auto p = live.getDisplayedChainParams();
    bool ok = p.dynamicEqEnabled && p.riderEnabled && std::abs (p.riderResponse - .25f) < .001f;
    live.setPlayConfigDetails (2, 2, sr, block);
    live.prepareToPlay (sr, block);
    auto offlineOwner = std::make_unique<Pipeline>();
    auto& offline = *offlineOwner;
    offline.prepare (sr, 2, block);
    juce::AudioBuffer<float> a (2, block), b (2, block);
    juce::MidiBuffer midi;
    double error = 0, energy = 0, inputEnergy = 0;
    for (int k = 0; k < 375; ++k)
    {
        for (int n = 0; n < block; ++n)
        {
            const float x = .04f * std::sin (2.0 * juce::MathConstants<double>::pi * 350.0 * (k * block + n) / sr);
            for (int c = 0; c < 2; ++c) { a.setSample (c, n, x); b.setSample (c, n, x); }
            if (k > 300) inputEnergy += (double) x * x;
        }
        live.processBlock (a, midi);
        offline.process (b, block, p);
        if (k > 300)
            for (int n = 0; n < block; ++n)
            {
                const double x = a.getSample (0, n), y = b.getSample (0, n);
                error += (x - y) * (x - y);
                energy += y * y;
            }
    }
    const double errorDb = 10.0 * std::log10 (std::max (error, 1e-20) / std::max (energy, 1e-20));
    const double changeDb = 10.0 * std::log10 (std::max (energy, 1e-20) / std::max (inputEnergy, 1e-20));
    ok = ok && errorDb < -65 && std::abs (changeDb) > 1;
    std::printf ("VOICE integration: restored=%d live/offline error=%.1f dB level change=%.1f dB (%s)\n",
                 p.dynamicEqEnabled && p.riderEnabled, errorDb, changeDb, ok ? "ok" : "failed");
    live.releaseResources();
    return ok ? 0 : 1;
}

static int testExpandedChain()
{
    int failures = 0;
    auto check = [&] (bool ok, const char* name)
    {
        if (! ok) { std::printf ("EXPANDED FAILED: %s\n", name); ++failures; }
    };
    for (int order = 0; order < 6; ++order)
    {
        const double sr = order % 3 == 0 ? 44100 : order % 3 == 1 ? 48000 : 96000;
        constexpr int block = 256;
        auto live = std::make_unique<TurdPolishAudioProcessor>();
        auto& state = live->getAPVTS();
        auto set = [&] (const char* id, float value)
        {
            auto* p = state.getParameter (id);
            if (p) p->setValueNotifyingHost (p->convertTo0to1 (value));
        };
        for (auto* id : { pid::plosiveEnabled, pid::clickEnabled, pid::clarityEnabled, pid::echoEnabled,
                          pid::dynamicEqEnabled, pid::riderEnabled, pid::pitchEnabled, pid::fxEnabled }) set (id, 1);
        set (pid::chainOrder, (float) order);
        set (pid::noiseMode, (float) (order % 4));
        set (pid::pitchStrength, .7f); set (pid::pitchScale, 1);
        set (pid::fxMode, (float) (1 + order % 4)); set (pid::fxAmount, .35f);
        set (pid::riderResponse, .25f);
        live->setPlayConfigDetails (2, 2, sr, block);
        live->prepareToPlay (sr, block);
        std::array<float, 513> noise {};
        noise.fill (.00001f);
        live->setNoiseProfile (noise);
        const auto params = live->getDisplayedChainParams();
        auto offline = std::make_unique<Pipeline>();
        offline->prepare (sr, 2, block); offline->setNoiseProfile (noise);
        check (params.chainOrder == order && params.pitchEnabled && params.fxEnabled
               && params.speech.plosive && params.speech.click && params.speech.clarity && params.speech.echo,
               "new parameters reach live chain");
        check (live->getLatencySamples() == offline->getLatencySamples (params), "pitch latency reported");
        juce::AudioBuffer<float> a (2, block), b (2, block);
        juce::MidiBuffer midi;
        double err = 0, power = 0;
        bool finite = true;
        const int blocks = (int) (sr * .45 / block);
        for (int k = 0; k < blocks; ++k)
        {
            for (int n = 0; n < block; ++n)
            {
                const double t = (k * block + n) / sr;
                const float x = (float) (.08 * std::sin (2 * juce::MathConstants<double>::pi * 430 * t)
                                      + .02 * std::sin (2 * juce::MathConstants<double>::pi * 860 * t));
                for (int c = 0; c < 2; ++c) { a.setSample (c, n, x); b.setSample (c, n, x); }
            }
            live->processBlock (a, midi); offline->process (b, block, params);
            for (int n = 0; n < block; ++n)
            {
                const double x = a.getSample (0, n), y = b.getSample (0, n);
                finite = finite && std::isfinite (x) && std::isfinite (y);
                if (k > blocks / 2) { err += (x - y) * (x - y); power += y * y; }
            }
        }
        const double errorDb = 10 * std::log10 (std::max (err, 1e-20) / std::max (power, 1e-20));
        std::printf ("MATRIX order=%d rate=%.0f noise=%d error=%.1f dB\n", order, sr, order % 4, errorDb);
        check (finite && errorDb < -55, "live/offline matrix parity");
        live->releaseResources();
    }

    auto p = std::make_unique<TurdPolishAudioProcessor>();
    auto& state = p->getAPVTS();
    auto* trim = state.getParameter (pid::inputGain);
    trim->setValueNotifyingHost (trim->convertTo0to1 (4));
    check (! p->applyFactoryPreset (-1) && ! p->applyFactoryPreset (99), "invalid factory presets rejected");
    for (int i = 0; i < (int) factoryPresets().size(); ++i)
    {
        check (p->applyFactoryPreset (i), "factory preset applied");
        check (std::abs (state.getRawParameterValue (pid::inputGain)->load() - 4) < .01f, "factory preserves input trim");
        const auto xml = p->createPresetXml();
        juce::String error;
        auto restored = std::make_unique<TurdPolishAudioProcessor>();
        check (xml != nullptr && restored->restorePresetXml (*xml, error), "factory preset round trip");
        check (restored->getDisplayedChainParams().pitchEnabled == p->getDisplayedChainParams().pitchEnabled,
               "preset pitch state preserved");
    }
    juce::PropertySet settings;
    turdpolish::MicProfiles profiles (settings);
    auto xml = p->createPresetXml();
    check (xml != nullptr && ! profiles.save ({}, *xml), "empty mic rejected");
    check (xml != nullptr && profiles.save ("USB Mic", *xml), "mic profile saved");
    check (profiles.load ("USB Mic") != nullptr && profiles.load ("Other Mic") == nullptr, "mic profiles isolated");
    profiles.remove ("USB Mic");
    check (profiles.load ("USB Mic") == nullptr, "mic profile removed");
    std::printf ("EXPANDED CHAIN: %d failures\n", failures);
    return failures;
}

static int testFactoryPresetConsistency()
{
    int failures = 0;
    auto check = [&] (bool ok, const char* message)
    { if (! ok) { std::printf ("FACTORY PRESET FAILED: %s\n", message); ++failures; } };
    auto value = [] (TurdPolishAudioProcessor& p, const char* id)
    { return p.getAPVTS().getRawParameterValue (id)->load(); };
    for (int index = 0; index < (int) factoryPresets().size(); ++index)
    {
        auto clean = std::make_unique<TurdPolishAudioProcessor>();
        auto dirty = std::make_unique<TurdPolishAudioProcessor>();
        auto restored = std::make_unique<TurdPolishAudioProcessor>();
        for (auto* p : dirty->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (ranged->convertFrom0to1 (.83f)));
        auto& state = dirty->getAPVTS();
        state.getParameter (pid::inputGain)->setValueNotifyingHost (state.getParameter (pid::inputGain)->convertTo0to1 (4));
        state.getParameter (pid::gateThreshold)->setValueNotifyingHost (state.getParameter (pid::gateThreshold)->convertTo0to1 (-37));
        std::array<float, 513> noise {}; noise.fill (.002f); dirty->setNoiseProfile (noise);
        check (clean->applyFactoryPreset (index) && dirty->applyFactoryPreset (index), "apply");
        check (std::abs (value (*dirty, pid::inputGain) - 4) < .01f
               && std::abs (value (*dirty, pid::gateThreshold) + 37) < .01f, "calibration settings retained");
        check (value (*dirty, pid::compareDry) < .5f && value (*dirty, pid::compareMatch) < .5f
               && value (*dirty, pid::limiterEnabled) > .5f && value (*dirty, pid::reverbEnabled) < .5f
               && value (*dirty, pid::fxEnabled) < .5f && std::abs (value (*dirty, pid::outputGain)) < .01f,
               "old effects and listening state cleared, limiter enabled");
        const auto& preset = factoryPresets()[(size_t) index];
        check (std::abs (value (*dirty, pid::compThreshold) - preset.compThreshold) < .01f
               && std::abs (value (*dirty, pid::eqGain[1]) - preset.lowMid) < .01f
               && (value (*dirty, pid::pitchEnabled) > .5f) == preset.pitch
               && (value (*dirty, pid::riderEnabled) > .5f) == preset.rider, "preset values applied");
        auto xml = dirty->createPresetXml();
        juce::String error;
        check (xml && restored->restorePresetXml (*xml, error), "save and load");
        const auto& a = dirty->getParameters();
        const auto& b = restored->getParameters();
        bool same = a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i)
            if (std::abs (a[i]->getValue() - b[i]->getValue()) >= .00001f)
            {
                auto* p = dynamic_cast<juce::RangedAudioParameter*> (a[i]);
                std::printf ("PRESET roundtrip %s %.6f -> %.6f\n", p ? p->getParameterID().toRawUTF8() : "?", a[i]->getValue(), b[i]->getValue());
                same = false;
            }
        check (same, "all parameters survive round trip");
        const auto loaded = restored->createPresetXml();
        check (xml && loaded && xml->getFirstChildElement()->getStringAttribute ("noiseProfile")
               == loaded->getFirstChildElement()->getStringAttribute ("noiseProfile"), "noise profile survives");
        const auto& defaults = clean->getParameters();
        bool consistent = defaults.size() == a.size();
        for (size_t i = 0; consistent && i < a.size(); ++i)
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (a[i]);
            if (p == nullptr) continue;
            const auto id = p->getParameterID();
            bool preserved = id == pid::inputGain || id == pid::nrEnabled || id == pid::nrStrength
                || id == pid::noiseMode || id == pid::calSeconds || id == pid::monitorEnabled
                || id == pid::referenceAmount;
            for (const auto& info : getParamTable())
                if (id == info.id && juce::String (info.group) == "Gate") preserved = true;
            if (! preserved && std::abs (p->getValue() - defaults[i]->getValue()) >= .00001f)
            {
                std::printf ("PRESET inconsistent %s %.6f vs %.6f\n", id.toRawUTF8(), p->getValue(), defaults[i]->getValue());
                consistent = false;
            }
        }
        check (consistent, "preset independent of previous processor settings");
    }
    return failures;
}

static int testGroupedOrder()
{
    int failures = 0;
    auto check = [&] (bool ok, const char* message)
    { if (! ok) { std::printf ("GROUP ORDER FAILED: %s\n", message); ++failures; } };
    auto positions = defaultModulePositions;
    for (int group = 0; group < 4; ++group)
    {
        const int first = groupStarts[(size_t) group], end = groupStarts[(size_t) group + 1];
        for (int i = first; i < end; ++i)
            positions[(size_t) defaultModuleOrder[(size_t) i]] = first + end - 1 - i;
    }
    const auto order = resolveModuleOrder (positions, 0);
    check (order.back() == (int) Module::limiter, "limiter is always last");
    check (moduleGroup ((int) Module::pitch) == 3, "pitch belongs to effects");
    check (resolveModuleOrder (previousDefaultModulePositions, 2)
           == resolveModuleOrder (defaultModulePositions, 2), "legacy default order preserved");
    for (int i = 0; i < moduleCount; ++i)
    {
        check (moduleGroup (order[(size_t) i]) == moduleGroup (defaultModuleOrder[(size_t) i]), "group boundaries preserved");
        if (i < 14) check (order[(size_t) i] == defaultModuleOrder[(size_t) (groupStarts[(size_t) moduleGroup (order[(size_t) i])]
                      + groupStarts[(size_t) moduleGroup (order[(size_t) i]) + 1] - 1 - i)], "group reversed");
    }
    auto live = std::make_unique<TurdPolishAudioProcessor>();
    auto& state = live->getAPVTS();
    for (auto* id : { pid::plosiveEnabled, pid::clickEnabled, pid::clarityEnabled, pid::echoEnabled,
                      pid::dynamicEqEnabled, pid::riderEnabled, pid::pitchEnabled, pid::fxEnabled, pid::reverbEnabled })
        state.getParameter (id)->setValueNotifyingHost (1);
    state.getParameter (pid::fxMode)->setValueNotifyingHost (.25f);
    for (int i = 0; i < moduleCount; ++i)
    {
        auto* p = state.getParameter (modulePositionIds[(size_t) i]);
        p->setValueNotifyingHost (p->convertTo0to1 ((float) positions[(size_t) i]));
    }
    auto xml = live->createPresetXml();
    auto restored = std::make_unique<TurdPolishAudioProcessor>();
    juce::String error;
    check (xml && restored->restorePresetXml (*xml, error), "preset restores positions");
    check (resolveModuleOrder (restored->getDisplayedChainParams().modulePositions, 0) == order, "order round trip");
    constexpr double sr = 48000;
    constexpr int block = 256;
    live->setPlayConfigDetails (2, 2, sr, block); live->prepareToPlay (sr, block);
    auto offline = std::make_unique<Pipeline>(); offline->prepare (sr, 2, block);
    const auto params = live->getDisplayedChainParams();
    juce::AudioBuffer<float> a (2, block), b (2, block);
    juce::MidiBuffer midi;
    double err = 0, power = 0;
    for (int k = 0; k < 160; ++k)
    {
        for (int n = 0; n < block; ++n)
            for (int c = 0; c < 2; ++c)
            {
                const float x = (float) (.1 * std::sin (2 * juce::MathConstants<double>::pi * 730 * (k * block + n) / sr));
                a.setSample (c, n, x); b.setSample (c, n, x);
            }
        live->processBlock (a, midi); offline->process (b, block, params);
        if (k > 50) for (int n = 0; n < block; ++n)
        {
            const double x = a.getSample (0, n), y = b.getSample (0, n);
            err += (x - y) * (x - y); power += y * y;
        }
    }
    const double db = 10 * std::log10 (std::max (err, 1e-20) / std::max (power, 1e-20));
    check (db < -60, "reordered live/offline parity");
    std::printf ("GROUP ORDER: parity %.1f dB, %d failures\n", db, failures);
    live->releaseResources();
    return failures;
}

static int testEffectCardRemoval()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    auto& state = proc->getAPVTS();
    auto set = [&] (const char* id, float value)
    {
        auto* p = state.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    auto value = [&] (const char* id) { return state.getRawParameterValue (id)->load(); };
    set (pid::pitchStrength, .42f); set (pid::pitchEnabled, 1);
    set (pid::fxMode, 1); set (pid::fxEnabled, 1);
    set (pid::reverbMix, 8); set (pid::reverbEnabled, 1);
    ChainCard card (*proc, true);
    card.setSize (500, 120);
    ChainCard mainChain (*proc);
    mainChain.setSize (204, 500);
    auto click = [&] (int module)
    {
        const auto row = card.rowBounds (module);
        if (row.isEmpty()) return false;
        const juce::Point<float> point ((float) row.getRight() - 12, (float) row.getCentreY());
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1, 0, 0, 0, 0,
            &card, &card, now, point, now, 1, false);
        card.mouseDown (event);
        return true;
    };
    bool ok = mainChain.rowBounds ((int) Module::pitch).isEmpty()
        && ! card.rowBounds ((int) Module::pitch).isEmpty()
        && click ((int) Module::pitch) && value (pid::pitchEnabled) < .5f
        && std::abs (value (pid::pitchStrength) - .42f) < .01f;
    ok = click ((int) Module::voiceFx) && ok && value (pid::fxEnabled) < .5f
        && card.rowBounds ((int) Module::voiceFx).isEmpty() && ! card.rowBounds ((int) Module::reverb).isEmpty()
        && std::abs (value (pid::fxMode) - 1) < .01f;
    ok = click ((int) Module::reverb) && ok && value (pid::reverbEnabled) < .5f
        && std::abs (value (pid::reverbMix) - 8) < .01f;
    set (pid::fxEnabled, 1); card.refreshEnabledStates();
    ok = ok && ! card.rowBounds ((int) Module::voiceFx).isEmpty() && std::abs (value (pid::fxMode) - 1) < .01f;
    std::printf ("EFFECT CARD removal and retained settings: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int testSuperstarPitch()
{
   #if JUCE_WINDOWS
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    auto* pitch = proc->getAPVTS().getParameter (pid::pitchEnabled);
    pitch->setValueNotifyingHost (1);
    proc->setPlayConfigDetails (2, 2, 48000, 256);
    proc->prepareToPlay (48000, 256);
    const int dryLatency = proc->getLatencySamples();
    bool ok = proc->supportsSuperstar() && ! proc->getDisplayedChainParams().pitchEnabled;
    proc->setSuperstarEnabled (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    ok = ok && proc->getDisplayedChainParams().pitchEnabled
        && proc->getLatencySamples() == dryLatency + PitchCorrector::latency (48000);
    auto enable = [&] (const char* id) { proc->getAPVTS().getParameter (id)->setValueNotifyingHost (1); };
    enable (pid::fxEnabled); enable (pid::reverbEnabled);
    proc->getAPVTS().getParameter (pid::fxMode)->setValueNotifyingHost (.25f);
    std::unique_ptr<TurdPolishAudioProcessorEditor> editor (dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    auto snapshot = [&] (const char* filename)
    {
        if (! editor) return false;
        editor->setSize (880, 1040);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true);
        juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile ("build").getChildFile (filename);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat png;
        return stream.openedOk() && png.writeImageToStream (image, stream);
    };
    ok = snapshot ("ui_superstar.png") && ok;
    auto siteSnapshot = [&] (const char* filename, juce::Rectangle<int> area)
    {
        if (! editor) return false;
        auto image = editor->createComponentSnapshot (area, true);
        auto file = juce::File::getCurrentWorkingDirectory().getChildFile ("build").getChildFile (filename);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat png;
        return stream.openedOk() && png.writeImageToStream (image, stream);
    };
    ok = siteSnapshot ("ui_site_superstar.png", { 0, 200, 880, 660 }) && ok;
    proc->setSuperstarEnabled (false);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    ok = ok && ! proc->getDisplayedChainParams().pitchEnabled && proc->getLatencySamples() == dryLatency
        && proc->getAPVTS().getRawParameterValue (pid::pitchEnabled)->load() > .5f;
    if (editor)
    {
        // Website processing screenshots show the default chain. Optional effects
        // are exercised separately by the grouped-order and removal tests.
        ChainCard defaultChain (*proc);
        defaultChain.setSize (204, 500);
        for (auto id : { Module::plosive, Module::click, Module::dynamicEq, Module::rider,
                         Module::clarity, Module::echo, Module::pitch, Module::voiceFx, Module::reverb })
            ok = defaultChain.rowBounds ((int) id).isEmpty() && ok;
        for (auto id : { Module::gate, Module::denoise, Module::eq, Module::compressor, Module::deEsser, Module::limiter })
            ok = ! defaultChain.rowBounds ((int) id).isEmpty() && ok;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        editor->selectModule ((int) Module::eq);
        ok = snapshot ("ui_superstar_chain.png") && ok;
        // Give every processor enough vertical room to avoid capturing the viewport scrollbar.
        editor->setSize (880, 1300);
        constexpr int sitePanelTop = 448;
        struct SiteModule { Module id; const char* file; };
        for (auto item : { SiteModule { Module::gate, "ui_site_gate.png" },
                           SiteModule { Module::denoise, "ui_site_denoise.png" },
                           SiteModule { Module::eq, "ui_site_eq.png" },
                           SiteModule { Module::compressor, "ui_site_compressor.png" },
                           SiteModule { Module::deEsser, "ui_site_de-esser.png" },
                           SiteModule { Module::limiter, "ui_site_limiter.png" } })
        {
            editor->selectModule ((int) item.id);
            ok = siteSnapshot (item.file, { 0, sitePanelTop, 880, 560 }) && ok;
        }
        // Optional processors are shown after adding that processor to the chain.
        for (auto item : { SiteModule { Module::plosive, "ui_site_plosive.png" },
                           SiteModule { Module::click, "ui_site_de-click.png" },
                           SiteModule { Module::dynamicEq, "ui_site_dynamic-eq.png" },
                           SiteModule { Module::rider, "ui_site_gain-rider.png" },
                           SiteModule { Module::clarity, "ui_site_clarity.png" },
                           SiteModule { Module::echo, "ui_site_room-echo.png" } })
        {
            auto* enabled = proc->getAPVTS().getParameter (moduleEnabledId ((int) item.id));
            enabled->setValueNotifyingHost (1);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            editor->selectModule ((int) item.id);
            ok = siteSnapshot (item.file, { 0, sitePanelTop, 880, 560 }) && ok;
            enabled->setValueNotifyingHost (0);
        }
        // Superstar opens these controls in a separate panel.
        struct SiteEffect { Module id; const char* file; const char* description; };
        for (auto item : { SiteEffect { Module::pitch, "ui_site_pitch.png", "Corrects monophonic singing toward the selected scale. Enabled processing adds 40 ms of latency." },
                           SiteEffect { Module::voiceFx, "ui_site_voice-fx.png", "Choose a character effect and blend it with the original voice." },
                           SiteEffect { Module::reverb, "ui_site_reverb.png", "Adds a short, soft room sound. Start at 5% Dry/Wet and raise Size for a slightly longer decay." } })
        {
            ModulePanel panel (*proc, moduleNames[(size_t) item.id], item.description);
            panel.setSize (500, panel.getMinimumHeight());
            auto image = panel.createComponentSnapshot (panel.getLocalBounds(), true);
            auto file = juce::File::getCurrentWorkingDirectory().getChildFile ("build").getChildFile (item.file);
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat png;
            ok = stream.openedOk() && png.writeImageToStream (image, stream) && ok;
        }
    }
    editor.reset();
    proc->releaseResources();
    std::printf ("SUPERSTAR pitch activation and latency: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
   #else
    return 0;
   #endif
}

static int saveCurrentConsoleSnapshot()
{
   #if JUCE_WINDOWS
    constexpr double sr = 48000;
    juce::TemporaryFile wavFile (".wav");
    auto speech = makeSyntheticSpeech (sr);
    bool ok = false;
    {
        std::unique_ptr<juce::OutputStream> stream (wavFile.getFile().createOutputStream().release());
        juce::WavAudioFormat wav;
        auto options = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24);
        auto writer = stream != nullptr ? wav.createWriterFor (stream, options) : nullptr;
        if (writer)
        {
            juce::AudioBuffer<float> data (1, (int) speech.size());
            data.copyFrom (0, 0, speech.data(), data.getNumSamples());
            ok = writer->writeFromAudioSampleBuffer (data, 0, data.getNumSamples());
        }
    }
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    proc->setMicStatusHandlers ([]
    {
        return StandaloneMicStatus { "In Discord or a recorder, choose CABLE Output (VB-Audio Virtual Cable)", {}, false,
                                     "Microphone", "CABLE Input (VB-Audio Virtual Cable)" };
    }, {});
    proc->setPlayConfigDetails (2, 2, sr, 256);
    proc->prepareToPlay (sr, 256);
    for (int n = (int) sr; ok && n < (int) (sr * 1.75); n += 256)
        ok = feedBlock (*proc, speech.data(), n, 256);
    bool loaded = false, finished = false;
    juce::String status;
    ok = ok && proc->startSessionImport (wavFile.getFile());
    for (int i = 0; ok && ! finished && i < 6000; ++i)
    {
        finished = proc->collectSessionImport (status, loaded);
        if (! finished) juce::Thread::sleep (10);
    }
    ok = ok && finished && loaded;
    if (ok)
    {
        proc->setSuperstarMix (1.0f);
        proc->setSuperstarEnabled (true);
        ok = proc->refreshSessionProcessing();
        const auto withEffect = proc->getSessionWaveformMinMax (128, true);
        proc->setSuperstarEnabled (false);
        ok = proc->refreshSessionProcessing() && ok;
        const auto withoutEffect = proc->getSessionWaveformMinMax (128, true);
        double difference = 0.0;
        if (withEffect.size() == withoutEffect.size())
            for (size_t i = 0; i < withEffect.size(); ++i)
                difference += std::abs (withEffect[i] - withoutEffect[i]);
        ok = ok && difference > 0.01;
    }
    std::unique_ptr<TurdPolishAudioProcessorEditor> editor (dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    if (editor && ok)
    {
        editor->setSize (880, 700);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true);
        auto file = juce::File::getCurrentWorkingDirectory().getChildFile ("build/ui_site_console.png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat png;
        ok = stream.openedOk() && png.writeImageToStream (image, stream);
    }
    else ok = false;
    editor.reset();
    proc->releaseResources();
    std::printf ("CONSOLE website snapshot: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
   #else
    return 0;
   #endif
}

static int testRealtimeSessionOwnership()
{
    struct Probe
    {
        std::atomic<int>* destroyed;
        std::thread::id* destroyedOn;
        int value;
        ~Probe() { *destroyedOn = std::this_thread::get_id(); ++*destroyed; }
    };
    std::atomic<int> destroyed { 0 };
    std::thread::id destroyedOn;
    std::atomic<bool> reading { false }, release { false }, valid { false };
    RealtimeSessionStore<Probe> store;
    store.publish (std::shared_ptr<const Probe> (new Probe { &destroyed, &destroyedOn, 1 }));
    std::thread audio ([&]
    {
        const auto read = store.readForAudio();
        reading.store (true);
        while (! release.load()) std::this_thread::yield();
        valid.store (read && read->value == 1);
    });
    while (! reading.load()) std::this_thread::yield();
    store.publish (std::shared_ptr<const Probe> (new Probe { &destroyed, &destroyedOn, 2 }));
    const bool held = destroyed.load() == 0 && ! store.collect();
    release.store (true);
    audio.join();
    const bool collected = store.collect() && destroyed.load() == 1
                        && destroyedOn == std::this_thread::get_id();
    const bool ok = held && valid.load() && collected;
    std::printf ("REALTIME session retirement: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int runExportWorker (const juce::File& dir, int index)
{
   #ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8());
   #else
    setenv ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8(), 1);
   #endif
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    constexpr int rate = 48000, block = 512;
    proc->setPlayConfigDetails (1, 1, rate, block);
    proc->prepareToPlay (rate, block);
    proc->requestSessionStart (1.0);
    juce::MidiBuffer midi;
    for (int offset = 0; offset < rate + block; offset += block)
    {
        juce::AudioBuffer<float> audio (1, block);
        for (int n = 0; n < block; ++n)
            audio.setSample (0, n, (0.1f + 0.1f * (float) index)
                * std::sin (2.0f * juce::MathConstants<float>::pi * 330.0f * (float) (offset + n) / rate));
        proc->processBlock (audio, midi);
    }
    if (! proc->startCapturedSessionImport()) return 1;
    juce::String status;
    bool ok = false, collected = false;
    for (int n = 0; n < 3000 && ! collected; ++n)
    {
        collected = proc->collectSessionImport (status, ok);
        if (! collected) juce::Thread::sleep (10);
    }
    if (! collected || ! ok || ! dir.getChildFile ("ready-" + juce::String (index)).create().wasOk()) return 2;
    for (int n = 0; n < 3000 && ! dir.getChildFile ("go").existsAsFile(); ++n) juce::Thread::sleep (10);
    if (! dir.getChildFile ("go").existsAsFile()) return 3;
    for (int n = 0; n < 2; ++n)
        if (! proc->saveSessionWavs (&status))
        { std::printf ("Worker %d save failed: %s\n", index, status.toRawUTF8()); return 4; }
    return 0;
}

static int testConcurrentExports()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("turdpolish-export-test-" + juce::Uuid().toString());
    if (dir.createDirectory().failed()) return 1;
    constexpr int workers = 4;
    std::array<juce::ChildProcess, workers> children;
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    bool ok = true;
    int started = 0;
    for (int i = 0; i < workers; ++i)
    {
        if (! children[(size_t) i].start (juce::StringArray { exe.getFullPathName(), "--export-worker",
                                                             dir.getFullPathName(), juce::String (i) }))
        { ok = false; break; }
        ++started;
    }
    for (int n = 0; ok && n < 3000; ++n)
    {
        bool ready = true;
        for (int i = 0; i < workers; ++i) ready = ready && dir.getChildFile ("ready-" + juce::String (i)).existsAsFile();
        if (ready) break;
        if (n == 2999) ok = false;
        juce::Thread::sleep (10);
    }
    if (ok) ok = dir.getChildFile ("go").create().wasOk();
    for (int i = 0; i < started; ++i)
    {
        if (! children[(size_t) i].waitForProcessToFinish (30000))
        { std::printf ("EXPORT worker %d timed out\n", i); children[(size_t) i].kill(); ok = false; }
        else if (children[(size_t) i].getExitCode() != 0)
        { std::printf ("EXPORT worker %d exit %u: %s\n", i, children[(size_t) i].getExitCode(),
                       children[(size_t) i].readAllProcessOutput().toRawUTF8()); ok = false; }
    }
    const auto raw = dir.findChildFiles (juce::File::findFiles, false, "*-raw.wav");
    const auto wet = dir.findChildFiles (juce::File::findFiles, false, "*-processed.wav");
    std::printf ("EXPORT files raw=%d wet=%d started=%d\n", raw.size(), wet.size(), started);
    ok = ok && raw.size() == workers * 2 && wet.size() == workers * 2;
    std::array<int, workers> counts {};
    for (const auto& file : raw)
    {
        const auto samples = readWavMono (file);
        float peak = 0.0f;
        for (float v : samples) peak = std::max (peak, std::abs (v));
        const int index = (int) std::round (peak * 10.0f) - 1;
        std::printf ("EXPORT raw %s peak=%.4f index=%d\n", file.getFileName().toRawUTF8(), peak, index);
        if (index < 0 || index >= workers) ok = false;
        else ++counts[(size_t) index];
        const auto pair = file.getSiblingFile (file.getFileName().replace ("-raw.wav", "-processed.wav"));
        ok = ok && pair.existsAsFile();
    }
    for (int count : counts) ok = ok && count == 2;
    dir.deleteRecursively();
    std::printf ("CONCURRENT exports: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int testQuickVoiceTestCapture()
{
    constexpr int rate = 48000, block = 256;
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("turdpolish-quick-voice-test-" + juce::Uuid().toString());
    if (dir.createDirectory().failed()) return 1;

    const auto oldSessionDir = juce::SystemStats::getEnvironmentVariable ("TURDPOLISH_SESSION_DIR", {});
   #ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8());
   #else
    setenv ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8(), 1);
   #endif

    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    proc->setPlayConfigDetails (2, 2, rate, block);
    proc->prepareToPlay (rate, block);
    std::vector<float> voice ((size_t) rate * 2);
    for (int n = 0; n < (int) voice.size(); ++n)
        voice[(size_t) n] = 0.1f * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * (float) n / rate);

    proc->requestSessionStart (2.0);
    bool feedOk = true;
    const int captureSamples = rate * 5 / 4;
    for (int pos = 0; pos < captureSamples; pos += block)
        feedOk = feedBlock (*proc, voice.data(), pos, std::min (block, captureSamples - pos)) && feedOk;
    proc->requestSessionStop();
    std::vector<float> silence (block, 0.0f);
    feedOk = feedBlock (*proc, silence.data(), 0, block) && feedOk;

    bool imported = false, collected = false;
    juce::String status;
    bool started = proc->startCapturedSessionImport();
    for (int i = 0; started && i < 3000 && ! collected; ++i)
    {
        collected = proc->collectSessionImport (status, imported);
        if (! collected) juce::Thread::sleep (10);
    }
    const auto files = dir.findChildFiles (juce::File::findFiles, false);
    const bool ready = feedOk && started && collected && imported && proc->hasSession()
        && proc->getSessionDurationSeconds() >= 1.0f && files.isEmpty();

   #ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", oldSessionDir.toRawUTF8());
   #else
    if (oldSessionDir.isEmpty()) unsetenv ("TURDPOLISH_SESSION_DIR");
    else setenv ("TURDPOLISH_SESSION_DIR", oldSessionDir.toRawUTF8(), 1);
   #endif
    dir.deleteRecursively();
    std::printf ("QUICK voice test capture: %s\n", ready ? "ok" : "failed");
    if (! ready)
        std::printf ("  capture=%d import-start=%d collected=%d imported=%d duration=%.2f files=%d status=%s\n",
                     feedOk ? 1 : 0, started ? 1 : 0, collected ? 1 : 0, imported ? 1 : 0,
                     proc->getSessionDurationSeconds(), files.size(), status.toRawUTF8());
    return ready ? 0 : 1;
}

static int testSessionCompareControls()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    SessionBar bar (*proc);
    bar.setSize (680, 120);
    bar.refresh();
    auto* before = dynamic_cast<juce::Button*> (bar.findChildWithID ("session-before"));
    auto* after = dynamic_cast<juce::Button*> (bar.findChildWithID ("session-after"));
    auto* play = dynamic_cast<ConsoleButton*> (bar.findChildWithID ("session-play"));
    auto* match = dynamic_cast<juce::Button*> (bar.findChildWithID ("session-level-match"));
    auto* bypass = dynamic_cast<juce::Button*> (bar.findChildWithID ("session-live-bypass"));
    auto* quickTest = dynamic_cast<juce::Button*> (bar.findChildWithID ("session-quick-mic-test"));
    if (before == nullptr || after == nullptr || play == nullptr || match == nullptr || bypass == nullptr || quickTest == nullptr) return 1;
    auto& params = proc->getAPVTS();
    auto value = [&] (const char* id) { return params.getRawParameterValue (id)->load() > .5f; };
    bool ok = ! before->getBounds().intersects (after->getBounds())
           && ! play->isEnabled() && play->fill == mfui::kControl
           && ! after->getBounds().intersects (match->getBounds())
           && ! quickTest->getBounds().intersects (before->getBounds())
           && ! quickTest->getBounds().intersects (after->getBounds())
           && ! match->getBounds().intersects (bypass->getBounds())
           && bar.getLocalBounds().contains (match->getBounds());
    int quickTestClicks = 0;
    bar.onQuickTest = [&] { ++quickTestClicks; };
    quickTest->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    ok = ok && quickTestClicks == 1 && quickTest->getButtonText() == "Voice test";
    bar.setQuickTestState (SessionBar::QuickTestState::starting);
    ok = ok && quickTest->getButtonText() == "Starting..." && ! quickTest->isEnabled();
    bar.setQuickTestState (SessionBar::QuickTestState::recording);
    ok = ok && quickTest->getButtonText() == "Stop test" && quickTest->isEnabled();
    bar.setQuickTestState (SessionBar::QuickTestState::processing);
    ok = ok && quickTest->getButtonText() == "Preparing..." && ! quickTest->isEnabled();
    bar.setQuickTestState (SessionBar::QuickTestState::ready);
    ok = ok && quickTest->getButtonText() == "Voice test";
    before->onClick();
    ok = ok && value (pid::compareDry) && before->getToggleState() && ! after->getToggleState();
    after->onClick();
    ok = ok && ! value (pid::compareDry) && ! before->getToggleState() && after->getToggleState();
    match->setToggleState (true, juce::sendNotificationSync);
    ok = ok && value (pid::compareMatch);
    bypass->setToggleState (true, juce::sendNotificationSync);
    ok = ok && value (pid::liveBypass) && ! value (pid::compareDry);
    params.getParameter (pid::compareDry)->setValueNotifyingHost (1.0f);
    bar.refresh();
    ok = ok && before->getToggleState() && ! after->getToggleState() && value (pid::liveBypass);
    if (! ok)
        std::printf ("FAIL: session compare controls (before=%d after=%d match=%d bypass=%d param=%d compare=%d)\n",
                     before->getToggleState(), after->getToggleState(), match->getToggleState(),
                     bypass->getToggleState(), value (pid::liveBypass), value (pid::compareDry));
    return ok ? 0 : 1;
}

static int testMeterGuidance()
{
    MeterCard meter;
    auto tooltip = meter.getTooltip();
    bool ok = tooltip.contains ("integrated LUFS")
           && tooltip.contains ("estimated true peak in dBTP")
           && tooltip.contains ("lower the output level to leave headroom")
           && ! tooltip.contains ("No live input");
    meter.setInputGuidance (true, false);
    tooltip = meter.getTooltip();
    ok = ok && tooltip.contains ("Check the host's input selection and track routing");
    meter.setInputGuidance (true, true);
    tooltip = meter.getTooltip();
    ok = ok && tooltip.contains ("use Mic check")
           && ! tooltip.contains ("host's input selection");
    meter.setInputGuidance (false, true);
    ok = ok && ! meter.getTooltip().contains ("No live input");
    if (! ok)
        std::printf ("FAIL: meter guidance tooltip did not match current signal context\n");
    return ok ? 0 : 1;
}

static int testKeyboardFocusForProcessingControls()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    ModulePanel compressor (*proc, "Compressor", "Test compressor controls");
    ModulePanel voiceFx (*proc, "Voice FX", "Test voice effect controls");
    int sliders = 0, choices = 0, toggles = 0;
    bool ok = true;
    for (auto* panel : { &compressor, &voiceFx })
    {
        for (int i = 0; i < panel->getNumChildComponents(); ++i)
        {
            auto* child = panel->getChildComponent (i);
            if (auto* slider = dynamic_cast<juce::Slider*> (child))
            {
                ++sliders;
                ok = ok && slider->getWantsKeyboardFocus();
                ok = ok && dynamic_cast<ConsoleSlider*> (slider) != nullptr;
            }
            if (auto* choice = dynamic_cast<juce::ComboBox*> (child))
            {
                ++choices;
                ok = ok && choice->getWantsKeyboardFocus();
            }
            if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child))
            {
                ++toggles;
                ok = ok && toggle->getWantsKeyboardFocus();
            }
        }
    }
    ok = ok && sliders > 0 && choices > 0 && toggles > 0;
    if (! ok)
        std::printf ("FAIL: Advanced processing controls are not keyboard reachable\n");
    return ok ? 0 : 1;
}

static int testCalibrationCompletionFeedback()
{
    turdpolish::CalibrationResult result;
    result.valid = true;
    result.hasMeasuredLevels = true;
    result.noiseFloorDb = -54.0f;
    result.pauseFloorDb = -53.0f;
    result.snrDb = 18.5f;
    result.dynamicSpreadDb = 9.0f;
    result.noisePsd.fill (0.001f);
    auto fitsFooter = [] (const juce::String& text)
    {
        return mfui::uiFont (11.5f, true).getStringWidthFloat (text) <= 440.0f;
    };

    const auto good = mfui::calibrationCompletionFeedback (result);
    bool ok = good.contains ("18.5 dB") && good.contains ("Before/After") && fitsFooter (good);
    result.snrDb = 8.5f;
    const auto lowSnr = mfui::calibrationCompletionFeedback (result);
    ok = ok && lowSnr.contains ("8.5 dB") && lowSnr.contains ("Move closer") && fitsFooter (lowSnr);

    result.snrDb = 20.0f;
    result.speechTake.clipped = true;
    result.speechTake.peakDb = -0.2f;
    const auto clippedSpeech = mfui::calibrationCompletionFeedback (result);
    ok = ok && clippedSpeech.contains ("-0.2 dBFS") && clippedSpeech.contains ("recalibrate")
        && fitsFooter (clippedSpeech);

    result.speechTake.clipped = false;
    result.noiseTake.clipped = true;
    result.noiseTake.peakDb = -0.1f;
    auto clippedNoise = mfui::calibrationCompletionFeedback (result);
    ok = ok && clippedNoise.contains ("retake noise") && fitsFooter (clippedNoise);

    result.noiseTake.clipped = false;
    result.noisePsd.fill (0.0f);
    auto noNoiseProfile = mfui::calibrationCompletionFeedback (result);
    ok = ok && noNoiseProfile.contains ("Noise profile unavailable") && fitsFooter (noNoiseProfile);
    result.noisePsd.fill (0.001f);
    result.pauseFloorDb = -45.0f;
    auto noiseChanged = mfui::calibrationCompletionFeedback (result);
    ok = ok && noiseChanged.contains ("Room noise changed") && fitsFooter (noiseChanged);

    result.pauseFloorDb = -53.0f;
    result.usedLoudTake = false;
    result.dynamicSpreadDb = 19.0f;
    auto levelSpread = mfui::calibrationCompletionFeedback (result);
    ok = ok && levelSpread.contains ("optional loud take") && fitsFooter (levelSpread);
    std::printf ("CALIBRATION completion feedback: %s\n", ok ? "ok" : "failed");
    return ok ? 0 : 1;
}

static int testResetConfirmationCancel()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    auto* gain = proc->getAPVTS().getParameter (pid::outputGain);
    if (gain == nullptr) return 1;
    gain->setValueNotifyingHost (gain->convertTo0to1 (-6.0f));
    const float gainBefore = gain->getValue();

    std::unique_ptr<TurdPolishAudioProcessorEditor> editor (
        dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    if (editor == nullptr)
    {
        std::printf ("FAIL: reset confirmation editor missing\n");
        return 1;
    }
    editor->setSize (880, 720);
    auto findById = [] (auto&& self, juce::Component& parent, const juce::String& id) -> juce::Component*
    {
        if (parent.getComponentID() == id) return &parent;
        for (int i = 0; i < parent.getNumChildComponents(); ++i)
            if (auto* found = self (self, *parent.getChildComponent (i), id)) return found;
        return nullptr;
    };
    auto* reset = dynamic_cast<juce::Button*> (findById (findById, *editor, "reset-sound-settings"));
    if (reset == nullptr)
    {
        std::printf ("FAIL: reset confirmation button missing\n");
        return 1;
    }

    auto& lookAndFeel = juce::LookAndFeel::getDefaultLookAndFeel();
    const bool useNativeAlerts = lookAndFeel.isUsingNativeAlertWindows();
    lookAndFeel.setUsingNativeAlertWindows (false);
    reset->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    auto* alert = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
    const bool confirmationShown = alert != nullptr
        && alert->getButton ("Reset") != nullptr && alert->getButton ("Cancel") != nullptr;
    if (alert != nullptr && alert->getButton ("Cancel") != nullptr)
        alert->triggerButtonClick ("Cancel");
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    lookAndFeel.setUsingNativeAlertWindows (useNativeAlerts);

    const bool unchanged = std::abs (gain->getValue() - gainBefore) < 1.0e-6f;
    const bool ok = confirmationShown && unchanged;
    if (! ok)
        std::printf ("FAIL: reset confirmation cancel (shown=%d unchanged=%d)\n",
                     confirmationShown ? 1 : 0, unchanged ? 1 : 0);
    editor.reset();
    return ok ? 0 : 1;
}

static int testSimpleAdvancedMode()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    std::unique_ptr<TurdPolishAudioProcessorEditor> editor (
        dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    if (editor == nullptr) return 1;
    editor->setSize (800, 640);

    auto findById = [] (auto&& self, juce::Component& parent, const juce::String& id) -> juce::Component*
    {
        if (parent.getComponentID() == id) return &parent;
        for (int i = 0; i < parent.getNumChildComponents(); ++i)
            if (auto* found = self (self, *parent.getChildComponent (i), id)) return found;
        return nullptr;
    };
    auto* mode = dynamic_cast<juce::Button*> (findById (findById, *editor, "sound-mode-toggle"));
    auto* primary = dynamic_cast<juce::Button*> (findById (findById, *editor, "primary-mic-setup"));
    auto* reset = dynamic_cast<juce::Button*> (findById (findById, *editor, "reset-sound-settings"));
    auto* disclosure = dynamic_cast<DisclosureButton*> (
        findById (findById, *editor, "sound-controls-disclosure"));
    auto* overview = findById (findById, *editor, "simple-chain-overview");
    if (mode == nullptr || primary == nullptr || reset == nullptr || disclosure == nullptr || overview == nullptr)
    {
        std::printf ("FAIL: simple/advanced mode controls missing\n");
        return 1;
    }

    const bool simpleStartup = mode->getButtonText() == "Advanced" && primary->isVisible()
        && primary->getButtonText() == "Set up mic"
        && ! disclosure->getToggleState() && overview->isVisible() && reset->isVisible();
    const bool layoutFits = ! mode->getBounds().intersects (reset->getBounds())
        && ! primary->getBounds().intersects (mode->getBounds());
    auto simpleImage = editor->createComponentSnapshot (editor->getLocalBounds(), true);
    juce::File simpleImageFile ("build/ui_simple_mode.png");
    simpleImageFile.deleteFile();
    juce::FileOutputStream simpleImageStream (simpleImageFile);
    juce::PNGImageFormat simplePng;
    const bool simpleSnapshotSaved = simpleImageStream.openedOk()
        && simplePng.writeImageToStream (simpleImage, simpleImageStream);
    editor->setSize (1366, 768);
    const bool wideLayoutFits = mode->isVisible() && primary->isVisible() && reset->isVisible()
        && ! mode->getBounds().intersects (reset->getBounds())
        && ! primary->getBounds().intersects (mode->getBounds());
    auto wideImage = editor->createComponentSnapshot (editor->getLocalBounds(), true);
    juce::File wideImageFile ("build/ui_simple_mode_wide.png");
    wideImageFile.deleteFile();
    juce::FileOutputStream wideImageStream (wideImageFile);
    const bool wideSnapshotSaved = wideImageStream.openedOk()
        && simplePng.writeImageToStream (wideImage, wideImageStream);
    editor->setSize (800, 640);
    mode->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    const bool advancedVisible = mode->getButtonText() == "Simple"
        && disclosure->getToggleState() && ! overview->isVisible() && reset->isVisible();
    mode->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    const bool simpleRestored = mode->getButtonText() == "Advanced"
        && ! disclosure->getToggleState() && overview->isVisible();

    const auto gateId = "chain-overview-" + juce::String ((int) Module::gate);
    auto* gate = dynamic_cast<juce::Button*> (findById (findById, *editor, gateId));
    if (gate != nullptr && gate->isVisible()) gate->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    const bool selectingModuleOpensAdvanced = gate != nullptr && ! overview->isVisible()
        && mode->getButtonText() == "Simple" && disclosure->getToggleState();
    const bool ok = simpleStartup && layoutFits && simpleSnapshotSaved && wideLayoutFits && wideSnapshotSaved
        && advancedVisible && simpleRestored
        && selectingModuleOpensAdvanced;
    if (! ok)
        std::printf ("FAIL: simple/advanced mode (startup=%d layout=%d screenshot=%d wide=%d/%d advanced=%d return=%d select=%d)\n",
                     simpleStartup ? 1 : 0, layoutFits ? 1 : 0, simpleSnapshotSaved ? 1 : 0,
                     wideLayoutFits ? 1 : 0, wideSnapshotSaved ? 1 : 0,
                     advancedVisible ? 1 : 0, simpleRestored ? 1 : 0, selectingModuleOpensAdvanced ? 1 : 0);
    editor.reset();
    return ok ? 0 : 1;
}

static int testMicConnectionCheck()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    bool signalCheckOpened = false;
    proc->setSignalCheckHandler ([&] (juce::Component&) { signalCheckOpened = true; });
    proc->setMicStatusHandlers ([]
    {
        return StandaloneMicStatus { "In Discord or a recorder, choose CABLE Output (VB-Audio Virtual Cable)",
                                     {}, false, "USB microphone", "CABLE Input (VB-Audio Virtual Cable)" };
    }, {});

    std::unique_ptr<TurdPolishAudioProcessorEditor> editor (
        dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    if (editor == nullptr) return 1;
    editor->setSize (800, 640);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);

    auto findById = [] (auto&& self, juce::Component& parent, const juce::String& id) -> juce::Component*
    {
        if (parent.getComponentID() == id) return &parent;
        for (int i = 0; i < parent.getNumChildComponents(); ++i)
            if (auto* found = self (self, *parent.getChildComponent (i), id)) return found;
        return nullptr;
    };
    auto* check = dynamic_cast<juce::Button*> (findById (findById, *editor, "microphone-connection-check"));
    auto* status = dynamic_cast<juce::Label*> (findById (findById, *editor, "microphone-route-status"));
    auto* liveState = dynamic_cast<juce::Button*> (findById (findById, *editor, "microphone-live-state"));
    auto* shortcuts = dynamic_cast<juce::Button*> (findById (findById, *editor, "keyboard-shortcuts"));
    const bool controlsPresent = check != nullptr && status != nullptr && liveState != nullptr && shortcuts != nullptr;
    if (! controlsPresent)
    {
        std::printf ("FAIL: microphone connection controls missing\n");
        return 1;
    }

    const bool hintVisible = status->getText() == "Other apps: CABLE Output (VB-Audio Virtual Cable)";
    const bool layoutFits = ! check->getBounds().intersects (status->getBounds())
        && ! check->getBounds().intersects (liveState->getBounds())
        && ! check->getBounds().intersects (shortcuts->getBounds());
    auto micImage = editor->createComponentSnapshot (editor->getLocalBounds(), true);
    juce::File micImageFile ("build/ui_mic_connection.png");
    micImageFile.deleteFile();
    juce::FileOutputStream micImageStream (micImageFile);
    juce::PNGImageFormat micPng;
    const bool micSnapshotSaved = micImageStream.openedOk() && micPng.writeImageToStream (micImage, micImageStream);
    check->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    const bool ok = check->isVisible() && status->isVisible() && hintVisible
        && layoutFits && micSnapshotSaved && signalCheckOpened;
    if (! ok)
        std::printf ("FAIL: microphone connection check (visible=%d hint=%d layout=%d screenshot=%d opened=%d text=%s)\n",
                     check->isVisible() ? 1 : 0, hintVisible ? 1 : 0, layoutFits ? 1 : 0,
                     micSnapshotSaved ? 1 : 0, signalCheckOpened ? 1 : 0, status->getText().toRawUTF8());
    editor.reset();
    return ok ? 0 : 1;
}

static int testChainOverview()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    ChainOverview overview (*proc);
    overview.setSize (760, ChainOverview::preferredHeight);
    auto button = [&] (Module id)
    {
        return dynamic_cast<juce::Button*> (overview.findChildWithID ("chain-overview-" + juce::String ((int) id)));
    };
    auto* gate = button (Module::gate);
    auto* plosive = button (Module::plosive);
    auto* limiter = button (Module::limiter);
    auto* pitch = button (Module::pitch);
    if (gate == nullptr || plosive == nullptr || limiter == nullptr || pitch == nullptr) return 1;
    auto& params = proc->getAPVTS();
    params.getParameter (pid::gateEnabled)->setValueNotifyingHost (1.0f);
    params.getParameter (pid::plosiveEnabled)->setValueNotifyingHost (0.0f);
    overview.refresh();
    bool ok = gate->isVisible() && ! plosive->isVisible() && limiter->isVisible() && ! pitch->isVisible();
    int selected = -1;
    overview.onSelect = [&] (int id) { selected = id; };
    gate->onClick();
    ok = ok && selected == (int) Module::gate;
    params.getParameter (pid::plosiveEnabled)->setValueNotifyingHost (1.0f);
    overview.refresh();
    ok = ok && plosive->isVisible() && overview.getLocalBounds().contains (plosive->getBounds())
            && ! gate->getBounds().intersects (plosive->getBounds());
    if (! ok) std::printf ("FAIL: chain overview controls\n");
    return ok ? 0 : 1;
}

static int testSimpleSoundControls()
{
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    ChainOverview overview (*proc);
    overview.setSize (760, ChainOverview::preferredHeight);
    auto* noise = dynamic_cast<juce::ComboBox*> (overview.findChildWithID ("simple-background-noise"));
    auto* clarity = dynamic_cast<juce::ComboBox*> (overview.findChildWithID ("simple-speech-clarity"));
    auto* voice = dynamic_cast<juce::Slider*> (overview.findChildWithID ("simple-voice-level"));
    if (noise == nullptr || clarity == nullptr || voice == nullptr) return 1;

    bool ok = noise->getNumItems() == 4 && clarity->getNumItems() == 4
        && noise->getBounds().getRight() < clarity->getBounds().getX()
        && clarity->getBounds().getRight() < voice->getBounds().getX()
        && overview.getLocalBounds().contains (voice->getBounds());

    noise->setSelectedId (2, juce::sendNotificationSync);
    ok = ok && proc->getAPVTS().getRawParameterValue (pid::nrEnabled)->load() > 0.5f
        && std::abs (proc->getAPVTS().getRawParameterValue (pid::nrStrength)->load() - 0.50f) < 0.02f;
    noise->setSelectedId (3, juce::sendNotificationSync);
    ok = ok && std::abs (proc->getAPVTS().getRawParameterValue (pid::nrStrength)->load() - 0.80f) < 0.02f;
    noise->setSelectedId (1, juce::sendNotificationSync);
    ok = ok && proc->getAPVTS().getRawParameterValue (pid::nrEnabled)->load() < 0.5f;

    clarity->setSelectedId (3, juce::sendNotificationSync);
    ok = ok && proc->getAPVTS().getRawParameterValue (pid::clarityEnabled)->load() > 0.5f
        && std::abs (proc->getAPVTS().getRawParameterValue (pid::clarityAmount)->load() - 0.65f) < 0.02f;
    clarity->setSelectedId (1, juce::sendNotificationSync);
    ok = ok && proc->getAPVTS().getRawParameterValue (pid::clarityEnabled)->load() < 0.5f;

    voice->setValue (-4.5, juce::sendNotificationSync);
    ok = ok && std::abs (proc->getAPVTS().getRawParameterValue (pid::outputGain)->load() + 4.5f) < 0.11f;
    auto* customAmount = proc->getAPVTS().getParameter (pid::clarityAmount);
    auto* customEnabled = proc->getAPVTS().getParameter (pid::clarityEnabled);
    customAmount->setValueNotifyingHost (customAmount->convertTo0to1 (0.48f));
    customEnabled->setValueNotifyingHost (1.0f);
    overview.refresh();
    ok = ok && clarity->getSelectedId() == 4;

    if (! ok) std::printf ("FAIL: bounded simple sound controls\n");
    return ok ? 0 : 1;
}

static int testSessionPreviewQueue()
{
    SessionPreviewQueue queue;
    const std::array<float, 4> left { 1.0f, 2.0f, 3.0f, 4.0f };
    const std::array<float, 4> right { -1.0f, -2.0f, -3.0f, -4.0f };
    std::array<float, 4> outLeft {}, outRight {};
    bool ok = queue.write (left.data(), right.data(), left.size()) == left.size()
        && queue.readFrames (outLeft.data(), outRight.data(), outLeft.size()) == outLeft.size()
        && outLeft == left && outRight == right
        && queue.readFrames (outLeft.data(), outRight.data(), outLeft.size()) == 0;
    ok = ok && queue.write (left.data(), right.data(), left.size()) == left.size();
    queue.requestFlush();
    ok = ok && queue.readFrames (outLeft.data(), outRight.data(), outLeft.size()) == 0;
    ok = ok && queue.write (left.data(), right.data(), left.size()) == left.size();
    queue.requestFlush();
    ok = ok && queue.write (right.data(), left.data(), right.size()) == right.size()
        && queue.readFrames (outLeft.data(), outRight.data(), outLeft.size()) == outLeft.size()
        && outLeft == right && outRight == left;

    std::vector<float> source (SessionPreviewQueue::capacityFrames);
    std::vector<float> captured (SessionPreviewQueue::capacityFrames);
    for (std::size_t i = 0; i < source.size(); ++i) source[i] = (float) i;
    ok = ok && queue.write (source.data(), source.data(), source.size()) == source.size();
    const auto firstPart = source.size() - 3;
    ok = ok && queue.readFrames (captured.data(), nullptr, firstPart) == firstPart
        && std::equal (captured.begin(), captured.begin() + firstPart, source.begin());

    const std::array<float, 6> wrapped { 10000, 10001, 10002, 10003, 10004, 10005 };
    ok = ok && queue.write (wrapped.data(), wrapped.data(), wrapped.size()) == wrapped.size();
    std::array<float, 9> tailLeft {}, tailRight {};
    ok = ok && queue.readFrames (tailLeft.data(), tailRight.data(), tailLeft.size()) == tailLeft.size();
    for (int i = 0; i < 3; ++i)
        ok = ok && tailLeft[(size_t) i] == source[source.size() - 3 + (size_t) i]
            && tailRight[(size_t) i] == source[source.size() - 3 + (size_t) i];
    for (int i = 0; i < 6; ++i)
        ok = ok && tailLeft[(size_t) (i + 3)] == wrapped[(size_t) i]
            && tailRight[(size_t) (i + 3)] == wrapped[(size_t) i];
    if (! ok) std::printf ("FAIL: session preview queue ordering and wraparound\n");
    return ok ? 0 : 1;
}

static int testStandalonePrivateSessionPreview()
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    const juce::File directory ("build/session_private_test");
    directory.deleteRecursively();
    directory.createDirectory();
#ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", directory.getFullPathName().toRawUTF8());
#endif
    proc->setPlayConfigDetails (2, 2, sampleRate, blockSize);
    proc->prepareToPlay (sampleRate, blockSize);
    auto* monitor = proc->getAPVTS().getParameter (pid::monitorEnabled);
    auto* compare = proc->getAPVTS().getParameter (pid::compareDry);
    monitor->setValueNotifyingHost (1.0f);
    compare->setValueNotifyingHost (1.0f);

    SessionPreviewQueue preview;
    bool previewDeviceOpen = false;
    proc->setSessionPreviewHandler ([&] (bool enabled)
    {
        previewDeviceOpen = enabled;
        return true;
    });
    proc->setSessionPreviewBlockHandler ([&] (const float* const* channels, int numChannels, int numSamples)
    {
        preview.write (numChannels > 0 ? channels[0] : nullptr,
                       numChannels > 1 ? channels[1] : nullptr, (std::size_t) numSamples);
    });

    juce::MidiBuffer midi;
    proc->requestSessionStart (0.34);
    int position = 0;
    for (int block = 0; block < 40; ++block)
    {
        juce::AudioBuffer<float> input (2, blockSize);
        for (int i = 0; i < blockSize; ++i)
        {
            const float sample = 0.22f * std::sin (2.0f * juce::MathConstants<double>::pi * 330.0
                                                   * (double) (position + i) / sampleRate);
            input.setSample (0, i, sample);
            input.setSample (1, i, sample);
        }
        proc->processBlock (input, midi);
        position += blockSize;
    }
    proc->requestSessionStop();
    { juce::AudioBuffer<float> flush (2, blockSize); proc->processBlock (flush, midi); }
    juce::String status;
    bool ok = proc->finalizeSession (&status) && proc->hasSession();

    ok = proc->setPrivateSessionPreviewEnabled (true) && ok && previewDeviceOpen;
    proc->requestSessionPlay();
    std::array<float, blockSize> previewLeft {}, previewRight {};
    double previewPower = 0.0;
    int previewFrames = 0;
    float outputPeak = 0.0f;
    for (int block = 0; block < 50; ++block)
    {
        juce::AudioBuffer<float> output (2, blockSize);
        output.clear();
        proc->processBlock (output, midi);
        for (int i = 0; i < blockSize; ++i)
            outputPeak = std::max (outputPeak, std::abs (output.getSample (0, i)));
        const auto read = preview.readFrames (previewLeft.data(), previewRight.data(), blockSize);
        for (std::size_t i = 0; i < read; ++i)
        {
            previewPower += (double) previewLeft[i] * previewLeft[i];
            ++previewFrames;
        }
        if (block > 2 && ! proc->isSessionPlaying()) break;
    }
    ok = proc->setPrivateSessionPreviewEnabled (false) && ok && ! previewDeviceOpen;
    const double previewRms = previewFrames > 0 ? std::sqrt (previewPower / previewFrames) : 0.0;
    ok = ok && outputPeak < 1.0e-6f && previewRms > 0.03;
    // A block rendered without local delivery must never fall through to the virtual mic.
    proc->requestSessionPlay();
    juce::AudioBuffer<float> undelivered (2, blockSize);
    undelivered.clear();
    proc->processBlock (undelivered, midi);
    ok = ok && proc->isSessionPlaying()
            && undelivered.getMagnitude (0, blockSize) < 1.0e-6f;
    if (! ok)
        std::printf ("FAIL: standalone private session preview (out %.6f, local %.4f, frames %d)\n",
                     outputPeak, previewRms, previewFrames);
    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 4 && juce::String (argv[1]) == "--export-worker")
        return runExportWorker (juce::File (argv[2]), juce::String (argv[3]).getIntValue());
    if (argc == 2 && juce::String (argv[1]) == "--test-concurrent-exports")
        return testConcurrentExports();
    int fails = testRealtimeSessionOwnership();
    fails += testSessionPreviewQueue();
    fails += testStandalonePrivateSessionPreview();
    fails += testQuickVoiceTestCapture();
    fails += testSessionCompareControls();
    fails += testMeterGuidance();
    fails += testKeyboardFocusForProcessingControls();
    fails += testCalibrationCompletionFeedback();
    fails += testResetConfirmationCancel();
    fails += testSimpleAdvancedMode();
    fails += testMicConnectionCheck();
    fails += testChainOverview();
    fails += testSimpleSoundControls();
    fails += testConcurrentExports();
    fails += testVoiceDynamicsIntegration();
    fails += testExpandedChain();
    fails += testFactoryPresetConsistency();
    fails += testGroupedOrder();
    fails += testEffectCardRemoval();
    fails += testSuperstarPitch();
    fails += saveCurrentConsoleSnapshot();
    const double sr = 48000.0;
    auto speech = makeSyntheticSpeech (sr);

    auto proc = std::make_unique<TurdPolishAudioProcessor>();
    proc->setPlayConfigDetails (2, 2, sr, 512);
    proc->prepareToPlay (sr, 512);
    std::printf ("PROC latency=%d samples (%.1f ms) at 48 kHz\n", proc->getLatencySamples(),
                 proc->getLatencySamples() / sr * 1000.0);

    // ---- guided calibration: three independent takes (noise, speech, loud) ----
    const juce::File calDir ("build/cal_session_test");
    calDir.deleteRecursively();
    calDir.createDirectory();
#ifdef _WIN32
    _putenv_s ("TURDPOLISH_SESSION_DIR", calDir.getFullPathName().toRawUTF8());
#endif
    const int block = 512;
    auto makeNoiseTake = [&] (double seconds, uint32_t seed, bool withClick)
    {
        const int total = (int) (seconds * sr);
        std::vector<float> x ((size_t) total, 0.0f);
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
        for (int n = 0; n < total; ++n) x[(size_t) n] = rnd() * 0.0012f;
        if (withClick)
        {
            const int c = (int) (1.5 * sr);
            const int clickLen = (int) (0.002 * sr);
            for (int i = 0; i < clickLen && c + i < total; ++i)
                x[(size_t) (c + i)] += 0.03f * std::exp (-(float) i / (0.0004f * (float) sr));
        }
        return x;
    };
    auto makeLoudTake = [&] (double seconds)
    {
        const int total = (int) (seconds * sr);
        std::vector<float> x ((size_t) total, 0.0f);
        float peak = 0.0f;
        for (int n = 0; n < total; ++n)
        {
            const double t = (double) n / sr;
            const float phase = (float) std::fmod (t, 0.8) / 0.8f;
            const float env = std::min (1.0f, phase * 12.0f) * std::min (1.0f, (1.0f - phase) * 10.0f);
            float s = 0.0f;
            for (int h = 1; h <= 20; ++h)
                s += std::sin (2.0f * juce::MathConstants<float>::pi * 160.0f * (float) h * (float) t + (float) h) / (float) h;
            x[(size_t) n] = s * env;
            peak = std::max (peak, std::abs (x[(size_t) n]));
        }
        const float gain = 0.78f / std::max (peak, 1.0e-6f);
        for (auto& v : x) v *= gain;
        return x;
    };
    auto captureTake = [&] (TurdPolishAudioProcessor& p, CalibrationTake take, const std::vector<float>& audio,
                             juce::String* err = nullptr)
    {
        p.requestCalibrationStart (take);
        int pos = 0;
        bool started = false, feedOk = true;
        while (pos < (int) audio.size())
        {
            const int n = std::min (block, (int) audio.size() - pos);
            feedOk = feedOk && feedBlock (p, audio.data(), pos, n);
            pos += n;
            if (p.isCalRecording()) started = true;
            else if (started) break;
        }
        if (! feedOk || ! started || ! p.isAnalysisReady()) return false;
        return p.storeCalibrationTake (take, err);
    };

    const auto noiseA = makeNoiseTake (4.0, 777u, true);
    const auto noiseB = makeNoiseTake (4.0, 4242u, true);
    const auto loudTake = makeLoudTake (5.0);

    bool ok = true;
    juce::String takeErr;
    const bool tookNoise = captureTake (*proc, CalibrationTake::noise, noiseA, &takeErr);
    const bool tookSpeech = captureTake (*proc, CalibrationTake::speech, speech, &takeErr);
    const bool noLoudYet = ! proc->hasCalibrationTake (CalibrationTake::loud);
    std::printf ("PROC takes: noise=%d(%.2fs) speech=%d(%.2fs) loud=%d ready=%d\n",
                 proc->hasCalibrationTake (CalibrationTake::noise) ? 1 : 0,
                 proc->getCalibrationTakeSeconds (CalibrationTake::noise),
                 proc->hasCalibrationTake (CalibrationTake::speech) ? 1 : 0,
                 proc->getCalibrationTakeSeconds (CalibrationTake::speech),
                 proc->hasCalibrationTake (CalibrationTake::loud) ? 1 : 0,
                 proc->hasCalibrationTakesForAnalysis() ? 1 : 0);
    ok = ok && tookNoise && tookSpeech && noLoudYet && proc->hasCalibrationTakesForAnalysis()
         && std::abs (proc->getCalibrationTakeSeconds (CalibrationTake::noise) - 4.0f) < 0.01f
         && std::abs (proc->getCalibrationTakeSeconds (CalibrationTake::speech) - 8.0f) < 0.01f
         && takeErr.isEmpty();
    if (! ok) { std::printf ("FAIL: processing or guided take capture failed (%s)\n", takeErr.toRawUTF8()); ++fails; }

    // Background analysis (the editor's path) without the optional loud take:
    // noise 4 s + 250 ms gap + speech 8 s = 12.25 s session.
    // Calibration must restore output protection and audition the processed signal.
    proc->getAPVTS().getParameter (pid::limiterEnabled)->setValueNotifyingHost (0);
    proc->getAPVTS().getParameter (pid::compareDry)->setValueNotifyingHost (1);
    proc->getAPVTS().getParameter (pid::compareMatch)->setValueNotifyingHost (1);
    const bool analysisStarted = proc->startCalibrationAnalysis();
    if (! analysisStarted)
    {
        std::printf ("FAIL: could not start background calibration analysis\n");
        ++fails;
    }
    int waitedMs = 0;
    while (proc->isCalibrationAnalysisRunning() && waitedMs < 20000)
    {
        juce::Thread::sleep (2);
        waitedMs += 2;
    }
    const bool wasPending = proc->hasPendingCalibrationResult();
    auto collected = proc->collectCalibrationAnalysis();
    const bool secondCollectEmpty = proc->collectCalibrationAnalysis() == nullptr;
    std::printf ("PROC async calibration: started=%d waited=%d ms pending=%d collected=%d secondCollectNull=%d\n",
                 analysisStarted ? 1 : 0, waitedMs, wasPending ? 1 : 0,
                 collected != nullptr ? 1 : 0, secondCollectEmpty ? 1 : 0);
    if (collected == nullptr || ! wasPending || ! secondCollectEmpty)
    {
        std::printf ("FAIL: async calibration result handoff\n");
        ++fails;
    }
    CalibrationResult res = collected != nullptr ? *collected : CalibrationResult {};
    std::printf ("PROC calibration valid=%d usedLoud=%d notes=%zu\n", res.valid ? 1 : 0,
                 res.usedLoudTake ? 1 : 0, res.notes.size());
    if (! res.valid) { std::printf ("FAIL: calibration invalid: %s\n", res.error.c_str()); ++fails; }
    if (proc->getAPVTS().getRawParameterValue (pid::limiterEnabled)->load() < .5f
        || proc->getAPVTS().getRawParameterValue (pid::compareDry)->load() > .5f
        || proc->getAPVTS().getRawParameterValue (pid::compareMatch)->load() > .5f)
    { std::printf ("FAIL: calibration safety and audition settings\n"); ++fails; }
    if (res.valid && (res.usedLoudTake || std::abs (res.noiseTake.durationSec - 4.0f) > 0.01f
                      || std::abs (res.speechTake.durationSec - 8.0f) > 0.01f))
    {
        std::printf ("FAIL: skip-loud calibration summary mismatch\n");
        ++fails;
    }
    for (auto& n : res.notes) std::printf ("  %s\n", n.c_str());

    // The guided takes double as the initial A/B session (no auto-save).
    {
        const bool hasSess = proc->hasSession();
        const float dur = proc->getSessionDurationSeconds();
        const auto wave = proc->getSessionWaveformMinMax (64, false);
        float wavePeak = 0.0f;
        for (float v : wave) wavePeak = std::max (wavePeak, std::abs (v));
        const int autoSaved = calDir.findChildFiles (juce::File::findFiles, false, "*.wav").size();
        std::printf ("PROC calibration session: has=%d dur=%.2fs waveBuckets=%d wavePeak=%.2f autoSaved=%d\n",
                     hasSess ? 1 : 0, dur, (int) wave.size() / 2, wavePeak, autoSaved);
        if (! hasSess || std::abs (dur - 12.25f) > 0.05f || wave.size() != 64 * 2 || wavePeak < 0.5f
            || autoSaved != 0)
        {
            std::printf ("FAIL: calibration did not adopt the concatenated takes as the session\n");
            ++fails;
        }
    }

    // Re-record a single take (noise) without touching speech/loud takes, then add the
    // optional loud take and Recalibrate from the stored takes only (no new capture of
    // noise/speech). Session = 4 + 0.25 + 8 + 0.25 + 5 = 17.5 s.
    {
        const auto prevLatest = proc->getLatestResult();
        const float speechBefore = proc->getCalibrationTakeSeconds (CalibrationTake::speech);
        const bool noiseRetaken = captureTake (*proc, CalibrationTake::noise, noiseB, &takeErr);
        const bool loudTaken = captureTake (*proc, CalibrationTake::loud, loudTake, &takeErr);
        const bool speechKept = std::abs (proc->getCalibrationTakeSeconds (CalibrationTake::speech) - speechBefore) < 0.001f;
        const bool recalcStarted = proc->startCalibrationAnalysis (true);
        int w2 = 0;
        while (proc->isCalibrationAnalysisRunning() && w2 < 60000) { juce::Thread::sleep (2); w2 += 2; }
        auto recalc = proc->collectCalibrationAnalysis();
        std::printf ("PROC retake: noise=%d loud=%d speechKept=%d recalStarted=%d waited=%d ms\n",
                     noiseRetaken ? 1 : 0, loudTaken ? 1 : 0, speechKept ? 1 : 0,
                     recalcStarted ? 1 : 0, w2);
        if (! noiseRetaken || ! loudTaken || ! speechKept || ! recalcStarted || recalc == nullptr
            || ! recalc->valid || ! recalc->usedLoudTake || prevLatest == nullptr)
        {
            std::printf ("FAIL: per-take retake / loud take / Recalibrate\n");
            ++fails;
        }
        else
        {
            res = *recalc;
            const float dur = proc->getSessionDurationSeconds();
            std::printf ("PROC recalibrated: dur=%.2fs normalGR=%.2f loudLimGR=%.2f comp=%.2f:1 @ %.1f dB makeup %.1f\n",
                         dur, res.normalSpeechGrDb, res.loudLimiterGrDb, res.values.compRatio,
                         res.values.compThresholdDb, res.values.compMakeupDb);
            if (std::abs (dur - 17.5f) > 0.05f)
            {
                std::printf ("FAIL: recalibrated session duration\n");
                ++fails;
            }
        }
        for (auto& n : res.notes) std::printf ("  %s\n", n.c_str());
    }

    const float thr = proc->getAPVTS().getRawParameterValue (pid::gateThreshold)->load();
    const float la = proc->getAPVTS().getRawParameterValue (pid::gateLookahead)->load();
    const float ga = proc->getAPVTS().getRawParameterValue (pid::gateAttack)->load();
    std::printf ("PROC gate threshold param=%.1f lookahead=%.1f attack=%.1f\n", thr, la, ga);
    if (std::abs (thr - res.values.gateThresholdDb) > 0.2f) { std::printf ("FAIL: params not applied\n"); ++fails; }
    if (la < ga) { std::printf ("FAIL: lookahead < attack\n"); ++fails; }

    // process a speech burst after calibration and check that it comes through
    float outPeak = 0.0f;
    double outSq = 0.0; long outN = 0;
    const int speechStart = (int) (1.3 * sr);
    for (int b = 0; b < 40; ++b)
    {
        juce::AudioBuffer<float> buf (2, block);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const int idx = (speechStart + b * block + i) % (int) speech.size();
                buf.setSample (c, i, speech[(size_t) idx]);
            }
        juce::MidiBuffer midi;
        proc->processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) { std::printf ("FAIL: non-finite output\n"); ++fails; }
                if (c == 0) { outPeak = std::max (outPeak, std::abs (v)); outSq += (double) v * v; ++outN; }
            }
    }
    std::printf ("PROC speech output peak=%.3f (%.1f dBFS) rms=%.1f dBFS latency=%d\n", outPeak, gainToDb (outPeak),
                 (float) (10.0 * std::log10 (outSq / std::max (1L, outN) + 1e-12)), proc->getLatencySamples());
    if (outPeak < 0.05f) { std::printf ("FAIL: speech output too quiet\n"); ++fails; }

    // state save / restore
    juce::MemoryBlock state;
    proc->getStateInformation (state);
    auto proc2 = std::make_unique<TurdPolishAudioProcessor>();
    proc2->setPlayConfigDetails (2, 2, sr, 512);
    proc2->prepareToPlay (sr, 512);
    proc2->setStateInformation (state.getData(), (int) state.getSize());
    const float thr2 = proc2->getAPVTS().getRawParameterValue (pid::gateThreshold)->load();
    auto r2 = proc2->getLatestResult();
    std::printf ("STATE bytes=%zu restored threshold=%.1f profile=%d\n", state.getSize(), thr2, r2 != nullptr ? 1 : 0);
    if (std::abs (thr2 - thr) > 0.05f || r2 == nullptr) { std::printf ("FAIL: state restore\n"); ++fails; }

    // A/B compare: dry path must be time-aligned with processed path
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        const int lat = p->getLatencySamples();
        const int total = (int) sr; // 1 s
        std::vector<float> in ((size_t) total), out ((size_t) total, 0.0f);
        for (int n = 0; n < total; ++n)
            in[(size_t) n] = 0.02f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr)
                           + 0.01f * std::sin (2.0f * 3.14159265f * 1750.0f * (float) n / (float) sr);
        auto* cp = p->getAPVTS().getParameter (pid::liveBypass);
        cp->setValueNotifyingHost (1.0f);
        // Level matching is tested separately below; disable it so the raw path is compared 1:1.
        if (auto* cm = p->getAPVTS().getParameter (pid::compareMatch))
            cm->setValueNotifyingHost (0.0f);
        juce::MidiBuffer midi;
        for (int pos = 0; pos + block <= total; pos += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i) buf.setSample (c, i, in[(size_t) (pos + i)]);
            p->processBlock (buf, midi);
            for (int i = 0; i < block; ++i) out[(size_t) (pos + i)] = buf.getSample (0, i);
        }
        double err = 0.0, sig = 0.0;
        const int start = lat + 4096; // well after the 15 ms crossfade
        for (int n = start; n < total - block; ++n)
        {
            const double ref = in[(size_t) (n - lat)];
            const double d = out[(size_t) n] - ref;
            err += d * d; sig += ref * ref;
        }
        const float errDb = 10.0f * (float) std::log10 (err / std::max (sig, 1e-20));
        std::printf ("AB compare: latency=%d aligned dry error=%.1f dB\n", lat, errDb);
        if (errDb > -60.0f) { std::printf ("FAIL: A/B dry path not aligned\n"); ++fails; }

        // The session Before/After selector must not bypass live processing.
        auto sessionCompareOnly = std::make_unique<TurdPolishAudioProcessor>();
        sessionCompareOnly->setPlayConfigDetails (2, 2, sr, block);
        sessionCompareOnly->prepareToPlay (sr, block);
        for (auto* id : { pid::nrEnabled, pid::gateEnabled, pid::eqEnabled, pid::compEnabled,
                          pid::deessEnabled, pid::limiterEnabled, pid::dynamicEqEnabled, pid::riderEnabled,
                          pid::plosiveEnabled, pid::clickEnabled, pid::clarityEnabled, pid::echoEnabled,
                          pid::pitchEnabled, pid::fxEnabled, pid::reverbEnabled })
            if (auto* parameter = sessionCompareOnly->getAPVTS().getParameter (id))
                parameter->setValueNotifyingHost (0.0f);
        if (auto* parameter = sessionCompareOnly->getAPVTS().getParameter (pid::compareDry))
            parameter->setValueNotifyingHost (1.0f);
        if (auto* parameter = sessionCompareOnly->getAPVTS().getParameter (pid::outputGain))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (-12.0f));
        std::vector<float> processed ((size_t) total, 0.0f);
        juce::MidiBuffer independentMidi;
        for (int pos = 0; pos + block <= total; pos += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i) buf.setSample (c, i, in[(size_t) (pos + i)]);
            sessionCompareOnly->processBlock (buf, independentMidi);
            for (int i = 0; i < block; ++i) processed[(size_t) (pos + i)] = buf.getSample (0, i);
        }
        const double independentRatio = rmsOf (processed, lat + 4096, total - block)
                                      / std::max (1.0e-9, rmsOf (in, lat + 4096, total - block));
        if (std::abs (independentRatio - std::pow (10.0, -12.0 / 20.0)) > 0.035)
        {
            std::printf ("FAIL: session Before/After changed live processing (ratio %.3f)\n", independentRatio);
            ++fails;
        }
    }

    // Session level matching must leave both live output modes unchanged.
    {
        auto make = [&] (bool before, bool match)
        {
            auto p = std::make_unique<TurdPolishAudioProcessor>();
            p->setPlayConfigDetails (2, 2, sr, block);
            p->prepareToPlay (sr, block);
            if (auto* cp = p->getAPVTS().getParameter (pid::liveBypass))
                cp->setValueNotifyingHost (before ? 1.0f : 0.0f);
            if (auto* cm = p->getAPVTS().getParameter (pid::compareMatch))
                cm->setValueNotifyingHost (match ? 1.0f : 0.0f);
            // +6 dB makeup makes the wet side clearly louder than raw so the matcher has work to do.
            if (auto* mp = p->getAPVTS().getParameter (pid::compMakeup))
                mp->setValueNotifyingHost (mp->convertTo0to1 (6.0f));
            return p;
        };
        auto render = [&] (TurdPolishAudioProcessor& p, int totalSamples) -> std::vector<float>
        {
            std::vector<float> out ((size_t) totalSamples, 0.0f);
            juce::MidiBuffer midi;
            for (int pos = 0; pos + block <= totalSamples; pos += block)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const int n = pos + i;
                    const float v = 0.15f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr)
                                  + 0.06f * std::sin (2.0f * 3.14159265f * 1750.0f * (float) n / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < block; ++i) out[(size_t) (pos + i)] = buf.getSample (0, i);
            }
            return out;
        };
        const int totalSamples = (int) (2.5 * sr);
        for (const bool bypassed : { false, true })
        {
            const auto unmatched = render (*make (bypassed, false), totalSamples);
            const auto matched = render (*make (bypassed, true), totalSamples);
            if (unmatched != matched
                || rmsOf (unmatched, (int) sr, totalSamples) < 0.01)
            {
                std::printf ("FAIL: Session level matching changed live output (bypass=%d)\n", bypassed);
                ++fails;
            }
        }
    }

    // ---- live input diagnostics: digital silence is detected, signal clears it ----
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        auto feed = [&] (float freq, float amp, int blocksN)
        {
            juce::MidiBuffer midi;
            for (int b = 0; b < blocksN; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const float v = amp * std::sin (2.0f * 3.14159265f * freq * (float) (b * block + i) / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p->processBlock (buf, midi);
            }
        };
        feed (0.0f, 0.0f, (int) std::ceil (2.2 * sr / block));
        const bool silentFlag = p->isInputSilent();
        const auto wfSilent = p->getLiveInputWaveformMinMax (32);
        float silentPeak = 0.0f;
        for (float v : wfSilent) silentPeak = std::max (silentPeak, std::abs (v));
        feed (220.0f, 0.3f, 40);
        const bool clearedFlag = ! p->isInputSilent();
        const auto wfLive = p->getLiveInputWaveformMinMax (32);
        float livePeak = 0.0f;
        for (float v : wfLive) livePeak = std::max (livePeak, std::abs (v));
        std::printf ("INPUT diagnostics: silent=%d wfSilentPeak=%.3f cleared=%d liveBuckets=%d livePeak=%.2f\n",
                     silentFlag ? 1 : 0, silentPeak, clearedFlag ? 1 : 0, (int) wfLive.size() / 2, livePeak);
        if (! silentFlag || silentPeak > 1.0e-4f || ! clearedFlag || wfLive.size() != 64 || livePeak < 0.5f)
        {
            std::printf ("FAIL: live input diagnostics\n");
            ++fails;
        }
    }

    // ---- session recorder: record raw, finalize (auto-save raw + processed WAVs), audition ----
    {
        const juce::File dir ("build/session_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        proc->requestSessionStart();
        const int recSamples = (int) (3.2 * sr);
        bool feedOk = true;
        for (int pos = 0; pos + block <= recSamples; pos += block)
            feedOk = feedBlock (*proc, speech.data(), pos, block) && feedOk;
        proc->requestSessionStop();
        std::vector<float> zeros (block, 0.0f);
        feedBlock (*proc, zeros.data(), 0, block); // applies the stop request at the next block
        juce::String msg;
        const bool finalized = proc->finalizeSession (&msg);
        const float dur = proc->getSessionDurationSeconds();
        std::printf ("SESS capture ok=%d recording=%d finalized=%d has=%d dur=%.2fs msg=%s\n",
                     feedOk ? 1 : 0, proc->isSessionRecording() ? 1 : 0, finalized ? 1 : 0,
                     proc->hasSession() ? 1 : 0, dur, msg.toRawUTF8());
        if (! feedOk || ! finalized || ! proc->hasSession() || proc->isSessionRecording()
            || std::abs (dur - 3.2f) > 0.1f)
        {
            std::printf ("FAIL: session capture/finalize\n");
            ++fails;
        }

        auto rawFiles = dir.findChildFiles (juce::File::findFiles, false, "*-raw.wav");
        auto wetFiles = dir.findChildFiles (juce::File::findFiles, false, "*-processed.wav");
        if (rawFiles.size() != 1 || wetFiles.size() != 1)
        {
            std::printf ("FAIL: expected one raw + one processed WAV, got %d / %d\n", rawFiles.size(), wetFiles.size());
            ++fails;
        }
        auto rawWav = rawFiles.size() > 0 ? readWavMono (rawFiles[0]) : std::vector<float>();
        auto wetWav = wetFiles.size() > 0 ? readWavMono (wetFiles[0]) : std::vector<float>();
        if (! rawWav.empty())
        {
            auto restoredOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& restored = *restoredOwner;
            auto saved = proc->createPresetXml();
            juce::String status;
            bool loaded = false;
            const bool started = saved && restored.restorePresetXml (*saved, status)
                && restored.hasSavedCalibration() && ! restored.hasReferenceSource()
                && restored.startSessionImport (rawFiles[0]);
            bool finished = false;
            for (int i = 0; started && i < 500 && ! finished; ++i)
            {
                finished = restored.collectSessionImport (status, loaded);
                if (! finished) juce::Thread::sleep (10);
            }
            if (! started || ! finished || ! loaded || ! restored.hasReferenceSource()
                || ! restored.hasSavedCalibration() || std::abs (restored.getSessionDurationSeconds() - dur) > 0.01f)
            {
                std::printf ("FAIL: restore calibration and load raw WAV: %s\n", status.toRawUTF8());
                ++fails;
            }
        }
        float wetPeak = 0.0f;
        for (float v : wetWav) wetPeak = std::max (wetPeak, std::abs (v));
        const double rawRms = rmsOf (rawWav, 4096, (int) rawWav.size() - 4096);
        const double wetRms = rmsOf (wetWav, 4096, (int) wetWav.size() - 4096);
        double abDiff = 0.0;
        {
            const int n = std::min ((int) rawWav.size(), (int) wetWav.size());
            double s = 0.0;
            for (int i = 4096; i < n - 4096; ++i)
            {
                const double d = (double) wetWav[(size_t) i] - (double) rawWav[(size_t) i];
                s += d * d;
            }
            abDiff = std::sqrt (s / (double) std::max (1, n - 8192));
        }
        std::printf ("SESS wav raw=%zu (rms %.4f) wet=%zu (rms %.4f peak %.3f) raw-vs-wet diff rms %.4f\n",
                     rawWav.size(), rawRms, wetWav.size(), wetRms, wetPeak, abDiff);
        if (rawWav.empty() || wetWav.empty() || wetRms < 0.01 || wetPeak > 0.99f || abDiff < 0.002)
        {
            std::printf ("FAIL: session WAV export looks wrong\n");
            ++fails;
        }
        // raw capture must match the input around the middle (edge fades only affect the first/last 6 ms)
        if (! rawWav.empty())
        {
            double rawErr = 0.0;
            for (int i = 4096; i < recSamples - 4096 && i < (int) rawWav.size(); ++i)
                rawErr = std::max (rawErr, (double) std::abs (rawWav[(size_t) i] - speech[(size_t) i]));
            if (rawErr > 2.0e-4)
            {
                std::printf ("FAIL: raw capture differs from input (max err %.5f)\n", rawErr);
                ++fails;
            }
        }

        auto setCompare = [&] (bool before)
        {
            if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry))
                cp->setValueNotifyingHost (before ? 1.0f : 0.0f);
        };
        auto setMatch = [&] (bool on)
        {
            if (auto* cp = proc->getAPVTS().getParameter (pid::compareMatch))
                cp->setValueNotifyingHost (on ? 1.0f : 0.0f);
        };
        // First check the raw Before path in its original state (level matching off).
        setMatch (false);
        auto playSession = [&] (bool before, bool loop, double maxSeconds) -> std::vector<float>
        {
            setCompare (before);
            proc->setSessionLoop (loop);
            proc->requestSessionPlay();
            std::vector<float> out;
            const int maxBlocks = (int) std::ceil (maxSeconds * sr / block) + 2;
            juce::MidiBuffer midi;
            for (int b = 0; b < maxBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                proc->processBlock (buf, midi);
                for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
                if (b > 1 && ! proc->isSessionPlaying())
                {
                    // finish this block only; playback ended inside it
                    break;
                }
            }
            return out;
        };

        // Play After: output must reproduce the processed WAV throughout.
        auto playAfter = playSession (false, false, 5.0);
        const double afterErr = relErrorDb (playAfter, wetWav, 0, (int) wetWav.size() - 16);
        std::printf ("SESS play After: %zu samples, vs processed WAV error=%.1f dB\n", playAfter.size(), afterErr);
        if (afterErr > -60.0 || playAfter.size() < wetWav.size())
        {
            std::printf ("FAIL: session After playback does not match processed WAV\n");
            ++fails;
        }
        if (proc->isSessionPlaying())
        {
            std::printf ("FAIL: session playback did not stop at end\n");
            ++fails;
        }

        // Play Before: output must reproduce the raw WAV (latency-aligned, no delay).
        auto playBefore = playSession (true, false, 5.0);
        const double beforeErr = relErrorDb (playBefore, rawWav, 0, (int) rawWav.size() - 16);
        std::printf ("SESS play Before: %zu samples, vs raw WAV error=%.1f dB\n", playBefore.size(), beforeErr);
        if (beforeErr > -60.0 || playBefore.size() < rawWav.size())
        {
            std::printf ("FAIL: session Before playback does not match raw WAV\n");
            ++fails;
        }

        // Play Before again with level matching on: raw side RMS-matched to the processed WAV.
        setMatch (true);
        auto playBeforeMatched = playSession (true, false, 5.0);
        {
            const double gain = proc->getSessionMatchGain();
            const double rawR = rmsOf (rawWav, 0, (int) rawWav.size() - 16);
            const double wetR = rmsOf (wetWav, 0, (int) wetWav.size() - 16);
            const double matchedR = rmsOf (playBeforeMatched, 0, (int) rawWav.size() - 16);
            const double levelErrDb = 20.0 * std::log10 (std::max (1.0e-9, matchedR) / std::max (1.0e-9, wetR));
            const double gainErr = std::abs (matchedR / std::max (1.0e-9, rawR) - gain);
            std::printf ("SESS play Before (level matched): gain=%.3f rms raw=%.4f matched=%.4f wet=%.4f (matched vs wet %.2f dB)\n",
                         gain, rawR, matchedR, wetR, levelErrDb);
            if (std::abs (levelErrDb) > 0.25 || gainErr > 0.01)
            {
                std::printf ("FAIL: session Before level matching does not reproduce the processed loudness\n");
                ++fails;
            }
        }
        setMatch (false);

        // Loop keeps playing past the end and wraps back to the speech at the start.
        setCompare (false);
        proc->setSessionLoop (true);
        proc->requestSessionPlay();
        {
            std::vector<float> loopOut;
            const int loopBlocks = (int) std::ceil ((3.2 + 2.0) * sr / block);
            juce::MidiBuffer midi;
            bool stayedPlaying = true;
            for (int b = 0; b < loopBlocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                proc->processBlock (buf, midi);
                if (! proc->isSessionPlaying()) stayedPlaying = false;
                for (int i = 0; i < block; ++i) loopOut.push_back (buf.getSample (0, i));
            }
            // After the 3.2 s wrap the source is at 1.2..1.8 s, inside the first speech burst.
            const double loopRms = rmsOf (loopOut, (int) ((3.2 + 1.2) * sr), (int) ((3.2 + 1.8) * sr));
            std::printf ("SESS loop: stayedPlaying=%d wrapped-burst rms=%.4f pos=%.2fs\n",
                         stayedPlaying ? 1 : 0, loopRms, proc->getSessionPositionSeconds());
            if (! stayedPlaying || loopRms < 0.005)
            {
                std::printf ("FAIL: loop playback\n");
                ++fails;
            }
        }
        proc->setSessionLoop (false);
        proc->requestSessionStopPlayback();
        {
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> buf (2, block);
            proc->processBlock (buf, midi);
            if (proc->isSessionPlaying())
            {
                std::printf ("FAIL: session playback did not stop on request\n");
                ++fails;
            }
        }

        // Parameter change + refreshSessionProcessing must alter the rendered processed side.
        {
            auto* p = proc->getAPVTS().getParameter (pid::outputGain);
            const double gainDb = -6.0;
            p->setValueNotifyingHost (p->convertTo0to1 ((float) gainDb));
            const bool refreshed = proc->refreshSessionProcessing();
            auto playNew = playSession (false, false, 5.0);
            const double changeDb = relErrorDb (playNew, wetWav, 0, (int) wetWav.size() - 16);
            std::printf ("SESS refresh: ok=%d output gain change=%.1f dB -> processed side moved %.1f dB (rms %.4f -> %.4f)\n",
                         refreshed ? 1 : 0, gainDb, changeDb, rmsOf (wetWav), rmsOf (playNew));
            if (! refreshed || changeDb < -40.0 || std::abs (rmsOf (playNew) / std::max (1.0e-9, rmsOf (wetWav)) - 0.5) > 0.05)
            {
                std::printf ("FAIL: session re-render after parameter change\n");
                ++fails;
            }
        }
        {
            if (auto* p = proc->getAPVTS().getParameter (pid::outputGain))
                p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
        }
        setCompare (false);

        // Background refresh (what the editor uses): start, poll, collect once; refuse overlap.
        {
            auto* p = proc->getAPVTS().getParameter (pid::outputGain);
            p->setValueNotifyingHost (p->convertTo0to1 (-3.0f));
            const int genBefore = proc->getSessionGeneration();
            const bool started = proc->startSessionRefresh();
            const bool whileRunning = proc->startSessionRefresh();
            int waited = 0;
            while (proc->isSessionRefreshRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
            const bool pending = proc->hasPendingSessionRefresh();
            const bool collected = proc->collectSessionRefresh();
            const bool secondCollect = proc->collectSessionRefresh();
            auto playBg = playSession (false, false, 5.0);
            const double ratio = rmsOf (playBg) / (0.5 * std::max (1.0e-9, rmsOf (wetWav)));
            std::printf ("SESS async refresh: started=%d whileRunning=%d waited=%d ms pending=%d collected=%d "
                         "secondCollect=%d gen %d->%d rms ratio=%.3f\n",
                         started ? 1 : 0, whileRunning ? 1 : 0, waited, pending ? 1 : 0, collected ? 1 : 0,
                         secondCollect ? 1 : 0, genBefore, proc->getSessionGeneration(), ratio);
            if (! started || whileRunning || ! pending || ! collected || secondCollect
                || proc->getSessionGeneration() != genBefore + 1
                || std::abs (ratio - std::pow (10.0, 3.0 / 20.0)) > 0.03)
            {
                std::printf ("FAIL: background session refresh\n");
                ++fails;
            }
            p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
            proc->refreshSessionProcessing();
        }

        // Background WAV save (what Save WAVs uses): message-thread result is collected later.
        {
            const juce::File saveDir ("build/session_save_async_test");
            saveDir.deleteRecursively();
            saveDir.createDirectory();
#ifdef _WIN32
            _putenv_s ("TURDPOLISH_SESSION_DIR", saveDir.getFullPathName().toRawUTF8());
#endif
            auto* saveGain = proc->getAPVTS().getParameter (pid::outputGain);
            saveGain->setValueNotifyingHost (saveGain->convertTo0to1 (-6.0f));
            const bool started = proc->startSessionSave();
            int waited = 0;
            while (proc->isSessionSaveRunning() && waited < 10000) { juce::Thread::sleep (2); waited += 2; }
            const bool pending = proc->hasPendingSessionSave();
            juce::String msg;
            bool ok = false;
            const bool collected = proc->collectSessionSaveResult (msg, ok);
            const bool second = proc->collectSessionSaveResult (msg, ok);
            juce::Array<juce::File> raws, wets;
            saveDir.findChildFiles (raws, juce::File::findFiles, false, "*-raw.wav");
            saveDir.findChildFiles (wets, juce::File::findFiles, false, "*-processed.wav");
            const auto savedWet = wets.size() == 1 ? readWavMono (wets[0]) : std::vector<float> {};
            const double exportedRatio = ! savedWet.empty()
                ? rmsOf (savedWet, 0, (int) savedWet.size() - 16)
                    / std::max (1.0e-9, rmsOf (wetWav, 0, (int) wetWav.size() - 16))
                : 0.0;
            std::printf ("SESS async save: started=%d waited=%d ms pending=%d collected=%d ok=%d second=%d "
                         "raw=%d wet=%d fresh-ratio=%.3f msg=%s\n",
                         started ? 1 : 0, waited, pending ? 1 : 0, collected ? 1 : 0, ok ? 1 : 0,
                         second ? 1 : 0, raws.size(), wets.size(), exportedRatio, msg.toRawUTF8());
            if (! started || ! pending || ! collected || ! ok || second || raws.size() != 1 || wets.size() != 1)
            {
                std::printf ("FAIL: background session save\n");
                ++fails;
            }
            if (std::abs (exportedRatio - std::pow (10.0, -6.0 / 20.0)) > 0.04)
            {
                std::printf ("FAIL: background session save must render current processing settings\n");
                ++fails;
            }
        }
    }

    // ---- live monitor routing: monitorEnabled=false must mute the live mic to the output ----
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        auto render = [&] (int blocks) -> float
        {
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                for (int i = 0; i < block; ++i)
                {
                    const int n = b * block + i;
                    const float v = 0.35f * std::sin (2.0f * 3.14159265f * 220.0f * (float) n / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p->processBlock (buf, midi);
                if (b >= blocks - 2)
                    peak = std::max (peak, buf.getMagnitude (0, 0, block));
            }
            return peak;
        };
        const float onPeak = render (60);
        std::printf ("LIVE monitor: on peak=%.3f in/out=%.1f/%.1fdB gateOpen=%d\n",
                     onPeak, p->getInputLevelDb(), p->getOutputLevelDb(), p->isGateOpen() ? 1 : 0);
        auto* mp = p->getAPVTS().getParameter (pid::monitorEnabled);
        if (mp->getValue() < 0.5f)
        {
            std::printf ("FAIL: Live Monitor should default to on\n");
            ++fails;
        }
        mp->setValueNotifyingHost (0.0f);
        render (4); // let the 15 ms fade finish
        const float offPeak = render (30);
        mp->setValueNotifyingHost (1.0f);
        render (4);
        const float backOnPeak = render (30);
        std::printf ("LIVE monitor on peak=%.3f  off peak=%.6f  back-on peak=%.3f\n", onPeak, offPeak, backOnPeak);
        if (onPeak < 0.02f || offPeak > 1.0e-4f || backOnPeak < 0.02f)
        {
            std::printf ("FAIL: Live Monitor mute/restore routing\n");
            ++fails;
        }
    }

    // ---- asymmetric bus layouts: mono -> stereo is processed dual-mono on both outputs ----
    {
        auto mkLayout = [] (int inCh, int outCh)
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (juce::AudioChannelSet::canonicalChannelSet (inCh));
            l.outputBuses.add (juce::AudioChannelSet::canonicalChannelSet (outCh));
            return l;
        };
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        const bool s11 = p->checkBusesLayoutSupported (mkLayout (1, 1));
        const bool s12 = p->checkBusesLayoutSupported (mkLayout (1, 2));
        const bool s21 = p->checkBusesLayoutSupported (mkLayout (2, 1));
        const bool s22 = p->checkBusesLayoutSupported (mkLayout (2, 2));
        const bool applied = p->setBusesLayout (mkLayout (1, 2));
        p->prepareToPlay (sr, block);
        const int numIn = p->getTotalNumInputChannels();
        const int numOut = p->getTotalNumOutputChannels();
        juce::MidiBuffer midi;
        bool finite = true;
        double sq0 = 0.0, diff = 0.0, refSq = 0.0;
        int counted = 0;
        for (int b = 0; b < 40; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            buf.clear();
            for (int i = 0; i < block; ++i)
            {
                const int n = b * block + i;
                buf.setSample (0, i, 0.4f * std::sin (2.0f * 3.14159265f * 330.0f * (float) n / (float) sr));
            }
            p->processBlock (buf, midi);
            if (b >= 20)
            {
                for (int i = 0; i < block; ++i)
                {
                    const float a = buf.getSample (0, i);
                    const float c = buf.getSample (1, i);
                    if (! std::isfinite (a) || ! std::isfinite (c)) finite = false;
                    sq0 += (double) a * a;
                    diff += (double) (a - c) * (a - c);
                    refSq += (double) a * a;
                    ++counted;
                }
            }
        }
        const double rmsOut = std::sqrt (sq0 / std::max (1, counted));
        const double chDiffDb = 10.0 * std::log10 (std::max (diff, 1.0e-20) / std::max (refSq, 1.0e-20));
        std::printf ("LAYOUT mono->stereo: supported=%d%d%d%d applied=%d channels=%d->%d rms=%.4f ch0-vs-ch1=%.1f dB\n",
                     s11 ? 1 : 0, s12 ? 1 : 0, s21 ? 1 : 0, s22 ? 1 : 0, applied ? 1 : 0,
                     numIn, numOut, rmsOut, chDiffDb);
        if (! (s11 && s12 && s21 && s22) || ! applied || numIn != 1 || numOut != 2
            || ! finite || rmsOut < 0.02 || chDiffDb > -80.0)
        {
            std::printf ("FAIL: mono->stereo bus layout\n");
            ++fails;
        }

        // A right-only stereo signal must reach the mono output at half amplitude.
        auto stereo = std::make_unique<TurdPolishAudioProcessor>();
        auto mono = std::make_unique<TurdPolishAudioProcessor>();
        const bool layoutsOk = stereo->setBusesLayout (mkLayout (2, 1))
                            && mono->setBusesLayout (mkLayout (1, 1));
        stereo->prepareToPlay (sr, block);
        mono->prepareToPlay (sr, block);
        double monoEnergy = 0.0, errorEnergy = 0.0;
        for (int b = 0; b < 60; ++b)
        {
            juce::AudioBuffer<float> stereoBuf (2, block), monoBuf (1, block);
            stereoBuf.clear();
            for (int i = 0; i < block; ++i)
            {
                const float x = 0.4f * std::sin (2.0f * 3.14159265f * 330.0f * (float) (b * block + i) / (float) sr);
                stereoBuf.setSample (1, i, x);
                monoBuf.setSample (0, i, 0.5f * x);
            }
            stereo->processBlock (stereoBuf, midi);
            mono->processBlock (monoBuf, midi);
            if (b >= 20)
                for (int i = 0; i < block; ++i)
                {
                    const double ref = monoBuf.getSample (0, i);
                    const double diff = stereoBuf.getSample (0, i) - ref;
                    monoEnergy += ref * ref;
                    errorEnergy += diff * diff;
                }
        }
        if (! layoutsOk || monoEnergy < 1.0 || errorEnergy > monoEnergy * 1.0e-8)
        {
            std::printf ("FAIL: stereo->mono right channel fold-down (energy %.4f, error %.4g)\n", monoEnergy, errorEnergy);
            ++fails;
        }
    }

    // ---- session captured at 48 kHz played while the host runs at 44.1 kHz ----
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        const juce::File dir ("build/sr_mismatch_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        if (auto* cp = p->getAPVTS().getParameter (pid::compareMatch)) cp->setValueNotifyingHost (0.0f);
        if (auto* cp = p->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (1.0f);
        juce::MidiBuffer midi;
        p->requestSessionStart();
        const int recLen = (int) (1.6 * sr);
        for (int pos = 0; pos + block <= recLen; pos += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.3f * std::sin (2.0f * 3.14159265f * 440.0f * (float) (pos + i) / (float) sr);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            p->processBlock (buf, midi);
        }
        p->requestSessionStop();
        { juce::AudioBuffer<float> flush (2, block); p->processBlock (flush, midi); }
        juce::String msg;
        p->finalizeSession (&msg);

        const double hostSr = 44100.0;
        p->setPlayConfigDetails (2, 2, hostSr, block);
        p->prepareToPlay (hostSr, block);
        p->requestSessionPlay();
        std::vector<float> out;
        const int maxBlocks = (int) std::ceil (1.6 * hostSr / block) + 6;
        for (int b = 0; b < maxBlocks; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            p->processBlock (buf, midi);
            for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
            if (b > 2 && ! p->isSessionPlaying()) break;
        }
        const int expected = (int) std::llround (1.6 * hostSr);
        const int from = (int) (0.2 * hostSr), to = (int) (1.4 * hostSr);
        double sum = 0.0; int crossings = 0; float prev = 0.0f;
        for (int i = from; i < to && i < (int) out.size(); ++i)
        {
            const float v = out[(size_t) i];
            sum += (double) v * v;
            if (prev <= 0.0f && v > 0.0f) ++crossings;
            prev = v;
        }
        const double rms = std::sqrt (sum / (double) std::max (1, to - from));
        const double expectRms = 0.3 / std::sqrt (2.0);
        const double expectCrossings = 440.0 * (double) (to - from) / hostSr;
        std::printf ("SESS sr mismatch: 48k session @ 44.1k -> %zu samples (expected %d), rms=%.4f (expected %.4f), "
                     "rising 440 Hz crossings=%d (expected %.0f) pos=%.2fs\n",
                     out.size(), expected, rms, expectRms, crossings, expectCrossings, p->getSessionPositionSeconds());
        if (out.size() < (size_t) expected || out.size() > (size_t) (expected + 2 * block)
            || std::abs (rms - expectRms) > 0.02 || std::abs ((double) crossings - expectCrossings) > 2.0)
        {
            std::printf ("FAIL: sample-rate mismatch session playback\n");
            ++fails;
        }
    }

    // ---- session ends mid-block while Live Monitor is off: tail + following blocks silent ----
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        const juce::File dir ("build/midblock_test");
        dir.deleteRecursively();
        dir.createDirectory();
#ifdef _WIN32
        _putenv_s ("TURDPOLISH_SESSION_DIR", dir.getFullPathName().toRawUTF8());
#endif
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        if (auto* mp = p->getAPVTS().getParameter (pid::monitorEnabled)) mp->setValueNotifyingHost (0.0f);
        juce::MidiBuffer midi;
        const int halfSec = (int) (0.5 * sr); // 24000 samples = 46.875 blocks -> ends mid-block
        auto fillTone = [&] (juce::AudioBuffer<float>& buf, int startSample, float freq)
        {
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float v = 0.35f * std::sin (2.0f * 3.14159265f * freq * (float) (startSample + i) / (float) sr);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
        };
        p->requestSessionStart();
        for (int pos = 0; pos < halfSec; )
        {
            const int n = std::min (block, halfSec - pos);
            juce::AudioBuffer<float> buf (2, n);
            fillTone (buf, pos, 440.0f);
            p->processBlock (buf, midi);
            pos += n;
        }
        p->requestSessionStop();
        { juce::AudioBuffer<float> flush (2, block); p->processBlock (flush, midi); }
        juce::String msg;
        const bool finalized = p->finalizeSession (&msg);

        // Let the Live Monitor fade complete before starting the session.
        int liveCounter = 0;
        auto feedLive = [&] (int blocksN)
        {
            for (int b = 0; b < blocksN; ++b)
            {
                juce::AudioBuffer<float> buf (2, block);
                fillTone (buf, liveCounter, 220.0f);
                liveCounter += block;
                p->processBlock (buf, midi);
            }
        };
        feedLive (6);
        p->setSessionLoop (false);
        p->requestSessionPlay();
        int endBlock = -1, tailStart = 0;
        float endTailPeak = 0.0f, lastPlayingPeak = 0.0f, afterPeak = 0.0f;
        const int blocksToRun = (int) std::ceil ((double) halfSec / (double) block) + 8;
        for (int b = 0; b < blocksToRun; ++b)
        {
            juce::AudioBuffer<float> buf (2, block);
            fillTone (buf, liveCounter, 220.0f);
            liveCounter += block;
            p->processBlock (buf, midi);
            const bool playingNow = p->isSessionPlaying();
            if (playingNow && b > 2)
                lastPlayingPeak = std::max (lastPlayingPeak, buf.getMagnitude (0, 0, block));
            if (! playingNow && endBlock < 0 && b > 1)
            {
                endBlock = b;
                tailStart = halfSec - b * block;
                for (int i = std::max (0, tailStart); i < block; ++i)
                    endTailPeak = std::max (endTailPeak, std::abs (buf.getSample (0, i)));
            }
            else if (endBlock >= 0 && b > endBlock)
            {
                afterPeak = std::max (afterPeak, buf.getMagnitude (0, 0, block));
            }
        }
        std::printf ("SESS mid-block end (monitor off): finalized=%d endBlock=%d tailStart=%d tailPeak=%.6f "
                     "afterPeak=%.6f sessionPeak=%.3f\n",
                     finalized ? 1 : 0, endBlock, tailStart, endTailPeak, afterPeak, lastPlayingPeak);
        if (! finalized || endBlock < 0 || tailStart < 64 || tailStart >= block
            || lastPlayingPeak < 0.02f || endTailPeak > 1.0e-4f || afterPeak > 1.0e-4f)
        {
            std::printf ("FAIL: session end mid-block / monitor-off routing\n");
            ++fails;
        }
    }

    // ---- calibration cancel / failure paths (per-take API) ----
    {
        auto p = std::make_unique<TurdPolishAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, block);
        p->prepareToPlay (sr, block);
        auto feedTake = [&] (CalibrationTake take, const std::vector<float>& audio)
        {
            p->requestCalibrationStart (take);
            int pos = 0;
            bool started = false;
            const int stopAt = std::min ((int) audio.size(), (int) (20 * sr));
            while (pos < stopAt)
            {
                const int n = std::min (block, stopAt - pos);
                feedBlock (*p, audio.data(), pos, n);
                pos += n;
                if (p->isCalRecording()) started = true;
                else if (started) break;
            }
            if (p->isCalRecording())
            {
                p->requestCalibrationStop();
                feedBlock (*p, audio.data(), 0, block);
            }
            return started;
        };
        auto rndNoise = [&] (double seconds, uint32_t seed, float amp)
        {
            const int total = (int) (seconds * sr);
            std::vector<float> x ((size_t) total, 0.0f);
            auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f; };
            for (int n = 0; n < total; ++n) x[(size_t) n] = rnd() * amp;
            return x;
        };
        auto toneSpeech = [&] (double seconds, float amp)
        {
            const int total = (int) (seconds * sr);
            std::vector<float> x ((size_t) total, 0.0f);
            for (int n = 0; n < total; ++n)
                x[(size_t) n] = amp * (0.6f + 0.4f * std::sin (2.0f * 3.14159265f * 3.0f * (float) n / (float) sr))
                                * std::sin (2.0f * 3.14159265f * 220.0f * (float) n / (float) sr);
            return x;
        };

        // request start + stop before either is processed -> no samples stored, nothing to analyse
        const std::vector<float> zeros ((size_t) block, 0.0f);
        p->requestCalibrationStart (CalibrationTake::noise);
        p->requestCalibrationStop();
        feedBlock (*p, zeros.data(), 0, block);
        juce::String err;
        const bool cancelOk = ! p->isCalRecording() && ! p->isAnalysisReady()
                              && ! p->storeCalibrationTake (CalibrationTake::noise, &err)
                              && ! p->hasCalibrationTake (CalibrationTake::noise)
                              && ! p->startCalibrationAnalysis();
        std::printf ("CAL cancel: recording=%d ready=%d startRefused=%d\n", p->isCalRecording() ? 1 : 0,
                     p->isAnalysisReady() ? 1 : 0, cancelOk ? 1 : 0);

        // short capture (< 1 s) -> store rejects it as too short
        const auto shortSpeech = toneSpeech (0.08, 0.2f);
        feedTake (CalibrationTake::speech, shortSpeech);
        juce::String shortErr;
        const bool shortRejected = p->isAnalysisReady()
                                   && ! p->storeCalibrationTake (CalibrationTake::speech, &shortErr)
                                   && ! p->hasCalibrationTake (CalibrationTake::speech)
                                   && shortErr.contains ("too short");
        std::printf ("CAL short: rejected=%d err=%s\n", shortRejected ? 1 : 0, shortErr.toRawUTF8());

        // full-length silence for the noise take -> rejected as "No signal"
        const std::vector<float> fullSilence ((size_t) (5 * sr), 0.0f);
        feedTake (CalibrationTake::noise, fullSilence);
        juce::String silentErr;
        const bool silentRejected = p->isAnalysisReady()
                                    && ! p->storeCalibrationTake (CalibrationTake::noise, &silentErr)
                                    && ! p->hasCalibrationTake (CalibrationTake::noise)
                                    && silentErr.contains ("No signal");
        std::printf ("CAL silence: rejected=%d err=%s\n", silentRejected ? 1 : 0, silentErr.toRawUTF8());

        // valid noise + speech takes, then a clipped loud take (peak 1.0) -> accepted
        // (never asks user to lower hardware gain after Steps 1 & 2) and fitted for dynamics.
        const auto noiseOk = rndNoise (4.0, 99u, 0.002f);
        const auto speechOk = toneSpeech (8.0, 0.2f);
        const bool storedNoise = feedTake (CalibrationTake::noise, noiseOk) && p->storeCalibrationTake (CalibrationTake::noise);
        const bool storedSpeech = feedTake (CalibrationTake::speech, speechOk) && p->storeCalibrationTake (CalibrationTake::speech);
        std::vector<float> clipped ((size_t) (5 * sr), 0.0f);
        for (int n = 0; n < (int) clipped.size(); ++n)
            clipped[(size_t) n] = 0.12f * std::sin (2.0f * 3.14159265f * 220.0f * (float) n / (float) sr);
        clipped[(size_t) (2 * sr)] = 1.0f;
        clipped[(size_t) (2 * sr + 1)] = -1.0f;
        feedTake (CalibrationTake::loud, clipped);
        juce::String clipErr;
        const bool clipAccepted = p->isAnalysisReady()
                                  && p->storeCalibrationTake (CalibrationTake::loud, &clipErr)
                                  && p->hasCalibrationTake (CalibrationTake::loud)
                                  && clipErr.isEmpty();
        std::printf ("CAL clipped loud: accepted=%d err=%s\n", clipAccepted ? 1 : 0, clipErr.toRawUTF8());

        // Blocking analysis path used by tests/tools; never started without both takes.
        auto noTakesProc = std::make_unique<TurdPolishAudioProcessor>();
        noTakesProc->setPlayConfigDetails (2, 2, sr, block);
        noTakesProc->prepareToPlay (sr, block);
        const bool refusedNoTakes = ! noTakesProc->hasCalibrationTakesForAnalysis()
                                    && ! noTakesProc->startCalibrationAnalysis();
        const auto blocking = p->runCalibrationAnalysis();
        const bool blockingOk = storedNoise && storedSpeech && blocking.valid && blocking.usedLoudTake
                                && blocking.loudTake.clipped
                                && p->hasSession() && std::abs (p->getSessionDurationSeconds() - 17.5f) < 0.05f;
        std::printf ("CAL blocking: noTakesRefused=%d stored=%d/%d valid=%d usedLoud=%d clipped=%d dur=%.2f\n",
                     refusedNoTakes ? 1 : 0, storedNoise ? 1 : 0, storedSpeech ? 1 : 0,
                     blocking.valid ? 1 : 0, blocking.usedLoudTake ? 1 : 0,
                     blocking.loudTake.clipped ? 1 : 0, p->getSessionDurationSeconds());
        if (! cancelOk || ! shortRejected || ! silentRejected || ! clipAccepted
            || ! refusedNoTakes || ! blockingOk)
        {
            std::printf ("FAIL: calibration cancel/failure handling\n");
            ++fails;
        }
    }

    // UI instantiation + offscreen snapshots
    std::unique_ptr<TurdPolishAudioProcessorEditor> ed (dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
    if (ed == nullptr) { std::printf ("FAIL: no editor\n"); ++fails; }
    else
    {
        auto saveSnapshot = [&] (const juce::String& name)
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true);
            juce::File outFile ("build/" + name);
            outFile.deleteFile();
            juce::FileOutputStream stream (outFile);
            if (stream.openedOk())
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, stream);
            }
            return img;
        };

        ed->setSize (880, 1040);
        static const char* moduleNames[] = { "Gate", "Denoise", "Plosive", "DeClick", "Clarity", "EchoReduction", "EQ", "DynamicEq", "Compressor", "DeEsser", "GainRider", "Pitch", "VoiceFx", "Reverb", "Limiter", "Global" };
        for (int i = 0; i < (int) std::size (moduleNames); ++i)
        {
            ed->selectModule (i);
            auto img = saveSnapshot (juce::String ("ui_") + moduleNames[i] + ".png");
            if (i == 0)
            {
                std::printf ("UI snapshot %dx%d\n", img.getWidth(), img.getHeight());
                if (img.getWidth() != 880 || img.getHeight() != 1040) ++fails;
            }
        }
        ed->selectModule (0);
        ed->setSize (800, 1000);
        auto small = saveSnapshot ("ui_small.png");
        if (small.getWidth() != 800 || small.getHeight() != 1000) ++fails;

        // The session comes only from Calibrate: the component tree must not expose a Record button.
        {
            juce::StringArray buttonTexts;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                if (auto* b = dynamic_cast<juce::Button*> (&c))
                    buttonTexts.add (b->getButtonText());
                for (auto* child : c.getChildren())
                    walk (*child);
            };
            walk (*ed);
            bool hasRecord = false, hasMicSetup = false, hasRecalibrate = false;
            for (const auto& t : buttonTexts)
            {
                if (t.containsIgnoreCase ("record")) hasRecord = true;
                if (t.equalsIgnoreCase ("Set up mic")) hasMicSetup = true;
                if (t.equalsIgnoreCase ("Recalibrate")) hasRecalibrate = true;
            }
            std::printf ("UI buttons (%d): %s\n", buttonTexts.size(),
                         buttonTexts.joinIntoString (" | ").toRawUTF8());
            if (hasRecord || ! hasMicSetup || ! hasRecalibrate)
            {
                std::printf ("FAIL: editor exposes a Record button or misses Set up mic/Recalibrate\n");
                ++fails;
            }
        }
    }

    // Before (bypass preview) snapshot
    {
        if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (1.0f);
        std::unique_ptr<TurdPolishAudioProcessorEditor> edBefore (dynamic_cast<TurdPolishAudioProcessorEditor*> (proc->createEditor()));
        if (edBefore != nullptr)
        {
            edBefore->setSize (880, 1040);
            auto img = edBefore->createComponentSnapshot (edBefore->getLocalBounds(), true);
            juce::File outFile ("build/ui_before.png");
            outFile.deleteFile();
            juce::FileOutputStream stream (outFile);
            if (stream.openedOk()) { juce::PNGImageFormat png; png.writeImageToStream (img, stream); }
        }
        if (auto* cp = proc->getAPVTS().getParameter (pid::compareDry)) cp->setValueNotifyingHost (0.0f);
    }
    std::printf ("UI snapshots saved to build/ui_*.png\n");

    // Guided calibration UI walk: Calibrate -> noise -> speech -> loud choice -> loud -> analyze
    // -> Recalibrate, driven through the real buttons and the editor's 30 Hz timer.
    {
        auto uiProc = std::make_unique<TurdPolishAudioProcessor>();
        uiProc->setPlayConfigDetails (2, 2, sr, block);
        uiProc->prepareToPlay (sr, block);
        std::unique_ptr<TurdPolishAudioProcessorEditor> uiEd (dynamic_cast<TurdPolishAudioProcessorEditor*> (uiProc->createEditor()));
        if (uiEd == nullptr) { std::printf ("FAIL: no editor for guided walk\n"); ++fails; }
        else
        {
            uiEd->setSize (880, 1040);
            // Dispatch posted button clicks and the editor's 30 Hz timer for a while.
            auto pump = [&] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
            auto findButton = [&] (const juce::String& text) -> juce::Button*
            {
                juce::Button* found = nullptr;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    if (found != nullptr) return;
                    if (auto* b = dynamic_cast<juce::Button*> (&c))
                        if (b->getButtonText().equalsIgnoreCase (text)) { found = b; return; }
                    for (auto* child : c.getChildren()) walk (*child);
                };
                walk (*uiEd);
                return found;
            };
            auto snap = [&] (const juce::String& name)
            {
                auto img = uiEd->createComponentSnapshot (uiEd->getLocalBounds(), true);
                auto outFile = juce::File ("build/" + name);
                outFile.deleteFile();
                juce::FileOutputStream stream (outFile);
                if (stream.openedOk()) { juce::PNGImageFormat png; png.writeImageToStream (img, stream); }
            };
            auto feed = [&] (const std::vector<float>& data, int fromSample, int toSample)
            {
                for (int pos = fromSample; pos < toSample; pos += block)
                {
                    const int n = std::min (block, toSample - pos);
                    juce::AudioBuffer<float> buf (2, n);
                    for (int i = 0; i < n; ++i)
                    {
                        buf.setSample (0, i, data[(size_t) (pos + i)]);
                        buf.setSample (1, i, data[(size_t) (pos + i)]);
                    }
                    juce::MidiBuffer midi;
                    uiProc->processBlock (buf, midi);
                }
            };
            auto click = [&] (const juce::String& text) -> bool
            {
                auto* b = findButton (text);
                if (b == nullptr || ! b->isVisible() || ! b->isEnabled()) return false;
                b->triggerClick();
                pump (90);
                return true;
            };
            auto waitForRecording = [&] (int maxMs) -> bool
            {
                for (int ms = 0; ms < maxMs; ms += 50)
                {
                    pump (50);
                    if (uiProc->isCalRecording() || uiProc->isCalibrationStartPending())
                        return true;
                }
                return false;
            };
            // Step 1: Calibrate opens Step 1 prep modal -> Ready -> countdown -> recording.
            bool okUi = click ("Set up mic");
            okUi = okUi && findButton ("Ready") != nullptr && findButton ("Skip") != nullptr
                        && findButton ("Cancel") != nullptr;
            snap ("ui_guided_step1_prep.png");
            okUi = okUi && click ("Ready");
            pump (200);
            snap ("ui_guided_countdown.png");
            okUi = okUi && waitForRecording (4000);
            feed (noiseA, 0, (int) noiseA.size() / 2);
            pump (80);
            snap ("ui_guided_noise.png");
            feed (noiseA, (int) noiseA.size() / 2, (int) noiseA.size());
            pump (120);

            // Step 2: Prep modal with the plosive/sibilant script -> Ready -> countdown -> recording.
            const int extraSpeechSamples = (int) speech.size() / 2;
            const double expectedDuration = 17.5 + (double) extraSpeechSamples / sr;
            okUi = okUi && findButton ("Ready") != nullptr && findButton ("Skip") != nullptr;
            snap ("ui_guided_step2_prep.png");
            okUi = okUi && click ("Ready");
            okUi = okUi && waitForRecording (4000);
            feed (speech, 0, extraSpeechSamples);
            pump (80);
            snap ("ui_guided_speech.png");
            feed (speech, (int) speech.size() / 2, (int) speech.size());
            // Going past the old 8-second timer should still leave the speech take open.
            feed (speech, 0, (int) speech.size() / 2);
            pump (80);
            okUi = okUi && uiProc->isCalRecording() && click ("Done");
            feed (speech, 0, block);
            pump (120);

            // Step 3: Optional loud take prep modal -> Ready -> countdown -> recording.
            okUi = okUi && findButton ("Ready") != nullptr && findButton ("Skip") != nullptr
                        && findButton ("Skip")->isEnabled();
            snap ("ui_guided_step3_prep.png");
            okUi = okUi && click ("Ready");
            okUi = okUi && waitForRecording (4000);
            feed (loudTake, 0, (int) loudTake.size());
            pump (80);
            snap ("ui_guided_analyzing.png");

            for (int ms = 0; ms < 20000; ms += 25)
            {
                pump (25);
                if (! uiProc->isCalibrationAnalysisRunning() && uiProc->hasSession()
                    && findButton ("Set up mic") != nullptr)
                    break;
            }
            pump (100);
            snap ("ui_guided_done.png");
            const bool analyzed = uiProc->hasSession()
                                  && std::abs (uiProc->getSessionDurationSeconds() - expectedDuration) < 0.05
                                  && findButton ("Set up mic") != nullptr;
            // Recalibrate from the stored takes only (no capture), through the header button.
            auto* recalBtn = findButton ("Recalibrate");
            const bool recalEnabled = recalBtn != nullptr && recalBtn->isEnabled();
            const bool recalClicked = click ("Recalibrate");
            for (int ms = 0; ms < 20000; ms += 25)
            {
                pump (25);
                if (! uiProc->isCalibrationAnalysisRunning() && uiProc->hasSession()
                    && findButton ("Set up mic") != nullptr)
                    break;
            }
            pump (80);
            const bool recalDone = uiProc->hasSession()
                                   && std::abs (uiProc->getSessionDurationSeconds() - expectedDuration) < 0.05
                                   && findButton ("Set up mic") != nullptr;
            std::printf ("UI guided walk: clicks=%d analyzed=%d recalEnabled=%d recalClicked=%d recalDone=%d\n",
                         okUi ? 1 : 0, analyzed ? 1 : 0, recalEnabled ? 1 : 0, recalClicked ? 1 : 0,
                         recalDone ? 1 : 0);
            if (! okUi || ! analyzed || ! recalEnabled || ! recalClicked || ! recalDone)
            {
                std::printf ("FAIL: guided calibration UI walk\n");
                ++fails;
            }
        }
    }

    // A reference overlay at zero or bypass must leave the calibrated DSP unchanged.
    {
        ReferenceSettings profile;
        profile.freq = { 180, 450, 2800, 8000 };
        profile.q = { 1, 1.2f, 1, .8f };
        profile.gain = { 4, -3, 2, 1 };
        profile.makeup = 6;
        const auto json = referenceProfile::toJson (profile);
        for (int mode : { 0, 1, 2, 3 })
        {
            auto baselineOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto matchedOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& baseline = *baselineOwner;
            auto& matched = *matchedOwner;
            baseline.setPlayConfigDetails (2, 2, sr, 512);
            matched.setPlayConfigDetails (2, 2, sr, 512);
            juce::String warning;
            bool ok = matched.importReferenceProfile (json, warning);
            juce::MemoryBlock stateData;
            matched.getStateInformation (stateData);
            auto restoredOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& restored = *restoredOwner;
            restored.setStateInformation (stateData.getData(), (int) stateData.getSize());
            ok = ok && restored.exportReferenceProfile() == matched.exportReferenceProfile();
            auto& state = matched.getAPVTS();
            auto set = [&] (const char* id, float value)
            {
                auto* p = state.getParameter (id);
                p->setValueNotifyingHost (p->convertTo0to1 (value));
            };
            set (pid::referenceAmount, mode == 0 ? 0 : 100);
            set (pid::referenceBypass, mode == 1 ? 1 : 0);
            if (mode >= 2)
            {
                set (pid::compareMatch, 1);
                baseline.getAPVTS().getParameter (pid::compareMatch)->setValueNotifyingHost (1);
            }
            baseline.prepareToPlay (sr, 512);
            matched.prepareToPlay (sr, 512);
            juce::MidiBuffer midi;
            for (int block = 0; block < 24; ++block)
            {
                if (mode == 2 && block == 12) set (pid::referenceBypass, 1);
                if (mode == 3 && block == 12) set (pid::referenceAmount, 0);
                juce::AudioBuffer<float> a (2, 512), b (2, 512);
                for (int c = 0; c < 2; ++c)
                    for (int n = 0; n < 512; ++n)
                        a.setSample (c, n, speech[(size_t) (block*512+n)]);
                b.makeCopyOf (a);
                baseline.processBlock (a, midi);
                matched.processBlock (b, midi);
                for (int c = 0; c < 2; ++c)
                    for (int n = 0; n < 512; ++n)
                        if ((mode < 2 || block >= 12) && a.getSample(c,n) != b.getSample(c,n)) ok = false;
            }
            if (! ok) { std::printf ("FAIL: zero/bypass parity\n"); ++fails; }
        }
    }

    // Dynamics history reports the active detector stages and clears disabled ones.
    {
        auto dynamicsProcessor = std::make_unique<TurdPolishAudioProcessor>();
        auto& dynamics = *dynamicsProcessor;
        dynamics.setPlayConfigDetails (1, 1, sr, 512);
        dynamics.prepareToPlay (sr, 512);
        juce::MidiBuffer midi;
        auto feed = [&]
        {
            for (int block = 0; block < 24; ++block)
            {
                juce::AudioBuffer<float> audio (1, 512);
                for (int n = 0; n < 512; ++n)
                    audio.setSample (0, n, .15f * std::sin (2 * juce::MathConstants<float>::pi * 440 * (block*512+n) / (float) sr));
                dynamics.processBlock (audio, midi);
            }
        };
        feed();
        auto h = dynamics.getDynamicsHistory();
        bool ok = h.count > 0 && h.frames[h.count-1].input > -40
               && h.frames[h.count-1].gate > -60 && h.frames[h.count-1].compressor > -80;
        for (auto* id : { pid::gateEnabled, pid::compEnabled })
            dynamics.getAPVTS().getParameter (id)->setValueNotifyingHost (0);
        feed();
        h = dynamics.getDynamicsHistory();
        ok = ok && h.count > 0 && h.frames[h.count-1].gate == -120 && h.frames[h.count-1].compressor == -120;
        if (! ok) { std::printf ("FAIL: dynamics detector history\n"); ++fails; }

        auto set = [&] (const char* id, float value)
        {
            auto* p = dynamics.getAPVTS().getParameter (id);
            p->setValueNotifyingHost (p->convertTo0to1 (value));
        };
        for (auto* id : { pid::nrEnabled, pid::eqEnabled, pid::deessEnabled, pid::limiterEnabled })
            set (id, 0.0f);
        set (pid::gateEnabled, 1.0f);
        set (pid::compEnabled, 1.0f);
        set (pid::gateThreshold, -10.0f);
        set (pid::gateRange, 36.0f);
        set (pid::compRatio, 1.0f);
        set (pid::compRelease, 20.0f);
        set (pid::compMakeup, 0.0f);
        feed();
        h = dynamics.getDynamicsHistory();
        const auto closed = h.frames[h.count - 1];
        const auto closedOutputDb = dynamics.getOutputLevelDb();
        set (pid::compMakeup, 12.0f);
        feed();
        h = dynamics.getDynamicsHistory();
        const auto withMakeup = h.frames[h.count - 1];
        const auto makeupDelta = dynamics.getOutputLevelDb() - closedOutputDb;
        const bool stillClosed = dynamics.getGateState() == SpeechGate::State::closed;
        set (pid::gateEnabled, 0.0f);
        feed();
        h = dynamics.getDynamicsHistory();
        const auto compressorDelta = h.frames[h.count - 1].compressor - closed.compressor;
        std::printf ("GATE -> COMP: %.1f dB at compressor input, makeup raises output %.1f dB, gate closed=%d\n",
                     compressorDelta, makeupDelta, (int) stillClosed);
        if (! stillClosed || std::abs (compressorDelta - 36.0f) > 0.1f || std::abs (makeupDelta - 12.0f) > 0.1f
            || std::abs (withMakeup.gate - closed.gate) > 0.1f)
        {
            std::printf ("FAIL: gate must attenuate the compressor input independently of compressor makeup\n");
            ++fails;
        }
    }

    // Optional manual bands survive host state and remain outside the reference fit.
    {
        auto extraOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& extra = *extraOwner;
        auto set = [&] (const char* id, float v)
        {
            auto* p = extra.getAPVTS().getParameter (id);
            if (p) p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        set (pid::extraEqEnabled[0], 1); set (pid::extraEqGain[0], 5);
        set (pid::extraEqEnabled[1], 1); set (pid::extraEqGain[1], -4);
        juce::MemoryBlock state;
        extra.getStateInformation (state);
        auto restoredOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& restored = *restoredOwner;
        restored.setStateInformation (state.getData(), (int) state.getSize());
        const auto p = restored.getDisplayedChainParams();
        if (! p.extraEq.enabled[0] || ! p.extraEq.enabled[1] || std::abs (p.extraEq.gain[0] - 5) > .01f
            || std::abs (p.extraEq.gain[1] + 4) > .01f)
        { std::printf ("FAIL: optional EQ state round-trip\n"); ++fails; }
    }

    // Editing the visible matched EQ must be audible, and a fresh match must replace
    // those edits while leaving the calibrated chain available for bypass.
    {
        auto matchedOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& matched = *matchedOwner;
        ReferenceSettings profile;
        profile.freq = { 180, 450, 2800, 8000 };
        profile.q = { 1, 1.2f, 1, .8f };
        profile.gain = { 2, -3, 1, 0 };
        const auto original = referenceProfile::toJson (profile);
        juce::String warning;
        bool ok = matched.importReferenceProfile (original, warning);
        std::array<float, reference::bands> inputShape {};
        const auto initialCurve = predictReferenceEqShape (inputShape, matched.getDisplayedChainParams(), 48000);
        const auto baseGain = matched.getAPVTS().getRawParameterValue (pid::eqGain[0])->load();
        matched.setDisplayedEqValue (pid::eqGain[0], 9);
        const auto editedCurve = predictReferenceEqShape (inputShape, matched.getDisplayedChainParams(), 48000);
        ok = ok && initialCurve != editedCurve;
        auto disabled = matched.getDisplayedChainParams();
        disabled.eqEnabled = false;
        ok = ok && predictReferenceEqShape (inputShape, disabled, 48000) == inputShape;
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 9) < .001f;
        ok = ok && matched.getAPVTS().getRawParameterValue (pid::eqGain[0])->load() == baseGain;
        const auto edited = matched.exportReferenceProfile();
        auto restoredOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& restored = *restoredOwner;
        ok = ok && restored.importReferenceProfile (edited, warning);
        ok = ok && std::abs (restored.getDisplayedChainParams().eqGain[0] - 9) < .001f;
        ok = ok && matched.importReferenceProfile (original, warning);
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 2) < .001f;
        auto* amount = matched.getAPVTS().getParameter (pid::referenceAmount);
        amount->setValueNotifyingHost (amount->convertTo0to1 (50));
        matched.setDisplayedEqValue (pid::eqGain[0], 3);
        ok = ok && std::abs (matched.getDisplayedChainParams().eqGain[0] - 3) < .001f;
        amount->setValueNotifyingHost (0);
        ok = ok && matched.getDisplayedChainParams().eqGain[0] == baseGain;
        if (! ok) { std::printf ("FAIL: matched EQ editing and replacement\n"); ++fails; }
    }

    // Re-selecting the same recording replaces manual edits with the new fit.
    {
        juce::TemporaryFile referenceFile (".wav");
        bool ok = false;
        {
            std::unique_ptr<juce::OutputStream> stream (referenceFile.getFile().createOutputStream().release());
            juce::WavAudioFormat wav;
            auto options = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24);
            auto writer = stream != nullptr ? wav.createWriterFor (stream, options) : nullptr;
            if (writer != nullptr)
            {
                juce::AudioBuffer<float> data (1, (int) (sr * 3));
                data.copyFrom (0, 0, speech.data(), data.getNumSamples());
                ok = writer->writeFromAudioSampleBuffer (data, 0, data.getNumSamples());
            }
        }
        auto runMatch = [&]
        {
            if (! proc->startReferenceMatch (referenceFile.getFile())) return false;
            for (int ms = 0; proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            return proc->collectReferenceMatch (status) && status.startsWith ("Reference matched:");
        };
        ok = ok && runMatch();
        const auto first = proc->getDisplayedChainParams().eqGain;
        proc->setDisplayedEqValue (pid::eqGain[0], first[0] > 0 ? -9.0f : 9.0f);
        ok = ok && std::abs (proc->getDisplayedChainParams().eqGain[0] - first[0]) > 1;
        ok = ok && runMatch();
        const auto second = proc->getDisplayedChainParams().eqGain;
        for (int i = 0; i < 4; ++i) ok = ok && std::abs (first[i] - second[i]) < .001f;
        if (! ok) { std::printf ("FAIL: re-matching did not replace manual EQ\n"); ++fails; }

        // Recalibrate re-runs calibration from the stored takes only and re-applies the
        // retained reference sample to the freshly installed session.
        // Recalibration installs the session built from the stored takes; match the reference
        // against that same session first so the re-applied fit is directly comparable.
        auto base = proc->runCalibrationAnalysis (false);
        ok = ok && base.valid && runMatch();
        const auto matchedEq = proc->getDisplayedChainParams().eqGain;
        const bool hadRetained = proc->hasRetainedReference();
        auto recalced = proc->runCalibrationAnalysis (true);
        // A second recalibration must replace any still-pending retained fit.
        auto recalcedAgain = proc->runCalibrationAnalysis (true);
        // A wet-only refresh must not cancel the retained-reference fit.
        const bool refreshedDuringMatch = proc->refreshSessionProcessing();
        // Monitoring automation does not change the fit's source or input trim.
        auto* monitorDuringMatch = proc->getAPVTS().getParameter (pid::monitorEnabled);
        monitorDuringMatch->setValueNotifyingHost (monitorDuringMatch->getValue() > 0.5f ? 0.0f : 1.0f);
        for (int ms = 0; proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
            juce::Thread::sleep (10);
        juce::String status;
        const bool refCollected = proc->collectReferenceMatch (status);
        const auto reappliedEq = proc->getDisplayedChainParams().eqGain;
        bool same = true;
        for (int i = 0; i < 4; ++i) same = same && std::abs (matchedEq[i] - reappliedEq[i]) < .001f;
        std::printf ("RECALIBRATE reference: retained=%d valid=%d refCollected=%d sameEq=%d dur=%.2fs status=%s\n",
                     hadRetained ? 1 : 0, recalced.valid ? 1 : 0, refCollected ? 1 : 0, same ? 1 : 0,
                     proc->getSessionDurationSeconds(), status.toRawUTF8());
        if (! ok || ! hadRetained || ! recalced.valid || ! recalcedAgain.valid || ! refreshedDuringMatch || ! refCollected || ! same
            || ! status.startsWith ("Reference matched:"))
        {
            std::printf ("FAIL: Recalibrate did not re-apply the retained reference match\n");
            ++fails;
        }
        // Recalibrating without re-apply clears the reference overlay but keeps the sample.
        auto recalced2 = proc->runCalibrationAnalysis (false);
        if (! recalced2.valid || proc->getReferencePlot().hasPlot || ! proc->hasRetainedReference())
        {
            std::printf ("FAIL: recalibration without re-apply kept a stale reference overlay\n");
            ++fails;
        }
        // An unrelated parameter change must not discard a valid calibration.
        const bool changedStarted = proc->startCalibrationAnalysis (false);
        auto* monitor = proc->getAPVTS().getParameter (pid::monitorEnabled);
        monitor->setValueNotifyingHost (monitor->getValue() > 0.5f ? 0.0f : 1.0f);
        for (int ms = 0; changedStarted && proc->isCalibrationAnalysisRunning() && ms < 60000; ms += 10)
            juce::Thread::sleep (10);
        const auto changedResult = proc->collectCalibrationAnalysis();
        if (! changedStarted || ! changedResult || ! changedResult->valid)
        { std::printf ("FAIL: transport change discarded calibration\n"); ++fails; }
        for (int ms = 0; proc->isSessionRefreshRunning() && ms < 60000; ms += 10)
            juce::Thread::sleep (10);
        if (proc->hasPendingSessionRefresh()) proc->collectSessionRefresh();

        // A retake or reset while the worker runs must invalidate its old result.
        const bool started = proc->startCalibrationAnalysis (false);
        proc->clearCalibrationTake (CalibrationTake::loud);
        for (int ms = 0; started && proc->isCalibrationAnalysisRunning() && ms < 60000; ms += 10)
            juce::Thread::sleep (10);
        const auto stale = proc->collectCalibrationAnalysis();
        if (! started || ! stale || stale->valid || stale->error.find ("changed") == std::string::npos)
        { std::printf ("FAIL: stale calibration result was not discarded\n"); ++fails; }
    }

    {
        const juce::File wrongRate ("Tests/fixtures/reference/clean_reference.wav");
        if (! proc->startReferenceMatch (wrongRate)) ++fails;
        else
        {
            for (int ms = 0; proc->isReferenceMatchRunning() && ms < 10000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            if (! proc->collectReferenceMatch (status) || ! status.contains ("sample rate")) ++fails;
        }
    }

    // Exercise the file reader and background match when the reference fixture exists.
    {
        const juce::File reference ("build/reference/markiplier_take_2_299s.wav");
        if (reference.existsAsFile())
        {
            const bool started = proc->startReferenceMatch (reference);
            for (int ms = 0; started && proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                juce::Thread::sleep (10);
            juce::String status;
            const bool collected = started && proc->collectReferenceMatch (status);
            std::printf ("REFERENCE file: started=%d collected=%d %s\n", started, collected, status.toRawUTF8());
            if (! collected || ! status.startsWith ("Reference matched:")) ++fails;
            const bool restarted = proc->startReferenceMatch (reference);
            if (restarted)
            {
                if (auto* p = proc->getAPVTS().getParameter (pid::inputGain))
                    p->setValueNotifyingHost (p->getValue() > .5f ? .4f : .6f);
                for (int ms = 0; proc->isReferenceMatchRunning() && ms < 60000; ms += 10)
                    juce::Thread::sleep (10);
                juce::String discarded;
                if (! proc->collectReferenceMatch (discarded) || ! discarded.contains ("discarded")) ++fails;
            }
            else ++fails;
        }
    }

    {
        auto sourceOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto restoredOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& source = *sourceOwner;
            auto& restored = *restoredOwner;
        std::array<float, 513> noise {};
        noise.fill (0.002f);
        source.setNoiseProfile (noise);
        auto* gain = source.getAPVTS().getParameter (pid::inputGain);
        gain->setValueNotifyingHost (gain->convertTo0to1 (7.5f));
        ReferenceSettings reference;
        reference.freq = { 180, 450, 2800, 8000 };
        reference.q = { 1, 1.2f, 1, .8f };
        reference.gain = { 2, -3, 1, 0 };
        juce::String error;
        bool ok = source.importReferenceProfile (referenceProfile::toJson (reference), error);
        auto preset = source.createPresetXml();
        auto roundTrip = preset != nullptr ? juce::parseXML (preset->toString()) : nullptr;
        ok = ok && roundTrip != nullptr && restored.restorePresetXml (*roundTrip, error);
        if (ok)
        {
            const auto saved = source.createPresetXml();
            const auto loaded = restored.createPresetXml();
            ok = saved && loaded
                && saved->getFirstChildElement()->getStringAttribute ("noiseProfile")
                    == loaded->getFirstChildElement()->getStringAttribute ("noiseProfile")
                && restored.exportReferenceProfile() == source.exportReferenceProfile()
                && std::abs (restored.getAPVTS().getRawParameterValue (pid::inputGain)->load() - 7.5f) < .01f;
        }
        juce::XmlElement invalid ("TurdPolishPreset");
        invalid.setAttribute ("version", 999);
        ok = ! restored.restorePresetXml (invalid, error) && ok;

        if (roundTrip != nullptr)
        {
            auto* state = roundTrip->getFirstChildElement();
            auto* size = state->getChildByAttribute ("id", pid::reverbSize);
            auto* mix = state->getChildByAttribute ("id", pid::reverbMix);
            if (size != nullptr && size->hasAttribute ("value") && mix != nullptr && mix->hasAttribute ("value"))
            {
                // Legacy saves may omit an untouched value or predate the parameter.
                size->removeAttribute ("value");
                state->removeChildElement (mix, true);
                auto& params = restored.getAPVTS();
                params.getParameter (pid::reverbSize)->setValueNotifyingHost (0.9f);
                params.getParameter (pid::reverbMix)->setValueNotifyingHost (1.0f);
                ok = restored.restorePresetXml (*roundTrip, error) && ok
                    && std::abs (params.getRawParameterValue (pid::reverbSize)->load() - 25.0f) < .01f
                    && std::abs (params.getRawParameterValue (pid::reverbMix)->load() - 5.0f) < .01f;

                size->setAttribute ("value", "25bad");
                ok = ! restored.restorePresetXml (*roundTrip, error) && ok
                    && std::abs (params.getRawParameterValue (pid::reverbSize)->load() - 25.0f) < .01f;
            }
            else ok = false;
        }
        // Loading a sound preset must not change the user's live microphone state.
        // Use a clean preset because the legacy-validation case above intentionally corrupts one.
        if (roundTrip != nullptr)
        {
            auto monitorPreset = source.createPresetXml();
            auto monitorRoundTrip = monitorPreset != nullptr ? juce::parseXML (monitorPreset->toString()) : nullptr;
            auto* monitor = restored.getAPVTS().getParameter (pid::monitorEnabled);
            ok = monitorRoundTrip != nullptr && restored.restorePresetXml (*monitorRoundTrip, error) && ok;
            monitor->setValueNotifyingHost (0.0f);
            ok = monitorRoundTrip != nullptr && restored.restorePresetXml (*monitorRoundTrip, error) && ok
                && restored.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() < 0.5f;
            auto mutedPreset = restored.createPresetXml();
            auto mutedRoundTrip = mutedPreset != nullptr ? juce::parseXML (mutedPreset->toString()) : nullptr;
            monitor->setValueNotifyingHost (1.0f);
            ok = mutedRoundTrip != nullptr && restored.restorePresetXml (*mutedRoundTrip, error) && ok
                && restored.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() > 0.5f;

            // Legacy presets without a monitor parameter also preserve the current mute.
            if (monitorRoundTrip != nullptr)
            {
                auto* monitorState = monitorRoundTrip->getFirstChildElement()->getChildByAttribute (
                    "id", pid::monitorEnabled);
                if (monitorState != nullptr)
                    monitorRoundTrip->getFirstChildElement()->removeChildElement (monitorState, true);
                monitor->setValueNotifyingHost (0.0f);
                ok = restored.restorePresetXml (*monitorRoundTrip, error) && ok
                    && restored.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() < 0.5f;
            }
            else ok = false;
        }
        if (! ok) { std::printf ("FAIL: preset round trip or validation\n"); ++fails; }
    }

    {
        auto subjectOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto defaultsOwner = std::make_unique<TurdPolishAudioProcessor>();
            auto& subject = *subjectOwner;
            auto& defaults = *defaultsOwner;
        std::array<float, 513> noise {};
        noise.fill (0.002f);
        subject.setNoiseProfile (noise);
        ReferenceSettings reference;
        reference.freq = { 200, 500, 3000, 9000 };
        reference.q = { 1, 1.2f, 1, .8f };
        reference.gain = { 5, -4, 3, 2 };
        juce::String error;
        bool ok = subject.importReferenceProfile (referenceProfile::toJson (reference), error);
        subject.getAPVTS().getParameter (pid::monitorEnabled)->setValueNotifyingHost (0.0f);
        auto* extra = subject.getAPVTS().getParameter (pid::extraEqEnabled[0]);
        extra->setValueNotifyingHost (1);
        ok = ok && subject.isEditingReferenceEq();
        const auto before = subject.createPresetXml();
        subject.resetToDefaults();
        const auto after = subject.createPresetXml();
        const auto actualEq = subject.getDisplayedChainParams();
        const auto defaultEq = defaults.getDisplayedChainParams();
        bool eqMatches = std::abs (actualEq.hpfHz - defaultEq.hpfHz) < .01f;
        for (int i = 0; i < 4; ++i)
            eqMatches = eqMatches && std::abs (actualEq.eqFreq[i] - defaultEq.eqFreq[i]) < .01f
                && std::abs (actualEq.eqGain[i] - defaultEq.eqGain[i]) < .001f
                && std::abs (actualEq.eqQ[i] - defaultEq.eqQ[i]) < .001f;
        ok = ok && subject.exportReferenceProfile().isEmpty() && ! subject.isEditingReferenceEq()
            && ! subject.getReferencePlot().hasPlot
            && eqMatches
            && before && after
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile").isNotEmpty()
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile")
                == after->getFirstChildElement()->getStringAttribute ("noiseProfile");
        for (auto* parameter : subject.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                if (ranged->getParameterID() != pid::monitorEnabled)
                    ok = ok && std::abs (ranged->getValue() - ranged->getDefaultValue()) < .00001f;
        ok = ok && subject.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() < 0.5f;
        if (! ok) { std::printf ("FAIL: reset with active reference match\n"); ++fails; }
    }

    {
        auto subjectOwner = std::make_unique<TurdPolishAudioProcessor>();
        auto& subject = *subjectOwner;
        subject.setPlayConfigDetails (2, 2, sr, block);
        subject.prepareToPlay (sr, block);
        std::array<float, 513> savedNoise {};
        savedNoise.fill (0.002f);
        subject.setNoiseProfile (savedNoise);
        subject.getAPVTS().getParameter (pid::monitorEnabled)->setValueNotifyingHost (0.0f);

        juce::String takeError;
        const bool capturedNoise = captureTake (subject, CalibrationTake::noise, noiseA, &takeError);
        const bool capturedSpeech = captureTake (subject, CalibrationTake::speech, speech, &takeError);
        const bool takesReadyBeforeReset = subject.hasCalibrationTakesForAnalysis();
        const auto before = subject.createPresetXml();
        subject.resetToDefaults();
        const auto after = subject.createPresetXml();
        const bool takesCleared = ! subject.hasCalibrationTake (CalibrationTake::noise)
            && ! subject.hasCalibrationTake (CalibrationTake::speech)
            && ! subject.hasCalibrationTake (CalibrationTake::loud)
            && ! subject.hasCalibrationTakesForAnalysis();
        const bool noiseProfileKept = before && after
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile").isNotEmpty()
            && before->getFirstChildElement()->getStringAttribute ("noiseProfile")
                == after->getFirstChildElement()->getStringAttribute ("noiseProfile")
            && subject.hasSavedCalibration();
        const bool micStillMuted = subject.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() < 0.5f;
        const bool ok = capturedNoise && capturedSpeech && takesReadyBeforeReset
            && takesCleared && noiseProfileKept && micStillMuted;
        std::printf ("RESET calibration data: captured=%d/%d ready=%d takesCleared=%d noiseProfileKept=%d muted=%d\n",
                     capturedNoise ? 1 : 0, capturedSpeech ? 1 : 0, takesReadyBeforeReset ? 1 : 0,
                     takesCleared ? 1 : 0, noiseProfileKept ? 1 : 0, micStillMuted ? 1 : 0);
        if (! ok) { std::printf ("FAIL: reset calibration data boundary (%s)\n", takeError.toRawUTF8()); ++fails; }
    }

    std::printf ("\n%s (%d failures)\n", fails == 0 ? "PROCESSOR TESTS PASSED" : "PROCESSOR TESTS FAILED", fails);
    return fails;
}
