#!/bin/bash
# Stem Splitter benchmark (TODO 369): CPU only (the Neural Engine run froze the Mac on 2026-11-27 and is taken out).
# Clean-ness of the stems for the quality settings + CPU timings. About 8 - 12 minutes. Result: Logs/stem_bench.txt next to this file.
cd "$(dirname "$0")"
mkdir -p Logs
export MAXSTUDIO_BENCH_LOG="$(pwd)/Logs/stem_bench.txt"
export MAXSTUDIO_BENCH_VOCAL="$HOME/Desktop/vocals/VC TOZALANGAN MELO.wav"
export MAXSTUDIO_BENCH_INST="$HOME/Desktop/vocals/1_Komil Mirazizov - Qizim_(Instrumental).mp3"
echo "vocal: $MAXSTUDIO_BENCH_VOCAL"; echo "instrumental: $MAXSTUDIO_BENCH_INST"; echo "log: $MAXSTUDIO_BENCH_LOG"
"/Applications/Max Studio.app/Contents/MacOS/Max Studio" --stem-bench
echo "Done. Result: $MAXSTUDIO_BENCH_LOG"
