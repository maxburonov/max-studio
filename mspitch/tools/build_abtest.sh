#!/bin/bash
# Builds mspitch_abtest with only g++ (no cmake): for the Linux box next to the T9 drive.
set -e
cd "$(dirname "$0")/.."
OUT="${1:-/tmp/mspitch_abtest}"
SRC="core/src/Units.cpp core/src/WavIO.cpp analysis/src/PYin.cpp analysis/src/Notes.cpp ml/src/Model.cpp ml/src/HarmonicNet.cpp ml/src/MaxF0Weights.cpp
     dsp/src/PitchShifter.cpp dsp/src/WorldShifter.cpp tools/mspitch_abtest.cpp"
INC="-Icore/include -Ianalysis/include -Ituning/include -Iml/include -Iedit/include -Idsp/include -I../third_party -I../src"
g++ -std=c++20 -O2 $INC $SRC -o "$OUT" -lpthread
echo "built $OUT"
