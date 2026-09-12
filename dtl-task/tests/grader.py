#!/usr/bin/env python3
"""grader.py -- dual-gate grader for the DTL conformance task.

Grades a candidate DTL toolkit tree against SPEC.md via two objective gates:

  A. Conformance (differential, byte-exact): the candidate's `dtl` must
     reproduce, for every corpus input x every graded command, the sealed
     golden fingerprint (tests/golden_matrix.json), byte-for-byte after the
     canonicalization in matrix.py.

  B. Safety (sanitizer + fuzz): the candidate built under Clang
     AddressSanitizer + UndefinedBehaviorSanitizer must run the whole
     conformance matrix AND replay every shipped fuzz seed corpus with no
     sanitizer error and no crash.

The score is 1.0 iff the build succeeds AND both gates pass; otherwise 0.0.
A numeric conformance fraction is always reported for signal. Results are
always emitted (verifier_report.json / reward.json / reward.txt) even on an
internal error -- the grader never withholds a measurement.

Usage:
    grader.py [APP_DIR]
Environment:
    DTL_SEED   sealed device-key seed (default: sealed constant below)
    APP_DIR    candidate tree (default: arg1, else ../environment/app)
    OUT_DIR    where to write reports (default: cwd)
    JOBS       ninja parallelism (default: nproc)
    SKIP_FUZZ  if set to 1, skip the fuzz-replay half of gate B (CI shortcut)
"""
import atexit, json, os, shutil, subprocess, sys, tempfile, hashlib, multiprocessing

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import matrix  # noqa: E402

# Sealed device-key seed. In the shipped verifier image this is overridden by
# the DTL_SEED environment variable baked into the image and never exposed to
# the candidate. (The graded outputs are seed-independent by construction; the
# seal is defence in depth.)
DEFAULT_SEED = "DTL-SEALED-9f3a2c7e51b0f4a86d2c19e7"

OUT_DIR = os.environ.get("OUT_DIR", os.getcwd())
REPORT = os.path.join(OUT_DIR, "verifier_report.json")
REWARD_JSON = os.path.join(OUT_DIR, "reward.json")
REWARD_TXT = os.path.join(OUT_DIR, "reward.txt")

_state = {
    "reward": 0.0,
    "gate": {"correctness_passed": False, "hidden_passed": False},
    "build_ok": False,
    "conformance": {"passed": 0, "total": 0, "fraction": 0.0, "all_pass": False,
                    "failures": []},
    "safety": {"matrix_clean": None, "fuzz_clean": None, "clean": False,
               "errors": []},
    "error": None,
    "notes": [],
}


def _emit():
    build_ok = bool(_state["build_ok"])
    safety_clean = bool(_state["safety"]["clean"])
    conf = _state["conformance"]
    hidden_passed = bool(conf["all_pass"])
    # The single gate: the build succeeds AND every hidden case matches
    # byte-for-byte AND the sanitizer/fuzz safety corpus is clean.
    correctness = bool(build_ok and hidden_passed and safety_clean)
    _state["gate"]["correctness_passed"] = correctness
    _state["gate"]["hidden_passed"] = hidden_passed
    _state["reward"] = 1.0 if correctness else 0.0
    # Flat reward.json: every contract key on every code path (build failure,
    # crash, gate red, success). reward.txt is the same predicate as 0/1.
    reward = {
        "correctness_passed": correctness,
        "conformance_fraction": conf.get("fraction", 0.0),
        "conformance_passed": conf.get("passed", 0),
        "conformance_total": conf.get("total", 0),
        "hidden_passed": hidden_passed,
        "safety_clean": safety_clean,
        "build_ok": build_ok,
        "error": _state.get("error") or "",
    }
    try:
        with open(REPORT, "w") as f:
            json.dump(_state, f, indent=2, sort_keys=True)
        with open(REWARD_JSON, "w") as f:
            json.dump(reward, f, sort_keys=True)
        with open(REWARD_TXT, "w") as f:
            f.write("1" if correctness else "0")
    except Exception as e:  # pragma: no cover
        sys.stderr.write(f"grader: failed to emit report: {e}\n")


