# DTL conformance task -- design notes (maintainer-facing, not shipped to solvers)

## Governing principle

The byte-exact prediction target is unreachable without whole-system
comprehension, and comprehension is worthless unless it yields the exact bytes.
The wrongness is spread across the pipeline (header/section table -> CRC/HMAC ->
TLV framing -> codec dispatch -> record render -> query eval -> report
aggregation), so a failing byte-diff cannot be localized without understanding
how the modules compose. The task is framed as "make it conform to SPEC.md",
never "find the bug": there is no single bug, there is a system to be made
conformant.

## The two gates (they constrain each other)

- **A. Conformance** -- byte-exact differential oracle over a sealed hidden
  corpus, every command. Defined by `tests/matrix.py` (exit + stdout + first
  stderr line + written-container bytes, path-canonicalized) compared to
  `tests/golden_matrix.json`.
- **B. Safety** -- the candidate built under Clang ASan+UBSan must run the whole
  conformance matrix AND replay every `fuzz/corpus/*` seed set with no sanitizer
  error and no crash.

A fix that matches bytes but reads OOB fails B; a safe fix that changes a byte
fails A. The overlapping-LZ77 regression is the canonical example: it both
diverges (A) and trips ASan `memcpy-param-overlap` (B).

## Reference tree = `solution/`; starter = `environment/app/`

Both are full copies of the ~21k-line toolkit. `solution/` is pristine and is
the oracle-of-fact (golden generator). `environment/app/` carries the
regressions (every command present, none stubbed) and is what the candidate
edits. The upstream repository is never modified.

Note: the upstream tree is a "v2" that also carries pre-existing planted
memory-safety bugs (a separate bug-finding eval). Those bugs are dormant on
well-formed input; the reference is ASan+UBSan clean over the entire graded
matrix (verified). The graded corpus and the safety matrix are chosen so the
reference passes gate B: in particular `topk` is graded with `n=0` (rank-all,
always in-bounds) plus small-`n` cases only on `edge_manyrec.dtl` (>=6 records),
because the reference `topk` has a latent OOB when `n > candidate_count`.

## Regression graph (all applied to `environment/app`, all spec-defined)

Each regression is a divergence from a rule pinned in `SPEC.md`. "Bites" = the
class of hidden cases that diverge. The set is deliberately **de-archetyped**
(no recognizable famous-C-bug shapes) and **cross-module/cascading**, and the
regressed code carries **no breadcrumb comments** -- it reads as plausible,
intentional code, so localization requires reasoning from the spec, not grep.

Cascading keystones (a fix here is prerequisite for a whole class, and forces
reading across the tree):

| # | Site | Change | Spec rule | Cascades to |
|---|------|--------|-----------|-------------|
| K1 | report/walk.c | `record_index` reset per-section (not global) | 6.1 global index | export csv/json index, topk `record=`, timeline `first_record_index` -- **and the candidate-visible topk/timeline, which call walk** -- on every multi-section container |
| K2 | crypto/redact.c | DIAG sensitive `>= 0xFF00` -> `> 0xFF00` | 4.1 threshold | `decode` and `query` on every 0xFF00-subsystem DIAG (the base corpus) |
| K3 | report/diff.c | BATTERY comparator omits `temp_c_e1` | 6.9 first differing field | `diff` (and would cascade to a from-spec `dedup`) on temp-only differences |

