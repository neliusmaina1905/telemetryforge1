#!/usr/bin/env python3
"""tests/gen/mkadv.py -- adversarial DTL container generator.

Emits a large, deterministic corpus of crafted-malformed containers into
<out>/dtl/ plus a manifest.json mapping each file to the spec defect it targets.
Every input must, per SPEC.md, be REJECTED with a defined error (never crash,
never undefined behaviour, never wrongly accepted) and be memory-safe under the
sanitizers. This is the adversarial-robustness half of gate B: hardening the
parser to be simultaneously spec-correct and memory-safe on all of these is the
iteration-heavy core of the task.

Usage: mkadv.py <out-dir>
"""
import struct, os, sys, zlib, json, random

OUT = os.path.join(sys.argv[1], "dtl")
os.makedirs(OUT, exist_ok=True)
random.seed(12345)
manifest = {}

def crc8(h): return zlib.crc32(h) & 0xffffffff

def container(sections, flags=0, hmac=b""):
    hdr = bytearray(struct.pack("<IBBH", 0x014C5444, 1, flags, len(sections)))
    hdr += struct.pack("<I", crc8(bytes(hdr)))
    tbl = bytearray(); blobs = bytearray(); off = 0
    for (typ, codec, raw, blob) in sections:
        tbl += struct.pack("<HBBIII", typ, codec, 0, raw, len(blob), off)
        blobs += blob; off += len(blob)
    return bytes(hdr) + bytes(tbl) + bytes(blobs) + hmac

def store(tlv_bytes, typ=1): return (typ, 0, len(tlv_bytes), tlv_bytes)
def tlv(tag, val): return bytes([tag]) + struct.pack("<H", len(val)) + val
def hb(u, s): return tlv(0x10, struct.pack("<II", u, s))

def sec_raw(codec, blob, raw_len):
    hdr = struct.pack("<IBBH", 0x014C5444, 1, 0, 1); hdr += struct.pack("<I", crc8(hdr))
    return hdr + struct.pack("<HBBIII", 1, codec, 0, raw_len, len(blob), 0) + blob

def emit(name, data, defect):
    open(os.path.join(OUT, name), "wb").write(data); manifest[name] = defect

valid = container([store(hb(1, 2) + hb(3, 4))])
emit("adv_valid.dtl", valid, "none")   # control: accepted (kept out of "reject" checks)

# header
for i in range(4):
    b = bytearray(valid); b[i] ^= 0xFF; emit(f"adv_magic_{i}.dtl", bytes(b), "bad magic")
b = bytearray(valid); b[4] = 2; b[8:12] = struct.pack("<I", crc8(bytes(b[0:8])))
emit("adv_version.dtl", bytes(b), "bad version")
for bit in (1, 2, 4, 0x80):
    b = bytearray(valid); b[5] |= bit; b[8:12] = struct.pack("<I", crc8(bytes(b[0:8])))
    emit(f"adv_flag_{bit}.dtl", bytes(b), "reserved flag")
b = bytearray(valid); b[8] ^= 0xFF; emit("adv_crc.dtl", bytes(b), "bad crc")
for n in range(12): emit(f"adv_trunc_hdr_{n:02d}.dtl", valid[:n], "truncated header")

# section table / ranges
b = bytearray(valid); b[15] = 1; emit("adv_reserved.dtl", bytes(b), "reserved section byte")
b = bytearray(valid[:6]) + struct.pack("<H", 1000); b += struct.pack("<I", crc8(bytes(b[0:8])))
emit("adv_seccount_notable.dtl", bytes(b), "truncated table")
def hdr1():
    h = struct.pack("<IBBH", 0x014C5444, 1, 0, 1); return h + struct.pack("<I", crc8(h))
emit("adv_complen_oob.dtl", hdr1() + struct.pack("<HBBIII", 1, 0, 0, 8, 999, 0) + b"\x00" * 4, "range comp_len")
emit("adv_offset_oob.dtl", hdr1() + struct.pack("<HBBIII", 1, 0, 0, 4, 100, 0) + b"\x00" * 4, "range offset")
emit("adv_raw0.dtl", hdr1() + struct.pack("<HBBIII", 1, 0, 0, 0, 4, 0) + b"\x00" * 4, "range raw_len")
emit("adv_rawhuge.dtl", hdr1() + struct.pack("<HBBIII", 1, 0, 0, 0x7FFFFFFF, 4, 0) + b"\x00" * 4, "range raw_len")
emit("adv_codec_unknown.dtl", hdr1() + struct.pack("<HBBIII", 1, 99, 0, 4, 4, 0) + b"\x00" * 4, "bad codec")
emit("adv_hmac_short.dtl", container([store(hb(1, 2))], flags=1, hmac=b"\x00" * 8), "truncated hmac")

