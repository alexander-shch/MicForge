cmake_minimum_required(VERSION 3.22)
set(MICFORGE_BASE_VERSION "0.1.0")
if(NOT DEFINED MICFORGE_VERSION)
    set(MICFORGE_VERSION "${MICFORGE_BASE_VERSION}")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" tag --merged HEAD --list "v*" --sort=-version:refname
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE version_tags OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        string(REPLACE "\n" ";" version_tags "${version_tags}")
        foreach(tag IN LISTS version_tags)
            if(tag MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)$")
                set(MICFORGE_VERSION "${CMAKE_MATCH_1}")
                break()
            endif()
        endforeach()
    endif()
endif()
project(MicForge VERSION ${MICFORGE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(third_party/JUCE)

juce_add_plugin(MicForge
    COMPANY_NAME "AfterHoursAudio"
    PRODUCT_NAME "MicForge"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/MicForgeIcon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/MicForgeTray.png"
    BUNDLE_ID "com.afterhoursaudio.micforge"
    PLUGIN_MANUFACTURER_CODE Ahau
    PLUGIN_CODE Mfg1
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics Eq)
    # Standalone app is installed in build/MicForge_artefacts for quick offline testing on Windows,
    # but AU only builds on macOS.

target_sources(MicForge PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)

target_compile_definitions(MicForge PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MicForge PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

if(WIN32)
    juce_add_binary_data(MicForgeIcons SOURCES assets/MicForgeTray.png)
    # JUCE's generated .rc rule does not depend on its version info file.
    # Regenerate it when reconfiguring an existing build for a new version.
    get_target_property(micforge_juce_dir MicForge JUCE_GENERATED_SOURCES_DIRECTORY)
    set(micforge_rc "${micforge_juce_dir}/MicForge_resources.rc")
    if(EXISTS "${micforge_rc}")
        file(READ "${micforge_rc}" micforge_rc_contents)
        string(FIND "${micforge_rc_contents}" "${PROJECT_VERSION}" micforge_version_position)
        if(micforge_version_position EQUAL -1)
            file(REMOVE "${micforge_rc}")
        endif()
    endif()
    # Keep the VST3 wrapper unchanged. The standalone wrapper uses a tray application.
    target_sources(MicForge_Standalone PRIVATE Source/StandaloneApp.cpp)
    target_link_libraries(MicForge_Standalone PRIVATE MicForgeIcons shell32)
    target_compile_definitions(MicForge_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
endif()

# Processor/UI smoke test (no audio device needed).
add_executable(MicForgeProcessorTest
    Tests/ProcessorTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)
target_compile_definitions(MicForgeProcessorTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1) # lets the UI walk pump button clicks and the editor timer
target_include_directories(MicForgeProcessorTest PRIVATE Source)
target_link_libraries(MicForgeProcessorTest PRIVATE
    juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Real-voice integration test (uses clipper/voices/Recording (76).wav when present; optional argv[1] override).
add_executable(MicForgeIntegrationTest
    Tests/IntegrationTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)
target_compile_definitions(MicForgeIntegrationTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_include_directories(MicForgeIntegrationTest PRIVATE Source)
target_link_libraries(MicForgeIntegrationTest PRIVATE
    juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Headless DSP smoke test (no audio device needed).
add_executable(MicForgeTests Tests/HeadlessTest.cpp Source/Calibration.cpp)
target_compile_definitions(MicForgeTests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_include_directories(MicForgeTests PRIVATE Source)
target_link_libraries(MicForgeTests PRIVATE
    juce::juce_audio_basics juce::juce_dsp juce::juce_core
    juce::juce_recommended_config_flags)
