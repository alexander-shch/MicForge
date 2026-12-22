#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace mfui
{
inline const juce::Colour kBg          (0xFF0B1116);
inline const juce::Colour kCard        (0xFF121A21);
inline const juce::Colour kCardBorder  (0xFF1F2C37);
inline const juce::Colour kInset       (0xFF0A1015);
inline const juce::Colour kInsetBorder (0xFF22313D);
inline const juce::Colour kTrack       (0xFF26333F);
inline const juce::Colour kText        (0xFFE9F1F6);
inline const juce::Colour kTextSoft    (0xFFBAC8D3);
inline const juce::Colour kTextDim     (0xFF7F919F);
inline const juce::Colour kTextMuted   (0xFF5C6E7D);
inline const juce::Colour kTeal        (0xFF48E0C6);
inline const juce::Colour kTealDeep    (0xFF2A7770);
inline const juce::Colour kTealFill    (0xFF163330);
inline const juce::Colour kAmber       (0xFFEBA94E);
inline const juce::Colour kAmberBg     (0xFF2B2419);
inline const juce::Colour kAmberBorder (0xFF5A4424);
inline const juce::Colour kDark        (0xFF06110F);

inline juce::Font makeFont (const char* family, float height, bool bold, float kerning = 0.0f)
{
    juce::FontOptions opts (height);
    opts = opts.withName (family);
    if (bold) opts = opts.withStyle ("Bold");
    if (kerning != 0.0f) opts = opts.withKerningFactor (kerning);
    return juce::Font (opts);
}

inline juce::Font uiFont (float h, bool bold = false, float kerning = 0.0f)
{
    return makeFont ("Segoe UI", h <= 13 ? std::max (12.5f, h * 1.30f) : h * 1.12f, bold, kerning);
}

inline juce::Font capsFont (float h)
{
    return makeFont ("Segoe UI", std::max (12.5f, h * 1.30f), true, 0.04f);
}

inline juce::Font numFont (float h, bool bold = true)
{
    return makeFont ("Consolas", h <= 13 ? std::max (12.5f, h * 1.30f) : h * 1.12f, bold, 0.0f);
}
} // namespace mfui

//==============================================================================
// Value box drawn under each rotary (serves as the Slider's text box so typing works).
class KnobValueLabel : public juce::Label
{
public:
    KnobValueLabel();
    void paint (juce::Graphics& g) override;
};

class ConsoleLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ConsoleLookAndFeel();

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override;

    juce::Label* createSliderTextBox (juce::Slider& slider) override;

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox& box) override;

    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
};

//==============================================================================
class ConsoleButton : public juce::TextButton
{
public:
    ConsoleButton() : juce::TextButton() {}
    explicit ConsoleButton (const juce::String& text);

    juce::Colour fill { mfui::kCard };
    juce::Colour onFill { mfui::kTeal };
    juce::Colour border { 0 };
    juce::Colour textColour { mfui::kText };
    juce::Colour onTextColour { mfui::kDark };
    float radius = 8.0f;
    float fontSize = 13.0f;
    bool bold = true;
    float kerning = 0.01f;

    enum class Glyph { none, record, play, stop };
    Glyph glyph = Glyph::none;

    void paintButton (juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;
};

class CardComponent : public juce::Component
{
public:
    void paint (juce::Graphics& g) override;
};

//==============================================================================
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (MicForgeAudioProcessor& p) : proc (p) {}

    void setResult (std::shared_ptr<const micforge::CalibrationResult> r);
    void setRecording (bool rec, float progress, int durationSeconds);
    void setFailureText (const juce::String& text);
    void showReference (bool show) { referenceVisible = show; hoveredCurve = -1; repaint(); }
    void showDynamics (bool show) { dynamicsVisible = show; repaint(); }
    bool isDynamicsVisible() const noexcept { return dynamicsVisible && ! referenceVisible; }
    void setCompareBefore (bool before) { compareBefore = before; repaint(); }
    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    MicForgeAudioProcessor& proc;
    std::shared_ptr<const micforge::CalibrationResult> result;
    juce::String failureText;
    bool recording = false;
    bool referenceVisible = false;
    bool dynamicsVisible = true, compareBefore = false;
    int hoveredCurve = -1;
    float progress = 0.0f;
    int recordSeconds = 8;
};

class AnalyzerCard : public CardComponent
{
public:
    explicit AnalyzerCard (MicForgeAudioProcessor& proc);

    void resized() override;
    void paint (juce::Graphics& g) override;

    void setResult (std::shared_ptr<const micforge::CalibrationResult> r);
    void setFailureText (const juce::String& text);
    void setRecording (bool rec, float progress);
    void setCompareBefore (bool before);
    bool isBefore() const noexcept { return beforeMode; }
    void tickRecording();
    void tickLive();
    void refreshReference() { if (curveButton.getToggleState()) wave.repaint(); }
    void syncFromParameters();

private:
    void setCompare (bool before);

