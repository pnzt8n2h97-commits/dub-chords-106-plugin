cmake_minimum_required(VERSION 3.22)
project(DubChordsPlugin VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0")
add_subdirectory(JUCE)

juce_add_plugin(DubChords
    COMPANY_NAME "DubChords"
    PLUGIN_MANUFACTURER_CODE Dubc
    PLUGIN_CODE Dc06
    FORMATS AU VST3
    PRODUCT_NAME "Dub Chords 106"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    NEEDS_WEB_BROWSER TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(DubUIData HEADER_NAME DubUIData.h NAMESPACE DubUIData SOURCES UI/index.html)

target_sources(DubChords PRIVATE
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/Params.cpp Source/Params.h
    Source/DubVoice.cpp Source/DubVoice.h
    Source/DubSynth.cpp Source/DubSynth.h Source/DubSeq.cpp
    Source/HostLooper.h Source/WebAudioDsp.h Source/DubOsc.h Source/JunoLadder.h Source/DubEnvelopes.h Source/GlobalMod.h
    Source/JunoChorus.h Source/DubFlanger.h Source/DubDelay.h Source/IrReverb.h Source/MasterBus.h)
target_compile_definitions(DubChords PUBLIC
    JUCE_WEB_BROWSER=1 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(DubChords PRIVATE
    DubUIData
    juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
