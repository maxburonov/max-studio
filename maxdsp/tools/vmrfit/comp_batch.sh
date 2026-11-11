#!/bin/bash
# fit maxdsp::CompModel to every measured setting of one VMR compressor module, each started from the module's default fit
# usage: comp_batch.sh <module> "<start params>" <iters> <out.txt>
M="$1"; START="$2"; IT="$3"; OUT="$4"
cd "$(dirname "$0")/../compfit"
export LABP="/mnt/user-data/uploads/Plugin Lab/"
for d in "$LABP/Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/$M"/*/; do
  s=$(basename "$d"); [ "$s" = default ] && continue
  [ -f "$d/voice.wav" ] || continue
  grep -q "^$s |" "$OUT" 2>/dev/null && continue   # fitted already: a rerun only adds the missing settings
  r=$(python3 compopt.py "Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/$M/$s" 1 "$IT" "$START" 2>&1 | grep -E "^best|residual|rms error" | tr '\n' ' ')
  echo "$s | $r" >> "$OUT"
done
echo DONE >> "$OUT"
