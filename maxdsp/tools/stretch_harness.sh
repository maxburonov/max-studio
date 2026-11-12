#!/bin/sh
# builds stretch_harness from the engine's own stretcher code (Signalsmith + Soloist structs)
set -e
TS=tracktion_engine/modules/tracktion_engine/timestretch/tracktion_TimeStretch.cpp
mkdir -p /tmp/sh
a=$(grep -n '^struct SignalsmithStretcher' $TS | cut -d: -f1)
b=$(grep -n 'JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloistStretcher)' $TS | cut -d: -f1)
sed -n "${a},$((b+1))p" $TS > /tmp/sh/stretchers.inc
c++ -std=c++20 -O2 -I tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch maxdsp/tools/stretch_harness.cpp -o /tmp/sh/stretch_harness
