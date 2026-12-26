#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace mfui
{
juce::String calibrationCompletionFeedback (const turdpolish::CalibrationResult& result);

inline const juce::Colour kBg          (0xFF08090A);
inline const juce::Colour kCard        (0xFF141517);
inline const juce::Colour kCardBorder  (0xFF2A2B2F);
inline const juce::Colour kInset       (0xFF0C0D0F);
inline const juce::Colour kInsetBorder (0xFF25272B);
inline const juce::Colour kTrack       (0xFF2A2C30);
inline const juce::Colour kControl     (0xFF1D1F22);
inline const juce::Colour kText        (0xFFF8F9FA);
inline const juce::Colour kTextSoft    (0xFFD4D6DB);
inline const juce::Colour kTextDim     (0xFFA8ABB2);
inline const juce::Colour kTextMuted   (0xFF858990);
inline const juce::Colour kAccent      (0xFFFF750B);
inline const juce::Colour kAccentLight (0xFFFF9A35);
inline const juce::Colour kAccentDeep  (0xFFC6601D);
inline const juce::Colour kAccentFill  (0xFF2B190E);
inline const juce::Colour kAmber       (0xFFFFCE73);
inline const juce::Colour kAmberBg     (0xFF352716);
inline const juce::Colour kAmberBorder (0xFF695024);
inline const juce::Colour kDark        (0xFF18100A);
inline constexpr float kCardRadius = 19.0f;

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

    juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> mousePosition,
                                           juce::Rectangle<int> parentArea) override;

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
    juce::Colour onFill { mfui::kAccent };
    juce::Colour border { 0 };
    juce::Colour textColour { mfui::kText };
    juce::Colour onTextColour { mfui::kDark };
    float radius = 8.0f;
    float fontSize = 13.0f;
    bool bold = true;
    float kerning = 0.01f;

    enum class Glyph { none, record, play, stop, speaker, close };
    Glyph glyph = Glyph::none;

    void paintButton (juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;
};

class ConsoleSlider : public juce::Slider
{
public:
    void paint (juce::Graphics& g) override;
};

class CardComponent : public juce::Component
{
public:
    void paint (juce::Graphics& g) override;
};

class DisclosureButton : public juce::TextButton
{
public:
    DisclosureButton (const juce::String& title, const juce::String& summary);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::String collapsedSummary;
};

class SuperstarButton : public juce::TextButton
{
public:
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

//==============================================================================
/** Overlay state for the guided calibration captures shown in the Input Analyzer. */
struct GuidedPrompt
{
    enum Stage { off = 0, noise, speech, loud, loudChoice, analyzing };
    Stage stage = off;
    float progress = 0.0f;
    int seconds = 0;
    juce::String step;     // e.g. "STEP 1 OF 3 · ROOM NOISE"
    juce::String message;  // prompt / script / instructions
};

class WaveformView : public juce::Component
{
public:
    explicit WaveformView (TurdPolishAudioProcessor& p) : proc (p) {}

    void setResult (std::shared_ptr<const turdpolish::CalibrationResult> r);
    void setGuided (const GuidedPrompt& p);
    void setFailureText (const juce::String& text);
    void showReference (bool show) { referenceVisible = show; hoveredCurve = -1; repaint(); }
    void showDynamics (bool show) { dynamicsVisible = show; repaint(); }
    void showActivity (bool show) { activityVisible = show; repaint(); }
    bool isActivityVisible() const noexcept { return activityVisible; }
    bool isDynamicsVisible() const noexcept { return dynamicsVisible && ! referenceVisible; }
    void setCompareBefore (bool before) { compareBefore = before; repaint(); }
    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    TurdPolishAudioProcessor& proc;
    std::shared_ptr<const turdpolish::CalibrationResult> result;
    juce::String failureText;
    GuidedPrompt guided;
    bool referenceVisible = false;
    bool dynamicsVisible = true, compareBefore = false, activityVisible = false;
    int hoveredCurve = -1;
};

class AnalyzerCard : public CardComponent
{
public:
    explicit AnalyzerCard (TurdPolishAudioProcessor& proc);

    void resized() override;
    void paint (juce::Graphics& g) override;

    /** Guided calibration action codes passed to onGuidedAction. */
    enum GuidedAction { retakeNoise = 0, retakeSpeech = 1, captureLoud = 2, skipLoud = 3 };
    std::function<void (int)> onGuidedAction;
    std::function<void()> onClearReferenceMatch;

