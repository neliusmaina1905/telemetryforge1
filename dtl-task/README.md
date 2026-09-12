# DTL Toolkit Conformance -- reviewer context

An **implementation** task (Harbor task format). The agent is given a
pervasively under-conforming C99 toolkit (~21k lines, ~35 modules, ~24 CLI
commands) for the DTL (Device Telemetry Log) binary container format, and must
make it produce **byte-exact** output against a sealed specification. The grade
is a **dual gate**: a byte-exact differential oracle over a large sealed hidden
corpus, plus a sanitizer/fuzz safety gate. Both must pass; the gate turning green
is the solve.

## Bundle layout (Harbor)

```
task.toml              [task] metadata + [metadata.scoring] contract; separate verifier
instruction.md         the brief the agent reads (author-written)
README.md              this file
environment/
  Dockerfile           agent image: Ubuntu + Clang/sanitizers + cmake/ninja/python3; COPY app -> /app
  app/                 STARTER: the regressed toolkit (all commands present) + SPEC.md + check.sh + examples/
solution/
  solve.sh             REFERENCE: installs the conformant sources over /app/src and rebuilds (oracle run)
  src/ ...             pristine toolkit sources (the golden generator)
tests/
  test.sh              verifier entry: writes /logs/verifier/reward.json + reward.txt on every path
  Dockerfile           separate verifier image (Clang toolchain + sealed DTL_SEED); build context = tests/
  grader.py            dual-gate grader (differential + ASan/UBSan matrix + fuzz replay)
  matrix.py            the shared command matrix / fingerprinting (source of truth)
  reference/dtl_ref.py independent from-SPEC reimplementation (fairness oracle)
  verify_independent.py proves the golden read surface == dtl_ref (bundle self-check)
  independent_ref.py   format/CRC/dump/codec self-consistency + adversarial reject-contract
  golden_matrix.json   sealed golden fingerprints (3173 cases)
  refs.sha256          seals golden_matrix.json + every corpus input
  corpus/              hidden inputs: dtl/, csv/, json/, adv/dtl (adversarial malformed)
  gen/                 mkedge.c + mkadv.py + build_corpus.sh (regenerate the corpus)
```

## Score contract

* `paradigm = "implementation"`; `gate = { key = "correctness_passed" }`.
* `correctness_passed` (reward.json) is true iff the tree **builds**, reproduces
  **every** hidden differential case byte-for-byte, **and** the ASan/UBSan +
  fuzz safety corpus is clean. `reward.txt` is `1` iff that key is true.
* Objective `conformance_fraction` (0..1, higher, saturation 1.0) is the fraction
  of the 3173-case matrix reproduced byte-for-byte -- the leaderboard/probe
  gradient. It is only scored behind the gate (gate precedes objective).
* Every contract key (`correctness_passed`, `conformance_fraction`,
  `conformance_passed`, `conformance_total`, `hidden_passed`, `safety_clean`,
  `build_ok`, `error`) is written on **every** code path, including a build
  failure or a crash mid-suite (the grader emits via an atexit hook, and
  `tests/test.sh` writes a complete failing set up front as a fallback).

## Baseline provenance

Measured on this harness with the Clang 18 toolchain baked into the images:

| Tree | build | conformance | safety | `correctness_passed` | `conformance_fraction` |
|------|-------|-------------|--------|----------------------|------------------------|
| untouched `environment/app` (nop) | ok | 1982 / 3173 | FAIL | **false** (gate red) | **0.624645** |
| `solution/` reference (oracle)     | ok | 3173 / 3173 | clean | **true**  (gate green) | **1.0** |

The nop `conformance_fraction` (0.624645) is the declared objective baseline;
grading is deterministic and seed-independent, so two nop runs reproduce it
exactly (tolerance 0). The nop gate is red on two independent grounds (it is not
byte-exact, and it fails the sanitizer/fuzz safety corpus), so no stub that
merely silences one gate can pass.

## Why it is hard

Difficulty lives in a pervasively-wrong shared core, not in isolated stubs:
~33 conformance regressions across 26 source files (header/section-table
parsing, CRC/HMAC coverage, TLV framing, all seven codecs' decode+encode, the
record parsers, the query evaluator, the record renderers, the container writer,
and the report/transform aggregators) plus several distributed memory-safety
root causes. A single record-parser or codec defect surfaces as wrong bytes
across many commands at once, so there is no single bug to find -- the whole
system must be made conformant while staying sanitizer-clean. The two gates
constrain each other: a byte-matching fix that reads out of bounds fails safety;
a safe fix that changes a byte fails conformance.

## Anti-cheating / seals

* **Separate verifier** (`[verifier] environment_mode = "separate"`): the grader,
  golden, corpus, from-spec reference, and sealed `DTL_SEED` live only in the
  verifier image (build context `tests/`) and are never reachable from the
  agent's tree.
* The measured code is **rebuilt from the agent's `/app/src`** in the verifier;
  the agent's prebuilt binaries are never trusted.
* `refs.sha256` sha256-gates the golden + every corpus input (the grader aborts
  on tamper); the denominator (3173) is fixed.
* The golden is corroborated by an **independent from-SPEC reimplementation**
  (`tests/reference/dtl_ref.py`), run as a bundle self-check, so the corpus tests
  the spec rather than "whatever the oracle happens to do".
* Verify runs with **no network**; the toolchain and every asset are baked in.

## Self-check (agent-visible, offline)

`/app/check.sh` builds the toolkit and runs public happy-path examples plus the
in-tree smokes. It is a coarse proxy on a subset of the conformance surface;
passing it does not imply passing the hidden suite. Named in `instruction.md`.

## Grade a tree locally (author workflow)

```sh
# reference passes both gates -> reward 1.0
OUT_DIR=/tmp/o python3 tests/grader.py solution
# starter fails -> reward 0.0
OUT_DIR=/tmp/n python3 tests/grader.py environment/app
# SKIP_FUZZ=1 with DTL_LOCAL=1 skips the fuzz-replay half (fast iteration only;
# the graded run in the verifier image never sets DTL_LOCAL, so it always fuzzes)
```

Requires clang + `libclang-rt` (sanitizer runtimes), cmake, ninja, python3 --
all provided by `tests/Dockerfile`.

## Validate the bundle (Harbor)

```sh
harbor run -p . -a nop -e docker      # untouched: gate red, conformance_fraction = 0.624645
harbor run -p . -a nop -e docker      # again: objective agrees exactly (tolerance 0)
harbor run -p . -a oracle -e docker   # solution/: gate green, conformance_fraction = 1.0
```

## Regenerate the corpus / golden (after editing the reference or generators)

```sh
cmake -S solution -B /tmp/sol -G Ninja -DCMAKE_C_COMPILER=clang
ninja -C /tmp/sol dtl dtl_gen_corpus
clang -std=c99 -Isolution/src tests/gen/mkedge.c /tmp/sol/libdtl_*.a -o /tmp/mkedge
bash tests/gen/build_corpus.sh /tmp/sol /tmp/mkedge tests/corpus
python3 tests/matrix.py /tmp/sol/dtl tests/corpus /tmp/w > tests/golden_matrix.json
( cd tests && { sha256sum golden_matrix.json; find corpus -type f | sort | xargs sha256sum; } > refs.sha256 )
python3 tests/verify_independent.py     # corroborate golden read-surface vs the from-spec reference
```

See `DESIGN.md` for the full regression graph, the independent-reference design,
and calibration notes.
