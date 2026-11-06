# OpenBeatz Studio: the recording app (a clip grid). An app, not a plugin: it HOSTS
# plugins (AUv3 on iPad; AU / AUv3 / VST3 on Mac; VST3 elsewhere) and every OpenBeatz instrument,
# OB SPL3000, OB Stage (with its Looper) and OB FX, built from their own folders.
#
# Mac:  cmake -S plugins/studio -B build/studio -G Xcode && cmake --build build/studio --config Release
# iOS:  plugins/studio/ios/open-in-xcode.sh (see README.md)
# Test: cmake -S plugins/studio -B build/studio-test -DOBZ_BUILD_TESTS=ON && cmake --build build/studio-test --target StudioEngineTest Apc40Test

cmake_minimum_required(VERSION 3.22)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS version")
elseif(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()

# Every test build gets the next number (1.0, 1.1, ...); it shows in the app's name.
project(OpenBeatzStudio VERSION 2.7.0 LANGUAGES C CXX)
set(OBZ_STUDIO_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(OBZ_JUCE_DIR "" CACHE PATH "Local JUCE source tree (optional)")
include(FetchContent)
if(OBZ_JUCE_DIR)
    add_subdirectory(${OBZ_JUCE_DIR} juce)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.9
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../common/OBZSkin.cmake)

# MP3 export: the shine encoder (LGPL-2), a small fixed-point MP3 encoder. Only its C library is built.
set(OBZ_SHINE_DIR "" CACHE PATH "Local shine source tree (optional)")
if(NOT OBZ_SHINE_DIR)
    FetchContent_Declare(shine
        GIT_REPOSITORY https://github.com/toots/shine.git
        GIT_TAG        ab5e3526b64af1a2eaa43aa6f441a7312e013519
        SOURCE_SUBDIR  no-cmake-here)
    FetchContent_MakeAvailable(shine)
    set(OBZ_SHINE_DIR "${shine_SOURCE_DIR}")
endif()
if(NOT TARGET obz_shine)
    file(GLOB OBZ_SHINE_SOURCES "${OBZ_SHINE_DIR}/src/lib/*.c")
    add_library(obz_shine STATIC ${OBZ_SHINE_SOURCES})
    target_include_directories(obz_shine PUBLIC "${OBZ_SHINE_DIR}/src/lib")
    set_target_properties(obz_shine PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 99)
    if(NOT MSVC)
        target_compile_options(obz_shine PRIVATE -w)
    endif()
endif()

set(OBZ_TEAM_ID "" CACHE STRING "Apple development team id (iOS device builds)")
# A free Apple account allows only 3 apps on an iPad and 10 new app ids a week: to reuse the id of an
# app you took off, pass e.g. -DOBZ_BUNDLE_ID=com.openbeatz.penta.
set(OBZ_BUNDLE_ID "com.openbeatz.studio" CACHE STRING "App bundle id")

juce_add_gui_app(OpenBeatzStudio
    PRODUCT_NAME                "OB Studio"
    VERSION                     ${PROJECT_VERSION}
    PLIST_TO_MERGE              "<plist><dict><key>CFBundleDisplayName</key><string>OB Studio ${OBZ_STUDIO_VERSION}</string></dict></plist>"
    COMPANY_NAME                "OpenBeatz"
    BUNDLE_ID                   "${OBZ_BUNDLE_ID}"
    ICON_BIG                    "${CMAKE_CURRENT_LIST_DIR}/icon/OBStudio.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "OB Studio records your instruments and voice from the microphone or your audio interface."
    BACKGROUND_AUDIO_ENABLED    TRUE
    FILE_SHARING_ENABLED        TRUE
    DOCUMENT_BROWSER_ENABLED    TRUE
    IPHONE_SCREEN_ORIENTATIONS  UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS    UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN        TRUE
    TARGETED_DEVICE_FAMILY      "1,2")

if(OBZ_TEAM_ID)
    set_target_properties(OpenBeatzStudio PROPERTIES
        XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${OBZ_TEAM_ID}"
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
endif()

# Private e-piano recordings for the OB EPiano inside Studio. LOCAL BUILDS ONLY: never commit a
# .obzbank and never set these in CI or for a public build. Same options as plugins/epiano and stage.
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
        target_sources(OpenBeatzStudio PRIVATE "${copy}")
        message(STATUS "Bundling ${bundled} from ${${var}}")
    endif()
endforeach()

# The OB Piano's recordings (shareable, see plugins/piano/PianoBank.cmake).
include(${CMAKE_CURRENT_LIST_DIR}/../piano/PianoBank.cmake)
obz_bundle_piano_bank(OpenBeatzStudio)

# ---- the OpenBeatz apps that run inside Studio, straight from their own folders --------------------
# Same files as each single app, so every update reaches Studio on its next build. Each one's
# createPluginFilter() is renamed (Studio is an app; it makes them itself).
set(OBZ_PLUGINS "${CMAKE_CURRENT_LIST_DIR}/..")
set(OBZ_HOSTED_SOURCES)
foreach(s epiano mono poly penta fm organ piano)
    file(STRINGS "${OBZ_PLUGINS}/${s}/CMakeLists.txt" projLine REGEX "^project\\(.* VERSION ")
    string(REGEX REPLACE ".* VERSION ([0-9]+)\\.([0-9]+).*" "\\1.\\2" instVersion "${projLine}")
    file(GLOB srcs CONFIGURE_DEPENDS "${OBZ_PLUGINS}/${s}/Source/*.cpp")
    foreach(src ${srcs})
        list(APPEND OBZ_HOSTED_SOURCES "${src}")
        set_source_files_properties("${src}" PROPERTIES COMPILE_DEFINITIONS
            "createPluginFilter=obzUnused_${s}_createPluginFilter;OBZ_VERSION=\"${instVersion}\"")
    endforeach()
endforeach()

# OB Stage (with the Looper) and OB SPL3000
foreach(s stage sampler)
    file(STRINGS "${OBZ_PLUGINS}/${s}/CMakeLists.txt" projLine REGEX "^project\\(.* VERSION ")
    string(REGEX REPLACE ".* VERSION ([0-9]+)\\.([0-9]+).*" "\\1.\\2" ver_${s} "${projLine}")
endforeach()
set(OBZ_STAGE_SOURCES
    ${OBZ_PLUGINS}/stage/Source/StageProcessor.cpp
    ${OBZ_PLUGINS}/stage/Source/StageEditor.cpp
    ${OBZ_PLUGINS}/stage/Source/StageFX.cpp
    ${OBZ_PLUGINS}/stage/Source/KeyLab.cpp
    ${OBZ_PLUGINS}/looper/engine/LoopEngine.cpp
    ${OBZ_PLUGINS}/looper/Source/LoopPage.cpp)
foreach(src ${OBZ_STAGE_SOURCES})
    set_source_files_properties("${src}" PROPERTIES COMPILE_DEFINITIONS "createPluginFilter=obzUnused_stage_createPluginFilter;OBZ_VERSION=\"${ver_stage}\"")
endforeach()
set(OBZ_SPL_SOURCES
    ${OBZ_PLUGINS}/sampler/Source/PluginProcessor.cpp
    ${OBZ_PLUGINS}/sampler/Source/KeyLabMenu.cpp
    ${OBZ_PLUGINS}/sampler/Source/Controllers.cpp
    ${OBZ_PLUGINS}/sampler/Source/PluginEditor.cpp
    ${OBZ_PLUGINS}/sampler/Source/MediaImport.cpp
    ${OBZ_PLUGINS}/sampler/engine/SamplerEngine.cpp)
if(APPLE)
    list(APPEND OBZ_SPL_SOURCES ${OBZ_PLUGINS}/sampler/Source/MediaImportApple.mm)
endif()
foreach(src ${OBZ_SPL_SOURCES})
    set_source_files_properties("${src}" PROPERTIES COMPILE_DEFINITIONS "createPluginFilter=obzUnused_spl_createPluginFilter;OBZ_VERSION=\"${ver_sampler}\"")
endforeach()
# OB Amp and OB Preamp (the plugin entry point stays out: Studio makes them itself)
file(STRINGS "${OBZ_PLUGINS}/amp/CMakeLists.txt" projLine REGEX "^project\\(.* VERSION ")
string(REGEX REPLACE ".* VERSION ([0-9]+)\\.([0-9]+).*" "\\1.\\2" ver_amp "${projLine}")
set(OBZ_RACK_SOURCES
    ${OBZ_PLUGINS}/amp/engine/AmpEngine.cpp
    ${OBZ_PLUGINS}/amp/engine/PreampEngine.cpp
    ${OBZ_PLUGINS}/amp/Source/RackProcessor.cpp
    ${OBZ_PLUGINS}/amp/Source/RackEditor.cpp)
set_source_files_properties(${OBZ_RACK_SOURCES} PROPERTIES COMPILE_DEFINITIONS "OBZ_AMP_VERSION=\"${ver_amp}\"")
list(APPEND OBZ_HOSTED_SOURCES ${OBZ_STAGE_SOURCES} ${OBZ_SPL_SOURCES} ${OBZ_RACK_SOURCES})
set(OBZ_HOSTED_DIRS
    ${OBZ_PLUGINS}/epiano/engine
    ${OBZ_PLUGINS}/mono/engine ${OBZ_PLUGINS}/poly/engine ${OBZ_PLUGINS}/penta/engine ${OBZ_PLUGINS}/fm/engine ${OBZ_PLUGINS}/organ/engine ${OBZ_PLUGINS}/piano/engine
    ${OBZ_PLUGINS}/looper/engine ${OBZ_PLUGINS}/looper/Source
    ${OBZ_PLUGINS}/stage/Source
    ${OBZ_PLUGINS}/sampler/engine ${OBZ_PLUGINS}/sampler/Source
    ${OBZ_PLUGINS}/amp/engine ${OBZ_PLUGINS}/amp/Source)

# ---- Studio itself ---------------------------------------------------------------------------------
set(OBZ_STUDIO_ENGINE engine/StudioEngine.cpp engine/Exporter.cpp)
set(OBZ_STUDIO_SOURCES
    Source/Main.cpp
    Source/StudioApp.cpp
    Source/PluginHost.cpp
    Source/ClipGrid.cpp
    Source/Panels.cpp
    Source/SessionFile.cpp
    Source/Apc40.cpp
    Source/History.cpp
    Source/ClipEditor.cpp)
if(APPLE)
    list(APPEND OBZ_STUDIO_SOURCES Source/AuList.mm) # lists AU / AUv3 apps without a scan
endif()
set_source_files_properties(${OBZ_STUDIO_SOURCES} PROPERTIES COMPILE_DEFINITIONS "OBZ_STUDIO_VERSION=\"${OBZ_STUDIO_VERSION}\"")

target_sources(OpenBeatzStudio PRIVATE ${OBZ_STUDIO_SOURCES} ${OBZ_STUDIO_ENGINE} ${OBZ_HOSTED_SOURCES})
target_include_directories(OpenBeatzStudio PRIVATE engine Source ${OBZ_HOSTED_DIRS})

set(OBZ_HOST_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="OB Studio"
    JUCE_APPLICATION_VERSION_STRING="${OBZ_STUDIO_VERSION}"
    JucePlugin_Build_Standalone=0)
if(APPLE)
    list(APPEND OBZ_HOST_DEFS JUCE_PLUGINHOST_AU=1)
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # VST3 and LV2 (many free / open-source plugins) on the Mac
    list(APPEND OBZ_HOST_DEFS JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1)
endif()
target_compile_definitions(OpenBeatzStudio PRIVATE ${OBZ_HOST_DEFS})

target_link_libraries(OpenBeatzStudio
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        obz_shine
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
if(APPLE)
    target_link_libraries(OpenBeatzStudio PRIVATE "-framework AVFoundation" "-framework CoreMedia")
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_link_libraries(OpenBeatzStudio PRIVATE "-framework PhotosUI" "-framework UniformTypeIdentifiers")
    endif()
endif()
obz_use_skin(OpenBeatzStudio)

# ---- checks without a screen -----------------------------------------------------------------------
option(OBZ_BUILD_TESTS "Build the tests" OFF)
if(OBZ_BUILD_TESTS)
    juce_add_console_app(StudioEngineTest PRODUCT_NAME "StudioEngineTest")
    target_sources(StudioEngineTest PRIVATE Tests/StudioEngineTest.cpp ${OBZ_STUDIO_ENGINE})
    target_include_directories(StudioEngineTest PRIVATE engine)
    target_compile_definitions(StudioEngineTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(StudioEngineTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_audio_devices obz_shine juce::juce_recommended_config_flags)

    # The Akai APC40 MK2, with a pretend controller.
    juce_add_console_app(Apc40Test PRODUCT_NAME "Apc40Test")
    target_sources(Apc40Test PRIVATE Tests/Apc40Test.cpp Source/Apc40.cpp ${OBZ_STUDIO_ENGINE})
    target_include_directories(Apc40Test PRIVATE engine Source)
    target_compile_definitions(Apc40Test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(Apc40Test PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_audio_devices obz_shine juce::juce_recommended_config_flags)

    # Everything that runs inside Studio, made and played without a screen.
    juce_add_console_app(StudioHostTest PRODUCT_NAME "StudioHostTest")
    target_sources(StudioHostTest PRIVATE Tests/StudioHostTest.cpp Source/PluginHost.cpp Source/SessionFile.cpp ${OBZ_STUDIO_ENGINE} ${OBZ_HOSTED_SOURCES})
    target_include_directories(StudioHostTest PRIVATE engine Source ${OBZ_HOSTED_DIRS})
    target_compile_definitions(StudioHostTest PRIVATE ${OBZ_HOST_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(StudioHostTest PRIVATE juce::juce_audio_utils juce::juce_audio_processors obz_shine juce::juce_recommended_config_flags)
    if(APPLE)
        target_link_libraries(StudioHostTest PRIVATE "-framework AVFoundation" "-framework CoreMedia")
        target_sources(StudioHostTest PRIVATE Source/AuList.mm)
    endif()
    obz_use_skin(StudioHostTest)

    # Undo / Redo.
    juce_add_console_app(HistoryTest PRODUCT_NAME "HistoryTest")
    target_sources(HistoryTest PRIVATE Tests/HistoryTest.cpp Source/History.cpp Source/PluginHost.cpp ${OBZ_STUDIO_ENGINE} ${OBZ_HOSTED_SOURCES})
    target_include_directories(HistoryTest PRIVATE engine Source ${OBZ_HOSTED_DIRS})
    target_compile_definitions(HistoryTest PRIVATE ${OBZ_HOST_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(HistoryTest PRIVATE juce::juce_audio_utils juce::juce_audio_processors obz_shine juce::juce_recommended_config_flags)
    if(APPLE)
        target_link_libraries(HistoryTest PRIVATE "-framework AVFoundation" "-framework CoreMedia")
        target_sources(HistoryTest PRIVATE Source/AuList.mm)
    endif()
    obz_use_skin(HistoryTest)
endif()
