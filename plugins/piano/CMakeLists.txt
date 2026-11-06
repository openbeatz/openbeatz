# OpenBeatz Piano: an acoustic grand. AUv3 for iPad/iPhone, AU + standalone app on Mac
# (VST3 + standalone elsewhere, only for testing). The sound comes from engine/PianoEngine.h, which
# OB Stage and OB Studio build from too, and the recordings in piano.obzpiano (see PianoBank.cmake).
#
# Mac:  cmake -S plugins/piano -B build/piano -G Xcode && cmake --build build/piano --config Release
# iOS:  plugins/piano/ios/open-in-xcode.sh

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Test builds are numbered 1.0, 1.1, 1.2 ... Bump this for every build Mike tests; the number shows
# in the app name on the iPad, in the plugin list of music apps, and on the plugin screen.
project(OpenBeatzPiano VERSION 1.0.0 LANGUAGES C CXX)
set(OBZ_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: use a local checkout if given (-DOBZ_JUCE_DIR=...), otherwise download a pinned version.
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
include(${CMAKE_CURRENT_LIST_DIR}/PianoBank.cmake)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(OBZ_FORMATS AUv3 Standalone) # AUv3 lives inside the standalone app on iOS
elseif(APPLE)
    set(OBZ_FORMATS AU Standalone) # Mac: Logic, GarageBand, MainStage
else()
    set(OBZ_FORMATS VST3 Standalone)
endif()

# Signing for a real iPad: pass -DOBZ_TEAM_ID=<your Apple team id>, or pick the team in Xcode.
set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")
# To install over another sideloaded app on the iPad, pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.mono.
set(OBZ_BUNDLE_ID "com.openbeatz.piano" CACHE STRING "App bundle id")

juce_add_plugin(OpenBeatzPiano
    PRODUCT_NAME                "OpenBeatz Piano"
    PLUGIN_NAME                 "OpenBeatz Piano ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB Piano ${OBZ_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObPn
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument
    DESCRIPTION                 "Acoustic grand piano"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OpenBeatzPiano.png"
    MICROPHONE_PERMISSION_ENABLED FALSE
    BACKGROUND_AUDIO_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OpenBeatzPiano OpenBeatzPiano_Standalone OpenBeatzPiano_AUv3 OpenBeatzPiano_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

# The recordings go in the bundle. On iPad the app reads them from its embedded plugin, so they are
# stored only once.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    obz_bundle_piano_bank(OpenBeatzPiano_AUv3)
else()
    obz_bundle_piano_bank(OpenBeatzPiano_AU OpenBeatzPiano_Standalone OpenBeatzPiano_VST3)
endif()

set(OBZ_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/engine")

target_sources(OpenBeatzPiano PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(OpenBeatzPiano PRIVATE ${OBZ_ENGINE_DIR} Source)

target_compile_definitions(OpenBeatzPiano PUBLIC
    OBZ_VERSION="${OBZ_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenBeatzPiano
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

obz_use_skin(OpenBeatzPiano)

# Optional check without a host or screen: -DOBZ_BUILD_TESTS=ON, then run OpenBeatzPianoTest
# (with OBZ_PIANO_BANK=/path/to/piano.obzpiano set, so it can find the recordings).
option(OBZ_BUILD_TESTS "Build the plugin smoke test" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(OpenBeatzPianoTest PRODUCT_NAME "OpenBeatzPianoTest")
    target_sources(OpenBeatzPianoTest PRIVATE Tests/PluginSmokeTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(OpenBeatzPianoTest PRIVATE ${OBZ_ENGINE_DIR} Source)
    target_compile_definitions(OpenBeatzPianoTest PRIVATE OBZ_VERSION="${OBZ_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(OpenBeatzPianoTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(OpenBeatzPianoTest)
endif()
