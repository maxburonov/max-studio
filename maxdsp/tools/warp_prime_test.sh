#!/bin/sh
# (2026-11-13) builds and runs warp_prime_test: where warped audio lands after a marker, old vs new priming
set -e
sh maxdsp/tools/stretch_harness.sh
ST=tracktion_engine/modules/tracktion_engine/3rd_party/soundtouch
c++ -std=c++20 -O2 -I tracktion_engine/modules/tracktion_engine/3rd_party/signalsmith-stretch -I $ST/include maxdsp/tools/warp_prime_test.cpp /tmp/sh/libst.a -o /tmp/sh/warp_prime_test
/tmp/sh/warp_prime_test
