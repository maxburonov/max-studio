#!/bin/bash
# Max Studio: the 64-track CPU test (docs/daw_study/reaper.md A13), four runs one after another (about 2 minutes):
# audio threads 4 and 10, the audio workgroup on and off. Nothing is saved; the app quits by itself after each run.
cd "$(dirname "$0")"
APP="/Applications/Max Studio.app/Contents/MacOS/Max Studio"
if pgrep -x "Max Studio" >/dev/null; then echo "Avval Max Studio'ni yoping (Cmd+Q), keyin qayta ishga tushiring."; read -n 1 -s -r; exit 1; fi
: > "Logs/audioperf_matrix.txt"
for wg in 1 0; do for cpus in 4 10; do
  echo "== threads $cpus, workgroup $wg" | tee -a "Logs/audioperf_matrix.txt"
  AUDIOPERF_CPUS=$cpus AUDIOPERF_WORKGROUP=$wg MAXSTUDIO_SHOT=audioperf "$APP" 2>&1 | grep AUDIOPERF | tee -a "Logs/audioperf_matrix.txt"
done; done
echo; echo "Natija: Logs/audioperf_matrix.txt"; read -n 1 -s -r -p "Yopish uchun istalgan tugma..."
