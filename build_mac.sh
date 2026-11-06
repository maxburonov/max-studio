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
# the project document icon (Finder shows .maxs files with it until a Quick Look picture exists)
ICONSET="build-mac/ProjectIcon.iconset"; rm -rf "$ICONSET"; mkdir -p "$ICONSET"
for sz in 16 32 128 256 512; do
    sips -z $sz $sz resources/ProjectIcon.png --out "$ICONSET/icon_${sz}x${sz}.png" >/dev/null
    sips -z $((sz*2)) $((sz*2)) resources/ProjectIcon.png --out "$ICONSET/icon_${sz}x${sz}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/ProjectIcon.icns"
# Quick Look extensions (Space on a project in Finder plays it; thumbnails show the arrangement)
mkdir -p "$APP/Contents/PlugIns"
for QL in Preview Thumbnail; do
    SRC="build-mac/MaxQL$QL.appex"
    [ -d "$SRC" ] || SRC="$(find build-mac -maxdepth 3 -name "MaxQL$QL.appex" -type d | head -1)"
    if [ -d "$SRC" ]; then
        rm -rf "$APP/Contents/PlugIns/MaxQL$QL.appex"
        cp -R "$SRC" "$APP/Contents/PlugIns/"
        codesign --force -s - --entitlements resources/QuickLook.entitlements "$APP/Contents/PlugIns/MaxQL$QL.appex"
    fi
done
# sign inside-out: the x86-64 helper, then the app (entitlements: plugins from other developers, JIT in plugins)
HELPER="$APP/Contents/Helpers/Max Bridge.app"
[ -d "$HELPER" ] && codesign --force -s - --entitlements resources/MaxBridge.entitlements "$HELPER"
for L in "$APP/Contents/Frameworks/"*.dylib; do [ -f "$L" ] && codesign --force -s - "$L"; done   # ONNX Runtime
codesign --force -s - --entitlements resources/MaxStudio.entitlements "$APP"
# Max Bridge self-test (Rosetta must be installed): the result goes to build-mac/selftest.log
if true; then
    if /usr/bin/arch -x86_64 /usr/bin/true 2>/dev/null; then
        HOME="$(mktemp -d)" MAXBRIDGE_TEST_VST2="$PWD/build-mac/Max Test VST2 Gain.vst" MAXSTUDIO_SHOT=selftest \
            "$APP/Contents/MacOS/Max Studio" > build-mac/selftest.log 2>&1 &
        ST=$!; ( sleep 300; kill $ST 2>/dev/null; sleep 5; kill -9 $ST 2>/dev/null; echo "SELFTEST FAIL  hung (stopped after 300 s)" >> build-mac/selftest.log ) & KILLER=$!
        wait $ST || true; kill $KILLER 2>/dev/null || true
        grep -E "SELFTEST (FAIL|DONE)|Max Bridge" build-mac/selftest.log || true
    else
        echo "⚠️  Rosetta is not installed: Intel plugins can't run. Install it: softwareupdate --install-rosetta"
    fi
fi
# a zip to take to another Mac: "Max Studio <version>.zip" next to this script (the app + how to open it)
VER="$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$APP/Contents/Info.plist" 2>/dev/null || echo 0.1)"
PKG="build-mac/package/Max Studio $VER"; rm -rf "build-mac/package"; mkdir -p "$PKG"
ditto "$APP" "$PKG/Max Studio.app"
cat > "$PKG/O'rnatish (Install).txt" <<TXT
Max Studio $VER  (Apple Silicon Mac, macOS 12 or newer)

1. "Max Studio.app" ni Applications papkasiga torting.
2. Birinchi marta: ilovani o'ng tugma bilan bosing -> Open -> Open.
   (Ilova Apple'da notarizatsiya qilinmagan. "Open" bo'lmasa: System Settings -> Privacy & Security -> "Open Anyway".)
   Yoki Terminal'da:  xattr -dr com.apple.quarantine "/Applications/Max Studio.app"
3. Intel pluginlari uchun Rosetta kerak:  softwareupdate --install-rosetta

1. Drag "Max Studio.app" to Applications.
2. First launch: right-click the app -> Open -> Open (it is not notarized).
3. Intel-only plugins need Rosetta:  softwareupdate --install-rosetta
TXT
rm -f "Max Studio $VER.zip"
ditto -c -k --sequesterRsrc --keepParent "$PKG" "Max Studio $VER.zip"
echo "📦 Max Studio $VER.zip ($(du -h "Max Studio $VER.zip" | cut -f1))"
rm -rf "/Applications/Max Studio.app"
cp -R "$APP" /Applications/
xattr -dr com.apple.quarantine "/Applications/Max Studio.app" 2>/dev/null || true
# register the file type and the Quick Look extensions with macOS
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "/Applications/Max Studio.app" 2>/dev/null || true
for QL in Preview Thumbnail; do pluginkit -a "/Applications/Max Studio.app/Contents/PlugIns/MaxQL$QL.appex" 2>/dev/null || true; done
qlmanage -r >/dev/null 2>&1 || true; qlmanage -r cache >/dev/null 2>&1 || true
echo ""
echo "✅ Max Studio.app is in /Applications"
open "/Applications/Max Studio.app"
