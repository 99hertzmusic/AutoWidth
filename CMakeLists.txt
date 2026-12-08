cmake_minimum_required(VERSION 3.24)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")

project(AutoWidth VERSION 1.0.0)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # 8 Dec 2026: self-contained Windows build, no VC++ redist needed

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
option(AUTOWIDTH_COPY_PLUGIN_AFTER_BUILD "Copy built plugins into local plug-in folders" OFF)
option(AUTOWIDTH_BUILD_TEST "Build the offline test app" OFF)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.13
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Audio effect (aufx AWid Hz99 / VST3 Fx). Stereo out; stereo or mono in.
juce_add_plugin(AutoWidth
    COMPANY_NAME "99Hertz"
    BUNDLE_ID "com.99hertz.autowidth"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${AUTOWIDTH_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Hz99
    PLUGIN_CODE AWid
    FORMATS VST3 AU Standalone
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Spatial
    PRODUCT_NAME "AutoWidth"
)

juce_add_binary_data(AutoWidthData SOURCES
    Resources/Fonts/BarlowCondensed-Bold.ttf
    Resources/Fonts/BarlowCondensed-SemiBold.ttf
    Resources/Fonts/BarlowCondensed-Medium.ttf
    Resources/Fonts/ShareTechMono-Regular.ttf)
set_target_properties(AutoWidthData PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(AUTOWIDTH_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Licence/Licence.cpp
    Source/Licence/tweetnacl.c)

target_sources(AutoWidth PRIVATE ${AUTOWIDTH_SOURCES})
target_compile_definitions(AutoWidth PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_compile_features(AutoWidth PUBLIC cxx_std_17)
target_link_libraries(AutoWidth
    PRIVATE AutoWidthData juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Offline test: mono fold-down null, width, safe limit, mono bass, delay picking, state, gate, allocations, CPU,
# editor, UI snapshots. Not shipped.
if(AUTOWIDTH_BUILD_TEST)
    juce_add_console_app(AutoWidthTest PRODUCT_NAME "AutoWidthTest")
    target_sources(AutoWidthTest PRIVATE Test/Main.cpp ${AUTOWIDTH_SOURCES})
    target_compile_definitions(AutoWidthTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
        AUTOWIDTH_TEST=1 JucePlugin_VersionString="0.1.0" JucePlugin_Name="AutoWidth" JUCE_MODAL_LOOPS_PERMITTED=1)
    target_compile_features(AutoWidthTest PRIVATE cxx_std_17)
    target_link_libraries(AutoWidthTest PRIVATE AutoWidthData juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)
endif()
