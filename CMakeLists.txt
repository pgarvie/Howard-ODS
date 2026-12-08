cmake_minimum_required(VERSION 3.22)
project(PlexisODS VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(ODS_BUILD_TESTS  "Construire les tests DSP (sans JUCE)" ON)
option(ODS_BUILD_PLUGIN "Construire le plugin JUCE (telecharge JUCE)" ON)
option(ODS_BUILD_STANDALONE "Ajouter le format Standalone" OFF)
option(ODS_AVX2 "Compiler avec /arch:AVX2 (MSVC) ou -mavx2 -mfma ; aucun gain mesure sur ce solveur sequentiel, et plante sur un CPU sans AVX2" OFF)

# Flags d'optimisation Release : -O3 (GCC/Clang), /O2 /fp:fast (MSVC)
function(ods_set_flags target)
    if(MSVC)
        target_compile_options(${target} PRIVATE $<$<CONFIG:Release>:/O2 /fp:fast> /permissive- /Zc:__cplusplus)
        if(ODS_AVX2)
            target_compile_options(${target} PRIVATE /arch:AVX2)
        endif()
    else()
        target_compile_options(${target} PRIVATE $<$<CONFIG:Release>:-O3>)
        if(ODS_AVX2)
            target_compile_options(${target} PRIVATE -mavx2 -mfma)
        endif()
    endif()
endfunction()

# ------------------------------------------------------------------ tests DSP
if(ODS_BUILD_TESTS)
    add_executable(OdsDspTests Tests/DspTests.cpp)
    ods_set_flags(OdsDspTests)
    enable_testing()
    add_test(NAME OdsDspTests COMMAND OdsDspTests)
endif()

# ------------------------------------------------------------------ plugin
if(ODS_BUILD_PLUGIN)
    include(FetchContent)
    set(FETCHCONTENT_QUIET OFF)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(juce)

    set(ODS_FORMATS VST3)
    if(ODS_BUILD_STANDALONE)
        list(APPEND ODS_FORMATS Standalone)
    endif()

    juce_add_plugin(PlexisODS
        COMPANY_NAME "PLEXIS Labs"
        BUNDLE_ID com.plexislabs.plexisods
        PLUGIN_MANUFACTURER_CODE Plxs
        PLUGIN_CODE OdS1
        FORMATS ${ODS_FORMATS}
        PRODUCT_NAME "PLEXIS ODS"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Distortion)

    target_sources(PlexisODS PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/UI/OdsLookAndFeel.h
        Source/Parameters.h)

    target_compile_definitions(PlexisODS PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(PlexisODS
        PRIVATE juce::juce_audio_utils
        PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    ods_set_flags(PlexisODS)

    # Outil de developpement : rend l'editeur dans un PNG (sans ecran). Pas utilise par la CI.
    option(ODS_BUILD_SNAPSHOT "Outil de capture de l'interface" OFF)
    if(ODS_BUILD_SNAPSHOT)
        juce_add_console_app(OdsEditorSnapshot PRODUCT_NAME "OdsEditorSnapshot")
        target_sources(OdsEditorSnapshot PRIVATE tools/EditorSnapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
        target_compile_definitions(OdsEditorSnapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
        target_link_libraries(OdsEditorSnapshot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    endif()
endif()
