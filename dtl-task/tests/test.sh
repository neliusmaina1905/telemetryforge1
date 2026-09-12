#!/usr/bin/env bash
# Verifier entry point for the DTL toolkit conformance task.
#
# Grades the tree the agent left at /app and writes the reward files with EVERY
# contract key on EVERY code path -- missing tree, build failure, crash
# mid-suite, gate red, or success. reward.txt is 1 exactly when the gate
# (correctness_passed) is true, computed from the same values as reward.json.
#
# Runs with no network. The Clang toolchain and every graded asset (golden
# fingerprints, hidden corpus, from-spec reference, sealed seed) are baked into
# this verifier image under /tests; nothing the grader trusts is agent-writable.
set -u

VERIFIER_DIR=/logs/verifier
mkdir -p "$VERIFIER_DIR"

# Write a complete, failing reward set up front. The grader overwrites both files
# with the measured result on its normal (atexit) path; if it dies before that,
# this stands, so a reward is never missing.
write_reward() {
    # $1 correctness(true/false) $2 frac $3 passed $4 total $5 hidden $6 safety $7 build $8 error
    printf '{"correctness_passed": %s, "conformance_fraction": %s, "conformance_passed": %s, "conformance_total": %s, "hidden_passed": %s, "safety_clean": %s, "build_ok": %s, "error": "%s"}\n' \
        "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" > "$VERIFIER_DIR/reward.json"
    if [ "$1" = "true" ]; then echo 1 > "$VERIFIER_DIR/reward.txt"; else echo 0 > "$VERIFIER_DIR/reward.txt"; fi
}
write_reward false 0.0 0 0 false false false "verifier did not complete"

# The agent's deliverable. Copy to a writable scratch tree so an out-of-tree or
# in-tree build cannot fail on a read-only mount and cannot mutate ground truth.
APP=/app
WORK=/tmp/agent_app
if [ ! -d "$APP" ]; then
    write_reward false 0.0 0 0 false false false "agent tree /app not found"
    exit 0
fi
rm -rf "$WORK"
if ! cp -a "$APP" "$WORK" 2>>"$VERIFIER_DIR/test.log"; then
    write_reward false 0.0 0 0 false false false "could not stage agent tree"
    exit 0
fi

# Grade. The grader emits reward.json / reward.txt / verifier_report.json into
# OUT_DIR on every path via an atexit hook, overwriting the fallback above.
OUT_DIR="$VERIFIER_DIR" python3 /tests/grader.py "$WORK" \
    >"$VERIFIER_DIR/grader.stdout" 2>"$VERIFIER_DIR/grader.stderr"
rc=$?

# Belt and braces: if the grader somehow left no reward.json, keep a failing one.
if [ ! -s "$VERIFIER_DIR/reward.json" ]; then
    err=$(tail -c 300 "$VERIFIER_DIR/grader.stderr" 2>/dev/null | tr -d '\n"\\' )
    write_reward false 0.0 0 0 false false false "grader emitted no reward (rc=$rc): $err"
fi

# The verifier itself always exits 0; the reward files carry the verdict.
exit 0
