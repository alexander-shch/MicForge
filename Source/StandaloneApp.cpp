#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <BinaryData.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include "PluginProcessor.h"
#include "WindowsTray.h"
#include "StandaloneRouting.h"
#include "StandaloneMonitorControl.h"
#include "Parameters.h"

namespace
{
class TurdPolishPluginHolder final : public juce::StandalonePluginHolder
{
public:
    TurdPolishPluginHolder (juce::PropertySet* settings, std::function<void()> onPluginReset)
        : StandalonePluginHolder (settings, false), pluginReset (std::move (onPluginReset))
    {
        // This flag controls JUCE's banner and checkbox. Its audio callback
        // still checks the separate input mute.
        processorHasPotentialFeedbackLoop = false;
    }

    void createPlugin() override
    {
        StandalonePluginHolder::createPlugin();
        processorHasPotentialFeedbackLoop = false;
        if (pluginReset) pluginReset();
    }

private:
    std::function<void()> pluginReset;
};

class TurdPolishWindow final : public juce::StandaloneFilterWindow
{
public:
    TurdPolishWindow (juce::PropertySet* settings, std::function<void()> hide, std::function<void()> pluginReset)
        : StandaloneFilterWindow ("TurdPolish", juce::Colour (0xff141517),
                                  std::make_unique<TurdPolishPluginHolder> (settings, std::move (pluginReset))),
          hideWindow (std::move (hide))
    {
        setIcon (juce::ImageFileFormat::loadFrom (BinaryData::TurdPolishTray_png,
                                                  BinaryData::TurdPolishTray_pngSize));
    }

    void closeButtonPressed() override { hideWindow(); }

    void minimisationStateChanged (bool minimised) override
    {
        if (minimised) hideWindow();
    }

private:
    std::function<void()> hideWindow;
};

struct SignalCheckSnapshot
{
    juce::String inputDevice, outputDevice;
    float inputDb = -120.0f, outputDb = -120.0f;
    bool audioInputMuted = false, micMuted = false, cableRoute = false;
};

class SignalCheckPanel final : public juce::Component, private juce::Timer
{
public:
    SignalCheckPanel (std::function<SignalCheckSnapshot()> readStatus,
                      std::function<void (juce::Component&)> setUpCable)
        : readStatus (std::move (readStatus)), setUpCable (std::move (setUpCable))
    {
        setSize (560, 500);
        routeButton.setButtonText ("Set up VB-CABLE");
        routeButton.setTooltip ("Connect TurdPolish to the virtual microphone.");
        routeButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xfff47721));
        routeButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff8c38));
        routeButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff17191b));
        routeButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff17191b));
        routeButton.onClick = [this]
        {
            if (this->setUpCable) this->setUpCable (routeButton);
            refresh();
        };
        addAndMakeVisible (routeButton);
        startTimerHz (8);
        refresh();
    }

    void paint (juce::Graphics& g) override
    {
        const auto bg = juce::Colour (0xff11171b);
        const auto card = juce::Colour (0xff192126);
        const auto border = juce::Colour (0xff29363d);
        const auto white = juce::Colour (0xfff4f5f6);
        const auto secondary = juce::Colour (0xffb5c0c5);
        const auto dim = juce::Colour (0xff7f9098);
        const auto orange = juce::Colour (0xffff842e);
        const auto green = juce::Colour (0xff35d5b6);
        const auto amber = juce::Colour (0xffffb44c);
        g.fillAll (bg);

        g.setColour (white);
        g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
        g.drawText ("Signal check", 22, 18, getWidth() - 44, 30, juce::Justification::centredLeft);
        g.setColour (secondary);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText ("Follow your microphone from TurdPolish to the app that records it.",
                    22, 50, getWidth() - 44, 22, juce::Justification::centredLeft);

        const auto inputStatusColour = snapshot.audioInputMuted ? amber
            : snapshot.inputDb > -70.0f ? green : dim;
        const auto inputStatus = snapshot.audioInputMuted ? "Microphone input is muted"
            : snapshot.inputDb > -70.0f ? "Microphone signal detected" : "Speak to check the input";
        drawMeterCard (g, { 20, 82, getWidth() - 40, 100 }, card, border, white, secondary, dim,
                       "1  TURDPOLISH INPUT", deviceLabel (snapshot.inputDevice, "No input selected"),
                       snapshot.inputDb, inputStatus, inputStatusColour, green, orange);

        const auto outputStatusColour = snapshot.micMuted ? amber
            : snapshot.inputDb > -70.0f && snapshot.outputDb > -78.0f ? green
            : snapshot.inputDb > -70.0f ? amber : dim;
        const auto outputStatus = snapshot.micMuted ? "Mic output is muted"
            : snapshot.inputDb > -70.0f && snapshot.outputDb > -78.0f ? "Processed signal is flowing"
            : snapshot.inputDb > -70.0f ? "Input detected · output is quiet; check the gate"
            : "Waiting for microphone signal";
        const auto routeText = snapshot.cableRoute ? "VB-CABLE route active" : "VB-CABLE is not the selected output";
        drawMeterCard (g, { 20, 192, getWidth() - 40, 100 }, card, border, white, secondary, dim,
                       "2  PROCESSED TURDPOLISH OUTPUT",
                       deviceLabel (snapshot.outputDevice, "No output selected") + "  ·  " + routeText,
                       snapshot.outputDb, outputStatus, outputStatusColour, green, orange);

        const juce::Rectangle<int> receiver (20, 302, getWidth() - 40, 96);
        g.setColour (card);
        g.fillRoundedRectangle (receiver.toFloat(), 12.0f);
        g.setColour (border);
        g.drawRoundedRectangle (receiver.toFloat().reduced (0.5f), 12.0f, 1.0f);
        g.setColour (orange);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText ("3  IN DISCORD, RECORDER OR ANOTHER APP", receiver.getX() + 14,
                    receiver.getY() + 10, receiver.getWidth() - 28, 17, juce::Justification::centredLeft);
        g.setColour (white);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText ("Select CABLE Output (VB-Audio Virtual Cable) as the microphone.",
                    receiver.getX() + 14, receiver.getY() + 33, receiver.getWidth() - 28, 22,
                    juce::Justification::centredLeft, true);
        g.setColour (secondary);
        g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.drawText ("TurdPolish sends audio to CABLE Input. This check can confirm TurdPolish's meters and route,"
                    " but the receiving app's selected device must be checked there.",
                    receiver.getX() + 14, receiver.getY() + 57, receiver.getWidth() - 28, 31,
                    juce::Justification::centredLeft, true);

        g.setColour (snapshot.cableRoute ? green : amber);
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        const juce::String footer = snapshot.cableRoute
            ? "TurdPolish is routed to VB-CABLE. Start speaking and watch both meters."
            : "Use Set up VB-CABLE, or choose CABLE Input in Options → Audio/MIDI Settings.";
        g.drawFittedText (footer, 22, 406, getWidth() - 44, 28, juce::Justification::centredLeft, 2);
    }

    void resized() override
    {
        routeButton.setBounds (getWidth() - 190, getHeight() - 48, 168, 32);
    }

