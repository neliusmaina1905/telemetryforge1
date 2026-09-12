#!/bin/bash
# gate.sh <module> -- build one module's smoke in the ASan+UBSan+LSan config,
# run it, and report PASS only if it exits 0 with no sanitizer output.
# This is the per-subsystem gate every new module must pass on the happy path.
set -u
SRC="${SRC:-/home/claude/work/tfx}"
B="${B:-/home/claude/build3}"
CF="-std=gnu99 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -I$SRC/src -I$B/gen -Wall -Wextra"
mod="$1"
gcc $CF "$SRC/src/$mod/_smoke.c" "$B/libA.a" -o "$B/gate_$mod" -fsanitize=address,undefined 2>"$B/gate_$mod.buildlog"
if [ $? -ne 0 ]; then echo "$mod: BUILD-FAIL"; grep -v 'unused param' "$B/gate_$mod.buildlog"|head -3; exit 2; fi
out=$(cd /tmp && ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=0 "$B/gate_$mod" 2>&1); rc=$?
bad=$(echo "$out"|grep -cE "ERROR: AddressSanitizer|runtime error|leaked")
if [ "$rc" = "0" ] && [ "$bad" = "0" ]; then echo "$mod: PASS"; exit 0; fi
echo "$mod: FAIL rc=$rc"; echo "$out"|grep -E "ERROR|runtime error|leaked"|head -3; exit 1
