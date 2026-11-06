# OpenBeatz electric piano as a plugin: AUv3 for iPad/iPhone, AU + standalone app on Mac
# (VST3 + standalone elsewhere, only for testing). The sound comes from the shared engine in
#   plugins/epiano/engine/EPianoEngine.h
# which OB Stage and OB Studio build from too.
#
# Mac:  cmake -S plugins/epiano -B build/epiano -G Xcode && cmake --build build/epiano --config Release
# iOS:  see plugins/epiano/README.md (Xcode project, then run on your iPad from Xcode).

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Test builds are numbered 1.1, 1.2, 1.3 ... Bump this for every build Mike tests; the number shows
# in the app name on the iPad, in the plugin list of music apps, and on the plugin screen.
project(OpenBeatzEPiano VERSION 3.0.0 LANGUAGES C CXX)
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

# Signing for a real iPad: pass -DOBZ_TEAM_ID=<your Apple team id>, or pick the team in Xcode.
set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")

juce_add_plugin(OpenBeatzEPiano
    PRODUCT_NAME                "OpenBeatz EPiano"
    PLUGIN_NAME                 "OpenBeatz EPiano ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB EPiano ${OBZ_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "com.openbeatz.epiano"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObEp
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Synth
    DESCRIPTION                 "Synthesized electric piano"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OpenBeatzEPiano.png"
    MICROPHONE_PERMISSION_ENABLED FALSE
    BACKGROUND_AUDIO_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OpenBeatzEPiano OpenBeatzEPiano_Standalone OpenBeatzEPiano_AUv3 OpenBeatzEPiano_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

# Studio model recordings. LOCAL BUILDS ONLY: these are private recordings, so never commit a
# .obzbank (it's gitignored) and never set these in CI or for a public build.
#   -DOBZ_STUDIO_BANK=/path/to/rhodes.obzbank       (Studio model)
#   -DOBZ_STUDIO_REED_BANK=/path/to/wurly.obzbank   (Studio Reed model)
# Each is copied into the bundle under a fixed name so the plugin knows which slot it fills.
set(OBZ_STUDIO_BANK "" CACHE FILEPATH "Private Studio sample bank to bundle (local builds only)")
set(OBZ_STUDIO_REED_BANK "" CACHE FILEPATH "Private Studio Reed sample bank to bundle (local builds only)")
set(OBZ_TINE3_BANK "" CACHE FILEPATH "Private Tine 3.0 sample bank to bundle (local builds only)")
set(OBZ_REED3_BANK "" CACHE FILEPATH "Private Reed 3.0 sample bank to bundle (local builds only)")
foreach(pair "OBZ_STUDIO_BANK;studio.obzbank" "OBZ_STUDIO_REED_BANK;studio_reed.obzbank" "OBZ_TINE3_BANK;tine3.obzbank" "OBZ_REED3_BANK;reed3.obzbank")
    list(GET pair 0 var)
    list(GET pair 1 bundled)
    if(${var})
        if(NOT EXISTS "${${var}}")
            message(FATAL_ERROR "${var} not found: ${${var}}")
        endif()
        set(copy "${CMAKE_CURRENT_BINARY_DIR}/banks/${bundled}")
        configure_file("${${var}}" "${copy}" COPYONLY)
        set_source_files_properties("${copy}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources HEADER_FILE_ONLY TRUE)
        # On iPad the app reads the bank from its embedded plugin, so it is stored only once.
        foreach(t OpenBeatzEPiano_AU OpenBeatzEPiano_AUv3 OpenBeatzEPiano_Standalone)
            if(TARGET ${t} AND NOT (CMAKE_SYSTEM_NAME STREQUAL "iOS" AND t STREQUAL "OpenBeatzEPiano_Standalone"))
                target_sources(${t} PRIVATE "${copy}")
            endif()
        endforeach()
        message(STATUS "Bundling ${bundled} from ${${var}}")
    endif()
endforeach()

set(OBZ_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/engine")

target_sources(OpenBeatzEPiano PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(OpenBeatzEPiano PRIVATE ${OBZ_ENGINE_DIR} Source)

target_compile_definitions(OpenBeatzEPiano PUBLIC
    OBZ_VERSION="${OBZ_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenBeatzEPiano
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

obz_use_skin(OpenBeatzEPiano)

# Optional check without a host or screen: -DOBZ_BUILD_TESTS=ON, then run OpenBeatzEPianoTest.
option(OBZ_BUILD_TESTS "Build the plugin smoke test" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(OpenBeatzEPianoTest PRODUCT_NAME "OpenBeatzEPianoTest")
    target_sources(OpenBeatzEPianoTest PRIVATE Tests/PluginSmokeTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(OpenBeatzEPianoTest PRIVATE ${OBZ_ENGINE_DIR} Source)
    target_compile_definitions(OpenBeatzEPianoTest PRIVATE OBZ_VERSION="${OBZ_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(OpenBeatzEPianoTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(OpenBeatzEPianoTest)
endif()
