cmake_minimum_required(VERSION 3.22)
project(DubChordsPlugin VERSION 0.6.13)
set(CMAKE_CXX_STANDARD 17)
# Windows: the C++ runtime is built into the plugin (no "Visual C++ Redistributable" needed on the user's PC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0")
else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0")
endif()
if(APPLE)
    # Dub Chords only plays sound: JUCE's start-up check opens iOS audio in play-AND-record mode, which asks for the
    # microphone (and hangs the Simulator). This one-line patch makes that check play-only. Skipped if already applied.
    # juce-ios-webupload: choosing a file for the page (Import > CHOOSE FILE) deadlocked inside the Files picker and iOS killed the app (11 Dec).
    # juce-open-file: a double-clicked .dub reaches the app (24 Dec; Windows and Linux get it on the command line, no patch).
    set(DUB_PATCHES juce-open-file)
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        list(APPEND DUB_PATCHES juce-ios-playback-only juce-ios-webupload)
    endif()
    foreach(DUB_PATCH ${DUB_PATCHES})
        execute_process(COMMAND git apply --reverse --check ${CMAKE_CURRENT_SOURCE_DIR}/patches/${DUB_PATCH}.patch
                        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/JUCE RESULT_VARIABLE DUB_JUCE_PATCHED OUTPUT_QUIET ERROR_QUIET)
        if(NOT DUB_JUCE_PATCHED EQUAL 0)
            execute_process(COMMAND git apply ${CMAKE_CURRENT_SOURCE_DIR}/patches/${DUB_PATCH}.patch
                            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/JUCE COMMAND_ERROR_IS_FATAL ANY)
        endif()
    endforeach()
endif()
# Shipped builds must not carry this Mac's folder paths (they name the user): map the source folder to "."
if(NOT MSVC)
    add_compile_options("-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=." "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=build")
endif()
add_subdirectory(JUCE)

# .dub = our song file (JSON inside), shown with our logo. It is declared as plain data: as public.json Finder's icon view draws a page of its text instead of the logo (25 Dec)
set(DUB_ICON "Icon.icns")
if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(DUB_ICON "DubFile.icns")      # rounded corners (owner 25 Dec); copied into the bundles below
endif()
# the app is offered for older .json files too, but never becomes their default
set(DUB_TYPES "<key>UTExportedTypeDeclarations</key><array><dict><key>UTTypeIdentifier</key><string>com.dubchords.dub</string><key>UTTypeDescription</key><string>Dub Chords song</string><key>UTTypeIconFile</key><string>${DUB_ICON}</string><key>UTTypeConformsTo</key><array><string>public.data</string></array><key>UTTypeTagSpecification</key><dict><key>public.filename-extension</key><array><string>dub</string></array></dict></dict></array><key>CFBundleDocumentTypes</key><array><dict><key>CFBundleTypeName</key><string>Dub Chords song</string><key>CFBundleTypeRole</key><string>Editor</string><key>LSHandlerRank</key><string>Owner</string><key>CFBundleTypeIconFile</key><string>${DUB_ICON}</string><key>LSItemContentTypes</key><array><string>com.dubchords.dub</string></array></dict><dict><key>CFBundleTypeName</key><string>Dub Chords song (older)</string><key>CFBundleTypeRole</key><string>Viewer</string><key>LSHandlerRank</key><string>Alternate</string><key>LSItemContentTypes</key><array><string>public.json</string></array></dict></array>")

# Mac: AU + VST3. Windows: VST3 + Standalone, with the Edge WebView2 browser linked statically (no extra DLL to ship).
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(DUB_FORMATS AUv3 Standalone)  # iPhone / iPad: an app, plus an AUv3 plugin for GarageBand, AUM, Cubasis...
    set(DUB_PLIST "<plist><dict><key>CFBundleDisplayName</key><string>Dub 106</string><key>ITSAppUsesNonExemptEncryption</key><false/><key>LSSupportsOpeningDocumentsInPlace</key><false/>${DUB_TYPES}</dict></plist>")  # home-screen name; the full name is cut off there
    set(DUB_WEBVIEW2 FALSE)
    set(DUB_MIDI_OUT FALSE)