    void setResult (std::shared_ptr<const turdpolish::CalibrationResult> r);
    void setFailureText (const juce::String& text);
    void setGuided (const GuidedPrompt& p);
    void setLoudButtonLabels (const juce::String& captureLabel, const juce::String& analyzeLabel);
    void setCompareBefore (bool before);
    bool isBefore() const noexcept { return beforeMode; }
    void tickLive();
    void refreshReference() { if (curveButton.getToggleState()) wave.repaint(); }

private:
    void setCompare (bool before);

    TurdPolishAudioProcessor& proc;
    WaveformView wave;
    void chooseProfile (bool save);
    ConsoleButton beforeBtn, afterBtn, curveButton, profileButton, activityButton;
    ConsoleButton retakeNoiseButton, retakeSpeechButton, loudButton, skipLoudButton;
    juce::ToggleButton dynamicsButton;
    ConsoleSlider amountSlider;
    juce::ToggleButton bypassMatch;
    std::unique_ptr<juce::FileChooser> profileChooser;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttach;
    juce::ToggleButton matchButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> matchAttach;
    std::shared_ptr<const turdpolish::CalibrationResult> result;
    juce::String failureText;
    GuidedPrompt guided;
    bool beforeMode = false;
};

class SessionBar : public CardComponent
{
public:
    enum class QuickTestState { ready, starting, recording, processing };

    explicit SessionBar (TurdPolishAudioProcessor& proc);

    void resized() override;
    void paint (juce::Graphics& g) override;
    void refresh();
    void setLoadEnabled (bool enabled) { loadButton.setEnabled (enabled); }
    void setQuickTestState (QuickTestState state);
    void setQuickTestEnabled (bool enabled) { quickTestEnabled = enabled; refresh(); }
    void setStatus (juce::String text, bool isError = false, double durationMs = 7000.0);
    std::function<void()> onLoadWav;
    std::function<void()> onQuickTest;

private:
    juce::Rectangle<int> waveBounds() const;
    void updateButtons (bool playing, bool hasSession);

    TurdPolishAudioProcessor& proc;
    ConsoleButton playButton, loopButton, saveButton, loadButton, liveBypassButton, quickTestButton;
    ConsoleButton beforeButton, afterButton;
    juce::ToggleButton liveMonitorButton, localMonitorButton, levelMatchButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> matchAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monitorAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> liveBypassAttach;

    bool lastPlaying = false;
    bool lastHasSession = false;
    bool lastLoop = false;
    bool lastBefore = false;
    bool lastMonitor = true;
    bool lastSaving = false;
    bool privatePreviewActive = false;
    bool quickTestEnabled = true;
    QuickTestState quickTestState = QuickTestState::ready;
    double privatePreviewStopAtMs = 0.0;
    juce::String statusText;
    bool statusIsError = false;
    double statusUntilMs = 0.0;

    // cached session waveform (the buffer can be up to 60 s; don't rescan it at 30 fps)
    std::vector<float> cachedWave;
    int cachedWaveGen = -1;
    int cachedWaveBars = 0;
    bool cachedWaveBefore = false;
};

class MeterCard : public CardComponent, public juce::SettableTooltipClient
{
public:
    MeterCard();
    void setState (float inDb, float outDb, float grDb, float lufs, float tp);
    void setInputGuidance (bool noLiveInput, bool standalone);
    std::function<void()> onReset;
    void mouseDown (const juce::MouseEvent&) override { if (onReset) onReset(); }
    void paint (juce::Graphics& g) override;

private:
    float inDb = -120.0f, outDb = -120.0f, grDb = 0.0f, lufs = -120.0f, truePeak = -120.0f;
};

class ChainCard : public CardComponent, public juce::SettableTooltipClient
{
public:
    explicit ChainCard (TurdPolishAudioProcessor& proc, bool effectsOnly = false);

    std::function<void (int)> onSelect;
    void setSelected (int index);
    int getSelected() const noexcept { return selected; }
    void refreshEnabledStates();
    void removeEffect (int module);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;

