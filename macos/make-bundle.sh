#!/bin/bash
# Makes the zipped macOS app.
# Usage: make-bundle.sh <dolphin-relay binary> <Sys folder> <version> <output folder>
set -e
here=$(cd "$(dirname "$0")" && pwd)
binary=$1 sys=$2 version=$3 out=$4
dolphin=$(tr -d '[:space:]' < "$here/../DOLPHIN_TAG")
qt=$(brew --prefix qt@6)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

app="$stage/Dolphin-Relay.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$out"
cp "$binary" "$app/Contents/MacOS/dolphin-relay"
cp -r "$sys" "$app/Contents/Resources/Sys"
cp "$here/../LICENSE" "$app/Contents/Resources/LICENSE.txt"
cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key>
  <string>dolphin-relay</string>
  <key>CFBundleIdentifier</key>
  <string>org.dolphin-emu.dolphin-relay</string>
  <key>CFBundleName</key>
  <string>Dolphin-Relay</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>${version}</string>
  <key>NSHighResolutionCapable</key>
  <true/>
</dict>
</plist>
EOF
"$qt/bin/macdeployqt" "$app" -always-overwrite
codesign --force --deep --sign - "$app"
ditto -c -k --sequesterRsrc --keepParent "$app" \
  "$out/Dolphin-Relay-${version}-dolphin-${dolphin}-macOS-arm64.zip"
