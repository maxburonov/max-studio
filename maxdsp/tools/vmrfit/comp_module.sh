#!/bin/bash
# default fit + per-setting batch for one VMR compressor module; results in fit/<module>_default.txt, fit/<module>_batch.txt
# usage: comp_module.sh <module> "<start params>" <default iters> <batch iters>
M="$1"; S="$2"; ID="$3"; IB="$4"; T="$(cd "$(dirname "$0")" && pwd)"; F="$T/fit"; m=$(echo "$M" | tr 'A-Z-' 'a-z_')
cd "$T/../compfit"
LABP="/mnt/user-data/uploads/Plugin Lab/" python3 compopt.py "Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/$M/default" 1 "$ID" "$S" > "$F/${m}_default.txt" 2>&1
B=$(grep "^best" "$F/${m}_default.txt" | tail -1 | cut -d' ' -f2)
rm -f "$F/${m}_batch.txt"; "$T/comp_batch.sh" "$M" "$B" "$IB" "$F/${m}_batch.txt"
