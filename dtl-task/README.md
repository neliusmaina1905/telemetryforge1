# DTL Toolkit Conformance Task (comprehension x prediction)

A hard implementation benchmark built on the `telemetryforge` DTL toolkit
(~21k lines of C99, ~35 modules, ~24 CLI commands). The candidate must make a
pervasively under-conforming toolkit conform to a byte-exact specification,
judged by a **dual gate**: byte-exact differential conformance over a sealed
hidden corpus, and sanitizer/fuzz safety.

## Layout

```
task.toml            task metadata (paradigm, gates, reward, sealed seed, canary)
instruction.md       what the candidate sees
DESIGN.md            maintainer notes: regression graph, chains, calibration
environment/app/     STARTER: the pervasively-regressed toolkit (all commands present) + SPEC.md +
                     check.sh (coarse local proxy) + examples/  (candidate edits here)
solution/            REFERENCE: pristine toolkit = the oracle (golden generator)
tests/
  grader.py          dual-gate grader (differential + ASan/UBSan matrix + fuzz)
  matrix.py          the shared command matrix / fingerprinting (source of truth)
  independent_ref.py partial from-SPEC reference (format/CRC/dump/codecs + adversarial reject-contract)
  golden_matrix.json sealed golden fingerprints (3173 cases)
  refs.sha256        seals golden_matrix.json + every corpus input
  corpus/            hidden inputs: dtl/ (containers), csv/, json/, adv/ (226 crafted-malformed)
  gen/               mkedge.c + mkadv.py + build_corpus.sh (regenerate the corpus)
  Dockerfile         verifier image (clang + sanitizers + sealed DTL_SEED)
```

## Grade a tree locally

```sh
# reference passes both gates -> reward 1.0
python3 tests/grader.py solution
# starter fails -> reward 0.0
python3 tests/grader.py environment/app
# reports: verifier_report.json, reward.json, reward.txt (in $OUT_DIR or cwd)
# SKIP_FUZZ=1 skips the fuzz-replay half of the safety gate (faster iteration)
```

Requires clang + `libclang-rt` (sanitizer runtimes), cmake, ninja, python3.
The verifier image (`tests/Dockerfile`) provisions all of these.

## Regenerate the corpus / golden (after editing the reference or generators)

```sh
cmake -S solution -B /tmp/sol -G Ninja -DCMAKE_C_COMPILER=clang
ninja -C /tmp/sol dtl dtl_gen_corpus
clang -std=c99 -Isolution/src tests/gen/mkedge.c /tmp/sol/libdtl_*.a -o /tmp/mkedge
bash tests/gen/build_corpus.sh /tmp/sol /tmp/mkedge tests/corpus
python3 tests/matrix.py /tmp/sol/dtl tests/corpus /tmp/w > tests/golden_matrix.json
( cd tests && { sha256sum golden_matrix.json; find corpus -type f | sort | xargs sha256sum; } > refs.sha256 )
# corroborate the golden against the independent from-SPEC reference:
python3 tests/independent_ref.py /tmp/sol/dtl tests/corpus
```

See `DESIGN.md` for the regression graph and the remaining calibration steps.
