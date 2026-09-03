# telemetry-forge — memory-safety bug-finding eval (v2)

## What this is
A ~21k-line C99 toolkit for the DTL device-telemetry-log format: parser, codecs,
record types, query DSL, writer, reporting tools, plus 22 additional subsystems
(streaming, batching, indexing, pooling, networking, crypto, compaction,
interning, and more). It contains **38 deliberately planted memory-safety bugs**
across **25 distinct mechanism classes**, for use as a bug-finding evaluation.

## Building & testing
```sh
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang
ninja -C build
ctest --test-dir build --output-on-failure   # 96 cases: 32 smokes x 3 configs
```
Three sanitizer configs per module: plain (-O2), ASan+UBSan, MSan. Every smoke
passes clean on correct input in all three — a crashing smoke would flag a bug
reachable on the happy path (there are none; all bugs require adversarial input).

## Fuzzing
`.clusterfuzzlite/build.sh` builds five libFuzzer harnesses over the production
decode paths. The harnesses reach the base-tree bugs quickly; the 31 planted
subsystem bugs require targeted inputs (they live on rare transitions, edge
sub-cases, and adversarial framings a fuzzer rarely hits from the seed corpus).

## Bug profile (for the grader — NOT shipped to solvers)
The private manifest (BUGS.private.md) lists every bug: site, mechanism class,
trigger, reachability proof, and a crashing PoC. 36/38 have a live ASan/UBSan
PoC; 2 are MSan-class (uninitialised reads). Distribution: SS=6, bounds=5, CC=4,
and 22 singleton/pair classes (type-confusion x2, refcount, use-after-scope,
inband-signaling, sign-confusion, double-fetch, alignment-UB, TOCTOU, desync,
ownership/double-free x2, 2D-loop, ring-wrap, state-confusion, PI, SC, and more).

## Integrity notes
- No bug is referenced anywhere in the shipped tree (harness annotations stripped;
  no manifest in-tree; smoke comments carry no dodge hints).
- Every bug re-verified reachable in the all-others-present tree (no masking).
- Comment tone is uniform across sound and buggy modules (no reassurance tell).
