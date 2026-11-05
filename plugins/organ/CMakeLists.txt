# OpenBeatz Tonewheel (modelled tonewheel organ with rotary cabinet) as a plugin: AUv3 for iPad/iPhone,
# AU + standalone app on Mac (VST3 + standalone elsewhere, only for testing). The sound engine is plain
# C++ in engine/ (no JUCE, no samples), so it can move to KICK or a Pi later unchanged.
#
# Mac:  cmake -S plugins/organ -B build/organ -G Xcode && cmake --build build/organ --config Release
# iOS:  plugins/organ/ios/open-in-xcode.sh (Xcode project, then run on your iPad from Xcode).

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

project(OpenBeatzTonewheel VERSION 1.1.0 LANGUAGES C CXX)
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

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(OBZ_FORMATS AUv3 Standalone) # AUv3 lives inside the standalone app on iOS
elseif(APPLE)
    set(OBZ_FORMATS AU Standalone) # Mac: Logic, GarageBand, MainStage
else()
    set(OBZ_FORMATS VST3 Standalone)
endif()

set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")
# A free Apple account allows only 10 new app ids a week. To reuse one you already registered (for an
# app you took off the iPad), pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.mono; the plugin inside follows it.
set(OBZ_BUNDLE_ID "com.openbeatz.tonewheel" CACHE STRING "App bundle id")

juce_add_plugin(OpenBeatzTonewheel
    PRODUCT_NAME                "OpenBeatz Tonewheel"
    PLUGIN_NAME                 "OpenBeatz Tonewheel ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB Tonewheel ${OBZ_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObTw
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Synth
    DESCRIPTION                 "Modelled tonewheel organ with rotary speaker"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OpenBeatzTonewheel.png"
    MICROPHONE_PERMISSION_ENABLED FALSE
    BACKGROUND_AUDIO_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OpenBeatzTonewheel OpenBeatzTonewheel_Standalone OpenBeatzTonewheel_AUv3 OpenBeatzTonewheel_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

set(OBZ_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/engine")

target_sources(OpenBeatzTonewheel PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(OpenBeatzTonewheel PRIVATE ${OBZ_ENGINE_DIR} Source)

target_compile_definitions(OpenBeatzTonewheel PUBLIC
    OBZ_VERSION="${OBZ_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenBeatzTonewheel
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

obz_use_skin(OpenBeatzTonewheel)

# Optional check without a host or screen: -DOBZ_BUILD_TESTS=ON, then run OpenBeatzTonewheelTest.
option(OBZ_BUILD_TESTS "Build the plugin smoke test" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(OpenBeatzTonewheelTest PRODUCT_NAME "OpenBeatzTonewheelTest")
    target_sources(OpenBeatzTonewheelTest PRIVATE Tests/PluginSmokeTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(OpenBeatzTonewheelTest PRIVATE ${OBZ_ENGINE_DIR} Source)
    target_compile_definitions(OpenBeatzTonewheelTest PRIVATE OBZ_VERSION="${OBZ_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(OpenBeatzTonewheelTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(OpenBeatzTonewheelTest)
endif()
