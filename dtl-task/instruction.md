# Make the DTL toolkit conform to the spec

You are working in `/app`, a C99 toolkit for the DTL (Device Telemetry Log)
binary container format: a decoder, seven codecs, a query engine, a writer, and
a family of reporting and transformation commands, all behind the `dtl`
command-line front end.

The implementation is **pervasively under-conforming**. Every command is present
and compiles, but its behaviour diverges from the specification in `/app/SPEC.md`
because the shared core it is built on is wrong in many small, interacting ways:
header and section-table parsing, CRC and HMAC coverage, TLV framing, the seven
codecs (decode and encode), the record parsers, the query evaluator, the record
renderers, the container writer, and the report aggregators. A single record
parser or codec defect surfaces as wrong bytes across many commands at once, so
there is no single bug to find -- there is a system to be made conformant. Your
job is to make the toolkit conform to `SPEC.md` exactly.

## What "done" means

Your build is graded on a large **sealed** hidden corpus by two objective gates,
both of which must pass:

1. **Conformance (byte-exact).** For every hidden input and every command
   (`decode`, `dump`, `stats`, `index`, `export csv|json`, `query`, `select`,
   `validate`, `diff`, `timeline`, `topk`, `dedup`, `sample`, `merge`, `split`,
   `repack`, `sign`, `verify`, `import`, `import-json`), your `dtl` must produce
   the reference output **byte-for-byte** (stdout, the first diagnostic line of
   stderr, exit code, and the bytes of any container it writes). There is no
   tolerance.

2. **Safety.** Built under Clang AddressSanitizer + UndefinedBehaviorSanitizer,
   your toolkit must run the whole conformance corpus and replay every fuzz seed
   corpus under `fuzz/corpus/` with **no sanitizer error and no crash**.

These gates constrain each other: a change that fixes bytes but reads out of
bounds fails safety; a change that is safe but alters a byte fails conformance.

## Ground truth

`/app/SPEC.md` is the contract. It pins the container layout, CRC/HMAC coverage,
TLV framing edges, each codec's exact algorithm and edge cases, the query
grammar and its type/coercion/missing-field semantics, and every command's exact
output format -- down to field order, number formatting, separators, and
newlines. Where you must choose a behaviour, `SPEC.md` decides it.

## Local feedback is coarse

`./check.sh` builds the toolkit and runs a handful of trivial happy-path
examples plus the in-tree smoke tests. **Passing `check.sh` does not imply
passing the hidden suite** -- the graded difficulty is in edge cases and
cross-command interactions that are not represented locally. Reason from
`SPEC.md`; you cannot observe the hidden corpus.

## Build

```sh
cmake -S /app -B /app/build -G Ninja -DCMAKE_C_COMPILER=clang
ninja -C /app/build            # dtl, dtl_asan, dtl_msan, and the smokes
ctest --test-dir /app/build    # in-tree smoke tests
```

Edit the sources under `/app/src`. Do not weaken the format's safety invariants
to make bytes match; both gates are graded together.
