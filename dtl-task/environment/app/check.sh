#!/bin/bash
# check.sh -- COARSE local proxy for the DTL task.
#
# This is NOT the grader. It builds the toolkit and runs a handful of trivial
# happy-path examples plus the in-tree smoke binaries. Passing check.sh does
# NOT imply passing the hidden conformance + safety suite: the graded difficulty
# lives in codec/format/query edge cases and cross-command interactions that are
# deliberately absent here. Use SPEC.md as the source of truth and reason from
# it; you cannot observe the hidden corpus locally.
#
# Usage: ./check.sh            (build + examples + smokes)
#        ./check.sh build      (build only)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="${BUILD:-$HERE/build}"
CC="${CC:-clang}"

echo "== configuring & building (dtl, dtl_asan) =="
cmake -S "$HERE" -B "$BUILD" -G Ninja -DCMAKE_C_COMPILER="$CC" >/dev/null 2>&1 || {
    echo "FAIL: cmake configure"; exit 1; }
ninja -C "$BUILD" dtl dtl_asan >/dev/null 2>&1 || { echo "FAIL: build"; exit 1; }
echo "  build ok"
[ "${1:-}" = "build" ] && exit 0

DTL="$BUILD/dtl"; EX="$HERE/examples"; pass=0; fail=0
run() { # <label> <expected-file> <cmd...>
    local label="$1" exp="$2"; shift 2
    if diff -u "$exp" <("$@" 2>/dev/null) >/dev/null 2>&1; then
        echo "  PASS $label"; pass=$((pass+1))
    else
        echo "  FAIL $label"; fail=$((fail+1))
    fi
}
echo "== public examples (trivial happy paths) =="
run "ex_store dump"   "$EX/ex_store.dump.expected"   "$DTL" dump   "$EX/ex_store.dtl"
run "ex_store decode" "$EX/ex_store.decode.expected" "$DTL" decode "$EX/ex_store.dtl"
run "ex_store stats"  "$EX/ex_store.stats.expected"  "$DTL" stats  "$EX/ex_store.dtl"
run "ex_base dump"    "$EX/ex_base.dump.expected"    "$DTL" dump   "$EX/ex_base.dtl"
run "ex_base decode"  "$EX/ex_base.decode.expected"  "$DTL" decode "$EX/ex_base.dtl"

echo "== in-tree smoke tests (ctest) =="
if ninja -C "$BUILD" >/dev/null 2>&1 && ctest --test-dir "$BUILD" >/dev/null 2>&1; then
    echo "  smokes: all pass"
else
    echo "  smokes: some FAIL (expected while work remains; see ctest output)"
fi

echo "== summary: $pass passed, $fail failed (coarse proxy only) =="
[ "$fail" -eq 0 ] || exit 1
