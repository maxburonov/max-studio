#!/bin/sh
# builds stretch_harness from the engine's own stretcher code (Signalsmith + Soloist structs)
set -e
TS=tracktion_engine/modules/tracktion_engine/timestretch/tracktion_TimeStretch.cpp
mkdir -p /tmp/sh
a=$(grep -n '^struct SignalsmithStretcher' $TS | cut -d: -f1)
b=$(grep -n 'JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloistStretcher)' $TS | cut -d: -f1)
sed -n "${a},$((b+1))p" $TS > /tmp/sh/stretchers.inc
# (309) the "Beats / transients" mode: SoundTouch (LGPL-2.1, vendored in the engine) and its wrapper
c=$(grep -n '^struct SoundTouchStretcher' $TS | cut -d: -f1)
d=$(awk -v s=$c 'NR>s && /JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR \(SoundTouchStretcher\)/{print NR; exit}' $TS)
sed -n "${c},$((d+1))p" $TS > /tmp/sh/soundtouch.inc
ST=tracktion_engine/modules/tracktion_engine/3rd_party/soundtouch
[ -f /tmp/sh/libst.a ] || { mkdir -p /tmp/sh/st && for f in AAFilter FIFOSampleBuffer FIRFilter InterpolateCubic InterpolateLinear InterpolateShannon RateTransposer SoundTouch TDStretch cpu_detect_x86 sse_optimized mmx_optimized; do [ -f $ST/source/SoundTouch/$f.cpp ] && c++ -O2 -c -I $ST/include $ST/source/SoundTouch/$f.cpp -o /tmp/sh/st/$f.o; done; ar rcs /tmp/sh/libst.a /tmp/sh/st/*.o; }
c++ -std=c++20 -O2 -I tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch -I $ST/include maxdsp/tools/stretch_harness.cpp /tmp/sh/libst.a -o /tmp/sh/stretch_harness
