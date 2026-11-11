#!/bin/bash
# default fit + every setting (each started from the default fit with its own control value put in: gate_seed.py) of one VMR gate module (GateModel), each from the default fit
# usage: gate_module.sh <module> <default iters> <batch iters>   -> ../vmrfit/fit/<module>_default.txt, _batch.txt
M="$1"; ID="$2"; IB="$3"; T="$(cd "$(dirname "$0")" && pwd)"; F="${FITDIR:-$T/../vmrfit/fit}"; m=$(echo "$M" | tr 'A-Z-' 'a-z_'); cd "$T"
export LABP="/mnt/user-data/uploads/Plugin Lab/"; R="Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/$M"
grep -q "^best" "$F/${m}_default.txt" 2>/dev/null || python3 gateopt.py "$R/default" 1 "$ID" > "$F/${m}_default.txt" 2>&1   # a finished default fit is kept
B=$(grep "^best" "$F/${m}_default.txt" | tail -1 | cut -d' ' -f2); [ -n "$B" ] || { echo "default fit failed" >&2; exit 1; }; rm -f "$F/${m}_batch.txt"
for d in "$LABP$R"/*/; do s=$(basename "$d"); [ "$s" = default ] && continue
  S=$(python3 gate_seed.py "$B" "$s"); r=$(python3 gateopt.py "$R/$s" 1 "$IB" "$S" 2>&1 | grep -E "^best|residual|rms error" | tr '\n' ' '); echo "$s | $r" >> "$F/${m}_batch.txt"; done
echo DONE >> "$F/${m}_batch.txt"
