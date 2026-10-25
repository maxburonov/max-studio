#!/bin/bash
# Max Studio — macOS build (Apple Silicon)
set -e
cd "$(dirname "$0")"
# cmake / ninja: Homebrew, Xcode or the user's Python packages
for d in /opt/homebrew/bin /usr/local/bin "$HOME"/Library/Python/*/bin; do [ -d "$d" ] && PATH="$d:$PATH"; done
export PATH
if ! command -v cmake >/dev/null || ! command -v ninja >/dev/null; then
    python3 -m pip install --user --quiet cmake ninja
    for d in "$HOME"/Library/Python/*/bin; do [ -d "$d" ] && PATH="$d:$PATH"; done
    export PATH
fi
cmake -S . -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-mac --config Release
APP="build-mac/MaxStudio_artefacts/Release/Max Studio.app"
codesign --force --deep -s - "$APP"
rm -rf "/Applications/Max Studio.app"
cp -R "$APP" /Applications/
xattr -dr com.apple.quarantine "/Applications/Max Studio.app" 2>/dev/null || true
echo ""
echo "✅ Max Studio.app is in /Applications"
open "/Applications/Max Studio.app"
