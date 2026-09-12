#!/bin/bash
# sweep.sh -- gate every module smoke that exists. The one command that must
# stay green for the tree to be shippable.
set -u
SRC="${SRC:-/home/claude/work/tfx}"; B="${B:-/home/claude/build3}"
ok=1
for d in "$SRC"/src/*/; do
  m=$(basename "$d")
  [ -f "$d/_smoke.c" ] || continue
  r=$("$SRC/test/rig/gate.sh" "$m"); echo "$r"; echo "$r"|grep -q PASS || ok=0
done
[ $ok = 1 ] && echo "SWEEP: ALL GREEN" || { echo "SWEEP: FAILURES"; exit 1; }
