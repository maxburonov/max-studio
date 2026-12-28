#!/bin/bash
# double-click: builds Max Studio on this Mac, installs it in /Applications and opens it
cd "$(dirname "$0")"
LOG="$(pwd)/build-mac.log"
echo "Building Max Studio... (log: $LOG)"
bash ./build_mac.sh 2>&1 | tee "$LOG"
echo "EXIT ${PIPESTATUS[0]}" >> "$LOG"
