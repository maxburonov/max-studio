#!/bin/bash
# Max Studio: the built-in self-test (every feature checks itself: SELFTEST PASS / SELFTEST FAIL lines).
# Close Max Studio first. It opens by itself, runs the checks (a minute or two), then quits by itself.
# The result: Logs/selftest.txt (the full list) - the FAIL lines are shown at the end.
cd "$(dirname "$0")"
mkdir -p Logs
rm -f Logs/selftest.txt 2>/dev/null
# the Max Bridge VST2 test plug-in (made by the build, Intel only - Rosetta must be installed)
VST2="$PWD/build-mac/Max Test VST2 Gain.vst"
MAXBRIDGE_TEST_VST2="$VST2" MAXSTUDIO_SELFTEST_LOG="$PWD/Logs/selftest.txt" MAXSTUDIO_SHOT=selftest "/Applications/Max Studio.app/Contents/MacOS/Max Studio" > /dev/null 2>&1
echo; echo "Tayyor. To'liq natija: Logs/selftest.txt"; echo
grep -c "SELFTEST PASS" Logs/selftest.txt | sed 's/^/PASS: /'
grep -c "SELFTEST FAIL" Logs/selftest.txt | sed 's/^/FAIL: /'
grep "SELFTEST FAIL" Logs/selftest.txt
grep "SELFTEST DONE" Logs/selftest.txt
echo; read -n 1 -s -r -p "Yopish uchun istalgan tugma..."