Codec regressions (subtle, spec-semantic; each bites only its codec's sections):

| # | Site | Change | Spec rule | Flavor |
|---|------|--------|-----------|--------|
| C1 | codec/lz77.c decode | forward byte-copy -> **reverse** byte-copy | 3.4 overlap-safe copy | wrong bytes on overlapping matches (memory-safe; not the `memcpy` archetype) |
| C2 | codec/varint.c decode | `shift > 28` -> `>= 28` | 3.3 fifth group valid | rejects legitimate values >= 2^28 |
| C3 | codec/delta.c decode | unzigzag `^(0-(z&1))` -> `^(z&1)` | 3.6 zig-zag | wrong bytes on negative deltas |
| C4 | codec/base32.c decode | pad-1 -> 3 data bytes (not 4) | 3.7 final-quantum map | wrong length on raw_len%5==4 |
| C5 | codec/rle.c encode | run cap 255 -> allows 256 (wraps to 0) | 3.2 max run 255 | wrong output re-encoding a >=256 run |
| C6 | codec/dict.c encode | dedup compares only first `len-1` bytes | 3.5 content-equal dedup | collapses blocks agreeing on all-but-last byte |
| C7 | **codec/dict.c decode** | token bound `id >= n` -> `id > n` | 3.5 token bounds | **subtle OOB read** on a crafted `id==entry_count` -> ASan `use-after-poison` (the gate-B teeth; not an archetype) |

Format / query / render / writer regressions:

| # | Site | Change | Spec rule | Flavor |
|---|------|--------|-----------|--------|
| F1 | format/container.c | drop reserved-flag-bit check | 1.1 step 3 | accepts-invalid (crafted flag) |
| F2 | format/container.c | drop reserved-section-byte check | 1.1 step 6 | accepts-invalid (crafted reserved) |
| Q1 | query/eval.c | missing-field compare returns `op==NE` | 5 none never matches | wrong record set (`query` + `select` write) |
| S1 | report/stats.c | `geo.alt_mm` aggregate fed `lon_e7` | 6.4 aggregate source | wrong `geo.alt_mm` stats line |
| R1 | report/export.c | CSV DIAG subsystem `%u` -> `%x` | 6.6 subsystem decimal | wrong CSV text |
| N1 | cli/cli.c | NET class `iface_id >= 128` -> `> 128` | 6.1 NET render | wrong `int`/`ext` at iface_id==128 |
| W1 | writer/writer.c | section-table `offset` accumulates `raw_len` not `comp_len` | 1.1/writer | wrong offset field on every multi-section compressing write (`repack`/`select`/`sign`) |

Record-parser regressions (the widest cascade -- every command routes through
the parsers, including the present timeline/topk/dedup/sample commands,
which read records via the walk). Each reads the same bytes into the wrong field
or with wrong semantics; all are spec-defined by the wire layout (section 4) and
memory-safe:

| # | Site | Change | Cascades to |
|---|------|--------|-------------|
| P1 | records/heartbeat.c | `uptime_s` and `seq` read swapped | every HEARTBEAT reader (decode/stats/export/timeline/topk/query/diff) |
| P2 | records/geo.c | `lat_e7` and `alt_mm` read swapped | every GEO reader |
| P3 | records/net.c | `rx_bytes` and `tx_bytes` read swapped | every NET reader |
| P4 | records/firmware.c | `major` and `minor` read swapped | decode/export/diff + the FIRMWARE version string |
| P5 | records/battery.c | `temp_c_e1` masks off the sign bit (`t & 0x7FFF`) | negative-temp BATTERY readers |
| P6 | records/config.c | pair key/value read order swapped | every CONFIG reader |
| Q2 | query/eval.c | string comparison tie-break inverted (shorter-is-greater) | `query`/`select` on string fields |
| R2 | report/export.c | CSV sensor sample `%.6g` -> `%.7g` | CSV export of sensors |

## Memory-safety regressions (gate B teeth) + the adversarial corpus

Gate B is not "replay a few fuzz seeds": it is a **large adversarial-robustness
corpus** (`tests/corpus/adv/`, 404 crafted-malformed containers from
`tests/gen/mkadv.py`) driven through the read + repack surface under ASan+UBSan.
Per SPEC every one must be **rejected with a defined error and be memory-safe**;
the pristine oracle satisfies this on all of them (measured: 0 sanitizer
firings across ~2,900 calls). The starter carries subtle, spec-defined
memory-safety regressions distributed across the parse core, each a weakened
bound that overflows only on a specific malformed edge and is safe on valid
input:

| # | Site | Change | Triggered by | Sanitizer |
|---|------|--------|--------------|-----------|
| M1 | format/tlv.c | len check `> remaining` -> `> remaining + 3` | records declaring 1-3 bytes past the section | heap over-read |
| M2 | codec/varint.c | out-cap guard `< 4` -> `< 1` | varint decoding past a non-4-aligned `raw_len` | heap over-write |
| M3 | codec/base32.c | out-cap guard `< databytes` -> `< 1` | base32 group decoding past `raw_len` | heap over-write |
| M4 | codec/dict.c decode | token bound `id >= n` -> `id > n` | crafted `id == entry_count` | use-after-poison |

These are the "fix one, the corpus surfaces the next" work: four distinct unsafe
root causes across tlv / varint / base32 / dict, each proven memory-safe under
the sanitizers only once the whole input surface is bounds-checked. Hardening
the parser to be simultaneously spec-correct (right error per input) and
memory-safe on the full adversarial corpus is the most iteration-heavy activity
in the task, and it forces re-reading the parse core across many cycles.

Difficulty is **inverted into the core, not the leaves**. Every command --
including `timeline`, `topk`, `dedup`, `sample`, `import-json` -- ships *present
and correct* in `environment/app`; none is stubbed. They are wrong only because
the shared core they route through is wrong: `timeline`/`topk`/`dedup`/`sample`
read records through the (regressed) walk + record parsers, so a heartbeat field
swap or a codec edge surfaces in their output with zero lines of their own to
write. `import-json` builds records from JSON and writes them, so it gets its own
core-adjacent regression (P7 below). The agent cannot pass by transcribing ~1600
lines of isolated command code from the spec; it must comprehend and correct the
core that every command depends on. Extra record-adjacent regressions:

| # | Site | Change | Cascades to |
|---|------|--------|-------------|
| P7 | records/sensor.c | sample f32 bits byte-swapped (spec: little-endian) | every SENSOR reader (decode/stats/export/diff/topk) |
| P8 | report/jimport.c | `import-json` GEO reads `lat_e7`/`alt_mm` swapped | `import-json` output containers |

## Dependency order / interaction chains

- **K1 (walk) is the widest keystone**: it silently corrupts the record index
  used by many read commands *and* by the present
  `topk`/`timeline` (which call `dtl_walk`), so a plausible-looking topk still
  fails until walk is understood.
- Codec-decode regressions (C1-C4, C7) bite only sections using that codec, so a
  mixed-codec container fails on exactly the records from the wrong codec: the
  byte-diff points at a symptom, and the solver must reason back to the codec.
- Encode regressions (C5, C6) surface only after re-encode+re-decode: `repack`,
  and any command that preserves a source codec (`select`/`sign` over a
  container whose section uses dict/rle). Fixing a codec's decode can pass
  `dump`/`decode` yet still fail `repack` until encode conforms too.
- Q1 corrupts both `query` (read) and `select` (which writes a container), so a
  query bug becomes a round-trip corruption.
- K2/K3/N1/S1/R1 spread comprehension across redaction, the diff comparator,
  the render layer, and the aggregators -- modules a codec-only bug hunt never
  touches.

## Corpus (`tests/corpus/`, sealed by `tests/refs.sha256`)

- `base_*` procedural containers (store/lz77/dict sections; KEYREF + sensitive
  DIAG for redaction).
- `edge_*` single-purpose containers from `tests/gen/mkedge.c`.
- `dec_*` codec-transcoded inputs so a *decode* hits a specific codec edge.
- `mal_*` crafted malformed containers (reserved byte/flag, bad version,
  truncated) for format-validation edges.
- `signed_42` (explicit-key HMAC), `csv/` and `json/` inputs for the importers
  (exporter output + hand-written JSON grammar-coverage files).

Plus the adversarial corpus (`corpus/adv/`, 404 crafted-malformed containers +
`adv_manifest.json`). 4069 differential cases total; the starter diverges on
~35% of conformance cases and fails safety hard (ASan OOB/use-after-poison
across the parse surface). The `dups`/`dupsvar` pair isolates a temp-only diff;
`mal_dicttoken` triggers M4/C7.

## Independent reference (the fairness police)

The golden is generated by running the reference C implementation through
`matrix.py`, but its correctness is anchored to the **spec**, not to the binary,
by a full second implementation written **from SPEC.md alone**:

- `tests/reference/dtl_ref.py` -- an independent, drop-in reimplementation of the
  whole read/prediction surface (container parse, CRC, HMAC, all six codec
  decoders, TLV, the 11 record parsers, redaction, the query lexer/parser/
  evaluator, and `decode/dump/stats/index/export csv|json/validate/query/
  timeline/topk/diff/verify`).
- `tests/verify_independent.py` -- recomputes every read-command fingerprint in
  `golden_matrix.json` from `dtl_ref` and asserts it equals the shipped golden.
  Result: **2398 golden read-surface cases reproduced, 0 disagreements** (all
  read commands over the well-formed corpus, plus the 124 *structured*
  adversarial defined-error inputs). It also corroborates the *write* commands
  (`repack/select/sign/merge`) by independently decoding the oracle's output and
  checking the spec transform (**43 checks, 0 disagreements**).
- `tests/independent_ref.py` -- corroborates the adversarial reject-contract from
  the spec (control accepted, all 404 structural/random defects rejected, none
  crash) plus the CRC/dump/base32/varint self-consistency.

Building these forced **three** spec reconciliations (the step-8 blob-region
range check; the JSON exporter's footer-on-error; and the missing-field `!=`
semantics -- which also caught that an earlier draft of the reference had
encoded the *buggy* behaviour). What remains outside independent scope: the
exact error bytes on *random-garbage* adversarial inputs (held to the safety
reject-contract instead, since they are not spec-pinned) and a full independent
*encoder* for the write commands (their outputs are corroborated by independent
decode + invariant checks rather than byte-generated).

## Validation status (reproduce with `tests/grader.py <tree>`)

- Oracle (`solution/`): conformance 3173/3173, safety clean (matrix + 404
  adversarial inputs + fuzz), reward 1.0; full grade run ~85s (budget 1800s).
- Starter (`environment/app/`, "nop"): conformance 1670/3173, safety FAIL
  (ASan over-read / over-write / use-after-poison across tlv/varint/base32/dict
  on the adversarial corpus), reward 0.0.
- Independence: `verify_independent.py` reproduces 2398 read-surface golden
  cases from the from-SPEC `dtl_ref` (0 disagreements) and corroborates the
  write commands (43 checks, 0 disagreements); it runs as a grader self-check.
- Golden is byte-identical under two different `DTL_SEED` values.
- `refs.sha256` integrity is checked at grade time.
- `SKIP_FUZZ` is honoured only when `DTL_LOCAL=1`; the verifier image sets
  neither, so the graded run always includes the fuzz half.

## Honest caveats / remaining calibration (measure, do not reason)

1. **Independent reference (done for the read surface; write side corroborated).**
   A full from-SPEC second implementation (`tests/reference/dtl_ref.py`) now
   reproduces the entire read/prediction golden byte-for-byte (2398 cases, 0
   disagreements, `verify_independent.py`), and the write commands are
   corroborated by independent decode + invariant checks (43 checks, 0
   disagreements). Remaining: a full independent *encoder* would let the write
   golden be byte-*generated* rather than corroborated, and random-garbage
   adversarial error bytes are held to the reject-contract rather than
   byte-exact (they are not spec-pinned). These are refinements, not open
   fairness holes on the prediction surface.
2. **200M-token calibration is not yet measured.** The design maximizes the
   token multipliers (blind edge iteration on an all-or-nothing hidden gate;
   ~21k lines re-read per cycle; ASan debugging), but the only proof is a
   high-effort agent pass token count. Deepen by widening regression breadth and
   interaction depth (more keystones, deeper chains), not by padding, if a pass
   plateaus short.
3. **Mid-model easiness check** (should NOT clear the gate in ~30-40 min) is
   likewise pending agent tooling.
4. **MSan** is configured in-tree but excluded from the graded build to fit
   `build_runtime_sec`; ASan+UBSan are graded. Re-benchmark before enabling.
5. **Memorization surface.** CRC-32, base32, LEB128, LZ77 are standard; the
   graded difficulty is kept in the custom container invariants, the dict/delta
   codecs, the query language, cross-command canonical output, and the
   interactions -- not in reimplementing a textbook algorithm.