private:
    static juce::String deviceLabel (const juce::String& name, const juce::String& fallback)
    {
        return name.isNotEmpty() ? name : fallback;
    }

    static juce::String levelText (float db)
    {
        return ! std::isfinite (db) || db <= -119.0f ? "-inf dBFS" : juce::String (db, 1) + " dBFS";
    }

    static void drawMeterCard (juce::Graphics& g, juce::Rectangle<int> bounds,
                               juce::Colour card, juce::Colour border, juce::Colour text,
                               juce::Colour secondary, juce::Colour dim,
                               const juce::String& title, const juce::String& device,
                               float db, const juce::String& status, juce::Colour statusColour,
                               juce::Colour meterColour, juce::Colour hotColour)
    {
        g.setColour (card);
        g.fillRoundedRectangle (bounds.toFloat(), 12.0f);
        g.setColour (border);
        g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 12.0f, 1.0f);
        g.setColour (text);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        g.drawText (title, bounds.getX() + 14, bounds.getY() + 9, bounds.getWidth() - 170, 17,
                    juce::Justification::centredLeft);
        g.setColour (statusColour);
        g.drawText (status, bounds.getRight() - 205, bounds.getY() + 9, 190, 17,
                    juce::Justification::centredRight, true);
        g.setColour (secondary);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawFittedText (device, bounds.getX() + 14, bounds.getY() + 29,
                          bounds.getWidth() - 28, 20, juce::Justification::centredLeft, 1);

        const auto meter = juce::Rectangle<float> ((float) bounds.getX() + 14.0f,
            (float) bounds.getY() + 63.0f, (float) bounds.getWidth() - 92.0f, 10.0f);
        g.setColour (juce::Colour (0xff0e1418));
        g.fillRoundedRectangle (meter, 5.0f);
        const float amount = db <= -119.0f || ! std::isfinite (db)
            ? 0.0f : juce::jlimit (0.0f, 1.0f, (db + 72.0f) / 72.0f);
        g.setColour (db > -9.0f ? hotColour : meterColour);
        if (amount > 0.0f) g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * amount), 5.0f);
        g.setColour (secondary);
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.drawText (levelText (db), bounds.getRight() - 72, bounds.getY() + 59, 60, 18,
                    juce::Justification::centredRight);
        g.setColour (dim);
        g.drawText ("-72", (int) meter.getX(), bounds.getBottom() - 15, 30, 12,
                    juce::Justification::centredLeft);
        g.drawText ("0 dBFS", (int) meter.getRight() - 42, bounds.getBottom() - 15, 42, 12,
                    juce::Justification::centredRight);
    }

    void refresh()
    {
        if (readStatus) snapshot = readStatus();
        repaint();
    }

    void timerCallback() override { refresh(); }

    std::function<SignalCheckSnapshot()> readStatus;
    std::function<void (juce::Component&)> setUpCable;
    SignalCheckSnapshot snapshot;
    juce::TextButton routeButton;
};

