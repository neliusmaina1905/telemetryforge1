#!/bin/bash
# rebuild.sh -- recompile the whole production tree into libA.a with the
# ASan+UBSan config, reporting any real warning (excluding pre-existing
# unused-parameter). Run after adding/editing a module.
set -u
SRC="${SRC:-/home/claude/work/tfx}"; B="${B:-/home/claude/build3}"
CF="-std=gnu99 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -I$SRC/src -I$B/gen -Wall -Wextra"
mkdir -p "$B/objA"
# MODS is derived from the CMake source lists so the rig never drifts from the build.
MODS=$(grep -hoE 'src/[a-z_]+/[a-z_]+\.c' "$SRC/CMakeLists.txt" | sed 's#src/##;s#\.c##' | sort -u)
warn=0
for f in $MODS; do
  [ -f "$SRC/src/$f.c" ] || continue
  gcc $CF -c "$SRC/src/$f.c" -o "$B/objA/$(echo $f|tr '/' '_').o" 2>"$B/w.txt" || { echo "COMPILE-FAIL $f"; cat "$B/w.txt"|head; exit 2; }
  n=$(grep warning "$B/w.txt"|grep -v 'unused parameter'|wc -l); warn=$((warn+n))
  [ "$n" -gt 0 ] && grep warning "$B/w.txt"|grep -v 'unused parameter'|head -2
done
ar rcs "$B/libA.a" "$B/objA"/*.o
echo "rebuild OK, real warnings: $warn, modules: $(echo "$MODS"|wc -l)"
