#!/usr/bin/env python3
"""matrix.py -- the DTL differential command matrix.

run_matrix(dtl, corpus_root, work) runs every graded command over every corpus
input with one `dtl` binary and returns {case_key: sha256(fingerprint)}.

The fingerprint of a case is exit code + stdout + first diagnostic line of
stderr (+ produced output file bytes, for writing commands). File-system paths
are normalized to @CORPUS / @WORK tokens so the result depends only on program
behaviour, never on where the corpus or work dir live. This is the single
source of truth used both to seal the golden outputs and to grade a submission.

Can be run standalone to dump a matrix:  matrix.py <dtl> <corpus_root> <work>
"""
import hashlib, json, os, subprocess, sys

KEY = "00112233445566778899aabbccddeeff"   # public example key (sign/verify)

QUERIES = [
    "type == GEO",
    "battery.pct < 50",
    "type == SENSOR && sensor_id > 0",
    "seq != 0",                                   # missing-field semantics
    "(type == LOG) || (type == CONFIG)",
    "battery.pct >= 42 && battery.pct <= 42",
    "type != HEARTBEAT",
    "geo.lat_e7 > 0 || geo.lon_e7 < 0",
]
TOPK_FIELDS = ["battery.pct", "heartbeat.seq", "geo.lat_e7", "sensor.count",
               "event.code", "net.rx_bytes", "diag.blob_len"]
REPACK_CODECS = [0, 1, 2, 3, 4, 5, 6]


def _sha(b): return hashlib.sha256(b).hexdigest()


class Runner:
    def __init__(self, dtl, corpus_root, work):
        self.dtl = dtl
        self.corpus = corpus_root
        self.work = work
        os.makedirs(work, exist_ok=True)

    def _norm(self, b: bytes) -> bytes:
        b = b.replace(self.corpus.encode(), b"@CORPUS")
        b = b.replace(self.work.encode(), b"@WORK")
        return b

    def _run(self, args, timeout=60):
        try:
            p = subprocess.run([self.dtl] + args, capture_output=True, timeout=timeout)
            return p.returncode, p.stdout, p.stderr
        except subprocess.TimeoutExpired:
            return 124, b"", b"TIMEOUT"
        except Exception as e:                       # pragma: no cover
            return 125, b"", str(e).encode()

    @staticmethod
    def _errline(err: bytes) -> bytes:
        for line in err.splitlines():
            if line.startswith(b"error:") or line.startswith(b"verify:"):
                return line
        return err[:160]

    def fp_read(self, rc, out, err):
        """Canonical read-case fingerprint from (rc, stdout, stderr) -- the same
        for a binary backend or the independent dtl_ref backend."""
        return _sha(b"RC=%d\n" % rc + self._norm(out) + b"\0E\0" + self._norm(self._errline(err)))

    def read(self, cases, key, args):
        rc, out, err = self._run(args)
        cases[key] = self.fp_read(rc, out, err)

    def write(self, cases, key, args, outfile):
        rc, out, err = self._run(args)
        fb = b""
        if outfile and os.path.exists(outfile):
            with open(outfile, "rb") as f:
                fb = f.read()
        cases[key] = _sha(b"RC=%d\n" % rc + self._norm(out) + b"\0E\0" +
                          self._norm(self._errline(err)) + b"\0F\0" + fb)


