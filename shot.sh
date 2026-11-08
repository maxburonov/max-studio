#!/bin/bash
# usage: shot.sh <name> <shot-flags> <theme> [wait]
OUT=/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/$1.png
pgrep Xvfb >/dev/null || (Xvfb :99 -screen 0 1700x1060x24 >/dev/null 2>&1 &); sleep 1
mkdir -p /tmp/mshome
find /tmp/mshome -name session.lock -delete 2>/dev/null; DISPLAY=:99 MAXSTUDIO_WINSIZE="$WINSIZE" HOME=/tmp/mshome MAXSTUDIO_SHOT="$2" MAXSTUDIO_THEME="$3" "/home/claude/maxstudio/build/MaxStudio_artefacts/Release/Max Studio" > /tmp/run.log 2>&1 &
PID=$!
sleep ${4:-9}
DISPLAY=:99 import -window root "$OUT"
kill $PID 2>/dev/null; sleep 1; kill -9 $PID 2>/dev/null
echo "$OUT"