class TurdPolishTray final : public WindowsTrayIcon
{
public:
    std::function<void()> showWindow, setup, audioSettings, renameMicrophone, quit, toggleMute, toggleSuperstar;

    TurdPolishTray ()
    {
        onLeftClick = [this] { if (showWindow) showWindow(); };
        onRightClick = [this] { showMenu(); };
        onHotkey = [this] (int id)
        {
            if (id == shortcuts[0].registration && toggleMute) toggleMute();
            if (id == shortcuts[1].registration && showWindow)
            {
                focusForMenu();
                showWindow();
            }
            if (id == shortcuts[2].registration && toggleSuperstar) toggleSuperstar();
        };
    }

    ~TurdPolishTray() override
    {
        for (const auto& shortcut : shortcuts) unregisterHotkey (shortcut.registration);
    }

    void initialiseShortcuts (juce::PropertySet* userSettings)
    {
        settings = userSettings;
        for (size_t i = 0; i < shortcuts.size(); ++i)
        {
            auto& shortcut = shortcuts[i];
            const auto saved = settings != nullptr ? settings->getIntValue (shortcut.property, (int) shortcut.key)
                                                    : (int) shortcut.key;
            if (saved == 0 || isShortcutKey ((UINT) saved)) shortcut.key = (UINT) saved;
            setShortcut (i, shortcut.key);
        }
    }

    void showShortcutMenu (juce::Component& anchor)
    {
        auto menu = makeShortcutMenu();
        juce::WeakReference<TurdPolishTray> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor), [safe] (int choice)
        {
            if (safe != nullptr) safe->handleShortcutChoice (choice);
        });
    }

private:
    static constexpr int firstShortcutItem = 20;
    struct Shortcut
    {
        const char* name;
        const char* property;
        UINT key;
        int registration = 0;
    };

    static bool isShortcutKey (UINT key)
    {
        return (key >= VK_F1 && key <= VK_F11) || (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9');
    }

    static juce::String keyName (UINT key)
    {
        if (key == 0) return "Off";
        if (key >= VK_F1 && key <= VK_F11) return "Ctrl+Alt+F" + juce::String ((int) (key - VK_F1 + 1));
        return "Ctrl+Alt+" + juce::String::charToString ((juce::juce_wchar) key);
    }

    bool setShortcut (size_t index, UINT key)
    {
        auto& shortcut = shortcuts[index];
        if (key == shortcut.key && shortcut.registration != 0) return true;

        const int firstId = 100 + (int) index;
        const int newId = shortcut.registration == firstId ? firstId + 10 : firstId;
        // Keep the existing binding if Windows rejects the replacement.
        if (key != 0 && ! registerHotkey (newId, MOD_CONTROL | MOD_ALT, key)) return false;
        unregisterHotkey (shortcut.registration);
        shortcut.key = key;
        shortcut.registration = key == 0 ? 0 : newId;
        return true;
    }

    void editShortcut (size_t index)
    {
        juce::Array<UINT> keys { 0 };
        for (UINT key = VK_F1; key <= VK_F11; ++key) keys.add (key);
        for (UINT key = 'A'; key <= 'Z'; ++key) keys.add (key);
        for (UINT key = '0'; key <= '9'; ++key) keys.add (key);
        juce::StringArray labels;
        for (UINT key : keys) labels.add (keyName (key));

        if (showWindow) showWindow();
        auto* dialog = new juce::AlertWindow ("Keyboard shortcut", shortcuts[index].name,
                                              juce::MessageBoxIconType::NoIcon);
        dialog->addComboBox ("key", labels, "Shortcut");
        dialog->getComboBoxComponent ("key")->setSelectedItemIndex (keys.indexOf (shortcuts[index].key));
        dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::WeakReference<TurdPolishTray> safe (this);
        juce::Component::SafePointer<juce::AlertWindow> safeDialog (dialog);
        dialog->enterModalState (true, juce::ModalCallbackFunction::create (
            [safe, safeDialog, index, keys] (int result)
            {
                if (safe == nullptr || safeDialog == nullptr || result != 1) return;
                const int selected = safeDialog->getComboBoxComponent ("key")->getSelectedItemIndex();
                if (! juce::isPositiveAndBelow (selected, keys.size())) return;
                const auto key = keys[selected];
                if (safe->setShortcut (index, key))
                {
                    if (safe->settings != nullptr)
                        safe->settings->setValue (safe->shortcuts[index].property, (int) key);
                }
                else
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                        "Keyboard shortcut unavailable", keyName (key) + " is already in use or reserved by Windows.");
            }), true);
    }

    juce::PopupMenu makeShortcutMenu() const
    {
        juce::PopupMenu menu;
        for (size_t i = 0; i < shortcuts.size(); ++i)
        {
            const auto& shortcut = shortcuts[i];
            auto label = juce::String (shortcut.name) + "  (" + keyName (shortcut.key);
            if (shortcut.key != 0 && shortcut.registration == 0) label += ", unavailable";
            menu.addItem (firstShortcutItem + (int) i, label + ")");
        }
        return menu;
    }

    void handleShortcutChoice (int choice)
    {
        const int index = choice - firstShortcutItem;
        if (juce::isPositiveAndBelow (index, (int) shortcuts.size())) editShortcut ((size_t) index);
    }

    void showMenu ()
    {
        focusForMenu ();
        juce::PopupMenu menu;
        menu.addItem (1, "Show TurdPolish");
        menu.addItem (2, "Virtual microphone setup...");
        menu.addItem (3, "Audio settings...");
        menu.addItem (5, "Rename virtual microphone...");
        menu.addSubMenu ("Keyboard shortcuts", makeShortcutMenu());
        menu.addSeparator();
        menu.addItem (4, "Exit TurdPolish");
        juce::WeakReference<TurdPolishTray> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe] (int choice)
        {
            if (safe == nullptr) return;
            safe->finishMenu ();
            if (choice == 1 && safe->showWindow) safe->showWindow();
            if (choice == 2 && safe->setup) safe->setup();
            if (choice == 3 && safe->audioSettings) safe->audioSettings();
            if (choice == 5 && safe->renameMicrophone) safe->renameMicrophone();
            if (choice == 4 && safe->quit) safe->quit();
            safe->handleShortcutChoice (choice);
        });
    }

    std::array<Shortcut, 3> shortcuts {{
        { "Mute or unmute mic", "hotkeyMute", VK_F9 },
        { "Show TurdPolish", "hotkeyShow", VK_F10 },
        { "Toggle Superstar", "hotkeySuperstar", VK_F11 }
    }};
    juce::PropertySet* settings = nullptr;
    JUCE_DECLARE_WEAK_REFERENCEABLE (TurdPolishTray)
};

