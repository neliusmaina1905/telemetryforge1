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
regressions and stubs and is what the candidate edits. The upstream repository
is never modified.

Note: the upstream tree is a "v2" that also carries pre-existing planted
memory-safety bugs (a separate bug-finding eval). Those bugs are dormant on
well-formed input; the reference is ASan+UBSan clean over the entire graded
matrix (verified). The graded corpus and the safety matrix are chosen so the
reference passes gate B: in particular `topk` is graded with `n=0` (rank-all,
always in-bounds) plus small-`n` cases only on `edge_manyrec.dtl` (>=6 records),
because the reference `topk` has a latent OOB when `n > candidate_count`.

## Regression graph (all applied to `environment/app`, all spec-defined)

Each regression is a divergence from a rule pinned in `SPEC.md`. "Bites" = the
class of hidden cases that diverge.

| # | Site | Change | Spec rule | Bites | Flavor |
|---|------|--------|-----------|-------|--------|
| R1 | codec/lz77.c decode | byte-by-byte copy -> `memcpy` | 3.4 overlap-safe copy | LZ77 sections with overlapping matches | wrong bytes **and** ASan overlap (both gates) |
| R2 | codec/varint.c decode | `shift > LAST` -> `>=` | 3.3 fifth group valid | varint sections with values >= 2^28 | rejects-valid (error) |
| R3 | codec/delta.c decode | unzigzag `^(0-(z&1))` -> `^(z&1)` | 3.6 zig-zag | delta sections with negative steps | wrong bytes |
| R4 | codec/base32.c decode | pad-1 -> 3 data bytes (not 4) | 3.7 final-quantum map | base32 sections with raw_len%5==4 | wrong length (error) |
| R5 | codec/rle.c encode | run cap 255 -> allows 256 (wraps to 0) | 3.2 max run 255 | re-encode to rle of a >=256 run | wrong output bytes |
| R6 | codec/dict.c encode | dedup by length only (drop memcmp) | 3.5 content-equal dedup | any dict re-encode with >1 same-length block | wrong output bytes |
| R7 | query/eval.c | missing-field compare returns `op==NE` | 5 none never matches | `field != const` over records lacking the field | wrong record set (query + select) |
| R8 | format/container.c | drop reserved-flag-bit check | 1.1 step 3 | crafted containers with a reserved flag bit | accepts-invalid |
| R9 | format/container.c | drop reserved-section-byte check | 1.1 step 6 | crafted containers with reserved != 0 | accepts-invalid |
| R10 | report/export.c | CSV DIAG subsystem `%u` -> `%x` | 6.6 subsystem decimal | any CSV export of a DIAG record | wrong text |

Stubs (return `not implemented`; candidate re-implements from spec):
`timeline`, `topk`, `dedup`, `sample`, `import-json` (report/{timeline,topk,dedup,sample,jimport}.c).

## Dependency order / interaction chains

- Codec-decode regressions (R1-R4) bite only sections using that codec, so a
  mixed-codec container fails on exactly the records from the wrong codec: the
  byte-diff points at a symptom, and the solver must reason back to the codec.
- Encode regressions (R5, R6) surface only after re-encode+re-decode: `repack`,
  and any command that preserves a source codec (`select`/`dedup`/`sample`/
  `sign` over a container whose section uses dict/rle). Fixing a codec's decode
  can pass `dump`/`decode` yet still fail `repack` until encode conforms too.
- R7 corrupts both `query` (read) and `select` (which writes a container), so a
  query bug becomes a round-trip corruption.
- The stubs (`timeline`/`topk`/`dedup`/`sample` read decoded records) only pass
  once the codec keystones are fixed, joining implement-from-spec volume to the
  comprehension core.

## Corpus (`tests/corpus/`, sealed by `tests/refs.sha256`)

- `base_*` procedural containers (store/lz77/dict sections; KEYREF + sensitive
  DIAG for redaction).
- `edge_*` single-purpose containers from `tests/gen/mkedge.c`.
- `dec_*` codec-transcoded inputs so a *decode* hits a specific codec edge.
- `mal_*` crafted malformed containers (reserved byte/flag, bad version,
  truncated) for format-validation edges.
- `signed_42` (explicit-key HMAC), `csv/` and `json/` inputs for the importers
  (exporter output + hand-written JSON grammar-coverage files).

1414 differential cases total; the starter diverges on ~48% and fails safety.

## Validation status (reproduce with `tests/grader.py <tree>`)

- Oracle (`solution/`): conformance 1414/1414, safety clean (matrix + fuzz),
  reward 1.0.
- Starter (`environment/app/`, "nop"): conformance 736/1414, safety FAIL,
  reward 0.0.
- Golden is byte-identical under two different `DTL_SEED` values
  (seed-independence confirmed).
- `refs.sha256` integrity is checked at grade time.

## Honest caveats / remaining calibration (measure, do not reason)

1. **Independent reference.** Golden is generated from the reference
   implementation, not from a second independent implementation. To fully
   satisfy the fairness/totality check, author a second from-`SPEC.md`
   implementation (or an independently-audited golden set) and reconcile every
   disagreement into `SPEC.md`. A partial Python cross-check of CRC, header
   parse, and codec round-trips is a cheaper first step.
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
