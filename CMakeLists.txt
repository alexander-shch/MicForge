cmake_minimum_required(VERSION 3.22)
set(TURDPOLISH_BASE_VERSION "0.1.0")
if(NOT DEFINED TURDPOLISH_VERSION)
    set(TURDPOLISH_VERSION "${TURDPOLISH_BASE_VERSION}")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" tag --merged HEAD --list "v*" --sort=-version:refname
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE version_tags OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        string(REPLACE "\n" ";" version_tags "${version_tags}")
        foreach(tag IN LISTS version_tags)
            if(tag MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)$")
                set(TURDPOLISH_VERSION "${CMAKE_MATCH_1}")
                break()
            endif()
        endforeach()
    endif()
endif()
project(TurdPolish VERSION ${TURDPOLISH_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(third_party/JUCE)

set_source_files_properties(Source/PluginEditor.cpp PROPERTIES
    COMPILE_DEFINITIONS "TURDPOLISH_BUILD_VERSION=\"${PROJECT_VERSION}\"")

juce_add_plugin(TurdPolish
    COMPANY_NAME "AfterHoursAudio"
    PRODUCT_NAME "TurdPolish"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/TurdPolishIcon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/TurdPolishTray.png"
    BUNDLE_ID "com.afterhoursaudio.turdpolish"
    PLUGIN_MANUFACTURER_CODE Ahau
    PLUGIN_CODE Tdp1
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics Eq)
    # Standalone app is installed in build/TurdPolish_artefacts for quick offline testing on Windows,
    # but AU only builds on macOS.

target_sources(TurdPolish PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)

target_compile_definitions(TurdPolish PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TurdPolish PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

juce_add_binary_data(TurdPolishIcons SOURCES
    assets/TurdPolishTray.png
    assets/TurdPolishLogo.png)
target_link_libraries(TurdPolish PRIVATE TurdPolishIcons)

if(WIN32)
    # JUCE's generated .rc rule does not depend on its version info file.
    # Regenerate it when reconfiguring an existing build for a new version.
    get_target_property(turdpolish_juce_dir TurdPolish JUCE_GENERATED_SOURCES_DIRECTORY)
    set(turdpolish_rc "${turdpolish_juce_dir}/TurdPolish_resources.rc")
    if(EXISTS "${turdpolish_rc}")
        file(READ "${turdpolish_rc}" turdpolish_rc_contents)
        string(FIND "${turdpolish_rc_contents}" "${PROJECT_VERSION}" turdpolish_version_position)
        if(turdpolish_version_position EQUAL -1)
            file(REMOVE "${turdpolish_rc}")
        endif()
    endif()
    # Keep the VST3 wrapper unchanged. The standalone wrapper uses a tray application.
    target_sources(TurdPolish_Standalone PRIVATE Source/StandaloneApp.cpp Source/WindowsDefaultMic.cpp)
    target_link_libraries(TurdPolish_Standalone PRIVATE TurdPolishIcons shell32 ole32 propsys uuid)
    target_compile_definitions(TurdPolish_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    add_executable(TurdPolishPlaybackGuard Source/WindowsPlaybackGuardMain.cpp Source/WindowsDefaultMic.cpp)
    target_compile_definitions(TurdPolishPlaybackGuard PRIVATE JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(TurdPolishPlaybackGuard PRIVATE juce::juce_core shell32 ole32 propsys uuid)
    add_dependencies(TurdPolish_Standalone TurdPolishPlaybackGuard)
endif()

# Processor/UI smoke test (no audio device needed).
add_executable(TurdPolishProcessorTest
    Tests/ProcessorTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)
target_compile_definitions(TurdPolishProcessorTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1) # lets the UI walk pump button clicks and the editor timer
target_include_directories(TurdPolishProcessorTest PRIVATE Source)
target_link_libraries(TurdPolishProcessorTest PRIVATE
    TurdPolishIcons juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Real-voice integration test (uses clipper/voices/Recording (76).wav when present; optional argv[1] override).
add_executable(TurdPolishIntegrationTest
    Tests/IntegrationTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Calibration.cpp)
target_compile_definitions(TurdPolishIntegrationTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_include_directories(TurdPolishIntegrationTest PRIVATE Source)
target_link_libraries(TurdPolishIntegrationTest PRIVATE
    TurdPolishIcons juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Headless DSP smoke test (no audio device needed).
add_executable(TurdPolishTests Tests/HeadlessTest.cpp Source/Calibration.cpp)
target_compile_definitions(TurdPolishTests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_include_directories(TurdPolishTests PRIVATE Source)
target_link_libraries(TurdPolishTests PRIVATE
    juce::juce_audio_basics juce::juce_dsp juce::juce_core
    juce::juce_recommended_config_flags)


# Run with ctest --test-dir build -C Release --output-on-failure.
enable_testing()
if(WIN32)
    add_test(NAME windows_playback_guard COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestPlaybackGuard.ps1"
        -Guard $<TARGET_FILE:TurdPolishPlaybackGuard> -TestDirectory "${CMAKE_CURRENT_BINARY_DIR}")
endif()
add_test(NAME gate COMMAND TurdPolishTests --gate-only)
add_test(NAME dsp COMMAND TurdPolishTests)
add_test(NAME processor_ui COMMAND TurdPolishProcessorTest)
set_tests_properties(gate dsp processor_ui PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set(TURDPOLISH_VOICE_FIXTURE "" CACHE FILEPATH "Optional 48 kHz voice WAV for the real-voice integration test")
if(TURDPOLISH_VOICE_FIXTURE)
    add_test(NAME real_voice COMMAND TurdPolishIntegrationTest "${TURDPOLISH_VOICE_FIXTURE}")
    set_tests_properties(real_voice PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
