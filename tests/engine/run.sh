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
# part 1: the tempo map's tables (seconds within 1 microsecond, the same bars)
if [ -n "$YARD" ]; then "$YARD" tempo tempo out go; fi
for c in tempo/*.json; do
  n=$(basename "$c" .json)
  if [ ! -f "out/$n.tracktion.txt" ]; then printf "%-22s no reference table\n" "$n"; bad=1; continue; fi
  "$TOOL" tempo "$c" "out/$n.max.txt" || { bad=1; continue; }
  r=$("$TOOL" tablediff "out/$n.tracktion.txt" "out/$n.max.txt" 1e-6); [ $? -eq 0 ] && s="ok  " || { s="FAIL"; bad=1; }
  printf "%-22s %s %s\n" "$n" "$s" "$r"
done
for c in cases/*.json; do
  n=$(basename "$c" .json)
  if [ ! -f "out/$n.tracktion.wav" ]; then printf "%-18s no reference render\n" "$n"; bad=1; continue; fi
  "$TOOL" render "$c" "out/$n.max.wav" || { bad=1; continue; }
  # (clips that start between frames with fades: the reference's first fade block depends on its block size, ours
  # does not - see maxengine/src/Player.cpp; those are held to 85 dB)
  need=$NEED; skip=0; case "$n" in *unaligned*) need=85;; esac
  # (the reference's latency tester fades itself in over its first block - up to 274 frames differ at the very start
  # and nothing after; those cases are compared from frame 4096 on)
  case "$n" in *latency*) skip=4096;; esac
  r=$("$TOOL" null "out/$n.tracktion.wav" "out/$n.max.wav" "$need" "$skip" | tr '\n' ' '); ok=${PIPESTATUS[0]}
  if grep -q "^$n " expected_differences.txt; then s="DIFF"; r="$r  <- on purpose: $(grep "^$n " expected_differences.txt | sed "s/^$n *//")"
  elif [ $ok -eq 0 ]; then s="ok  "; else s="FAIL"; bad=1; fi
  printf "%-18s %s %s\n" "$n" "$s" "$r"
done
exit $bad
