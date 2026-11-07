#!/bin/bash
# Builds mspitch_voices with only g++ (no cmake): for the Linux box next to the T9 drive.
#   mspitch/tools/build_voices.sh <out binary>
set -e
cd "$(dirname "$0")/.."
OUT="${1:-/tmp/mspitch_voices}"
SRC="core/src/Units.cpp core/src/WavIO.cpp core/src/Synth.cpp analysis/src/PYin.cpp analysis/src/Evaluate.cpp analysis/src/Notes.cpp
     analysis/src/Quality.cpp analysis/src/Sibilants.cpp analysis/src/Breaths.cpp analysis/src/BreathModelBuiltIn.cpp ml/src/Model.cpp ml/src/HarmonicNet.cpp ml/src/MaxF0Weights.cpp
     tools/mspitch_voices.cpp"
INC="-Icore/include -Ianalysis/include -Ituning/include -Iml/include -Iedit/include -Idsp/include -I../third_party -I../src"
g++ -std=c++20 -O2 $INC $SRC -o "$OUT" -lpthread
echo "built $OUT"
