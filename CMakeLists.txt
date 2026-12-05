cmake_minimum_required(VERSION 3.22)

project(Filament VERSION 0.8.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime: the .vst3 then works on any Windows machine without
# installing the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(FILAMENT_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" ON)
option(FILAMENT_BUILD_TESTS  "Build the offline DSP test renderer" ON)
set(FILAMENT_JUCE_PATH "" CACHE PATH "Optional path to a local JUCE checkout (otherwise JUCE is downloaded)")

# ---------------------------------------------------------------------------
# Framework-independent DSP engine
add_library(filament_dsp STATIC
    dsp/Voice.cpp
    dsp/Engine.cpp
    dsp/Sympathetic.cpp
    dsp/SympatheticEffect.cpp)
target_include_directories(filament_dsp PUBLIC dsp)
set_target_properties(filament_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(filament_dsp PRIVATE /W4)
else()
    target_compile_options(filament_dsp PRIVATE -Wall -Wextra)
endif()

if(FILAMENT_BUILD_TESTS)
    enable_testing()
    add_executable(filament_render_test tests/render_test.cpp)
    target_link_libraries(filament_render_test PRIVATE filament_dsp)
    add_test(NAME dsp_render_test COMMAND filament_render_test ${CMAKE_BINARY_DIR})
endif()

# ---------------------------------------------------------------------------
# ModSync: DAW -> modular clock/reset/gate sync with latency calibration
add_library(modsync_core STATIC
    modsync/core/SyncEngine.cpp
    modsync/core/Calibrator.cpp
    modsync/core/MidiLatencyMeter.cpp
    modsync/core/RhythmLibrary.cpp)
target_include_directories(modsync_core PUBLIC modsync/core)
set_target_properties(modsync_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(modsync_core PRIVATE /W4)
else()
    target_compile_options(modsync_core PRIVATE -Wall -Wextra)
endif()

if(FILAMENT_BUILD_TESTS)
    add_executable(modsync_test modsync/tests/sync_test.cpp)
    target_link_libraries(modsync_test PRIVATE modsync_core)
    add_test(NAME modsync_test COMMAND modsync_test)
endif()

# ---------------------------------------------------------------------------
# Plugin
if(FILAMENT_BUILD_PLUGIN)
    # JUCE 8.0.10 answers the VST3 host's "which parameter handles MIDI Program Change?"
    # (IMidiMapping, kCtrlProgramChange) by reading past the end of its controller table,
    # so Cubase sends Program Change to a wrong parameter. This patch routes it to the
    # program parameter. It is applied automatically (and only once).
    set(FILAMENT_JUCE_PATCH ${CMAKE_CURRENT_SOURCE_DIR}/patches/juce-vst3-program-change.patch)
    if(FILAMENT_JUCE_PATH)
        execute_process(COMMAND ${CMAKE_COMMAND} -DPATCH=${FILAMENT_JUCE_PATCH} -DSOURCE_DIR=${FILAMENT_JUCE_PATH}
                                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ApplyPatchOnce.cmake)
        add_subdirectory(${FILAMENT_JUCE_PATH} JUCE EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG        8.0.10
            GIT_SHALLOW    TRUE
            PATCH_COMMAND  ${CMAKE_COMMAND} -DPATCH=${FILAMENT_JUCE_PATCH} -DSOURCE_DIR=<SOURCE_DIR>
                           -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ApplyPatchOnce.cmake)
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_plugin(Filament
        COMPANY_NAME             "My VST Experiments"
        PLUGIN_MANUFACTURER_CODE Mvex
        PLUGIN_CODE              Flmt
        PRODUCT_NAME             "Filament"
        FORMATS                  VST3 Standalone
        IS_SYNTH                 TRUE
        NEEDS_MIDI_INPUT         TRUE
        NEEDS_MIDI_OUTPUT        FALSE
        IS_MIDI_EFFECT           FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD  FALSE
        VST3_CATEGORIES          Instrument Synth)

    target_sources(Filament PRIVATE
        plugin/PluginProcessor.cpp
        plugin/PluginEditor.cpp)

    target_compile_definitions(Filament PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(Filament
        PRIVATE
            filament_dsp
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    # ---- Filament Sympathetic: the sympathetic strings as an audio effect
    juce_add_plugin(FilamentSympathetic
        COMPANY_NAME             "My VST Experiments"
        PLUGIN_MANUFACTURER_CODE Mvex
        PLUGIN_CODE              Fsym
        PRODUCT_NAME             "Filament Sympathetic"
        FORMATS                  VST3
        IS_SYNTH                 FALSE
        NEEDS_MIDI_INPUT         FALSE
        NEEDS_MIDI_OUTPUT        FALSE
        IS_MIDI_EFFECT           FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD  FALSE
        VST3_CATEGORIES          Fx Reverb)

    target_sources(FilamentSympathetic PRIVATE
        plugin/sympathetic/SymProcessor.cpp
        plugin/sympathetic/SymEditor.cpp)

    target_compile_definitions(FilamentSympathetic PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(FilamentSympathetic
        PRIVATE
            filament_dsp
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    # ---- ModSync: DAW -> modular clock/reset/gate sync with latency calibration
    juce_add_plugin(ModSync
        COMPANY_NAME             "My VST Experiments"
        PLUGIN_MANUFACTURER_CODE Mvex
        PLUGIN_CODE              MSyn
        PRODUCT_NAME             "ModSync"
        FORMATS                  VST3 Standalone
        IS_SYNTH                 TRUE
        NEEDS_MIDI_INPUT         TRUE
        NEEDS_MIDI_OUTPUT        FALSE
        IS_MIDI_EFFECT           FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD  FALSE
        VST3_CATEGORIES          Instrument Generator)

    target_sources(ModSync PRIVATE
        modsync/plugin/ModSyncProcessor.cpp
        modsync/plugin/ModSyncEditor.cpp)

    target_compile_definitions(ModSync PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(ModSync
        PRIVATE
            modsync_core
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
