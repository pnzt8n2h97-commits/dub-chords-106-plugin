cmake_minimum_required(VERSION 3.22)
project(DubChordsPlugin VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
# Windows: the C++ runtime is built into the plugin (no "Visual C++ Redistributable" needed on the user's PC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0")
add_subdirectory(JUCE)

# Mac: AU + VST3. Windows: VST3 + Standalone, with the Edge WebView2 browser linked statically (no extra DLL to ship).
if(APPLE)
    set(DUB_FORMATS AU VST3)
    set(DUB_WEBVIEW2 FALSE)
    set(DUB_MIDI_OUT TRUE)      # on-screen keys are also sent out as MIDI so the host can record them
elseif(UNIX)
    set(DUB_FORMATS VST3 Standalone)     # Linux: VST3 plugin and a standalone app; the page runs in WebKitGTK
    set(DUB_WEBVIEW2 FALSE)
    set(DUB_MIDI_OUT FALSE)
else()
    set(DUB_FORMATS VST3 Standalone)     # Windows: VST3 plugin and (19 Nov 2026) a standalone app
    set(DUB_WEBVIEW2 TRUE)
    set(DUB_MIDI_OUT FALSE)
endif()

juce_add_plugin(DubChords
    COMPANY_NAME "DubChords"
    LV2URI "urn:dubchords:dub-chords-106"
    PLUGIN_MANUFACTURER_CODE Dubc
    PLUGIN_CODE Dc06
    FORMATS ${DUB_FORMATS}
    NEEDS_WEBVIEW2 ${DUB_WEBVIEW2}
    PRODUCT_NAME "Dub Chords 106"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT ${DUB_MIDI_OUT}
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    NEEDS_WEB_BROWSER TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(DubUIData HEADER_NAME DubUIData.h NAMESPACE DubUIData SOURCES UI/index.html)
file(GLOB DUB_SAMPLE_FILES ${CMAKE_CURRENT_SOURCE_DIR}/Resources/drum-samples/*.mp3)
juce_add_binary_data(DubSamples HEADER_NAME DubSamples.h NAMESPACE DubSamples SOURCES ${DUB_SAMPLE_FILES})   # CC0 cymbals + hats (DrumVoice.h)

target_sources(DubChords PRIVATE
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/Params.cpp Source/Params.h
    Source/DubVoice.cpp Source/DubVoice.h
    Source/DubSynth.cpp Source/DubSynth.h Source/DubSeq.cpp
    Source/HostLooper.h Source/LoopStretch.h Source/DubDrums.h Source/DrumVoice.h Source/WebAudioDsp.h Source/DubOsc.h Source/JunoLadder.h Source/DubEnvelopes.h Source/GlobalMod.h
    Source/JunoChorus.h Source/DubFlanger.h Source/DubDelay.h Source/IrReverb.h Source/MasterBus.h)
target_compile_definitions(DubChords PUBLIC
    JUCE_WEB_BROWSER=1 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_VST3_CAN_REPLACE_VST2=0
    $<$<PLATFORM_ID:Windows>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>)
target_link_libraries(DubChords PRIVATE
    DubUIData
    DubSamples
    juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# offline check of the drum voice against the web app (test/dvtest; not part of the plugin)
juce_add_console_app(DrumVoiceTest PRODUCT_NAME "DrumVoiceTest")
target_sources(DrumVoiceTest PRIVATE test/dvtest/main.cpp)
target_compile_definitions(DrumVoiceTest PRIVATE JUCE_USE_MP3AUDIOFORMAT=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(DrumVoiceTest PRIVATE DubSamples juce::juce_audio_formats juce::juce_gui_basics juce::juce_recommended_config_flags)

# offline host test: loads the INSTALLED AU and renders checks (test/hosttest; not part of the plugin)
juce_add_console_app(HostTest PRODUCT_NAME "HostTest")
target_sources(HostTest PRIVATE test/hosttest/main.cpp)
target_compile_definitions(HostTest PRIVATE JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(HostTest PRIVATE "-framework CoreAudioKit" juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)

# OpenPlugin: opens any AU / VST3 in a window with sound + MIDI keyboards, to see a build without a DAW (test/openplugin; not part of the plugin)
juce_add_gui_app(OpenPlugin PRODUCT_NAME "OpenPlugin")
target_sources(OpenPlugin PRIVATE test/openplugin/main.cpp)
target_compile_definitions(OpenPlugin PRIVATE JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(OpenPlugin PRIVATE "-framework CoreAudioKit" juce::juce_audio_utils juce::juce_recommended_config_flags)

juce_add_console_app(LooperTest PRODUCT_NAME "LooperTest")
target_sources(LooperTest PRIVATE test/loopertest/main.cpp)
target_compile_definitions(LooperTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(LooperTest PRIVATE juce::juce_core juce::juce_dsp juce::juce_recommended_config_flags)

# Windows: load the built VST3 like a DAW, check the sound + state, open the editor for a screenshot (test/wintest; CI only)
if(WIN32 OR DUB_WINTEST)      # DUB_WINTEST=ON builds it on a Mac too, to reproduce a CI failure
    juce_add_console_app(WinTest PRODUCT_NAME "WinTest")
    target_sources(WinTest PRIVATE test/wintest/main.cpp)
    target_compile_definitions(WinTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(WinTest PRIVATE juce::juce_audio_processors juce::juce_gui_extra juce::juce_recommended_config_flags)
endif()

# JunoFit: finds the Juno-view settings closest to each built-in preset by rendering with the plugin's engine (tools/junofit; not part of the plugin).
# Build with -DDUB_JUNOFIT=ON, then: JunoFit <export.json> <out.json> [shard shards]
if(DUB_JUNOFIT)
    juce_add_console_app(JunoFit PRODUCT_NAME "JunoFit")
    target_sources(JunoFit PRIVATE tools/junofit/main.cpp)
    target_compile_definitions(JunoFit PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(JunoFit PRIVATE DubChords DubSamples juce::juce_dsp juce::juce_recommended_config_flags)
endif()