# TLV framing (store section)
emit("adv_tlv_lenspan.dtl", container([store(bytes([0x10]) + struct.pack("<H", 100) + b"\x00" * 4)]), "tlv truncated")
emit("adv_tlv_trunchdr.dtl", container([store(bytes([0x10, 0x05]))]), "tlv truncated")
emit("adv_tlv_unknowntag.dtl", container([store(tlv(0x7F, b"abcd"))]), "unknown tag")
emit("adv_tlv_reclenmismatch.dtl", container([store(tlv(0x10, b"\x00\x00\x00"))]), "record len mismatch")
emit("adv_tlv_zerothenshort.dtl", container([store(tlv(0x10, b"") + bytes([0x10, 0x01]))]), "tlv truncated")
# record-level: declared inner length lies
emit("adv_event_lenlie.dtl", container([store(tlv(0x12, struct.pack("<HH", 1, 50) + b"\x00" * 2))]), "record len mismatch")
emit("adv_diag_lenlie.dtl", container([store(tlv(0x13, struct.pack("<HH", 1, 50) + b"\x00" * 2))]), "record len mismatch")
emit("adv_log_lenlie.dtl", container([store(tlv(0x17, bytes([3]) + struct.pack("<H", 40) + b"x"))]), "record len mismatch")
emit("adv_config_trunc.dtl", container([store(tlv(0x18, bytes([2, 3]) + b"key"))]), "record len mismatch")
emit("adv_sensor_lenlie.dtl", container([store(tlv(0x11, struct.pack("<HB", 1, 8) + b"\x00" * 4))]), "record len mismatch")

# codec streams
emit("adv_varint_overflow.dtl", sec_raw(2, b"\xff\xff\xff\xff\xff\x7f", 64), "varint range")
emit("adv_varint_trunc.dtl", sec_raw(2, b"\x80", 64), "varint truncated")
emit("adv_varint_over64.dtl", sec_raw(2, b"\x80" * 10 + b"\x01", 64), "varint range")
emit("adv_rle_zero.dtl", sec_raw(1, b"\x00\x41", 64), "rle bad")
emit("adv_rle_odd.dtl", sec_raw(1, b"\x03", 64), "rle truncated")
emit("adv_rle_overflow.dtl", sec_raw(1, b"\xff\x41", 4), "rle range")   # run 255 into raw_len 4
emit("adv_lz77_badref.dtl", sec_raw(3, b"\x01\x00\x00", 64), "lz77 bad ref")
emit("adv_lz77_trunc.dtl", sec_raw(3, b"\x01\x00", 64), "lz77 truncated")
emit("adv_lz77_overrun.dtl", sec_raw(3, b"\x00" + b"ABCD", 2), "lz77 range")  # 4 literals into raw_len 2
emit("adv_dict_tokoob.dtl", sec_raw(4, struct.pack("<H", 1) + bytes([1, 0x41]) + struct.pack("<H", 5), 64), "dict bad token")
emit("adv_dict_tokedge.dtl", sec_raw(4, struct.pack("<H", 1) + bytes([1, 0x41]) + struct.pack("<H", 1), 64), "dict bad token")
emit("adv_dict_phraseoob.dtl", sec_raw(4, struct.pack("<H", 1) + bytes([200, 0x41]), 64), "dict truncated")
emit("adv_dict_oddtoken.dtl", sec_raw(4, struct.pack("<H", 1) + bytes([1, 0x41]) + b"\x00", 64), "dict truncated")
emit("adv_dict_overrun.dtl", sec_raw(4, struct.pack("<H", 1) + bytes([4]) + b"ABCD" + struct.pack("<H", 0), 2), "dict range")
emit("adv_b32_len.dtl", sec_raw(6, b"ABC", 64), "base32 truncated")
emit("adv_b32_badchar.dtl", sec_raw(6, b"01234567", 64), "base32 bad")
emit("adv_b32_badpad.dtl", sec_raw(6, b"A=======", 64), "base32 bad")
emit("adv_b32_overrun.dtl", sec_raw(6, b"AAAAAAAA", 2), "base32 range")   # 5 bytes into raw_len 2
emit("adv_delta_shortfirst.dtl", sec_raw(5, b"\x01\x02", 64), "delta truncated")
emit("adv_delta_trunccont.dtl", sec_raw(5, b"\x01\x00\x00\x00\x80", 64), "delta truncated")
emit("adv_delta_overflow.dtl", sec_raw(5, b"\x01\x00\x00\x00" + b"\xff\xff\xff\xff\x7f", 64), "delta range")