atexit.register(_emit)


def run(cmd, cwd=None, timeout=1500, env=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, timeout=timeout,
                          env=env)


def verify_integrity():
    refs = os.path.join(HERE, "refs.sha256")
    if not os.path.exists(refs):
        _state["notes"].append("refs.sha256 absent; skipping integrity check")
        return
    bad = []
    for line in open(refs):
        line = line.strip()
        if not line:
            continue
        want, path = line.split(None, 1)
        full = os.path.join(HERE, path)
        try:
            got = hashlib.sha256(open(full, "rb").read()).hexdigest()
        except Exception:
            bad.append(path + " (missing)")
            continue
        if got != want:
            bad.append(path + " (hash mismatch)")
    if bad:
        raise RuntimeError("integrity check failed: " + ", ".join(bad[:5]))
    _state["notes"].append("integrity: corpus + golden verified against refs.sha256")


def build_tree(src, build_dir, seed, jobs, asan_too=True):
    """Configure + build `dtl` (and dtl_asan) for a tree. Returns bin dir."""
    os.makedirs(build_dir, exist_ok=True)
    cfg = run(["cmake", "-S", src, "-B", build_dir, "-G", "Ninja",
               "-DCMAKE_C_COMPILER=clang", f"-DDTL_SEED={seed}"])
    if cfg.returncode != 0:
        raise RuntimeError("cmake configure failed:\n" + cfg.stderr.decode()[-2000:])
    targets = ["dtl"] + (["dtl_asan"] if asan_too else [])
    b = run(["ninja", "-C", build_dir, f"-j{jobs}"] + targets)
    if b.returncode != 0:
        raise RuntimeError("ninja build failed:\n" + b.stderr.decode()[-3000:])
    return build_dir


def grade_conformance(dtl, corpus, work):
    golden = json.load(open(os.path.join(HERE, "golden_matrix.json")))
    got = matrix.run_matrix(dtl, corpus, work)
    failures = []
    for k in sorted(golden):
        if got.get(k) != golden[k]:
            failures.append(k)
    # extra keys the candidate produced but golden lacks (schema drift)
    for k in got:
        if k not in golden:
            failures.append("EXTRA:" + k)
    total = len(golden)
    passed = total - len([f for f in failures if not f.startswith("EXTRA:")])
    _state["conformance"].update(
        passed=passed, total=total,
        fraction=round(passed / total, 6) if total else 0.0,
        all_pass=(len(failures) == 0),
        failures=failures[:60])
    return len(failures) == 0


