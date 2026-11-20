#!/bin/bash
# The engine yardstick (docs/engine/PLAN.md part 0): every test project rendered by Tracktion Engine (the reference)
# and by Max Engine, then null-tested - the residual in dB under the reference.
#   tests/engine/run.sh <maxengine_tool> [<max_yardstick>]
# Without the yardstick binary the reference renders already in out/ are used (they do not change unless a case does).
# Exit code 1 when a case is less than NEED dB under the reference (default 100).
cd "$(dirname "$0")"
TOOL="$1"; YARD="$2"; NEED="${NEED:-100}"
[ -x "$TOOL" ] || { echo "usage: run.sh <maxengine_tool> [<max_yardstick>]"; exit 2; }
mkdir -p sources out
[ -f sources/drums.wav ] || "$TOOL" gen sources
python3 make_cases.py >/dev/null
if [ -n "$YARD" ]; then "$YARD" cases out | grep -v "^rendered" ; fi
bad=0
for c in cases/*.json; do
  n=$(basename "$c" .json)
  if [ ! -f "out/$n.tracktion.wav" ]; then printf "%-18s no reference render\n" "$n"; bad=1; continue; fi
  "$TOOL" render "$c" "out/$n.max.wav" || { bad=1; continue; }
  r=$("$TOOL" null "out/$n.tracktion.wav" "out/$n.max.wav" "$NEED"); [ $? -eq 0 ] && s="ok  " || { s="FAIL"; bad=1; }
  printf "%-18s %s %s\n" "$n" "$s" "$r"
done
exit $bad