# records whose declared inner length overshoots the payload by a small margin
# (1..3 bytes): a robust parser rejects each; a bound that "accounts for the
# header" by a few bytes over-reads. code(2)+plen(2)+payload; section raw is
# exactly header(3)+4 so `remaining`==4 and declared len = 4+delta.
for delta in (1, 2, 3):
    body = struct.pack("<HH", 1, 2)               # event: code=1, payload_len=2
    raw = bytes([0x12]) + struct.pack("<H", 4 + delta) + body   # declared len 4+delta, 4 real
    emit(f"adv_over_event_{delta}.dtl", container([store(raw)]), "record len mismatch")
# varint stream that decodes to more bytes than raw_len (raw_len not a multiple of 4)
emit("adv_varint_expand.dtl", sec_raw(2, b"\x01\x01", 6), "varint range")

# more record-length lies, one per variable-length record type
emit("adv_keyref_lenlie.dtl", container([store(tlv(0x19, bytes([1, 40]) + b"x"))]), "record len mismatch")
emit("adv_config_klenoob.dtl", container([store(tlv(0x18, bytes([1, 40]) + b"key"))]), "record len mismatch")
emit("adv_sensor_countoob.dtl", container([store(tlv(0x11, struct.pack("<HB", 1, 255) + b"\x00" * 4))]), "record len mismatch")
emit("adv_fw_short.dtl", container([store(tlv(0x1A, b"\x00" * 10))]), "record len mismatch")
emit("adv_geo_short.dtl", container([store(tlv(0x14, b"\x00" * 8))]), "record len mismatch")
# multi-section adversarial: a good section then a malformed one
good = store(hb(1, 2))
badcodec = (2, 3, 8, b"\x01\x00")   # lz77 blob that under-produces
emit("adv_multi_secondbad.dtl", container([good, badcodec]), "codec bad")
# a section whose declared raw_len disagrees with what the codec produces
emit("adv_store_rawmismatch.dtl", hdr1() + struct.pack("<HBBIII", 1, 0, 0, 16, 4, 0) + b"ABCD", "range raw_len")
# reserved flag on a container that is otherwise fine, valid CRC
b = bytearray(valid); b[5] = 0x03; b[8:12] = struct.pack("<I", crc8(bytes(b[0:8])))
emit("adv_flag_lowbit_plus.dtl", bytes(b), "reserved flag")

# fuzz-style mutations of the valid container (broad, deterministic)
base_variants = [valid,
                 container([store(hb(1, 2)), (2, 3, 8, b"\x00" * 8)]),
                 container([store(tlv(0x14, b"\x00" * 12) + tlv(0x15, b"\x00" * 7))])]
for i in range(220):
    src = bytearray(base_variants[i % len(base_variants)])
    for _ in range(random.randint(1, 6)):
        src[random.randrange(len(src))] = random.randrange(256)
    emit(f"adv_rand_{i:03d}.dtl", bytes(src), "random mutation")
# truncations at every prefix length of the valid container
for i, n in enumerate(range(0, len(valid), max(1, len(valid) // 40))):
    emit(f"adv_prefix_{i:03d}.dtl", valid[:n], "truncated")
# random small garbage buffers
for i in range(60):
    emit(f"adv_garbage_{i:03d}.dtl",
         bytes(random.randrange(256) for _ in range(random.randint(0, 48))), "garbage")

json.dump(manifest, open(os.path.join(os.path.dirname(OUT), "adv_manifest.json"), "w"),
          indent=0, sort_keys=True)
print(f"mkadv: emitted {len(manifest)} adversarial inputs")
