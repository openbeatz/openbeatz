# OB Amp (guitar and bass amps) and OB Preamp (mic preamps) as plugins: AUv3 for iPad/iPhone,
# AU + standalone app on Mac (VST3 + standalone elsewhere, for testing). Both are also built into
# OB Studio (plugins/studio). The sound engines are plain C++ in engine/ (no JUCE), on the shared
# OpenBeatz tube model (plugins/common/OBZTube.h); Mod/Delay/Reverb are the OB Stage effects.
#
# Mac:  cmake -S plugins/amp -B build/amp -G Xcode && cmake --build build/amp --config Release
# iOS:  plugins/amp/ios/open-in-xcode.sh
# Test: cmake -S plugins/amp -B build/amp-test -DOBZ_BUILD_TESTS=ON && cmake --build build/amp-test --target AmpTest

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Every test build gets the next number (1.0, 1.1, ...); it shows in the app's name.
project(OpenBeatzAmp VERSION 1.0.0 LANGUAGES C CXX)
set(OBZ_AMP_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(OBZ_JUCE_DIR "" CACHE PATH "Local JUCE source tree (optional)")
if(OBZ_JUCE_DIR)
    add_subdirectory(${OBZ_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.9
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../common/OBZSkin.cmake)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(OBZ_FORMATS AUv3 Standalone)
elseif(APPLE)
    set(OBZ_FORMATS AU Standalone)
else()
    set(OBZ_FORMATS VST3 Standalone)
endif()

set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")
set(OBZ_AMP_BUNDLE_ID "com.openbeatz.amp" CACHE STRING "OB Amp app bundle id")
set(OBZ_PREAMP_BUNDLE_ID "com.openbeatz.preamp" CACHE STRING "OB Preamp app bundle id")

# Files both plugins (and OB Studio) are made of. The plugin entry point is separate (PluginEntry.cpp).
set(OBZ_RACK_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(OBZ_RACK_SOURCES
    ${OBZ_RACK_DIR}/engine/AmpEngine.cpp
    ${OBZ_RACK_DIR}/engine/PreampEngine.cpp
    ${OBZ_RACK_DIR}/Source/RackProcessor.cpp
    ${OBZ_RACK_DIR}/Source/RackEditor.cpp
    ${OBZ_RACK_DIR}/../stage/Source/StageFX.cpp)
set(OBZ_RACK_INCLUDES ${OBZ_RACK_DIR}/engine ${OBZ_RACK_DIR}/Source ${OBZ_RACK_DIR}/../common ${OBZ_RACK_DIR}/../stage/Source)

function(obz_rack_plugin target name code bundle desc preamp)
    juce_add_plugin(${target}
        PRODUCT_NAME                "${name}"
        PLUGIN_NAME                 "${name} ${OBZ_AMP_VERSION}"
        VERSION                     ${PROJECT_VERSION}
        PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>${name} ${OBZ_AMP_VERSION}</string></dict></plist>"
        COMPANY_NAME                "OpenBeatz"
        BUNDLE_ID                   "${bundle}"
        PLUGIN_MANUFACTURER_CODE    Obtz
        PLUGIN_CODE                 ${code}
        FORMATS                     ${OBZ_FORMATS}
        IS_SYNTH                    FALSE
        NEEDS_MIDI_INPUT            FALSE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        AU_MAIN_TYPE                kAudioUnitType_Effect
        VST3_CATEGORIES             Fx
        DESCRIPTION                 "${desc}"
        ICON_BIG                    "${OBZ_RACK_DIR}/icon/${target}.png"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT  "${name} plays your guitar, bass or microphone through its amps."
        BACKGROUND_AUDIO_ENABLED    TRUE
        IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
        IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
        REQUIRES_FULL_SCREEN        TRUE
        TARGETED_DEVICE_FAMILY      "1,2"
        COPY_PLUGIN_AFTER_BUILD     FALSE)
    target_sources(${target} PRIVATE ${OBZ_RACK_SOURCES} ${OBZ_RACK_DIR}/Source/PluginEntry.cpp)
    target_include_directories(${target} PRIVATE ${OBZ_RACK_INCLUDES})
    target_compile_definitions(${target} PUBLIC
        OBZ_AMP_VERSION="${OBZ_AMP_VERSION}" OBZ_RACK_PREAMP=${preamp}
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(${target}
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    obz_use_skin(${target})
    if(OBZ_TEAM_ID)
        foreach(t ${target} ${target}_Standalone ${target}_AUv3 ${target}_AU)
            if(TARGET ${t})
                set_target_properties(${t} PROPERTIES XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}" XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
            endif()
        endforeach()
    endif()
endfunction()

obz_rack_plugin(OpenBeatzAmp "OB Amp" ObAm "${OBZ_AMP_BUNDLE_ID}" "Guitar and bass amps with cabinets and pedals" 0)
obz_rack_plugin(OpenBeatzPreamp "OB Preamp" ObPa "${OBZ_PREAMP_BUNDLE_ID}" "Mic preamps with vocal compressor and de-esser" 1)

# Checks and demos without a host or screen: -DOBZ_BUILD_TESTS=ON, then run AmpTest (engines) and
# RackPluginTest (both plugins load, play and save).
option(OBZ_BUILD_TESTS "Build the tests" OFF)
if(OBZ_BUILD_TESTS)
    add_executable(AmpTest Tests/AmpTest.cpp engine/AmpEngine.cpp engine/PreampEngine.cpp)
    target_include_directories(AmpTest PRIVATE engine Tests ../common)

    juce_add_console_app(RackPluginTest PRODUCT_NAME "RackPluginTest")
    target_sources(RackPluginTest PRIVATE Tests/RackPluginTest.cpp ${OBZ_RACK_SOURCES})
    target_include_directories(RackPluginTest PRIVATE ${OBZ_RACK_INCLUDES})
    target_compile_definitions(RackPluginTest PRIVATE OBZ_AMP_VERSION="${OBZ_AMP_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(RackPluginTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(RackPluginTest)
endif()
