# OpenBeatz Stage: every OpenBeatz instrument (E-Piano, Mono, Poly, Penta, FM) in one app, browsed
# from the screen or from an Arturia KeyLab Essential mk3 (big knob + its screen).
# AUv3 + standalone app for iPad, AU + standalone app on Mac (VST3 elsewhere, testing only).
# It builds each instrument's own plugin code from plugins/epiano, mono, poly, penta and fm unchanged,
# so a fix or new sound in one of them shows up here on the next build.
#
# Mac:  cmake -S plugins/stage -B build/stage -G Xcode && cmake --build build/stage --config Release
# iOS:  plugins/stage/ios/open-in-xcode.sh (see README.md)

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Every test build gets the next number (1.0, 1.1, ...); it shows in the app and plugin name.
project(OpenBeatzStage VERSION 2.15.0 LANGUAGES C CXX)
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
# app you took off the iPad), pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.penta; the plugin inside follows it.
set(OBZ_BUNDLE_ID "com.openbeatz.stage" CACHE STRING "App bundle id")

juce_add_plugin(OpenBeatzStage
    PRODUCT_NAME                "OpenBeatz Stage"
    PLUGIN_NAME                 "OpenBeatz Stage ${OBZ_VERSION}"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB Stage ${OBZ_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Obtz
    PLUGIN_CODE                 ObSt
    FORMATS                     ${OBZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Synth
    DESCRIPTION                 "Stage keyboard: e-piano and synths in one"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OpenBeatzStage.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "OB Stage records loops from your microphone or audio interface."
    BACKGROUND_AUDIO_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2"
    COPY_PLUGIN_AFTER_BUILD     FALSE)

if(OBZ_TEAM_ID)
    foreach(t OpenBeatzStage OpenBeatzStage_Standalone OpenBeatzStage_AUv3 OpenBeatzStage_AU)
        if(TARGET ${t})
            set_target_properties(${t} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    endforeach()
endif()

# Studio e-piano recordings. LOCAL BUILDS ONLY (private recordings): never commit a .obzbank and never
# set these in CI or for a public build. Same options as plugins/epiano.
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
        foreach(t OpenBeatzStage_AU OpenBeatzStage_AUv3 OpenBeatzStage_Standalone)
            if(TARGET ${t} AND NOT (CMAKE_SYSTEM_NAME STREQUAL "iOS" AND t STREQUAL "OpenBeatzStage_Standalone"))
                target_sources(${t} PRIVATE "${copy}")
            endif()
        endforeach()
        message(STATUS "Bundling ${bundled} from ${${var}}")
    endif()
endforeach()

# The piano's recordings (shareable, see plugins/piano/PianoBank.cmake). On iPad the app reads them
# from its embedded plugin, so they are stored only once.
include(${CMAKE_CURRENT_LIST_DIR}/../piano/PianoBank.cmake)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    obz_bundle_piano_bank(OpenBeatzStage_AUv3)
else()
    obz_bundle_piano_bank(OpenBeatzStage_AU OpenBeatzStage_Standalone OpenBeatzStage_VST3)
endif()

# The instruments, straight from their own folders: Stage compiles the very same files as each single
# app, so every instrument update is in the next Stage build automatically (new .cpp files too, they
# are picked up by the glob). Each one's createPluginFilter() is renamed so only this plugin's one is left.
set(OBZ_PLUGINS "${CMAKE_CURRENT_LIST_DIR}/..")
set(OBZ_SYNTH_SOURCES)
foreach(s epiano mono poly penta fm organ piano)
    # each instrument shows its own version number, not Stage's
    file(STRINGS "${OBZ_PLUGINS}/${s}/CMakeLists.txt" projLine REGEX "^project\\(.* VERSION ")
    string(REGEX REPLACE ".* VERSION ([0-9]+)\\.([0-9]+).*" "\\1.\\2" instVersion "${projLine}")
    file(GLOB srcs CONFIGURE_DEPENDS "${OBZ_PLUGINS}/${s}/Source/*.cpp")
    foreach(src ${srcs})
        list(APPEND OBZ_SYNTH_SOURCES "${src}")
        set_source_files_properties("${src}" PROPERTIES COMPILE_DEFINITIONS
            "createPluginFilter=obzUnused_${s}_createPluginFilter;OBZ_VERSION=\"${instVersion}\"")
    endforeach()
endforeach()
set_source_files_properties(Source/StageEditor.cpp PROPERTIES COMPILE_DEFINITIONS "OBZ_VERSION=\"${OBZ_VERSION}\"")
set(OBZ_ENGINE_DIRS ${OBZ_PLUGINS}/epiano/engine ${OBZ_PLUGINS}/mono/engine ${OBZ_PLUGINS}/poly/engine ${OBZ_PLUGINS}/penta/engine ${OBZ_PLUGINS}/fm/engine ${OBZ_PLUGINS}/organ/engine ${OBZ_PLUGINS}/piano/engine)

# The looper (plugins/looper): its engine and its screen.
set(OBZ_LOOPER_SOURCES ${OBZ_PLUGINS}/looper/engine/LoopEngine.cpp ${OBZ_PLUGINS}/looper/Source/LoopPage.cpp)
set(OBZ_LOOPER_DIRS ${OBZ_PLUGINS}/looper/engine ${OBZ_PLUGINS}/looper/Source)

target_sources(OpenBeatzStage PRIVATE Source/StageProcessor.cpp Source/StageEditor.cpp Source/KeyLab.cpp Source/StageFX.cpp ${OBZ_SYNTH_SOURCES} ${OBZ_LOOPER_SOURCES})
target_include_directories(OpenBeatzStage PRIVATE ${OBZ_ENGINE_DIRS} ${OBZ_LOOPER_DIRS} Source)

target_compile_definitions(OpenBeatzStage PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenBeatzStage
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

obz_use_skin(OpenBeatzStage)

# Optional check without a host or screen: -DOBZ_BUILD_TESTS=ON, then run OpenBeatzStageTest.
option(OBZ_BUILD_TESTS "Build the plugin smoke test" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(OpenBeatzStageTest PRODUCT_NAME "OpenBeatzStageTest")
    target_sources(OpenBeatzStageTest PRIVATE Tests/StageSmokeTest.cpp Source/StageProcessor.cpp Source/StageEditor.cpp Source/KeyLab.cpp Source/StageFX.cpp ${OBZ_SYNTH_SOURCES} ${OBZ_LOOPER_SOURCES})
    target_include_directories(OpenBeatzStageTest PRIVATE ${OBZ_ENGINE_DIRS} ${OBZ_LOOPER_DIRS} Source)
    target_compile_definitions(OpenBeatzStageTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Build_Standalone=0)
    target_link_libraries(OpenBeatzStageTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    obz_use_skin(OpenBeatzStageTest)

    # Renders a WAV through the effects (before/after demos): OpenBeatzFxRender in.wav out.wav lofiOn=1 ...
    juce_add_console_app(OpenBeatzFxRender PRODUCT_NAME "OpenBeatzFxRender")
    target_sources(OpenBeatzFxRender PRIVATE tools/fx_render.cpp Source/StageFX.cpp)
    target_include_directories(OpenBeatzFxRender PRIVATE Source)
    target_compile_definitions(OpenBeatzFxRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(OpenBeatzFxRender PRIVATE juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()
