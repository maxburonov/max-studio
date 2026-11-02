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
# sign inside-out: the x86-64 helper, then the app (entitlements: plugins from other developers, JIT in plugins)
HELPER="$APP/Contents/Helpers/Max Bridge.app"
[ -d "$HELPER" ] && codesign --force -s - --entitlements resources/MaxBridge.entitlements "$HELPER"
codesign --force -s - --entitlements resources/MaxStudio.entitlements "$APP"
# Max Bridge self-test (Rosetta must be installed): the result goes to build-mac/selftest.log
if true; then
    if /usr/bin/arch -x86_64 /usr/bin/true 2>/dev/null; then
        HOME="$(mktemp -d)" MAXBRIDGE_TEST_VST2="$PWD/build-mac/Max Test VST2 Gain.vst" MAXSTUDIO_SHOT=selftest \
            "$APP/Contents/MacOS/Max Studio" > build-mac/selftest.log 2>&1 &
        ST=$!; ( sleep 300; kill $ST 2>/dev/null ) & wait $ST || true
        grep -E "SELFTEST (FAIL|DONE)|Max Bridge" build-mac/selftest.log || true
    else
        echo "⚠️  Rosetta is not installed: Intel plugins can't run. Install it: softwareupdate --install-rosetta"
    fi
fi
rm -rf "/Applications/Max Studio.app"
cp -R "$APP" /Applications/
xattr -dr com.apple.quarantine "/Applications/Max Studio.app" 2>/dev/null || true
echo ""
echo "✅ Max Studio.app is in /Applications"
open "/Applications/Max Studio.app"
