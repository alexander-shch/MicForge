#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <BinaryData.h>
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
        : StandaloneFilterWindow ("MicForge", juce::Colour (0xff101820), settings, false),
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
    std::function<void()> showWindow, setup, audioSettings, renameMicrophone, quit;

    MicForgeTray ()
    {
        onLeftClick = [this] { if (showWindow) showWindow(); };
        onRightClick = [this] { showMenu(); };
    }

private:
    void showMenu ()
    {
        focusForMenu ();
        juce::PopupMenu menu;
        menu.addItem (1, "Show MicForge");
        menu.addItem (2, "Virtual microphone setup...");
        menu.addItem (3, "Audio settings...");
        menu.addItem (5, "Rename virtual microphone...");
        menu.addSeparator();
        menu.addItem (4, "Exit MicForge");
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this] (int choice)
        {
            finishMenu ();
            if (choice == 1 && showWindow) showWindow();
            if (choice == 2 && setup) setup();
            if (choice == 3 && audioSettings) audioSettings();
            if (choice == 5 && renameMicrophone) renameMicrophone();
            if (choice == 4 && quit) quit();
        });
    }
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
                    "and turn on Live mic output. Select CABLE Output in Discord or Sound Recorder.",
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
            processor->setLocalMonitorHandler ({});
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

    void enableLiveMicOutput ()
    {
        if (window == nullptr || window->getAudioProcessor() == nullptr) return;
        for (auto* parameter : window->getAudioProcessor()->getParameters())
            if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter))
                if (identified->paramID == micforge::pid::monitorEnabled)
                {
                    identified->setValueNotifyingHost (1.0f);
                    return;
                }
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
                    "Live mic output is enabled and routed to CABLE Input. Select CABLE Output as your microphone in Discord or Windows.");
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
