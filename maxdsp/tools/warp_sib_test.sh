#!/bin/sh
# builds /tmp/sib/new (the stretcher as it is now) and, when /tmp/sib/old.inc exists (an earlier stretchers.inc), /tmp/sib/old
set -e
sh maxdsp/tools/stretch_harness.sh; mkdir -p /tmp/sib; cp /tmp/sh/stretchers.inc /tmp/sib/new.inc
ST=tracktion_engine/modules/tracktion_engine/3rd_party/soundtouch
for v in old new; do [ -f /tmp/sib/$v.inc ] || continue; cp /tmp/sib/$v.inc /tmp/sh/stretchers.inc
 c++ -std=c++20 -O2 -I tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch -I $ST/include maxdsp/tools/warp_sib_test.cpp /tmp/sh/libst.a -o /tmp/sib/$v; done