// Copies the VB-CABLE recording endpoint to the current Windows playback device.
// This gives the standalone app a local listen path without changing its primary
// output, which remains CABLE Input for Discord and other recording apps.
class CableLocalMonitor final : private juce::AudioIODeviceCallback
{
public:
    bool open (const juce::String& preferredType, juce::String& error)
    {
        close();
        auto& types = manager.getAvailableDeviceTypes();
        juce::AudioIODeviceType* selectedType = nullptr;
        juce::String inputName, outputName;

        auto findDevices = [&] (juce::AudioIODeviceType& type)
        {
            type.scanForDevices();
            const auto inputs = type.getDeviceNames (true);
            const auto outputs = type.getDeviceNames (false);
            juce::String cableInput;
            for (const auto& name : inputs)
                if (turdpolish::routing::isVbCableRecording (name))
                {
                    cableInput = name;
                    break;
                }
            if (cableInput.isEmpty() || outputs.isEmpty()) return false;

            juce::String playback;
            const int defaultIndex = type.getDefaultDeviceIndex (false);
            if (juce::isPositiveAndBelow (defaultIndex, outputs.size())
                && ! outputs[defaultIndex].containsIgnoreCase ("CABLE"))
                playback = outputs[defaultIndex];
            if (playback.isEmpty())
                for (const auto& candidate : outputs)
                    if (! candidate.containsIgnoreCase ("CABLE")
                        && ! candidate.containsIgnoreCase ("VB-Audio"))
                    {
                        playback = candidate;
                        break;
                    }
            if (playback.isEmpty()) return false;

            selectedType = &type;
            inputName = cableInput;
            outputName = playback;
            return true;
        };

        if (preferredType.isNotEmpty())
            for (auto* type : types)
                if (type->getTypeName() == preferredType && findDevices (*type)) break;
        if (selectedType == nullptr)
            for (auto* type : types)
                if (findDevices (*type)) break;

        if (selectedType == nullptr)
        {
            error = "TurdPolish could not find VB-CABLE's CABLE Output and a Windows playback device. Check the VB-CABLE installation and your Windows sound devices.";
            return false;
        }

        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.inputDeviceName = inputName;
        setup.outputDeviceName = outputName;
        setup.useDefaultInputChannels = true;
        setup.useDefaultOutputChannels = true;
        error = manager.initialise (1, 2, nullptr, false, selectedType->getTypeName(), &setup);
        if (error.isNotEmpty())
        {
            manager.closeAudioDevice();
            return false;
        }
        manager.addAudioCallback (this);
        return true;
    }

