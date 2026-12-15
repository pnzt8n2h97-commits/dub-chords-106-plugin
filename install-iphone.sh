#!/bin/bash
# Build the app (Release) for the cabled iPhone and install it. Local only: nothing is published or pushed.
set -e
cd "$HOME/local-work/app-update/build-ios"
touch ../Source/PluginEditor.h ../Source/HostLooper.h
xcodebuild -project DubChordsPlugin.xcodeproj -target DubChords_Standalone -configuration Release -sdk iphoneos -allowProvisioningUpdates build 2>&1 | grep -E "error:|BUILD (SUCCEEDED|FAILED)" | tail -5
APP=$(ls -d DubChords_artefacts/Release/Standalone/*.app | head -1)
xcrun devicectl device install app --device 58D605AA-6DA8-5A81-A25E-9B49B9661C95 "$APP" 2>&1 | grep -i "installed\|error" | head -3
echo "DONE: unlock the iPhone and open Dub Chords 106"
