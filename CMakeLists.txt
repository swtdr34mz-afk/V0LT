# V0LT - the plugin (VST3, AU on the Mac, LV2 on Linux) and the standalone app, with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
# JUCE comes from GitHub (or -DV0LT_JUCE_DIR=/path/to/JUCE). The version is the number in VERSION.
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
endif()
# Windows: build the MSVC runtime into the plugin (no MSVCP140.dll needed). Must be set before project(),
# and MSVC is not known yet there, so check WIN32. Otherwise hosts with an older runtime DLL fail to scan it.
if(WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" V0LT_VERSION LIMIT_COUNT 1)
string(STRIP "${V0LT_VERSION}" V0LT_VERSION)
project(V0LT VERSION ${V0LT_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(V0LT_JUCE_DIR "" CACHE PATH "a JUCE checkout (empty: from GitHub)")
if(V0LT_JUCE_DIR)
    add_subdirectory(${V0LT_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

# (V0LT_LOCAL_TEST: a machine without the audio and X11 extension headers - the VST3 alone, for checks)
set(V0LT_FORMATS VST3 Standalone)
if(V0LT_LOCAL_TEST)
    set(V0LT_FORMATS VST3)
endif()
if(APPLE)
    list(APPEND V0LT_FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT V0LT_LOCAL_TEST)
    list(APPEND V0LT_FORMATS LV2)
endif()

juce_add_plugin(V0lt
    PRODUCT_NAME "V0LT"
    COMPANY_NAME "SWTD AUDIO"
    BUNDLE_ID "com.swtdaudio.v0lt"
    LV2URI "https://github.com/swtdr34mz-afk/V0LT"
    PLUGIN_MANUFACTURER_CODE Swtd
    PLUGIN_CODE V0lt
    FORMATS ${V0LT_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Tools
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "V0LT listens to your VCO on an input of the audio interface to calibrate the outputs.")

juce_add_binary_data(V0ltData SOURCES
    fonts/BarlowCondensed-Medium.ttf
    fonts/BarlowCondensed-SemiBold.ttf
    fonts/BarlowCondensed-Bold.ttf)

set(V0LT_CORE core/Volt.cpp core/Cal.cpp core/Engine.cpp)
set(V0LT_SOURCES src/PluginProcessor.cpp src/PluginEditor.cpp src/ui/Panel.cpp src/ui/Render.cpp ${V0LT_CORE})
target_sources(V0lt PRIVATE ${V0LT_SOURCES})
target_include_directories(V0lt PRIVATE core src src/ui)

# (the panel is GUI code: GCC needs ages to optimise its many small functions at -O3; -O2 is plenty for it)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(src/ui/Panel.cpp PROPERTIES COMPILE_OPTIONS "-O1")
endif()

set(V0LT_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
if(V0LT_LOCAL_TEST)
    list(APPEND V0LT_DEFS JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
endif()
target_compile_definitions(V0lt PUBLIC ${V0LT_DEFS})

target_link_libraries(V0lt PRIVATE
    V0ltData
    juce::juce_audio_utils
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
# link-time optimisation on Windows and the Mac (GCC's LTO on Linux: very slow and memory-hungry, for little gain here)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(V0lt PUBLIC juce::juce_recommended_lto_flags)
endif()

# a picture of the editor and the processor's self test, without a window (tools/snapshot.cpp): -DV0LT_SNAPSHOT=ON
option(V0LT_SNAPSHOT "build V0ltShot, the editor's picture and the self test" OFF)
if(V0LT_SNAPSHOT)
    juce_add_console_app(V0ltShot PRODUCT_NAME "V0ltShot")
    target_sources(V0ltShot PRIVATE tools/snapshot.cpp ${V0LT_SOURCES})
    target_include_directories(V0ltShot PRIVATE core src src/ui)
    target_compile_definitions(V0ltShot PRIVATE ${V0LT_DEFS} JUCE_STANDALONE_APPLICATION=1 JucePlugin_Build_Standalone=0
        JucePlugin_VersionString="${V0LT_VERSION}" JucePlugin_Name="V0LT" JUCE_ALSA=0 JUCE_JACK=0)
    target_link_libraries(V0ltShot PRIVATE V0ltData juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
