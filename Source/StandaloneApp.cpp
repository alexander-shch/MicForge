#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <BinaryData.h>
#include <array>
#include <functional>
#include "WindowsTray.h"
#include "StandaloneRouting.h"
#include "StandaloneMonitorControl.h"
#include "Parameters.h"

namespace
{
class MicForgeWindow final : public juce::StandaloneFilterWindow
{
public:
    MicForgeWindow (juce::PropertySet* settings, std::function<void()> hide)
        : StandaloneFilterWindow ("MicForge", juce::Colour (0xff141517), settings, false),
          hideWindow (std::move (hide))
    {
        setIcon (juce::ImageFileFormat::loadFrom (BinaryData::MicForgeTray_png,
                                                  BinaryData::MicForgeTray_pngSize));
    }

    void closeButtonPressed() override { hideWindow(); }

    void minimisationStateChanged (bool minimised) override
    {
        if (minimised) hideWindow();
    }

private:
    std::function<void()> hideWindow;
};

class MicForgeTray final : public WindowsTrayIcon
{
public:
    std::function<void()> showWindow, setup, audioSettings, renameMicrophone, quit, toggleMute, toggleSuperstar;

    MicForgeTray ()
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

    ~MicForgeTray() override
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
        juce::WeakReference<MicForgeTray> safe (this);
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
        juce::WeakReference<MicForgeTray> safe (this);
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
        menu.addItem (1, "Show MicForge");
        menu.addItem (2, "Virtual microphone setup...");
        menu.addItem (3, "Audio settings...");
        menu.addItem (5, "Rename virtual microphone...");
        menu.addSubMenu ("Keyboard shortcuts", makeShortcutMenu());
        menu.addSeparator();
        menu.addItem (4, "Exit MicForge");
        juce::WeakReference<MicForgeTray> safe (this);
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
        { "Show MicForge", "hotkeyShow", VK_F10 },
        { "Toggle Superstar", "hotkeySuperstar", VK_F11 }
    }};
    juce::PropertySet* settings = nullptr;
    JUCE_DECLARE_WEAK_REFERENCEABLE (MicForgeTray)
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
                if (name.containsIgnoreCase ("CABLE Output")
                    && (name.containsIgnoreCase ("VB-Audio") || name.containsIgnoreCase ("Virtual Cable")))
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
            error = "MicForge could not find VB-CABLE's CABLE Output and a Windows playback device. Check the VB-CABLE installation and your Windows sound devices.";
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

class MicForgeDesktopApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "MicForge"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& arguments) override
    {
        if (arguments.contains ("--quit")) { quit(); return; }
        smokeTest = arguments.contains ("--smoke-test");
        juce::PropertiesFile::Options options;
        options.applicationName = "MicForge";
        options.filenameSuffix = ".settings";
        appProperties.setStorageParameters (options);
        auto* settings = smokeTest ? nullptr : appProperties.getUserSettings();
        window = std::make_unique<MicForgeWindow> (settings, [this] { hideWindow(); });
        processor = dynamic_cast<StandaloneMonitorControl*> (window->getAudioProcessor());
        localMonitor = std::make_unique<CableLocalMonitor>();
        if (processor != nullptr)
        {
            processor->setLocalMonitorHandler ([this] (bool enabled)
            {
                if (enabled)
                {
                    juce::String error;
                    const auto type = window != nullptr ? window->getDeviceManager().getCurrentAudioDeviceType() : juce::String();
                    if (! localMonitor->open (type, error))
                    {
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                            "Local monitor", error);
                        return false;
                    }
                }
                else
                    localMonitor->close();

                if (auto* userSettings = appProperties.getUserSettings())
                {
                    userSettings->setValue ("localMonitorEnabled", enabled);
                    appProperties.saveIfNeeded();
                }
                return true;
            });
            if (settings != nullptr && settings->getBoolValue ("localMonitorEnabled", false)
                && ! processor->setLocalMonitorEnabled (true))
            {
                settings->setValue ("localMonitorEnabled", false);
                appProperties.saveIfNeeded();
            }
        }
        tray = std::make_unique<MicForgeTray>();
        tray->showWindow = [this] { showWindow(); };
        tray->setup = [this] { showVirtualSetup(); };
        tray->audioSettings = [this] { showAudioSettings(); };
        tray->renameMicrophone = [this] { renameVirtualMicrophone(); };
        tray->quit = [this] { systemRequestedQuit(); };
        tray->toggleMute = [this] { toggleLiveMic(); };
        tray->toggleSuperstar = [this] { toggleSuperstarMode(); };
        if (! smokeTest) tray->initialiseShortcuts (settings);
        if (processor != nullptr)
            processor->setShortcutMenuHandler ([this] (juce::Component& anchor) { tray->showShortcutMenu (anchor); });

        // The installer requests setup after a newly installed driver is ready.
        // Otherwise only configure a fresh profile and preserve existing choices.
        const auto setupFlag = virtualSetupFlag();
        const bool setupRequested = setupFlag.existsAsFile();
        bool configured = false;
        if (settings != nullptr && (setupRequested || ! settings->containsKey ("audioSetup")))
        {
            configured = routeToCable (false);
            if (configured && setupRequested) setupFlag.deleteFile();
        }
        if ((! arguments.contains ("--background") || ! tray->isAvailable()) && ! smokeTest) showWindow();
        if (settings != nullptr && ! configured
            && (setupRequested || ! settings->getBoolValue ("virtualSetupShown", false)))
        {
            settings->setValue ("virtualSetupShown", true);
            if (arguments.contains ("--background"))
                tray->showInfoBubble ("MicForge", "Use the tray menu to set up a virtual microphone.");
            else
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::InfoIcon,
                    "Set up your virtual microphone",
                    "Select your physical microphone in Audio settings, route MicForge to CABLE Input, "
                    "and make sure the mic is unmuted. Select CABLE Output in Discord or Sound Recorder.",
                    "Set up", "Later", window.get(),
                    juce::ModalCallbackFunction::create ([this] (int result)
                    {
                        if (result == 1) showVirtualSetup();
                    }));
        }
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
                if (identified->paramID == micforge::pid::monitorEnabled)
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
            const bool mute = parameter->getValue() > 0.5f;
            parameter->setValueNotifyingHost (mute ? 0.0f : 1.0f);
            if (! window->isVisible())
                tray->showInfoBubble ("MicForge", mute ? "Mic muted" : "Mic unmuted");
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
            tray->showInfoBubble ("MicForge", "Complete mic calibration to unlock Superstar.");
        else if (result == Result::busy)
            tray->showInfoBubble ("MicForge", "Finish the current task before switching to Superstar.");
        else if (! window->isVisible())
            tray->showInfoBubble ("MicForge", result == Result::enabled ? "Superstar is on" : "Speaking mode restored");
    }

    void renameVirtualMicrophone ()
    {
        showWindow ();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::InfoIcon,
            "Rename virtual microphone",
            "Open the Recording tab, select CABLE Output, then Properties. "
            "Change the name at the top to MicForge Microphone and select OK. "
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
            tray->showInfoBubble ("MicForge is running", "Open MicForge from the notification area.");
    }

    void showAudioSettings()
    {
        if (window != nullptr)
        {
            // Opening manual settings cancels a pending automatic setup.
            virtualSetupFlag().deleteFile();
            showWindow();
            window->pluginHolder->showAudioSettingsDialog();
        }
    }

    bool routeToCable (bool notify)
    {
        if (window == nullptr) return false;
        auto& manager = window->getDeviceManager();
        for (auto* type : manager.getAvailableDeviceTypes())
        {
            type->scanForDevices();
            for (const auto& output : type->getDeviceNames (false))
            {
                if (! micforge::routing::isVbCablePlayback (output)) continue;
                const auto input = micforge::routing::chooseMicrophone (
                    manager.getAudioDeviceSetup().inputDeviceName, type->getDeviceNames (true));
                if (input.isEmpty())
                {
                    if (notify) juce::AlertWindow::showMessageBoxAsync (
                        juce::MessageBoxIconType::WarningIcon, "Virtual microphone",
                        "Choose your physical microphone in Audio settings, then route to VB-CABLE again.");
                    return false;
                }
                window->pluginHolder->getMuteInputValue().setValue (true);
                if (manager.getCurrentAudioDeviceType() != type->getTypeName())
                    manager.setCurrentAudioDeviceType (type->getTypeName(), true);
                auto setup = manager.getAudioDeviceSetup();
                setup.inputDeviceName = input;
                setup.useDefaultInputChannels = true;
                setup.outputDeviceName = output;
                setup.useDefaultOutputChannels = true;
                const auto error = manager.setAudioDeviceSetup (setup, true);
                if (error.isNotEmpty())
                {
                    if (notify) juce::AlertWindow::showMessageBoxAsync (
                        juce::MessageBoxIconType::WarningIcon, "Virtual microphone", error);
                    return false;
                }
                window->pluginHolder->getMuteInputValue().setValue (false);
                enableLiveMicOutput();
                window->pluginHolder->saveAudioDeviceState();
                window->pluginHolder->savePluginState();
                appProperties.saveIfNeeded();
                virtualSetupFlag().deleteFile();
                if (notify) juce::AlertWindow::showMessageBoxAsync (
                    juce::MessageBoxIconType::InfoIcon, "Virtual microphone",
                    "The live mic is unmuted and routed to CABLE Input. Select CABLE Output as your microphone in Discord or Windows.");
                return true;
            }
        }
        if (notify) juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, "Virtual microphone",
            "VB-CABLE was not found. Install it from Virtual microphone setup, or choose another virtual cable in Audio settings.");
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
            if (choice == 1) routeToCable (true);
            if (choice == 2) juce::URL ("https://vb-audio.com/Cable/").launchInDefaultBrowser();
            if (choice == 3) showAudioSettings();
        });
    }

    juce::ApplicationProperties appProperties;
    bool smokeTest = false;
    StandaloneMonitorControl* processor = nullptr;
    std::unique_ptr<CableLocalMonitor> localMonitor;
    std::unique_ptr<MicForgeWindow> window;
    std::unique_ptr<MicForgeTray> tray;
};
}

START_JUCE_APPLICATION (MicForgeDesktopApp)
