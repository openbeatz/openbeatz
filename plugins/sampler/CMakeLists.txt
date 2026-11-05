# OB SPL3000: a pad sampler + drum sequencer in the spirit of the early-90s boom-bap machines, as a
# plugin (AUv3 for iPad/iPhone, AU + standalone app on Mac; VST3 + standalone elsewhere, only for
# testing). The engine is plain C++ in engine/ (juce_audio_basics only, no screen), so OB Stage /
# OB Studio can host it later and the looper can hand it audio.
#
# Mac:  cmake -S plugins/sampler -B build/sampler -G Xcode && cmake --build build/sampler --config Release
# iOS:  plugins/sampler/ios/open-in-xcode.sh (Xcode project, then run on your iPad from Xcode).

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

project(OBSPL3000 VERSION 1.3.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()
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
    set(OBZ_FORMATS AU Standalone)
else()
    set(OBZ_FORMATS VST3 Standalone)
endif()

set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")
# A free Apple account allows only 10 new app ids a week. To reuse one you already registered (for an
# app you took off the iPad), pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.poly; the plugin inside follows it.
set(OBZ_BUNDLE_ID "com.openbeatz.spl3000" CACHE STRING "App bundle id")

juce_add_plugin(OBSPL3000
    PRODUCT_NAME                "OB SPL3000"
    PLUGIN_NAME                 "OB SPL3000 ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB SPL3000 ${OBZ_VERSION}</string><key>NSPhotoLibraryUsageDescription</key><string>OB SPL3000 takes the sound from videos you pick.</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObSp
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Sampler
    DESCRIPTION                 "Pad sampler and drum sequencer"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OBSPL3000.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "OB SPL3000 records samples from your microphone or audio interface."
    BACKGROUND_AUDIO_ENABLED    TRUE
    FILE_SHARING_ENABLED        TRUE
    DOCUMENT_BROWSER_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OBSPL3000 OBSPL3000_Standalone OBSPL3000_AUv3 OBSPL3000_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

set(OBZ_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/engine")
set(OBZ_KEYLAB_DIR "${CMAKE_CURRENT_LIST_DIR}/../stage/Source") # KeyLab link shared with OB Stage
set(OBZ_SPL_SOURCES
    Source/PluginProcessor.cpp
    Source/KeyLabMenu.cpp
    Source/Controllers.cpp
    Source/PluginEditor.cpp
    Source/MediaImport.cpp
    engine/SamplerEngine.cpp
    ${OBZ_KEYLAB_DIR}/KeyLab.cpp)
if(APPLE)
    list(APPEND OBZ_SPL_SOURCES Source/MediaImportApple.mm)
endif()

target_sources(OBSPL3000 PRIVATE ${OBZ_SPL_SOURCES})
target_include_directories(OBSPL3000 PRIVATE ${OBZ_ENGINE_DIR} Source)
target_include_directories(OBSPL3000 PRIVATE ${OBZ_KEYLAB_DIR})

target_compile_definitions(OBSPL3000 PUBLIC
    OBZ_VERSION="${OBZ_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OBSPL3000
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
if(APPLE)
    target_link_libraries(OBSPL3000 PRIVATE "-framework AVFoundation" "-framework CoreMedia")
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_link_libraries(OBSPL3000 PRIVATE "-framework PhotosUI" "-framework UniformTypeIdentifiers")
    endif()
endif()

obz_use_skin(OBSPL3000)

# Checks without a host or screen: -DOBZ_BUILD_TESTS=ON, then run SamplerEngineTest and OBSPL3000Test.
option(OBZ_BUILD_TESTS "Build the tests" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(SamplerEngineTest PRODUCT_NAME "SamplerEngineTest")
    target_sources(SamplerEngineTest PRIVATE Tests/SamplerEngineTest.cpp engine/SamplerEngine.cpp)
    target_include_directories(SamplerEngineTest PRIVATE ${OBZ_ENGINE_DIR})
    target_compile_definitions(SamplerEngineTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(SamplerEngineTest PRIVATE juce::juce_audio_basics juce::juce_recommended_config_flags)

    juce_add_console_app(OBSPL3000Test PRODUCT_NAME "OBSPL3000Test")
    target_sources(OBSPL3000Test PRIVATE Tests/PluginSmokeTest.cpp ${OBZ_SPL_SOURCES})
    target_include_directories(OBSPL3000Test PRIVATE ${OBZ_ENGINE_DIR} Source ${OBZ_KEYLAB_DIR})
    target_compile_definitions(OBSPL3000Test PRIVATE OBZ_VERSION="${OBZ_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Build_Standalone=0)
    target_link_libraries(OBSPL3000Test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    if(APPLE)
        target_link_libraries(OBSPL3000Test PRIVATE "-framework AVFoundation" "-framework CoreMedia")
    endif()
    obz_use_skin(OBSPL3000Test)
endif()