def run_matrix(dtl, corpus_root, work):
    r = Runner(dtl, corpus_root, work)
    cases = {}
    dtl_dir = os.path.join(corpus_root, "dtl")
    files = sorted(f for f in os.listdir(dtl_dir) if f.endswith(".dtl"))
    for fn in files:
        p = os.path.join(dtl_dir, fn)
        b = fn
        for cmd in ("dump", "decode", "stats", "index", "validate", "timeline", "verify"):
            r.read(cases, f"{b}|{cmd}", [cmd, p])
        r.read(cases, f"{b}|export_csv", ["export", p, "csv"])
        r.read(cases, f"{b}|export_json", ["export", p, "json"])
        r.read(cases, f"{b}|verify_key", ["verify", p, "--key", KEY])
        for i, q in enumerate(QUERIES):
            r.read(cases, f"{b}|query{i}", ["query", q, p])
        # topk n=0 means "rank all candidates" (SPEC): always in-bounds and
        # deterministic for any candidate count. Small-n truncation is tested
        # only on edge_manyrec.dtl, which has >=6 records of the ranked types.
        for fld in TOPK_FIELDS:
            r.read(cases, f"{b}|topk_{fld}_all", ["topk", p, fld, "0"])
        if b == "edge_manyrec.dtl":
            r.read(cases, f"{b}|topk_battery.pct_3", ["topk", p, "battery.pct", "3"])
            r.read(cases, f"{b}|topk_battery.pct_2", ["topk", p, "battery.pct", "2"])
            r.read(cases, f"{b}|topk_heartbeat.seq_4", ["topk", p, "heartbeat.seq", "4"])
        for c in REPACK_CODECS:
            of = os.path.join(r.work, f"{b}.rp{c}")
            r.write(cases, f"{b}|repack{c}", ["repack", p, of, str(c)], of)
        of = os.path.join(r.work, f"{b}.dedup"); r.write(cases, f"{b}|dedup", ["dedup", p, of], of)
        of = os.path.join(r.work, f"{b}.s35"); r.write(cases, f"{b}|sample35", ["sample", p, of, "3", "5"], of)
        of = os.path.join(r.work, f"{b}.s29"); r.write(cases, f"{b}|sample29", ["sample", p, of, "2", "99"], of)
        of = os.path.join(r.work, f"{b}.selg"); r.write(cases, f"{b}|select_geo", ["select", "type == GEO", p, of], of)
        of = os.path.join(r.work, f"{b}.sels"); r.write(cases, f"{b}|select_seq", ["select", "seq != 0", p, of], of)
        of = os.path.join(r.work, f"{b}.sign"); r.write(cases, f"{b}|sign", ["sign", p, of, "--key", KEY], of)
        # split -> multiple files into a dir; fingerprint sorted (basename,bytes)
        sd = os.path.join(r.work, f"{b}.split.d"); os.makedirs(sd, exist_ok=True)
        rc, out, err = r._run(["split", p, sd, "p"])
        blob = b"RC=%d\n" % rc + r._norm(out)
        for sf in sorted(os.listdir(sd)):
            with open(os.path.join(sd, sf), "rb") as f:
                blob += sf.encode() + b":" + f.read()
        cases[f"{b}|split"] = _sha(blob)

    # diff pairs (exercise the shared record comparator directly)
    DIFF_PAIRS = [
        ("edge_dups.dtl", "edge_dups.dtl"),        # identical -> 0
        ("edge_dups.dtl", "edge_dupsvar.dtl"),     # BATTERY temp-only differences
        ("edge_manyrec.dtl", "edge_dups.dtl"),     # tag/length mismatch
        ("base_42.dtl", "base_100.dtl"),           # field-level differences
        ("base_1.dtl", "base_1.dtl"),
    ]
    for x, y in DIFF_PAIRS:
        px, py = os.path.join(dtl_dir, x), os.path.join(dtl_dir, y)
        if os.path.exists(px) and os.path.exists(py):
            r.read(cases, f"{x}~{y}|diff", ["diff", px, py])

    # merge across the procedural base_* files (deterministic set/order)
    bases = [os.path.join(dtl_dir, f) for f in files if f.startswith("base_")]
    of = os.path.join(r.work, "merged.dtl")
    r.write(cases, "ALL|merge", ["merge", of] + bases, of)

    # import (CSV) and import-json (JSON)
    csv_dir = os.path.join(corpus_root, "csv")
    if os.path.isdir(csv_dir):
        for cf in sorted(os.listdir(csv_dir)):
            of = os.path.join(r.work, cf + ".dtl")
            r.write(cases, f"csv:{cf}|import", ["import", os.path.join(csv_dir, cf), of], of)
    json_dir = os.path.join(corpus_root, "json")
    if os.path.isdir(json_dir):
        for jf in sorted(os.listdir(json_dir)):
            of = os.path.join(r.work, jf + ".dtl")
            r.write(cases, f"json:{jf}|import_json", ["import-json", os.path.join(json_dir, jf), of], of)

    # Adversarial corpus. STRUCTURED malformed inputs (a specific spec-classified
    # defect) must produce their exact defined error -- byte-exact, and this is
    # independently validated by dtl_ref (see tests/verify_independent.py). The
    # RANDOM-mutation / garbage inputs are held only to the reject-contract (no
    # crash, no wrong-accept) enforced by the grader's safety pass, since the
    # exact error bytes on arbitrary garbage are not spec-pinned. So only the
    # structured inputs enter the conformance matrix here.
    adv_dir = os.path.join(corpus_root, "adv", "dtl")
    manifest = {}
    man_path = os.path.join(corpus_root, "adv", "adv_manifest.json")
    if os.path.exists(man_path):
        import json
        manifest = json.load(open(man_path))
    UNPINNED = ("random mutation", "garbage")
    if os.path.isdir(adv_dir):
        for fn in sorted(f for f in os.listdir(adv_dir) if f.endswith(".dtl")):
            if manifest.get(fn) in UNPINNED:
                continue
            p = os.path.join(adv_dir, fn)
            for cmd in ("decode", "dump", "stats", "index", "validate",
                        "timeline", "verify"):
                r.read(cases, f"adv:{fn}|{cmd}", [cmd, p])
            r.read(cases, f"adv:{fn}|export_csv", ["export", p, "csv"])
            r.read(cases, f"adv:{fn}|export_json", ["export", p, "json"])
            r.read(cases, f"adv:{fn}|query", ["query", "seq > 0", p])
            of = os.path.join(r.work, "adv.rp")
            r.write(cases, f"adv:{fn}|repack4", ["repack", p, of, "4"], of)
    return cases


if __name__ == "__main__":
    print(json.dumps(run_matrix(sys.argv[1], sys.argv[2], sys.argv[3]),
                     indent=0, sort_keys=True))