    MicForgeAudioProcessor& proc;
    WaveformView wave;
    void chooseProfile (bool save);
    ConsoleButton beforeBtn, afterBtn, curveButton, profileButton;
    juce::ToggleButton dynamicsButton;
    juce::Slider amountSlider;
    juce::ToggleButton bypassMatch;
    std::unique_ptr<juce::FileChooser> profileChooser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttach;
    juce::ToggleButton matchButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> matchAttach;
    juce::ComboBox captureCombo;
    std::shared_ptr<const micforge::CalibrationResult> result;
    juce::String failureText;
    bool beforeMode = false;
    bool recording = false;
    float progress = 0.0f;
};

class SessionBar : public CardComponent
{
public:
    explicit SessionBar (MicForgeAudioProcessor& proc);

    void resized() override;
    void paint (juce::Graphics& g) override;
    void refresh();

private:
    juce::Rectangle<int> waveBounds() const;
    void updateButtons (bool playing, bool hasSession);

    MicForgeAudioProcessor& proc;
    ConsoleButton playButton, loopButton, saveButton;
    juce::ToggleButton liveMonitorButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monitorAttach;

    bool lastPlaying = false;
    bool lastHasSession = false;
    bool lastLoop = false;
    bool lastBefore = false;
    bool lastMonitor = true;
    bool lastSaving = false;
    juce::String statusText;
    bool statusIsError = false;
    double statusUntilMs = 0.0;

    // cached session waveform (the buffer can be up to 60 s; don't rescan it at 30 fps)
    std::vector<float> cachedWave;
    int cachedWaveGen = -1;
    int cachedWaveBars = 0;
    bool cachedWaveBefore = false;
};

class MeterCard : public CardComponent
{
public:
    void setState (float inDb, float outDb, float grDb);
    void paint (juce::Graphics& g) override;

private:
    float inDb = -120.0f, outDb = -120.0f, grDb = 0.0f;
};

class ChainCard : public CardComponent
{
public:
    explicit ChainCard (MicForgeAudioProcessor& proc);

    std::function<void (int)> onSelect;
    void setSelected (int index);
    int getSelected() const noexcept { return selected; }
    void refreshEnabledStates();
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;

    juce::Rectangle<int> rowBounds (int index) const;

private:
    MicForgeAudioProcessor& proc;
    int selected = 0;
    std::array<bool, 6> enabledCache { { true, true, true, true, true, true } };
};

// Interactive EQ response and controls for the selected band.
class VisualEq : public juce::Component, private juce::Timer
{
public:
    explicit VisualEq (MicForgeAudioProcessor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void selectBand (int);
    void setNodeValue (const char*, float);
    void enableSelectedExtra();
    float value (const char*) const;
    float xForHz (float) const;
    float hzForX (float) const;
    float yForDb (float) const;
    void setFromPoint (juce::Point<float>);
    juce::Rectangle<float> plotBounds() const;
    MicForgeAudioProcessor& proc;
    int selected = 1;
    int hoveredRegion = -1;
    bool dragging = false;
    juce::Slider frequency, gain, width;
    juce::ComboBox bandSelector;
    juce::ToggleButton extraEnabled;
    juce::Label frequencyLabel, gainLabel, widthLabel, hint;
    std::array<float, 22> lastValues {};
};

class ModulePanel : public CardComponent
{
public:
    ModulePanel (MicForgeAudioProcessor& proc, const juce::String& groupName,
                 const juce::String& desc);

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    struct Control
    {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    std::unique_ptr<VisualEq> visualEq;
    juce::String group;
    juce::String description;
    juce::String enableParamId;
    bool hasEnable = false;
    int cols = 4;

    juce::ToggleButton enableButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> enableAttach;
    std::vector<std::unique_ptr<Control>> controls;
};

class FooterBar : public juce::Component
{
public:
    void setTexts (const juce::String& leftText, const juce::String& rightText,
                   juce::Colour rightColour);
    void paint (juce::Graphics& g) override;

private:
    juce::String left, right;
    juce::Colour rightColour { mfui::kTeal };
};

//==============================================================================
class MicForgeAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    explicit MicForgeAudioProcessorEditor (MicForgeAudioProcessor& p);
    ~MicForgeAudioProcessorEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Switches the right-hand processor panel and highlights the chain row. */
    void selectModule (int index);

private:
    void timerCallback() override;
    void startStopCalibration();
    void resetAllParameters();
    void choosePreset (bool save);
    void setCalibrateIdle();
    void setCalibrateRecording();
    void setCalibrateAnalyzing();

    MicForgeAudioProcessor& processor;
    ConsoleLookAndFeel lnf;
    ConsoleButton helpButton, presetButton, resetButton, calibrateButton, referenceButton;
    std::unique_ptr<juce::FileChooser> presetChooser;
    double presetFlashUntil = 0.0;
    std::unique_ptr<juce::FileChooser> referenceChooser;
    juce::String referenceStatus;
    double referenceStatusUntil = 0;
    AnalyzerCard analyzer;
    MeterCard meters;
    SessionBar sessionBar;
    ChainCard chain;
    FooterBar footer;
    std::vector<std::unique_ptr<ModulePanel>> modules;
    int selectedModule = 0;

    bool waitingForCal = false;
    bool analysisStarted = false;
    double resetFlashUntilMs = 0.0;
    bool beforeState = false;
    juce::uint64 paramSignature = 0;
    double paramDirtyAtMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MicForgeAudioProcessorEditor)
};