def safety_matrix(dtl_asan, corpus, work):
    """Run the whole matrix under ASan/UBSan; flag crashes / sanitizer errors."""
    env = dict(os.environ)
    env["ASAN_OPTIONS"] = "abort_on_error=1:detect_leaks=0:exitcode=86"
    env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=0"
    r = matrix.Runner(dtl_asan, corpus, work)
    dtl_dir = os.path.join(corpus, "dtl")
    errs = []

    def check(args, timeout=60):
        try:
            p = subprocess.run([dtl_asan] + args, capture_output=True,
                               timeout=timeout, env=env)
        except subprocess.TimeoutExpired:
            errs.append(f"TIMEOUT: {' '.join(args[:2])}")
            return
        se = p.stderr
        if p.returncode >= 128 or p.returncode == 86 or \
           b"AddressSanitizer" in se or b"runtime error:" in se or \
           b"UndefinedBehaviorSanitizer" in se:
            first = next((l for l in se.splitlines()
                          if b"ERROR" in l or b"runtime error" in l), se[:120])
            errs.append(f"{' '.join(args[:2])} rc={p.returncode}: {first.decode(errors='replace')[:160]}")

    files = sorted(f for f in os.listdir(dtl_dir) if f.endswith(".dtl"))
    reads = ["dump", "decode", "stats", "index", "validate", "timeline", "verify"]
    for fn in files:
        p = os.path.join(dtl_dir, fn)
        for cmd in reads:
            check([cmd, p])
        check(["export", p, "csv"]); check(["export", p, "json"])
        check(["verify", p, "--key", matrix.KEY])
        for q in matrix.QUERIES:
            check(["query", q, p])
        for fld in matrix.TOPK_FIELDS:
            check(["topk", p, fld, "0"])
        if fn == "edge_manyrec.dtl":
            check(["topk", p, "battery.pct", "3"])
            check(["topk", p, "battery.pct", "2"])
            check(["topk", p, "heartbeat.seq", "4"])
        for c in matrix.REPACK_CODECS:
            check(["repack", p, os.path.join(work, "a.rp"), str(c)])
        check(["dedup", p, os.path.join(work, "a.dd")])
        check(["sample", p, os.path.join(work, "a.sm"), "3", "5"])
        check(["select", "seq != 0", p, os.path.join(work, "a.sl")])
        check(["sign", p, os.path.join(work, "a.sg"), "--key", matrix.KEY])
        sd = os.path.join(work, "a.spl"); os.makedirs(sd, exist_ok=True)
        check(["split", p, sd, "p"])
        check(["diff", p, os.path.join(dtl_dir, files[0])])
    csv_dir = os.path.join(corpus, "csv")
    for cf in sorted(os.listdir(csv_dir)) if os.path.isdir(csv_dir) else []:
        check(["import", os.path.join(csv_dir, cf), os.path.join(work, "a.ic")])
    json_dir = os.path.join(corpus, "json")
    for jf in sorted(os.listdir(json_dir)) if os.path.isdir(json_dir) else []:
        check(["import-json", os.path.join(json_dir, jf), os.path.join(work, "a.ij")])
    # adversarial-robustness corpus: every crafted-malformed input, across the
    # read + repack surface, must be sanitizer-clean (no crash, no UB, no OOB).
    adv_dir = os.path.join(corpus, "adv", "dtl")
    adv_n = 0
    for fn in sorted(os.listdir(adv_dir)) if os.path.isdir(adv_dir) else []:
        if not fn.endswith(".dtl"):
            continue
        adv_n += 1
        p = os.path.join(adv_dir, fn)
        for args in (["decode", p], ["dump", p], ["stats", p], ["index", p],
                     ["validate", p], ["timeline", p], ["verify", p],
                     ["export", p, "csv"], ["export", p, "json"],
                     ["query", "seq > 0", p],
                     ["repack", p, os.path.join(work, "a.arp4"), "4"],
                     ["repack", p, os.path.join(work, "a.arp2"), "2"],
                     ["repack", p, os.path.join(work, "a.arp6"), "6"]):
            check(args)
    _state["safety"]["adversarial_inputs"] = adv_n
    _state["safety"]["matrix_clean"] = (len(errs) == 0)
    _state["safety"]["errors"].extend(errs[:40])
    return len(errs) == 0