    juce::Rectangle<int> rowBounds (int module) const;

private:
    TurdPolishAudioProcessor& proc;
    bool effectsOnly = false;
    int selected = 0;
    std::array<bool, turdpolish::moduleCount> enabledCache {};
    turdpolish::ModuleOrder orderCache = turdpolish::defaultModuleOrder;
    void showAddMenu();
    void moveModule (int module, int direction);
    void setParameter (const char* id, float value);
    int rowHeight() const;
    bool groupVisible (int group) const;
};

class ChainOverview : public CardComponent
{
public:
    explicit ChainOverview (TurdPolishAudioProcessor&);
    void refresh();
    void resized() override;
    void paint (juce::Graphics&) override;
    std::function<void (int)> onSelect;
    static constexpr int preferredHeight = 132;

private:
    TurdPolishAudioProcessor& proc;
    std::array<ConsoleButton, turdpolish::moduleCount> buttons;
    std::array<bool, turdpolish::moduleCount> enabled {};
    turdpolish::ModuleOrder order = turdpolish::defaultModuleOrder;
    juce::Label noiseCleanupLabel, speechClarityLabel, voiceLevelLabel;
    juce::ComboBox noiseCleanupChoice, speechClarityChoice;
    ConsoleSlider voiceLevelSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> voiceLevelAttachment;
};

// Interactive EQ response and controls for the selected band.
class VisualEq : public juce::Component, private juce::Timer
{
public:
    explicit VisualEq (TurdPolishAudioProcessor&);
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
    TurdPolishAudioProcessor& proc;
    int selected = 1;
    int hoveredRegion = -1;
    bool dragging = false;
    ConsoleSlider frequency, gain, width;
    juce::ComboBox bandSelector;
    juce::ToggleButton extraEnabled;
    juce::Label frequencyLabel, gainLabel, widthLabel, hint;
    std::array<float, 22> lastValues {};
};

class CompressorCurve : public juce::Component, private juce::Timer
{
public:
    explicit CompressorCurve (TurdPolishAudioProcessor&);
    void paint (juce::Graphics&) override;
    static constexpr int height = 230;

private:
    void timerCallback() override;
    void refresh();
    float reductionAt (float input) const;
    float makeupGain() const noexcept { return params.compEnabled ? params.compMakeupDb : 0.0f; }

    TurdPolishAudioProcessor& proc;
    turdpolish::ChainParams params;
    bool hasParams = false;
};

class ModulePanel : public CardComponent
{
public:
    ModulePanel (TurdPolishAudioProcessor& proc, const juce::String& groupName,
                 const juce::String& desc);

    void resized() override;
    void paint (juce::Graphics& g) override;
    int getMinimumHeight() const noexcept { return 500 + (compressorCurve ? CompressorCurve::height + 12 : 0); }

private:
    struct Control
    {
        juce::Label label;
        ConsoleSlider slider;
        std::unique_ptr<juce::ComboBox> choice;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> choiceAttach;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    std::unique_ptr<VisualEq> visualEq;
    std::unique_ptr<CompressorCurve> compressorCurve;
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
    juce::Colour rightColour { mfui::kAccent };
};

//==============================================================================
/** Full-editor modal overlay guiding the user through calibration:
    step intro (Ready / Skip), 3-2-1 countdown, live recording with script,
    and the "Making your microphone sound dreamy..." analyzing screen. */
class CalibrationModal : public juce::Component
{
public:
    enum class Mode { hidden, prep, countdown, recording, analyzing };

    explicit CalibrationModal (TurdPolishAudioProcessor& proc);

    std::function<void()> onReady;
    std::function<void()> onSkip;
    std::function<void()> onStop;
    std::function<void()> onCancel;

    void setState (Mode mode,
                   turdpolish::CalibrationTake take,
                   int countdownRemaining,
                   float recordProgress,
                   int targetSeconds,
                   const juce::String& errorText,
                   bool canSkip,
                   bool isRecalibrate);

    Mode getMode() const noexcept { return mode; }
    turdpolish::CalibrationTake getTake() const noexcept { return take; }

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    TurdPolishAudioProcessor& proc;
    Mode mode = Mode::hidden;
    turdpolish::CalibrationTake take = turdpolish::CalibrationTake::noise;
    int countdown = 0;
    float progress = 0.0f;
    int targetSecs = 4;
    juce::String error;
    bool skipAllowed = true;
    bool recalibrate = false;
    double animStartMs = 0.0;

