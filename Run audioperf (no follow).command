#!/bin/bash
# Max Studio: the same 64-track CPU test as the Reaper study (docs/daw_study/reaper.md A13).
# The same, but the view does not scroll with the playhead (drop-cause test, 0.1.3). Runs ~25 s, then Max Studio quits by itself. The result: the lines starting with AUDIOPERF (also in Logs/perf.log).
cd "$(dirname "$0")"
AUDIOPERF_FOLLOW=0 MAXSTUDIO_SHOT=audioperf "/Applications/Max Studio.app/Contents/MacOS/Max Studio" 2>&1 | grep AUDIOPERF | tee "Logs/audioperf_nofollow.txt"
echo; echo "Natija: Logs/audioperf_nofollow.txt"; read -n 1 -s -r -p "Yopish uchun istalgan tugma..."