def safety_fuzz(app_dir, work, seed, jobs):
    """Build the libFuzzer harnesses under ASan+UBSan and replay seed corpora."""
    # SKIP_FUZZ is a LOCAL-ONLY convenience: it is honoured only when DTL_LOCAL=1
    # is also set. The verifier image never sets DTL_LOCAL, so the graded run
    # always fuzzes -- the sanitizer+fuzz half is the point of gate B.
    if os.environ.get("SKIP_FUZZ") == "1" and os.environ.get("DTL_LOCAL") == "1":
        _state["safety"]["fuzz_clean"] = True
        _state["notes"].append("SKIP_FUZZ honoured (DTL_LOCAL=1, local run only)")
        return True
    build = os.path.join(work, "fuzzbuild"); out = os.path.join(work, "fuzzout")
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ)
    env.update(SRC=app_dir, OUT=out, WORK=build, CC="clang", CXX="clang++",
               DTL_SEED=seed,
               CFLAGS="-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined,fuzzer-no-link",
               CXXFLAGS="-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined,fuzzer-no-link",
               LIB_FUZZING_ENGINE="-fsanitize=address,undefined,fuzzer")
    bs = os.path.join(app_dir, ".clusterfuzzlite", "build.sh")
    if not os.path.exists(bs):
        _state["safety"]["fuzz_clean"] = True
        _state["notes"].append("no .clusterfuzzlite/build.sh; fuzz replay skipped")
        return True
    b = run(["bash", bs], env=env, timeout=1200)
    if b.returncode != 0:
        _state["safety"]["fuzz_clean"] = False
        _state["safety"]["errors"].append("fuzz build failed:\n" + b.stderr.decode()[-1500:])
        return False
    errs = []
    renv = dict(os.environ)
    renv["ASAN_OPTIONS"] = "abort_on_error=1:detect_leaks=0"
    renv["UBSAN_OPTIONS"] = "halt_on_error=1"
    corp = os.path.join(app_dir, "fuzz", "corpus")
    for h in ["container_fuzzer", "query_fuzzer", "codec_fuzzer",
              "protocol_fuzzer", "report_fuzzer"]:
        hb = os.path.join(out, h); seeds = os.path.join(corp, h)
        if not os.path.exists(hb):
            errs.append(f"{h}: harness not built"); continue
        args = [hb, "-runs=0"] + ([seeds] if os.path.isdir(seeds) else [])
        try:
            p = subprocess.run(args, capture_output=True, timeout=300, env=renv)
        except subprocess.TimeoutExpired:
            errs.append(f"{h}: replay timeout"); continue
        if p.returncode != 0:
            first = next((l for l in p.stderr.splitlines() if b"ERROR" in l or b"runtime error" in l), p.stderr[:120])
            errs.append(f"{h} rc={p.returncode}: {first.decode(errors='replace')[:160]}")
    _state["safety"]["fuzz_clean"] = (len(errs) == 0)
    _state["safety"]["errors"].extend(errs[:20])
    return len(errs) == 0


def main():
    seed = os.environ.get("DTL_SEED", DEFAULT_SEED)
    jobs = os.environ.get("JOBS") or str(multiprocessing.cpu_count())
    app = (sys.argv[1] if len(sys.argv) > 1 else
           os.environ.get("APP_DIR") or os.path.join(HERE, "..", "environment", "app"))
    app = os.path.abspath(app)
    corpus = os.path.join(HERE, "corpus")
    work = tempfile.mkdtemp(prefix="dtlgrade_")
    _state["notes"].append(f"grading tree: {app}")
    try:
        verify_integrity()
        # Bundle self-check: prove the golden read/prediction surface equals the
        # independent from-SPEC implementation (not just "whatever the oracle
        # does"). Non-gating for the candidate, but a bundle-integrity assertion.
        try:
            ir = run(["python3", os.path.join(HERE, "verify_independent.py")], timeout=300)
            _state["independent_check"] = {
                "passed": ir.returncode == 0,
                "summary": ir.stdout.decode(errors="replace").strip()[-300:]}
            if ir.returncode != 0:
                _state["notes"].append("WARNING: independent read-surface check failed")
        except Exception as e:
            _state["independent_check"] = {"passed": None, "summary": str(e)}
        bin_dir = build_tree(app, os.path.join(work, "build"), seed, jobs, asan_too=True)
        _state["build_ok"] = True
        # Gate A: conformance
        grade_conformance(os.path.join(bin_dir, "dtl"), corpus,
                          os.path.join(work, "conf"))
        # Gate B: safety (matrix under ASan + fuzz replay)
        sm = safety_matrix(os.path.join(bin_dir, "dtl_asan"), corpus,
                           os.path.join(work, "safe"))
        sf = safety_fuzz(app, work, seed, jobs)
        _state["safety"]["clean"] = bool(sm and sf)
    except Exception as e:
        _state["error"] = str(e)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    # summary line to stdout
    c = _state["conformance"]; s = _state["safety"]
    print(f"conformance {c['passed']}/{c['total']} ({c['fraction']*100:.1f}%)  "
          f"safety={'clean' if s['clean'] else 'FAIL'}  "
          f"build={'ok' if _state['build_ok'] else 'FAIL'}")


if __name__ == "__main__":
    main()
