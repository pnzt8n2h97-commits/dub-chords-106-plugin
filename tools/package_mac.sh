#!/bin/zsh
# Packs the built Mac AU and VST3 into the two beta zips, each with READ ME.txt (tools/MAC-READ-ME.txt).
# Usage: tools/package_mac.sh <output folder>   (build first: cmake --build build-uni --config Release --target DubChords_AU DubChords_VST3)
set -e
cd "${0:A:h}/.."
out=${1:?usage: tools/package_mac.sh <output folder>}; mkdir -p "$out"
B=build-uni/DubChords_artefacts/Release
for kind in AU:"Dub Chords 106.component" VST3:"Dub Chords 106.vst3"; do
  fmt=${kind%%:*} bundle=${kind#*:} tmp=$(mktemp -d)
  ditto "$B/$fmt/$bundle" "$tmp/$bundle"
  cp tools/MAC-READ-ME.txt "$tmp/READ ME.txt"
  rm -f "$out/DubChords106-Mac-$fmt.zip"
  (cd "$tmp" && ditto -c -k --sequesterRsrc . "${out:A}/DubChords106-Mac-$fmt.zip")
  rm -rf "$tmp"
  echo "wrote $out/DubChords106-Mac-$fmt.zip"
done