    void close()
    {
        manager.removeAudioCallback (this);
        manager.closeAudioDevice();
    }

private:
    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                           float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        if (outputs == nullptr) return;
        for (int c = 0; c < numOutputs; ++c)
        {
            if (outputs[c] == nullptr) continue;
            const int inputChannel = numInputs == 1 ? 0 : c;
            if (inputs != nullptr && inputChannel < numInputs && inputs[inputChannel] != nullptr)
                juce::FloatVectorOperations::copy (outputs[c], inputs[inputChannel], numSamples);
            else
                juce::FloatVectorOperations::clear (outputs[c], numSamples);
        }
    }

    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}

    juce::AudioDeviceManager manager;
};

class TurdPolishDesktopApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "TurdPolish"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& arguments) override
    {
        if (arguments.contains ("--quit")) { quit(); return; }
        smokeTest = arguments.contains ("--smoke-test");
        juce::PropertiesFile::Options options;
        options.applicationName = "TurdPolish";
        options.filenameSuffix = ".settings";
        appProperties.setStorageParameters (options);
        auto* settings = smokeTest ? nullptr : appProperties.getUserSettings();
        const auto savedDevices = settings != nullptr ? settings->getXmlValue ("audioSetup") : nullptr;
        const auto savedOutput = savedDevices != nullptr ? savedDevices->getStringAttribute ("audioOutputDeviceName")
                                                        : juce::String();
        preferredMic = savedDevices != nullptr ? savedDevices->getStringAttribute ("audioInputDeviceName")
                                              : juce::String();
        window = std::make_unique<TurdPolishWindow> (settings, [this] { hideWindow(); },
                                                   [this] { attachProcessorHandlers(); });
        if (settings != nullptr
            && (savedDevices == nullptr || virtualSetupFlag().existsAsFile()
                || settings->getBoolValue ("virtualMicSetupPending", false)
                || (turdpolish::routing::isVbCablePlayback (savedOutput) && ! hasWorkingCableRoute())))
            routeToCable();

        localMonitor = std::make_unique<CableLocalMonitor>();
        tray = std::make_unique<TurdPolishTray>();
        tray->showWindow = [this] { showWindow(); };
        tray->setup = [this] { showVirtualSetup(); };
        tray->audioSettings = [this] { showAudioSettings(); };
        tray->renameMicrophone = [this] { renameVirtualMicrophone(); };
        tray->quit = [this] { systemRequestedQuit(); };
        tray->toggleMute = [this] { toggleLiveMic(); };
        tray->toggleSuperstar = [this] { toggleSuperstarMode(); };
        if (! smokeTest) tray->initialiseShortcuts (settings);
        attachProcessorHandlers();

        if ((! arguments.contains ("--background") || ! tray->isAvailable()) && ! smokeTest) showWindow();
        if (smokeTest)
            juce::Timer::callAfterDelay (1500, []
            {
                if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            });
    }

    void anotherInstanceStarted (const juce::String& arguments) override
    {
        if (arguments.contains ("--quit")) systemRequestedQuit();
        else showWindow();
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr && ! smokeTest)
        {
            window->pluginHolder->savePluginState();
            window->pluginHolder->saveAudioDeviceState();
        }
        appProperties.saveIfNeeded();
        quit();
    }

    void shutdown() override
    {
        if (processor != nullptr)
        {
            processor->setLocalMonitorHandler ({});
            processor->setShortcutMenuHandler ({});
            processor->setSignalCheckHandler ({});
            processor->setMicStatusHandlers ({}, {});
        }
        if (localMonitor != nullptr)
            localMonitor->close();
        if (window != nullptr && ! smokeTest)
        {
            window->pluginHolder->savePluginState();
            window->pluginHolder->saveAudioDeviceState();
        }
        tray.reset();
        window.reset();
        appProperties.saveIfNeeded();
    }

