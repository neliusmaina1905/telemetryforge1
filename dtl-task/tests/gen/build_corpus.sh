#!/bin/bash
# build_corpus.sh -- deterministically populate the hidden DTL corpus.
#
# Usage: build_corpus.sh <oracle-bin-dir> <mkedge-bin> <out-corpus-dir>
#   <oracle-bin-dir> must contain `dtl` and `dtl_gen_corpus` built from the
#   reference (solution) tree. All inputs are byte-deterministic.
set -eu
BIN="$1"; MKEDGE="$2"; OUT="$3"
DTL="$BIN/dtl"; GEN="$BIN/dtl_gen_corpus"
rm -rf "$OUT"; mkdir -p "$OUT/dtl" "$OUT/csv" "$OUT/json"

# --- base procedural containers (store/lz77/dict sections; redaction material)
for s in 1 3 7 13 42 77 100 255 256 1000 4096 65535 65536 314159 1000003; do
    "$GEN" "$s" "$OUT/dtl/base_$s.dtl" >/dev/null
done

# --- edge store containers (single-purpose) -------------------------------
for k in bigval descend overlap run256 dictcollide smalldiag manyrec dups dupsvar; do
    "$MKEDGE" "$k" "$OUT/dtl/edge_$k.dtl" >/dev/null
done

# --- codec-exercising inputs: transcode edges/bases so a *decode* of the
#     result hits a specific codec edge. (Encode-side edges are exercised by
#     the command matrix running repack/select/... on these inputs.)
#     ids: store0 rle1 varint2 lz773 dict4 delta5 base326
"$DTL" repack "$OUT/dtl/edge_bigval.dtl"  "$OUT/dtl/dec_varint.dtl"  2 >/dev/null   # varint 5-byte value
"$DTL" repack "$OUT/dtl/edge_bigval.dtl"  "$OUT/dtl/dec_delta_b.dtl" 5 >/dev/null   # delta sign
"$DTL" repack "$OUT/dtl/edge_descend.dtl" "$OUT/dtl/dec_delta.dtl"   5 >/dev/null   # delta negative steps
"$DTL" repack "$OUT/dtl/edge_overlap.dtl" "$OUT/dtl/dec_lz77.dtl"    3 >/dev/null   # lz77 overlapping match
for s in 7 42 100; do
    "$DTL" repack "$OUT/dtl/base_$s.dtl"  "$OUT/dtl/dec_base32_$s.dtl" 6 >/dev/null # base32 tail quantum
    "$DTL" repack "$OUT/dtl/base_$s.dtl"  "$OUT/dtl/dec_rle_$s.dtl"    1 >/dev/null
    "$DTL" repack "$OUT/dtl/base_$s.dtl"  "$OUT/dtl/dec_lz77_$s.dtl"   3 >/dev/null
    "$DTL" repack "$OUT/dtl/base_$s.dtl"  "$OUT/dtl/dec_dict_$s.dtl"   4 >/dev/null
done

# --- signed container (explicit key) --------------------------------------
"$DTL" sign "$OUT/dtl/base_42.dtl" "$OUT/dtl/signed_42.dtl" --key 00112233445566778899aabbccddeeff >/dev/null

# --- crafted malformed containers (format-validation edges) ---------------
python3 - "$OUT/dtl/base_42.dtl" "$OUT/dtl" <<'PY'
import sys, zlib
src = open(sys.argv[1], "rb").read(); d = sys.argv[2]
a = bytearray(src); a[15] = 0x01                       # section reserved byte != 0
open(f"{d}/mal_reserved.dtl", "wb").write(a)
c = bytearray(src); c[5] |= 0x02                       # reserved flag bit set...
crc = zlib.crc32(bytes(c[0:8])) & 0xffffffff           # ...with a valid header CRC
c[8:12] = crc.to_bytes(4, "little")
open(f"{d}/mal_flag.dtl", "wb").write(c)
b = bytearray(src); b[4] = 0x02                         # unsupported version
crc = zlib.crc32(bytes(b[0:8])) & 0xffffffff
b[8:12] = crc.to_bytes(4, "little")
open(f"{d}/mal_version.dtl", "wb").write(b)
open(f"{d}/mal_truncated.dtl", "wb").write(src[:len(src)//2])  # truncated blob region
# A dict-coded section whose sole token id equals entry_count (one past the
# last valid id): a correct decoder rejects it; an off-by-one bound reads past
# the phrase table. Hand-built valid container around a minimal dict blob.
blob = bytes([0x01,0x00,  0x01,0x41,  0x01,0x00])   # entry_count=1; phrase "A"; token id=1
hdr = bytearray([0x44,0x54,0x4C,0x01, 0x01, 0x00, 0x01,0x00])   # magic,ver,flags,section_count=1
crc = zlib.crc32(bytes(hdr)) & 0xffffffff
hdr += crc.to_bytes(4,"little")
tbl = bytearray()
tbl += (1).to_bytes(2,"little")        # type
tbl += bytes([0x04, 0x00])             # codec_id=dict, reserved
tbl += (1).to_bytes(4,"little")        # raw_len
tbl += (len(blob)).to_bytes(4,"little")# comp_len
tbl += (0).to_bytes(4,"little")        # offset
open(f"{d}/mal_dicttoken.dtl","wb").write(bytes(hdr)+bytes(tbl)+blob)
PY

# --- import inputs: exact exporter output (round-trippable) ----------------
for s in 42 100; do
    "$DTL" export "$OUT/dtl/base_$s.dtl" csv  > "$OUT/csv/exp_$s.csv"
    "$DTL" export "$OUT/dtl/base_$s.dtl" json > "$OUT/json/exp_$s.json"
done

# --- hand-written JSON edge inputs for import-json (grammar coverage) ------
cat > "$OUT/json/edge_escapes.json" <<'JSON'
[
  {"index":0,"tag":23,"type":"LOG","severity":3,"msg":"tab\tnl\nquote\"back\\slash end"},
  {"tag":16,"uptime_s":4294967295,"seq":0},
  {"tag":24,"pairs":{"k1":"v1","k2":"","empty":"x"}},
  {"tag":26,"version":"1.2.3","hash_hex":"0011223344556677"}
]
JSON
cat > "$OUT/json/edge_empty.json" <<'JSON'
[]
JSON

# --- adversarial-robustness corpus (gate B): hundreds of crafted-malformed
#     containers, each of which must be REJECTED with a defined error and be
#     memory-safe under the sanitizers (SPEC sections 1-4). ------------------
python3 "$(dirname "$0")/mkadv.py" "$OUT/adv" >/dev/null

echo "conformance dtl: $(ls "$OUT/dtl" | wc -l); adversarial dtl: $(ls "$OUT/adv/dtl" | wc -l)"
