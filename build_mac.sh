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
# Quick Look taken out (2026-11-11): an app built before still had the two extensions inside - removed with it
rm -rf "$APP/Contents/PlugIns/MaxQLPreview.appex" "$APP/Contents/PlugIns/MaxQLThumbnail.appex"
rmdir "$APP/Contents/PlugIns" 2>/dev/null || true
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
# third-party licences travel with every copy (docs/THIRD_PARTY.md has the list; TODO 345). Beside the app, not inside
# it: a file added to the bundle after the build would break its code signature.
LIC="$PKG/Licences"; mkdir -p "$LIC"
cp docs/THIRD_PARTY.md "$LIC/THIRD_PARTY.md"
for f in docs/LICENSE_basic_pitch_Apache-2.0.txt docs/NOTICE_basic_pitch.txt src/pocketfft_LICENSE.md \
         third_party/nlohmann/LICENSE.MIT third_party/lame-4.0/COPYING \
         tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch/LICENSE.txt \
         ara_sdk/NOTICE.txt \
         tracktion_engine/LICENSE.md tracktion_engine/modules/juce/LICENSE.md \
         tracktion_engine/modules/3rd_party/choc/LICENSE.md tracktion_engine/modules/3rd_party/crill/LICENSE.txt \
         third_party/onnxruntime/*/LICENSE third_party/onnxruntime/*/ThirdPartyNotices.txt \
         tracktion_engine/modules/juce/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt; do
    if [ -f "$f" ]; then cp "$f" "$LIC/$(basename "$(dirname "$f")")_$(basename "$f")"; else echo "⚠️  licence file missing: $f"; fi
done
cat > "$PKG/O'rnatish (Install).txt" <<TXT
Max Studio $VER  (Apple Silicon Mac, macOS 13 or newer)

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
# the Quick Look extensions of an older install: unregistered before it goes (Quick Look taken out 2026-11-11)
for QL in Preview Thumbnail; do pluginkit -r "/Applications/Max Studio.app/Contents/PlugIns/MaxQL$QL.appex" 2>/dev/null || true; done
rm -rf "/Applications/Max Studio.app"
cp -R "$APP" /Applications/
xattr -dr com.apple.quarantine "/Applications/Max Studio.app" 2>/dev/null || true
# register the file type with macOS; Quick Look forgets the old previews and thumbnails
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "/Applications/Max Studio.app" 2>/dev/null || true
qlmanage -r >/dev/null 2>&1 || true; qlmanage -r cache >/dev/null 2>&1 || true
echo ""
echo "✅ Max Studio.app is in /Applications"
open "/Applications/Max Studio.app"
