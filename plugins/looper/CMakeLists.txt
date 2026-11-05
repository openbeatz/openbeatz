# OpenBeatz Loop engine: the looper inside OB Stage (see README.md). This file only builds its test;
# the engine itself is compiled into Stage (plugins/stage/CMakeLists.txt).
#   cmake -S plugins/looper -B build/looper -DOBZ_BUILD_TESTS=ON && cmake --build build/looper && build/looper/LoopEngineTest_artefacts/LoopEngineTest

cmake_minimum_required(VERSION 3.22)
project(OpenBeatzLoop VERSION 1.0.0 LANGUAGES C CXX)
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

juce_add_console_app(LoopEngineTest PRODUCT_NAME "LoopEngineTest")
target_sources(LoopEngineTest PRIVATE Tests/LoopEngineTest.cpp engine/LoopEngine.cpp)
target_include_directories(LoopEngineTest PRIVATE engine)
target_compile_definitions(LoopEngineTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(LoopEngineTest PRIVATE juce::juce_audio_basics juce::juce_recommended_config_flags)