private:
    enum class MicSetup { ready, missingCable, noMic, chooseMic, retry };

    void attachProcessorHandlers()
    {
        processor = dynamic_cast<StandaloneMonitorControl*> (window->getAudioProcessor());
        if (processor == nullptr) return;

        processor->setShortcutMenuHandler ([this] (juce::Component& anchor) { tray->showShortcutMenu (anchor); });
        processor->setSignalCheckHandler ([this] (juce::Component& anchor) { showSignalCheck (anchor); });
        processor->setMicStatusHandlers ([this] { return readMicStatus(); },
                                         [this] (juce::Component& anchor) { recoverMic (anchor); });
        processor->setLocalMonitorHandler ([this] (bool enabled)
        {
            if (enabled)
            {
                juce::String error;
                const auto type = window->getDeviceManager().getCurrentAudioDeviceType();
                if (! localMonitor->open (type, error))
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                        "Local monitor", error);
                    return false;
                }
            }
            else
                localMonitor->close();

            if (auto* settings = window->pluginHolder->settings.get())
            {
                settings->setValue ("localMonitorEnabled", enabled);
                appProperties.saveIfNeeded();
            }
            return true;
        });

        if (auto* settings = window->pluginHolder->settings.get();
            settings != nullptr && settings->getBoolValue ("localMonitorEnabled", false)
            && ! processor->setLocalMonitorEnabled (true))
        {
            settings->setValue ("localMonitorEnabled", false);
            appProperties.saveIfNeeded();
        }
    }

    bool hasWorkingAudio() const
    {
        auto* device = window->getDeviceManager().getCurrentAudioDevice();
        return device != nullptr && device->isPlaying()
            && ! device->getActiveInputChannels().isZero()
            && ! device->getActiveOutputChannels().isZero();
    }

    bool hasWorkingCableRoute() const
    {
        const auto setup = window->getDeviceManager().getAudioDeviceSetup();
        return hasWorkingAudio() && turdpolish::routing::isVbCablePlayback (setup.outputDeviceName)
            && turdpolish::routing::isMicrophoneCandidate (setup.inputDeviceName);
    }

    bool isAudioInputMuted() const
    {
        return (bool) window->pluginHolder->getMuteInputValue().getValue();
    }

    StandaloneMicStatus readMicStatus() const
    {
        switch (micSetup)
        {
            case MicSetup::missingCable: return { "The virtual microphone is missing.", "Get virtual microphone" };
            case MicSetup::noMic:        return { "Connect your microphone and try again.", "Reconnect microphone" };
            case MicSetup::chooseMic:    return { "Which microphone do you want to use?", "Choose microphone" };
            case MicSetup::retry:        return { "TurdPolish couldn't connect to your audio devices.", "Reconnect microphone" };
            case MicSetup::ready:        break;
        }

        if (! hasWorkingAudio())
            return { "The microphone or output is disconnected.", "Reconnect microphone" };

        juce::String hint;
        if (hasWorkingCableRoute())
        {
            auto* type = window->getDeviceManager().getCurrentDeviceTypeObject();
            if (type != nullptr)
                for (const auto& name : type->getDeviceNames (true))
                    if (turdpolish::routing::isVbCableRecording (name))
                    {
                        hint = "In Discord or a recorder, choose " + name;
                        break;
                    }
        }
        return { hint, {}, isAudioInputMuted() };
    }

    void recoverMic (juce::Component& anchor)
    {
        if (micSetup == MicSetup::ready && hasWorkingAudio())
        {
            if (isAudioInputMuted())
            {
                window->pluginHolder->getMuteInputValue().setValue (false);
                enableLiveMicOutput();
            }
            return;
        }

        if (micSetup == MicSetup::ready)
        {
            auto& manager = window->getDeviceManager();
            const auto previous = manager.getAudioDeviceSetup();
            if (previous.outputDeviceName.isEmpty() && previous.inputDeviceName.isEmpty())
                manager.initialiseWithDefaultDevices (1, 2);
            else
            {
                manager.closeAudioDevice();
                manager.restartLastAudioDevice();
            }
            if (hasWorkingAudio() || ! turdpolish::routing::isVbCablePlayback (previous.outputDeviceName))
                return;
        }

        const bool offerDownload = micSetup == MicSetup::missingCable;
        routeToCable();
        if (micSetup == MicSetup::missingCable && offerDownload)
            juce::URL ("https://vb-audio.com/Cable/").launchInDefaultBrowser();
        if (micSetup == MicSetup::chooseMic)
            chooseMic (anchor);
    }

    void chooseMic (juce::Component& anchor)
    {
        juce::PopupMenu menu;
        const auto choices = microphoneChoices;
        for (int i = 0; i < choices.size(); ++i)
            menu.addItem (i + 1, choices[i]);
        juce::Component::SafePointer<TurdPolishWindow> safe (window.get());
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor),
            [this, safe, choices] (int choice)
            {
                if (safe != nullptr && juce::isPositiveAndBelow (choice - 1, choices.size()))
                    routeToCable (choices[choice - 1]);
            });
    }

    SignalCheckSnapshot readSignalCheckStatus() const
    {
        SignalCheckSnapshot result;
        if (window == nullptr) return result;

        auto& manager = window->getDeviceManager();
        const auto setup = manager.getAudioDeviceSetup();
        result.inputDevice = setup.inputDeviceName;
        result.outputDevice = setup.outputDeviceName;
        if (auto* device = manager.getCurrentAudioDevice())
        {
            if (result.inputDevice.isEmpty() && device->getActiveInputChannels().countNumberOfSetBits() > 0)
                result.inputDevice = device->getName();
            if (result.outputDevice.isEmpty() && device->getActiveOutputChannels().countNumberOfSetBits() > 0)
                result.outputDevice = device->getName();
        }
        result.cableRoute = turdpolish::routing::isVbCablePlayback (result.outputDevice);
        result.audioInputMuted = isAudioInputMuted();

        if (auto* turdPolish = dynamic_cast<TurdPolishAudioProcessor*> (window->getAudioProcessor()))
        {
            result.inputDb = turdPolish->getInputLevelDb();
            result.outputDb = turdPolish->getOutputLevelDb();
            if (auto* parameter = turdPolish->getAPVTS().getRawParameterValue (turdpolish::pid::monitorEnabled))
                result.micMuted = parameter->load() < 0.5f;
        }
        return result;
    }

    void showSignalCheck (juce::Component& anchor)
    {
        if (window == nullptr) return;
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "TurdPolish Signal Check";
        options.dialogBackgroundColour = juce::Colour (0xff11171b);
        options.content.set (new SignalCheckPanel (
            [this] { return readSignalCheckStatus(); },
            [this] (juce::Component& button)
            {
                if (! routeToCable() && micSetup == MicSetup::chooseMic)
                    chooseMic (button);
            }), true);
        options.componentToCentreAround = &anchor;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.launchAsync();
    }

    static juce::File virtualSetupFlag ()
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
            .getSiblingFile ("configure-virtual-mic.flag");
    }

    juce::AudioProcessorParameterWithID* findLiveMicParameter ()
    {
        if (window == nullptr || window->getAudioProcessor() == nullptr) return nullptr;
        for (auto* parameter : window->getAudioProcessor()->getParameters())
            if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter))
                if (identified->paramID == turdpolish::pid::monitorEnabled)
                    return identified;
        return nullptr;
    }

    void enableLiveMicOutput ()
    {
        if (auto* parameter = findLiveMicParameter())
            parameter->setValueNotifyingHost (1.0f);
    }

    void toggleLiveMic ()
    {
        if (auto* parameter = findLiveMicParameter())
        {
            const bool mute = parameter->getValue() > 0.5f && ! isAudioInputMuted();
            if (! mute && hasWorkingAudio() && micSetup == MicSetup::ready)
                window->pluginHolder->getMuteInputValue().setValue (false);
            parameter->setValueNotifyingHost (mute ? 0.0f : 1.0f);
            if (! window->isVisible())
                tray->showInfoBubble ("TurdPolish", mute || isAudioInputMuted() ? "Mic muted"
                    : readMicStatus().action.isNotEmpty() ? "Open TurdPolish to reconnect your mic." : "Mic live");
        }
    }

    void toggleSuperstarMode ()
    {
        if (window == nullptr || window->getAudioProcessor() == nullptr) return;
        auto* target = dynamic_cast<StandaloneShortcutTarget*> (window->getAudioProcessor()->getActiveEditor());
        if (target == nullptr) return;
        const auto result = target->toggleSuperstarFromShortcut();
        using Result = StandaloneShortcutTarget::SuperstarResult;
        if (result == Result::calibrationNeeded)
            tray->showInfoBubble ("TurdPolish", "Complete mic calibration to unlock Superstar.");
        else if (result == Result::busy)
            tray->showInfoBubble ("TurdPolish", "Finish the current task before switching to Superstar.");
        else if (! window->isVisible())
            tray->showInfoBubble ("TurdPolish", result == Result::enabled ? "Superstar is on" : "Speaking mode restored");
    }

    void renameVirtualMicrophone ()
    {
        showWindow ();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::InfoIcon,
            "Rename virtual microphone",
            "Open the Recording tab, select CABLE Output, then Properties. "
            "Change the name at the top to TurdPolish Microphone and select OK. "
            "Leave CABLE Input on the Playback tab unchanged for automatic routing.",
            "Open Sound settings", "Cancel", window.get(),
            juce::ModalCallbackFunction::create ([] (int result)
            {
                if (result == 1)
                    ShellExecuteW (nullptr, L"open", L"control.exe", L"mmsys.cpl,,1", nullptr, SW_SHOWNORMAL);
            }));
    }

    void showWindow()
    {
        if (window == nullptr) return;
        window->setMinimised (false);
        window->setVisible (true);
        window->toFront (true);
    }

    void hideWindow()
    {
        if (window == nullptr) return;
        if (tray == nullptr || ! tray->isAvailable())
        {
            window->setMinimised (false);
            window->setVisible (true);
            return;
        }
        window->pluginHolder->savePluginState();
        window->pluginHolder->saveAudioDeviceState();
        appProperties.saveIfNeeded();
        window->setVisible (false);
        if (tray != nullptr)
            tray->showInfoBubble ("TurdPolish is running", "Open TurdPolish from the notification area.");
    }

    void showAudioSettings()
    {
        if (window != nullptr)
        {
            // Opening manual settings cancels a pending automatic setup.
            virtualSetupFlag().deleteFile();
            preferredMic.clear();
            setMicSetup (MicSetup::ready);
            showWindow();
            window->pluginHolder->showAudioSettingsDialog();
        }
    }

    void setMicSetup (MicSetup state)
    {
        micSetup = state;
        if (auto* settings = appProperties.getUserSettings())
            settings->setValue ("virtualMicSetupPending", state != MicSetup::ready);
    }

    bool routeToCable (const juce::String& requestedMic = {})
    {
        auto& manager = window->getDeviceManager();
        const auto previous = manager.getAudioDeviceSetup();
        const auto previousType = manager.getCurrentAudioDeviceType();
        const auto currentMic = requestedMic.isNotEmpty() ? requestedMic
            : preferredMic.isNotEmpty() ? preferredMic : previous.inputDeviceName;
        microphoneChoices.clear();
        auto failure = MicSetup::missingCable;
        juce::Array<juce::AudioIODeviceType*> types;
        if (auto* current = manager.getCurrentDeviceTypeObject())
            types.add (current);
        for (auto* type : manager.getAvailableDeviceTypes())
            types.addIfNotAlreadyThere (type);

        for (auto* type : types)
        {
            type->scanForDevices();
            const auto outputs = type->getDeviceNames (false);
            const auto found = std::find_if (outputs.begin(), outputs.end(), turdpolish::routing::isVbCablePlayback);
            if (found == outputs.end()) continue;

            const auto inputs = type->getDeviceNames (true);
            for (const auto& input : inputs)
                if (turdpolish::routing::isMicrophoneCandidate (input))
                    microphoneChoices.addIfNotAlreadyThere (input);

            const auto input = turdpolish::routing::chooseMicrophone (currentMic, inputs);
            if (input.isEmpty() || (requestedMic.isNotEmpty() && input != requestedMic))
            {
                failure = microphoneChoices.isEmpty() ? MicSetup::noMic : MicSetup::chooseMic;
                // Ask before switching to another driver with a different default microphone.
                if (failure == MicSetup::chooseMic && requestedMic.isEmpty()) break;
                continue;
            }

            auto& mute = window->pluginHolder->getMuteInputValue();
            const bool wasMuted = isAudioInputMuted();
            mute.setValue (true);
            if (type->getTypeName() != previousType)
                manager.setCurrentAudioDeviceType (type->getTypeName(), false);
            auto setup = manager.getAudioDeviceSetup();
            setup.inputDeviceName = input;
            setup.useDefaultInputChannels = true;
            setup.outputDeviceName = *found;
            setup.useDefaultOutputChannels = true;
            if (setup.inputDeviceName != previous.inputDeviceName || setup.outputDeviceName != previous.outputDeviceName)
            {
                setup.sampleRate = 0.0;
                setup.bufferSize = 0;
            }

            if (manager.setAudioDeviceSetup (setup, true).isEmpty() && hasWorkingCableRoute())
            {
                preferredMic.clear();
                mute.setValue (false);
                setMicSetup (MicSetup::ready);
                virtualSetupFlag().deleteFile();
                window->pluginHolder->saveAudioDeviceState();
                appProperties.saveIfNeeded();
                return true;
            }

            if (manager.getCurrentAudioDeviceType() != previousType && previousType.isNotEmpty())
                manager.setCurrentAudioDeviceType (previousType, false);
            manager.setAudioDeviceSetup (previous, true);
            mute.setValue (wasMuted);
            failure = MicSetup::retry;
            break;
        }

        setMicSetup (failure);
        appProperties.saveIfNeeded();
        return false;
    }

    void showVirtualSetup()
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Route to installed VB-CABLE");
        menu.addItem (2, "Open VB-CABLE website");
        menu.addItem (3, "Choose audio devices manually...");
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this] (int choice)
        {
            if (choice == 1)
            {
                showWindow();
                if (! routeToCable() && micSetup == MicSetup::chooseMic)
                    chooseMic (*window);
            }
            if (choice == 2) juce::URL ("https://vb-audio.com/Cable/").launchInDefaultBrowser();
            if (choice == 3) showAudioSettings();
        });
    }

    juce::ApplicationProperties appProperties;
    bool smokeTest = false;
    MicSetup micSetup = MicSetup::ready;
    juce::String preferredMic;
    juce::StringArray microphoneChoices;
    StandaloneMonitorControl* processor = nullptr;
    std::unique_ptr<CableLocalMonitor> localMonitor;
    std::unique_ptr<TurdPolishWindow> window;
    std::unique_ptr<TurdPolishTray> tray;
};
}

START_JUCE_APPLICATION (TurdPolishDesktopApp)
