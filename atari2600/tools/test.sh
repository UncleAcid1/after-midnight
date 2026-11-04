#!/bin/bash
# tools/test.sh OUTDIR "autoplay script" "stella debugger commands..." [extra CFLAGS]
# Builds a test ROM (build-test/) and takes Stella screenshots.
set -e
cd "$(dirname "$0")/.."
OUT=$1; SCRIPT=$2; shift 2
CMDS=()
while [ $# -gt 0 ] && [[ "$1" != -D* ]]; do CMDS+=("$1"); shift; done
mkdir -p build-test/gen
python3 tools/autoplay.py build-test/gen/autoplay.h "$SCRIPT"
rm -rf build-test/arm build-test/*.bin build-test/arm.elf
[ -f build-test/gen/mansion_data.c ] || cp build/gen/mansion_data.* build-test/gen/
make B=build-test GEN=build-test/gen CC="arm-none-eabi-gcc -DAUTOPLAY $*" >/dev/null
rm -rf "$OUT"
python3 tools/snap.py build-test/MidnightMansion.bin "$OUT" "${CMDS[@]}" | grep png
