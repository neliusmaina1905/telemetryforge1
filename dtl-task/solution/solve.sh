#!/usr/bin/env bash
# Reference solution for the DTL toolkit conformance task.
#
# The regressed starter at /app diverges from /app/SPEC.md only in its C sources
# under /app/src (the build files, spec, and layout are already correct). This
# reference replaces those sources with the conformant implementation shipped
# alongside this script and rebuilds. It establishes the oracle run the frontier
# probe is measured against; the agent never sees this directory.
set -euo pipefail

SELF="$(cd "$(dirname "$0")" && pwd)"

# Reference sources shipped with this solution (or copied to /solution by Harbor).
SRC=""
for cand in "$SELF/src" /solution/src; do
    if [ -d "$cand" ]; then SRC="$cand"; break; fi
done
if [ -z "$SRC" ]; then
    echo "solve.sh: reference sources not found next to solve.sh or at /solution/src" >&2
    exit 1
fi

echo "solve.sh: installing conformant sources from $SRC into /app/src"
rm -rf /app/src
cp -a "$SRC" /app/src

echo "solve.sh: rebuilding"
cmake -S /app -B /app/build -G Ninja -DCMAKE_C_COMPILER=clang
ninja -C /app/build dtl dtl_asan

echo "solve.sh: done"
