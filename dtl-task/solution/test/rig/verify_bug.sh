#!/bin/bash
# verify_bug.sh <poc.c> -- compile a bug PoC against the FULL current library
# (all other bugs present) and confirm it produces a sanitizer report. This is
# gate-4: every kept bug must be reachable in the all-others-present tree.
set -u
SRC="${SRC:-/home/claude/work/tfx}"; B="${B:-/home/claude/build3}"
CF="-std=gnu99 -g -O1 -fsanitize=address,undefined -I$SRC/src -I$B/gen -w"
poc="$1"; arg="${2:-}"
bin="$B/vb_$(basename "$poc" .c)"
gcc $CF "$poc" "$B/libA.a" -o "$bin" -fsanitize=address,undefined 2>/dev/null || { echo "$(basename $poc): BUILD-FAIL"; exit 2; }
sig=$(ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=0 "$bin" $arg 2>&1 | grep -oE "AddressSanitizer: [a-z-]+|runtime error|leaked" | head -1)
if [ -n "$sig" ]; then echo "$(basename $poc): FIRES [$sig]"; exit 0; fi
echo "$(basename $poc): NO-FIRE (not a memory bug on this path)"; exit 1
