cmake_minimum_required(VERSION 3.22)

# macOS build settings. These must be set before project().
# Universal binary (Apple Silicon + Intel) so the same build runs on the M4 Mac mini
# and on the Intel Mac. Deployment target 11.0 = macOS Big Sur or newer.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build for Apple Silicon and Intel")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(Moduquad VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(MODUQUAD_BUILD_PLUGIN "Build the AU/VST3 plugin (needs JUCE)" ON)
option(MODUQUAD_BUILD_TESTS  "Build the engine self-tests" ON)
option(MODUQUAD_BUILD_CHECK  "Build ModuquadCheck, the host-less test of the plugin layer (needs JUCE)" OFF)
set(MODUQUAD_JUCE_DIR "" CACHE PATH "Use a local JUCE folder instead of downloading it (optional)")

if(MODUQUAD_BUILD_TESTS)
    enable_testing()
endif()

# 1) The audio engine: plain C++, no plugin framework, reusable for later plugins.
add_subdirectory(engine)

# 2) The plugin wrapper, controls and panel (JUCE).
if(MODUQUAD_BUILD_PLUGIN OR MODUQUAD_BUILD_CHECK)
    if(MODUQUAD_JUCE_DIR)
        add_subdirectory(${MODUQUAD_JUCE_DIR} JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG        8.0.17-security
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(JUCE)
    endif()
    # The panel's fonts (built into the plugin so it looks and measures the same on every Mac and in the check).
    juce_add_binary_data(ModuquadFonts
        HEADER_NAME MqFontData.h
        NAMESPACE   MqFontData
        SOURCES
            plugin/Fonts/SpaceGrotesk-Regular.ttf
            plugin/Fonts/SpaceGrotesk-Medium.ttf
            plugin/Fonts/Marcellus-Regular.ttf
    )
    if(MODUQUAD_BUILD_PLUGIN)
        add_subdirectory(plugin)
    endif()
    if(MODUQUAD_BUILD_CHECK)
        add_subdirectory(check)
    endif()
endif()