elseif(APPLE)
    set(DUB_FORMATS AU VST3 Standalone)   # owner 11 Dec: the Mac app is the C++ standalone too (same engine as the plugin), not Electron
    set(DUB_PLIST "<plist><dict>${DUB_TYPES}</dict></plist>")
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
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon-1024.png"   # drawn by tools/make_icon.swift (same look as the web icon)
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT ${DUB_MIDI_OUT}
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    NEEDS_WEB_BROWSER TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    BUNDLE_ID "com.dubchords.dubchords106"
    PLIST_TO_MERGE "${DUB_PLIST}"
    IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight   # the page's Simple view is upright; sideways = bigger keys
    IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait UIInterfaceOrientationPortraitUpsideDown UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    REQUIRES_FULL_SCREEN TRUE
    BACKGROUND_AUDIO_ENABLED TRUE
    BLUETOOTH_PERMISSION_ENABLED TRUE
    BLUETOOTH_PERMISSION_TEXT "Dub Chords uses Bluetooth to connect MIDI keyboards."
    FILE_SHARING_ENABLED TRUE
    DOCUMENT_BROWSER_ENABLED TRUE)
if(DUB_ICON STREQUAL "DubFile.icns")
    foreach(DUB_FORMAT ${DUB_FORMATS})
        add_custom_command(TARGET DubChords_${DUB_FORMAT} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/DubFile.icns" "$<TARGET_BUNDLE_CONTENT_DIR:DubChords_${DUB_FORMAT}>/Resources/DubFile.icns")
    endforeach()
endif()

# The page ships without its developer notes (comments): tools/strip_notes.mjs, syntax-checked; a failure stops the build.
find_program(DUB_NODE node REQUIRED)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ui/index.html
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/ui
    COMMAND ${DUB_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/strip_notes.mjs ${CMAKE_CURRENT_SOURCE_DIR}/UI/index.html ${CMAKE_CURRENT_BINARY_DIR}/ui/index.html
    DEPENDS UI/index.html tools/strip_notes.mjs VERBATIM)
juce_add_binary_data(DubUIData HEADER_NAME DubUIData.h NAMESPACE DubUIData SOURCES ${CMAKE_CURRENT_BINARY_DIR}/ui/index.html)
file(GLOB DUB_SAMPLE_FILES ${CMAKE_CURRENT_SOURCE_DIR}/Resources/drum-samples/*.mp3)
juce_add_binary_data(DubSamples HEADER_NAME DubSamples.h NAMESPACE DubSamples SOURCES ${DUB_SAMPLE_FILES})   # CC0 cymbals + hats (DrumVoice.h)

target_sources(DubChords PRIVATE
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/Params.cpp Source/Params.h
    Source/DubVoice.cpp Source/DubVoice.h
    Source/DubSynth.cpp Source/DubSynth.h Source/DubSeq.cpp
    Source/HostLooper.h Source/LoopStretch.h Source/DubDrums.h Source/DrumVoice.h Source/WebAudioDsp.h Source/DubOsc.h Source/JunoLadder.h Source/DubEnvelopes.h Source/GlobalMod.h
    Source/JunoChorus.h Source/DubFlanger.h Source/DubDelay.h Source/IrReverb.h Source/MasterBus.h)
if(APPLE)
    target_sources(DubChords PRIVATE Source/CloudSync.mm Source/CloudSync.h)      # iCloud Drive (24 Dec)
endif()
target_compile_definitions(DubChords PUBLIC
    JUCE_WEB_BROWSER=1 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_VST3_CAN_REPLACE_VST2=0
    $<$<PLATFORM_ID:Windows>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
    # Linux needs curl for https (the update check), loaded at run time so a system without it still starts
    $<IF:$<PLATFORM_ID:Linux>,JUCE_USE_CURL=1,JUCE_USE_CURL=0> $<$<PLATFORM_ID:Linux>:JUCE_LOAD_CURL_SYMBOLS_LAZILY=1>)
target_link_libraries(DubChords PRIVATE
    DubUIData
    DubSamples
    juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")      # HAPTIC button: a tap on every beat (iPhone)
    target_sources(DubChords PRIVATE Source/Haptics.mm Source/Haptics.h Source/HapticBeat.h)
    target_link_libraries(DubChords PUBLIC "-framework UIKit")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")      # tips through Apple in-app purchase (Source/TipJar.h; the app only, an AUv3 cannot buy)
    target_link_libraries(DubChords PRIVATE juce::juce_product_unlocking PUBLIC "-framework StoreKit")   # PUBLIC: the app and the AUv3 targets link it too
    target_compile_definitions(DubChords PUBLIC JUCE_IN_APP_PURCHASES=1 JUCE_CONTENT_SHARING=1)      # CONTENT_SHARING: SHARE opens the share sheet
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    return()   # the test tools below are Mac/Windows/Linux only
endif()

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

juce_add_console_app(PhraseTest PRODUCT_NAME "PhraseTest")
target_sources(PhraseTest PRIVATE test/phrasetest/main.cpp test/phrasetest/plugin.cpp)
target_compile_definitions(PhraseTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(PhraseTest PRIVATE DubChords DubSamples juce::juce_dsp juce::juce_recommended_config_flags)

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
