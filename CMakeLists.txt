cmake_minimum_required(VERSION 3.22)
project(DieselSim VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(DIESELSIM_BUILD_APP "Build the JUCE desktop app (downloads JUCE)" ON)

if(MSVC)
    add_compile_options(/W3 /fp:fast /permissive- /utf-8)
endif()

# ---------------------------------------------------------------------------
# Core: engine physics, ECU and sound synthesis. No JUCE dependency, so it
# can be built and tested headless.
# ---------------------------------------------------------------------------
add_library(dieselcore STATIC
    src/core/EngineSpec.cpp
    src/core/Tune.cpp
    src/core/Ecu.cpp
    src/core/Engine.cpp
    src/core/Simulator.cpp
    src/audio/EngineSound.cpp
)
target_include_directories(dieselcore PUBLIC src)

# Headless tool: steady-state tables and offline WAV rendering.
add_executable(dieselsim_headless tools/headless.cpp)
target_link_libraries(dieselsim_headless PRIVATE dieselcore)

# ---------------------------------------------------------------------------
# Desktop app (JUCE)
# ---------------------------------------------------------------------------
if(DIESELSIM_BUILD_APP)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    juce_add_gui_app(DieselSim
        PRODUCT_NAME "DieselSim"
        COMPANY_NAME "DieselSim")

    target_sources(DieselSim PRIVATE
        src/app/Main.cpp
        src/app/MainComponent.cpp
        src/app/MapEditor.cpp
        src/app/Widgets.cpp)

    target_compile_definitions(DieselSim PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:DieselSim,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:DieselSim,JUCE_VERSION>")

    target_link_libraries(DieselSim PRIVATE
        dieselcore
        juce::juce_gui_extra
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
endif()
