#!/bin/bash
# Clang syntax check of the app (src/Main.cpp and every header it includes) on a Linux cloud session.
# First run sets the build folder up (packages, cmake configure, JuceHeader); later runs take ~20 s.
# usage: tools/syntax_check.sh     -> prints the error / warning counts and the errors; exit 0 = clean
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B=/home/claude/msbuild
if [ ! -f "$B/syntax.sh" ]; then
    dpkg -s libasound2-dev libxrandr-dev >/dev/null 2>&1 || {
        apt-get update -qq
        DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libasound2-dev libfontconfig1-dev libfreetype-dev libx11-dev \
            libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxcomposite-dev libgl1-mesa-dev libcurl4-openssl-dev pkg-config
    }
    mkdir -p /home/claude/xstub
    cmake -S "$ROOT" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null
    J="$B/build_juce/tools/extras/Build/juceaide/juceaide_artefacts/Custom/juceaide"
    (cd "$ROOT" && "$J" binarydata MaxStudioData MaxStudioData.h "$B/juce_binarydata_MaxStudioData/JuceLibraryCode" \
        "$B/juce_binarydata_MaxStudioData/JuceLibraryCode/input_file_list")
    (cd "$B" && "$J" header MaxStudio_artefacts/JuceLibraryCode/Release/Defs.txt MaxStudio_artefacts/JuceLibraryCode/JuceHeader.h)
    python3 - "$B" <<'P'
import json, shlex, sys
b = sys.argv[1]
e = [c for c in json.load(open(b + '/compile_commands.json')) if c['file'].endswith('src/Main.cpp')][0]
a = shlex.split(e['command']); i = a.index('-o'); del a[i:i + 2]
a += ['-fsyntax-only', '-ferror-limit=50']
open(b + '/syntax.sh', 'w').write('#!/bin/bash\ncd ' + shlex.quote(e['directory']) + ' && ' + ' '.join(shlex.quote(x) for x in a) + '\n')
P
    chmod +x "$B/syntax.sh"
fi
set +e
"$B/syntax.sh" > "$B/syntax.log" 2>&1; RC=$?
echo "errors: $(grep -c 'error:' "$B/syntax.log")  warnings: $(grep -c 'warning:' "$B/syntax.log")  (log: $B/syntax.log)"
grep -A3 'error:' "$B/syntax.log" | head -60
exit $RC
