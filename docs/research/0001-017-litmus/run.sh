#!/bin/sh
# Runs every test here through herd7's default AArch64 model (aarch64.cat).
# Usage: HERD7=/path/to/herd7 ./run.sh
cd "$(dirname "$0")" || exit 1
"${HERD7:-herd7}" -version
for test in *.litmus; do
    timeout 60 "${HERD7:-herd7}" "$test" 2>&1 \
        | awk -v t="$test" '/^Observation/ { print; seen = 1 } /[Ee]rror|Warning|Flag/ { print t ": " $0 } END { if (!seen) print t ": NO RESULT" }'
done