    ConsoleButton readyButton, skipButton, stopButton, cancelButton, closeButton;
    juce::Rectangle<int> cardBounds;
};

//==============================================================================
class TurdPolishAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public StandaloneShortcutTarget,
                                     private juce::Timer
{
public:
    explicit TurdPolishAudioProcessorEditor (TurdPolishAudioProcessor& p);
    ~TurdPolishAudioProcessorEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    SuperstarResult toggleSuperstarFromShortcut() override;

    /** Switches the right-hand processor panel and highlights the chain row. */
    void selectModule (int index);

private:
    enum class CalPhase { idle, prep, countdown, recording, loudChoice, analyzing };

    void timerCallback() override;
    void startStopCalibration();
    void confirmReset();
    void resetAllParameters();
    void choosePreset (bool save);
    std::vector<float> captureHistory() const;
    void pollHistory (double now);
    void commitHistory();
    void moveHistory (int direction);
    std::vector<std::vector<float>> historyStates;
    std::vector<float> pendingHistory;
    size_t historyIndex = 0;
    double historyChangedAt = 0, nextHistoryPoll = 0;
    void checkForUpdates();
    void startGuidedCalibration();
    void enterStepPrep (turdpolish::CalibrationTake take, const juce::String& errorMessage = {});
    void startStepCountdown();
    void skipCurrentStep();
    void cancelGuidedCalibration();
    void beginCalibrationTake (turdpolish::CalibrationTake take);
    void enterLoudChoice();
    void handleGuidedAction (int action);
    void beginGuidedAnalysis (bool reapplyReference);
    void finishGuidedAnalysis();
    void failCalibrationTake (const juce::String& message, bool toLoudChoice);
    void showGuidedRecording();
    void updateCalibrationModal();
    void setCalibrateIdle();
    void setCalibrateRecording();
    void setCalibrateLoudChoice();
    void setCalibrateAnalyzing();
    void updateSuperstarView();
    void updatePanelVisibility();
    void setAnalysisExpanded (bool expanded);
    void revealPanel (const DisclosureButton&, int belowHeader);
    void updateMicStatus();
    void chooseReference();
    void chooseSessionWav (bool continueToReference);
    void captureReferenceSource();
    void startQuickVoiceTest();
    void showReferenceStatus (juce::String text, double durationMs = 8000.0);

    class ConsolePage : public juce::Component
    {
    public:
        explicit ConsolePage (TurdPolishAudioProcessorEditor& editor) : owner (editor) {}
        void paint (juce::Graphics&) override;

    private:
        TurdPolishAudioProcessorEditor& owner;
    };

    TurdPolishAudioProcessor& processor;
    ConsoleLookAndFeel lnf;
    juce::TooltipWindow tooltips;
    ConsolePage consolePage { *this };
    juce::Viewport consoleViewport { "TurdPolish controls" };
    ConsoleButton helpButton, presetButton, resetButton, calibrateButton, recalibrateButton, referenceButton;
    ConsoleButton soundModeButton;
    ConsoleButton muteMicButton, micCheckButton, shortcutsButton;
    juce::Label micStatusLabel;
    StandaloneMicStatus micStatus;
    double nextMicStatusRefresh = 0.0;
    std::unique_ptr<juce::ParameterAttachment> muteMicAttachment;
    SuperstarButton superstarButton;
    ConsoleSlider superstarMix;
    bool showingSuperstar = false;
    double superstarGlowStartMs = 0.0, superstarGlowFrameMs = 0.0;
    float superstarVoiceGlow = 0.0f;
    std::unique_ptr<juce::FileChooser> presetChooser;
    double presetFlashUntil = 0.0;
    // The pointer is read and written only on the message thread.
    struct UpdateCheckTarget { TurdPolishAudioProcessorEditor* editor = nullptr; };
    std::shared_ptr<UpdateCheckTarget> updateCheckTarget = std::make_shared<UpdateCheckTarget>();
    bool updateCheckRunning = false;
    std::unique_ptr<juce::FileChooser> referenceChooser;
    std::unique_ptr<juce::FileChooser> sessionChooser;
    juce::Label referenceUnavailable;
    bool referenceAfterImport = false;
    double referenceCaptureDeadline = 0.0;
    bool quickTestCaptureActive = false;
    bool quickTestAfterImport = false;
    double quickTestCaptureDeadline = 0.0;
    juce::String referenceStatus;
    double referenceStatusUntil = 0;
    AnalyzerCard analyzer;
    MeterCard meters;
    SessionBar sessionBar;
    DisclosureButton analysisHeader { "Analyze & compare", "Live graph, Before/After and Reference Match" };
    DisclosureButton processingHeader { "Sound controls", "Gate, EQ, compressor and more" };
    ChainCard chain, effectsChain;
    ChainOverview chainOverview;
    FooterBar footer;
    std::vector<std::unique_ptr<ModulePanel>> modules;
    CalibrationModal calModal;
    int selectedModule = 0;

    CalPhase calPhase = CalPhase::idle;
    turdpolish::CalibrationTake calTake = turdpolish::CalibrationTake::speech;
    int calWaitTicks = 0;
    double calCountdownEndMs = 0.0;
    int calLastCountdownSec = 0;
    bool calIsRecalibrate = false;
    juce::String calModalError;
    double resetFlashUntilMs = 0.0;
    bool beforeState = false;
    juce::uint64 paramSignature = 0;
    double paramDirtyAtMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TurdPolishAudioProcessorEditor)
};
