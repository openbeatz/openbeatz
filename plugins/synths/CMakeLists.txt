# OpenBeatz Synths: Mono, Poly, Penta and FM in one plugin with a synth picker.
# AUv3 for iPad/iPhone (one app, one extension), AU + standalone app on Mac (VST3 elsewhere, testing only).
# It builds the four synths' own plugin code from plugins/mono, poly, penta and fm unchanged, so a
# fix or new sound in one of them shows up here on the next build.
#
# Mac:  cmake -S plugins/synths -B build/synths -G Xcode && cmake --build build/synths --config Release
# iOS:  plugins/synths/ios/open-in-xcode.sh (see README.md)

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Every test build gets the next number (1.0, 1.1, ...); it shows in the app and plugin name.
project(OpenBeatzSynths VERSION 1.4.0 LANGUAGES C CXX)
set(OBZ_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")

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
# A free Apple account allows only 10 new app ids a week. To reuse one you already registered (for an
# app you took off the iPad), pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.poly; the plugin inside follows it.
set(OBZ_BUNDLE_ID "com.openbeatz.synths" CACHE STRING "App bundle id")

juce_add_plugin(OpenBeatzSynths
    PRODUCT_NAME                "OpenBeatz Synths"
    PLUGIN_NAME                 "OpenBeatz Synths ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB Synths ${OBZ_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObSy
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Synth
    DESCRIPTION                 "Mono, Poly, Penta and FM synths in one"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OpenBeatzSynths.png"
    MICROPHONE_PERMISSION_ENABLED FALSE
    BACKGROUND_AUDIO_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OpenBeatzSynths OpenBeatzSynths_Standalone OpenBeatzSynths_AUv3 OpenBeatzSynths_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

# The four synths, straight from their own folders. Each one's createPluginFilter() is renamed so
# only this plugin's one is left.
set(OBZ_PLUGINS "${CMAKE_CURRENT_LIST_DIR}/..")
set(OBZ_SYNTH_SOURCES)
foreach(s mono poly penta fm)
    foreach(f PluginProcessor PluginEditor)
        set(src "${OBZ_PLUGINS}/${s}/Source/${f}.cpp")
        list(APPEND OBZ_SYNTH_SOURCES "${src}")
        set_source_files_properties("${src}" PROPERTIES COMPILE_DEFINITIONS "createPluginFilter=obzUnused_${s}_createPluginFilter")
    endforeach()
endforeach()
set(OBZ_ENGINE_DIRS ${OBZ_PLUGINS}/mono/engine ${OBZ_PLUGINS}/poly/engine ${OBZ_PLUGINS}/penta/engine ${OBZ_PLUGINS}/fm/engine)

target_sources(OpenBeatzSynths PRIVATE Source/SynthsProcessor.cpp Source/SynthsEditor.cpp ${OBZ_SYNTH_SOURCES})
target_include_directories(OpenBeatzSynths PRIVATE ${OBZ_ENGINE_DIRS} Source)

target_compile_definitions(OpenBeatzSynths PUBLIC
    OBZ_VERSION="${OBZ_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenBeatzSynths
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

obz_use_skin(OpenBeatzSynths)

# Optional check without a host or screen: -DOBZ_BUILD_TESTS=ON, then run OpenBeatzSynthsTest.
option(OBZ_BUILD_TESTS "Build the plugin smoke test" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(OpenBeatzSynthsTest PRODUCT_NAME "OpenBeatzSynthsTest")
    target_sources(OpenBeatzSynthsTest PRIVATE Tests/SynthsSmokeTest.cpp Source/SynthsProcessor.cpp Source/SynthsEditor.cpp ${OBZ_SYNTH_SOURCES})
    target_include_directories(OpenBeatzSynthsTest PRIVATE ${OBZ_ENGINE_DIRS} Source)
    target_compile_definitions(OpenBeatzSynthsTest PRIVATE OBZ_VERSION="${OBZ_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(OpenBeatzSynthsTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(OpenBeatzSynthsTest)
endif()
