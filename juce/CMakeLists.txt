# Faust Ceezy as an AU / VST3 / standalone instrument.
# The voice and the output stage are the C++ of faust-rs (make juce-export
# writes them to generated/juce, with CeezyData.h, the parameters and tones);
# the polyphony is Source/CeezyEngine.h, the panel Source/CeezyProcessor.cpp,
# the editor Source/CeezyEditor.cpp.
cmake_minimum_required(VERSION 3.22)
project(Ceezy VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

set(JUCE_DIR "" CACHE PATH "JUCE 8 checkout; downloaded when empty")
set(CEEZY_EXPORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../generated/juce"
    CACHE PATH "make juce-export output: CeezyVoice.h, CeezyEffect.h, CeezyData.h")
option(CEEZY_INSTALL_PLUGINS "Copy the AU and VST3 into ~/Library/Audio/Plug-Ins after each build" OFF)

foreach(header CeezyVoice.h CeezyEffect.h CeezyData.h)
    if(NOT EXISTS "${CEEZY_EXPORT_DIR}/${header}")
        message(FATAL_ERROR "No ${header} in ${CEEZY_EXPORT_DIR}: run make juce-export first.")
    endif()
endforeach()

if(JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                         GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(Ceezy
    PRODUCT_NAME "Faust Ceezy"
    COMPANY_NAME "GRAME"
    BUNDLE_ID com.grame.faustceezy
    PLUGIN_MANUFACTURER_CODE Grme
    PLUGIN_CODE Fcz1
    FORMATS AU VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD ${CEEZY_INSTALL_PLUGINS})

# Only CeezyProcessor.cpp includes the generated DSP.
set(CEEZY_SOURCES Source/CeezyProcessor.cpp Source/CeezyEditor.cpp)
set(CEEZY_INCLUDES Source "${CEEZY_EXPORT_DIR}")
set(CEEZY_DEFINITIONS FAUSTFLOAT=float JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

target_sources(Ceezy PRIVATE ${CEEZY_SOURCES})
target_include_directories(Ceezy PRIVATE ${CEEZY_INCLUDES})
target_compile_definitions(Ceezy PUBLIC ${CEEZY_DEFINITIONS})

# The generated classes have unused parameters and locals.
set_source_files_properties(Source/CeezyProcessor.cpp PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-parameter;-Wno-unused-variable;-Wno-shadow")

target_link_libraries(Ceezy
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags)

# Offscreen check (make juce-snapshot): renders the 32 tones through the
# plugin, checks programs, voices, solo, Tone Mix, the panel and the state,
# and renders the editor to PNG. Not part of the default build.
juce_add_console_app(CeezySnapshot PRODUCT_NAME "CeezySnapshot")
set_target_properties(CeezySnapshot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(CeezySnapshot PRIVATE ${CEEZY_SOURCES} tools/Snapshot.cpp)
target_include_directories(CeezySnapshot PRIVATE ${CEEZY_INCLUDES})
target_compile_definitions(CeezySnapshot PRIVATE
    ${CEEZY_DEFINITIONS}
    JUCE_MODAL_LOOPS_PERMITTED=1 # runDispatchLoopUntil lets timers and async calls run
    JucePlugin_Name="Faust Ceezy" JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0)
target_link_libraries(CeezySnapshot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
