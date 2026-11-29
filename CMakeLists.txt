cmake_minimum_required(VERSION 3.22)
project(StompPilot VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Release stage: "test" lists the plugin under "_A Creative Sum" so it sits at the top of the
# DAW's plugin browser; "approved" uses "Creative Sum". Codes never change between the two.
set(CS_STAGE "test" CACHE STRING "Release stage: test or approved")
if(CS_STAGE STREQUAL "approved")
    set(CS_VENDOR "Creative Sum")
else()
    set(CS_VENDOR "_A Creative Sum")
endif()
option(CS_INSTALL "Copy the plugin into ~/Library/Audio/Plug-Ins after the build" ON)
option(CS_UNIVERSAL "Build universal binaries (arm64 + x86_64)" ON)
if(APPLE AND CS_UNIVERSAL AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

find_package(JUCE 9.0.4 EXACT CONFIG QUIET)
if(NOT JUCE_FOUND)
    include(FetchContent)
    FetchContent_Declare(JUCE
        URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.4.tar.gz
        URL_HASH SHA256=e2bee25d5c776118aea550ad168a3dc9520c0669a79bd9f5a72b9f404ee1c40a
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(TOOLKIT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ZoomMultistompZDL")

set(CORE_SOURCES
    src/core/Patch.cpp
    src/core/EffectDb.cpp
    src/core/PedalLink.cpp
    src/core/PedalFiles.cpp
    src/core/Pedal.cpp
    src/core/Converter.cpp)

set(COMMON_DEFINITIONS
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    PILOT_VERSION="${PROJECT_VERSION}")

juce_add_binary_data(pilot_resources
    HEADER_NAME PilotResources.h
    NAMESPACE PilotResources
    SOURCES
        resources/fonts/Outfit-SemiBold.ttf
        resources/fonts/Inter-Regular.ttf
        resources/fonts/Inter-SemiBold.ttf
        tools/convert.cjs)
set_target_properties(pilot_resources PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(CS_INSTALL)
    set(COPY_AFTER TRUE)
else()
    set(COPY_AFTER FALSE)
endif()

juce_add_plugin(StompPilot
    PRODUCT_NAME "Stomp Pilot"
    COMPANY_NAME "${CS_VENDOR}"
    BUNDLE_ID "com.creativesum.stomp-pilot"
    DESCRIPTION "Editor and librarian for the MS-70CDR pedal"
    PLUGIN_MANUFACTURER_CODE CrSm
    PLUGIN_CODE StPl
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${COPY_AFTER}
    VST3_COPY_DIR "$ENV{HOME}/Library/Audio/Plug-Ins/VST3/${CS_VENDOR}"
    AU_COPY_DIR "$ENV{HOME}/Library/Audio/Plug-Ins/Components"
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(StompPilot PRIVATE
    ${CORE_SOURCES}
    src/plugin/PluginProcessor.cpp
    src/plugin/PluginEditor.cpp
    src/plugin/LookAndFeel.cpp
    src/plugin/PatchPage.cpp
    src/plugin/LibraryPage.cpp)
target_include_directories(StompPilot PRIVATE src)
target_compile_definitions(StompPilot PUBLIC ${COMMON_DEFINITIONS} PILOT_TOOLKIT_DIR="${TOOLKIT_DIR}" JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(StompPilot
    PRIVATE pilot_resources juce::juce_audio_utils juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# The standalone app goes to /Applications/Creative Sum (all users) with every build, like the plugins.
if(COPY_AFTER AND APPLE)
    add_custom_command(TARGET StompPilot_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "/Applications/Creative Sum"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "/Applications/Creative Sum/Stomp Pilot.app"
        COMMAND ditto "$<TARGET_BUNDLE_DIR:StompPilot_Standalone>" "/Applications/Creative Sum/Stomp Pilot.app"
        COMMAND codesign --force --deep -s - "/Applications/Creative Sum/Stomp Pilot.app"
        COMMAND xattr -cr "/Applications/Creative Sum/Stomp Pilot.app"
        VERBATIM)
endif()

# Command-line tool: talks to the pedal without a DAW (hardware checks, backups).
juce_add_console_app(StompPilotCli PRODUCT_NAME "stomp-pilot")
target_sources(StompPilotCli PRIVATE ${CORE_SOURCES} src/cli/Main.cpp)
target_include_directories(StompPilotCli PRIVATE src)
target_compile_definitions(StompPilotCli PRIVATE ${COMMON_DEFINITIONS} PILOT_TOOLKIT_DIR="${TOOLKIT_DIR}" JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(StompPilotCli
    PRIVATE pilot_resources juce::juce_core juce::juce_events juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Tests that need no pedal.
juce_add_console_app(StompPilotTests PRODUCT_NAME "StompPilotTests")
target_sources(StompPilotTests PRIVATE ${CORE_SOURCES} tests/Tests.cpp)
target_include_directories(StompPilotTests PRIVATE src)
target_compile_definitions(StompPilotTests PRIVATE ${COMMON_DEFINITIONS} PILOT_TOOLKIT_DIR="${TOOLKIT_DIR}"
    PILOT_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(StompPilotTests
    PRIVATE pilot_resources juce::juce_core juce::juce_events juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
enable_testing()
add_test(NAME StompPilotTests COMMAND StompPilotTests)

# Snapshot of the editor as a PNG, to check the interface without a DAW.
juce_add_console_app(StompPilotSnapshot PRODUCT_NAME "StompPilotSnapshot")
target_sources(StompPilotSnapshot PRIVATE src/cli/Snapshot.cpp)
target_include_directories(StompPilotSnapshot PRIVATE src)
target_compile_definitions(StompPilotSnapshot PRIVATE ${COMMON_DEFINITIONS})
target_link_libraries(StompPilotSnapshot
    PRIVATE StompPilot pilot_resources juce::juce_audio_utils juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags)
target_compile_options(StompPilotSnapshot PRIVATE -Wno-macro-redefined)
