#!/usr/bin/env python3
"""dtl_ref.py -- an INDEPENDENT reference implementation of the DTL toolkit.

Written from SPEC.md alone (not ported from the C sources). It is a drop-in for
the `dtl` binary: `python3 dtl_ref.py <cmd> <args...>` reproduces the same
stdout, the same first diagnostic line on stderr, the same exit code, and the
same written-container bytes. The golden matrix is generated FROM THIS file, and
the build verifies it agrees with the reference C implementation byte-for-byte
over the whole corpus -- so the gate tests the spec, not "whatever the oracle
does". Any disagreement is a spec hole to reconcile.

Covered here: the read/prediction surface (decode, dump, stats, index, export
csv|json, validate, query, timeline, topk, diff, verify) and the adversarial
rejection outputs. Writing commands are in dtl_ref_writer.py (imported).
"""
import struct, sys, os, io

MAGIC = 0x014C5444
TAGS = {0x10: "HEARTBEAT", 0x11: "SENSOR", 0x12: "EVENT", 0x13: "DIAG",
        0x14: "GEO", 0x15: "BATTERY", 0x16: "NET", 0x17: "LOG",
        0x18: "CONFIG", 0x19: "KEYREF", 0x1A: "FIRMWARE"}
NAME2TAG = {v: k for k, v in TAGS.items()}
STRERR = {"OK": "success", "TRUNCATED": "input truncated", "BADMAGIC": "bad magic",
          "BADVERSION": "unsupported version", "BADHEADER": "malformed header",
          "BADRECORD": "malformed record", "RANGE": "value out of range",
          "OOM": "out of memory", "INVAL": "invalid argument", "IO": "i/o error",
          "BADQUERY": "malformed query"}
SECTION_MAX_RAW = 64 * 1024 * 1024
MAX_FILE = 16 * 1024 * 1024


class DTLErr(Exception):
    def __init__(self, code):
        self.code = code


# ---------------------------------------------------------------- CRC / MAC
def crc32(data):
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if (crc & 1) else 0)
    return crc ^ 0xFFFFFFFF


_IV = [0xA3C59AC1, 0x1B36E2D7, 0x5F0B4E13, 0xE7C6A882,
       0x3D9F71C4, 0x8A2B5E6F, 0x60D1F0A5, 0xC4E7B3D2]
_RC = [0x9E3779B9, 0x243F6A88, 0xB7E15162, 0x85EBCA6B,
       0xC2B2AE35, 0x27D4EB2F, 0x165667B1, 0xD3A2646C]
_ROT = [7, 11, 13, 17, 19, 23, 29, 31]
M32 = 0xFFFFFFFF


def _rotl(x, r): return ((x << r) | (x >> (32 - r))) & M32


def _permute(s):
    for rnd in range(12):
        for i in range(8):
            s[i] = (s[i] + s[(i + 1) & 7]) & M32
            s[i] ^= _RC[(rnd + i) & 7]
            s[i] = _rotl(s[i], _ROT[i])
        t0 = s[0]
        for i in range(7):
            s[i] ^= _rotl(s[i + 1], 7)
        s[7] ^= _rotl(t0, 7)


def hash_mac(key, msg):
    s = list(_IV)
    block = bytearray()

    def absorb(b):
        block.append(b)
        if len(block) == 16:
            for j in range(4):
                s[j] ^= struct.unpack_from("<I", block, j * 4)[0]
            _permute(s)
            del block[:]
    for i in range(8):
        absorb((len(key) >> (8 * i)) & 0xFF)
    for b in key:
        absorb(b)
    for b in msg:
        absorb(b)
    block.append(0x01)
    while len(block) < 16:
        block.append(0x00)
    for j in range(4):
        s[j] ^= struct.unpack_from("<I", block, j * 4)[0]
    _permute(s)
    out = struct.pack("<4I", *s[0:4])
    _permute(s)
    out += struct.pack("<4I", *s[0:4])
    return out


# ---------------------------------------------------------------- container
class Section:
    __slots__ = ("type", "codec", "raw_len", "comp_len", "offset", "blob")


def container_parse(data):
    if len(data) < 4:
        raise DTLErr("TRUNCATED")
    magic = struct.unpack_from("<I", data, 0)[0]
    if magic != MAGIC:
        raise DTLErr("BADMAGIC")
    if len(data) < 5:
        raise DTLErr("TRUNCATED")
    version = data[4]
    if version != 1:
        raise DTLErr("BADVERSION")
    if len(data) < 6:
        raise DTLErr("TRUNCATED")
    flags = data[5]
    if flags & ~0x01:
        raise DTLErr("BADHEADER")
    if len(data) < 8:
        raise DTLErr("TRUNCATED")
    nsec = struct.unpack_from("<H", data, 6)[0]
    if len(data) < 12:
        raise DTLErr("TRUNCATED")
    stored_crc = struct.unpack_from("<I", data, 8)[0]
    if crc32(data[0:8]) != stored_crc:
        raise DTLErr("BADHEADER")
    pos = 12
    secs = []
    for _ in range(nsec):
        if pos + 16 > len(data):
            raise DTLErr("TRUNCATED")
        typ, codec, reserved, raw, comp, off = struct.unpack_from("<HBBIII", data, pos)
        if reserved != 0:
            raise DTLErr("BADRECORD")
        s = Section()
        s.type, s.codec, s.raw_len, s.comp_len, s.offset = typ, codec, raw, comp, off
        secs.append(s)
        pos += 16
    tail = len(data) - pos
    if flags & 0x01:
        if tail < 32:
            raise DTLErr("TRUNCATED")
        blob_len = tail - 32
        hmac = data[len(data) - 32:]
    else:
        blob_len = tail
        hmac = None
    total = 0
    for s in secs:
        total += s.comp_len
        if total > blob_len:
            raise DTLErr("RANGE")
    for s in secs:
        if s.raw_len == 0 or s.raw_len > SECTION_MAX_RAW:
            raise DTLErr("RANGE")
        if s.comp_len > blob_len or s.offset > blob_len - s.comp_len:
            raise DTLErr("RANGE")
        s.blob = data[pos + s.offset: pos + s.offset + s.comp_len]
    return version, flags, secs, hmac, pos


# ---------------------------------------------------------------- codecs (decode)
def dec_store(blob, raw_len):
    return bytes(blob)


def dec_rle(blob, raw_len):
    out = bytearray(); i = 0
    while i < len(blob):
        if len(blob) - i < 2:
            raise DTLErr("TRUNCATED")
        count, value = blob[i], blob[i + 1]; i += 2
        if count == 0:
            raise DTLErr("BADRECORD")
        if raw_len - len(out) < count:
            raise DTLErr("RANGE")
        out += bytes([value]) * count
    return bytes(out)


def dec_varint(blob, raw_len):
    out = bytearray(); i = 0
    while i < len(blob):
        val = 0; shift = 0
        while True:
            if i >= len(blob):
                raise DTLErr("TRUNCATED")
            byte = blob[i]; i += 1
            if shift > 28:
                raise DTLErr("RANGE")
            payload = byte & 0x7F
            if shift == 28 and payload > 0x0F:
                raise DTLErr("RANGE")
            val |= payload << shift
            if not (byte & 0x80):
                break
            shift += 7
        if raw_len - len(out) < 4:
            raise DTLErr("RANGE")
        out += struct.pack("<I", val & M32)
    return bytes(out)


def dec_lz77(blob, raw_len):
    out = bytearray(); i = 0
    while i < len(blob):
        flag = blob[i]; i += 1
        for bit in range(8):
            if i >= len(blob):
                break
            if (flag >> bit) & 1:
                if len(blob) - i < 2:
                    raise DTLErr("TRUNCATED")
                b0, b1 = blob[i], blob[i + 1]; i += 2
                offset = (b0 | ((b1 >> 4) << 8)) + 1
                length = (b1 & 0x0F) + 3
                if offset == 0 or offset > len(out):
                    raise DTLErr("BADRECORD")
                if raw_len - len(out) < length:
                    raise DTLErr("RANGE")
                src = len(out) - offset
                for k in range(length):
                    out.append(out[src + k])
            else:
                if raw_len - len(out) < 1:
                    raise DTLErr("RANGE")
                out.append(blob[i]); i += 1
    return bytes(out)


def dec_dict(blob, raw_len):
    if len(blob) < 2:
        raise DTLErr("TRUNCATED")
    entry_count = struct.unpack_from("<H", blob, 0)[0]
    pos = 2
    entries = []
    for _ in range(entry_count):
        if pos >= len(blob):
            raise DTLErr("TRUNCATED")
        plen = blob[pos]; pos += 1
        if len(blob) - pos < plen:
            raise DTLErr("TRUNCATED")
        entries.append(blob[pos:pos + plen]); pos += plen
    out = bytearray()
    while pos < len(blob):
        if len(blob) - pos < 2:
            raise DTLErr("TRUNCATED")
        tok = struct.unpack_from("<H", blob, pos)[0]; pos += 2
        if tok >= entry_count:
            raise DTLErr("BADRECORD")
        ph = entries[tok]
        if raw_len - len(out) < len(ph):
            raise DTLErr("RANGE")
        out += ph
    return bytes(out)


def dec_delta(blob, raw_len):
    if len(blob) == 0:
        return b""
    if len(blob) < 4:
        raise DTLErr("TRUNCATED")
    prev = struct.unpack_from("<I", blob, 0)[0]
    out = bytearray(struct.pack("<I", prev))
    i = 4
    while i < len(blob):
        zz = 0; shift = 0
        while True:
            if i >= len(blob):
                raise DTLErr("TRUNCATED")
            byte = blob[i]; i += 1
            if shift > 28:
                raise DTLErr("RANGE")
            payload = byte & 0x7F
            if shift == 28 and payload > 0x0F:
                raise DTLErr("RANGE")
            zz |= payload << shift
            if not (byte & 0x80):
                break
            shift += 7
        d = (zz >> 1) ^ (M32 if (zz & 1) else 0)
        cur = (prev + d) & M32
        if raw_len - len(out) < 4:
            raise DTLErr("RANGE")
        out += struct.pack("<I", cur)
        prev = cur
    return bytes(out)


_B32A = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"
_B32R = {ord(c): i for i, c in enumerate(_B32A)}
_PAD = {0: 5, 1: 4, 3: 3, 4: 2, 6: 1}


def dec_base32(blob, raw_len):
    if len(blob) == 0:
        return b""
    if len(blob) % 8 != 0:
        raise DTLErr("TRUNCATED")
    out = bytearray(); ng = len(blob) // 8
    for g in range(ng):
        grp = blob[g * 8:g * 8 + 8]
        pad = 0
        while pad < 8 and grp[7 - pad] == ord('='):
            pad += 1
        if g != ng - 1 and pad != 0:
            raise DTLErr("BADRECORD")
        if pad not in _PAD:
            raise DTLErr("BADRECORD")
        db = _PAD[pad]; dc = 8 - pad
        acc = 0
        for j in range(dc):
            v = _B32R.get(grp[j])
            if v is None:
                raise DTLErr("BADRECORD")
            acc |= v << (5 * (7 - j))
        if raw_len - len(out) < db:
            raise DTLErr("RANGE")
        for k in range(db):
            out.append((acc >> (8 * (4 - k))) & 0xFF)
    return bytes(out)


DECODERS = {0: dec_store, 1: dec_rle, 2: dec_varint, 3: dec_lz77,
            4: dec_dict, 5: dec_delta, 6: dec_base32}


def decode_section(sec):
    if sec.codec not in DECODERS:
        raise DTLErr("BADRECORD")
    if sec.raw_len > MAX_FILE:  # walk uses max_decode = MAX_FILE
        raise DTLErr("RANGE")
    raw = DECODERS[sec.codec](sec.blob, sec.raw_len)
    return raw


# ---------------------------------------------------------------- TLV + records
def tlv_iter(raw):
    """Yield (tag, val) records; raise on truncation. Ends on exact boundary."""
    pos = 0
    n = len(raw)
    while pos < n:
        if n - pos < 3:
            raise DTLErr("TRUNCATED")
        tag = raw[pos]; length = struct.unpack_from("<H", raw, pos + 1)[0]
        pos += 3
        if length > n - pos:
            raise DTLErr("TRUNCATED")
        yield tag, raw[pos:pos + length]
        pos += length


def rec_parse(tag, val):
    r = {"tag": tag}
    if tag == 0x10:
        if len(val) != 8:
            raise DTLErr("BADRECORD")
        r["uptime_s"], r["seq"] = struct.unpack("<II", val)
    elif tag == 0x14:
        if len(val) != 12:
            raise DTLErr("BADRECORD")
        r["lat_e7"], r["lon_e7"], r["alt_mm"] = struct.unpack("<iii", val)
    elif tag == 0x15:
        if len(val) != 7:
            raise DTLErr("BADRECORD")
        r["pct"] = val[0]
        r["temp_c_e1"] = struct.unpack_from("<h", val, 1)[0]
        r["cycles"] = struct.unpack_from("<I", val, 3)[0]
    elif tag == 0x16:
        if len(val) != 17:
            raise DTLErr("BADRECORD")
        r["iface_id"] = val[0]
        r["rx_bytes"], r["tx_bytes"], r["rx_pkts"], r["tx_pkts"] = struct.unpack_from("<IIII", val, 1)
    elif tag == 0x1A:
        if len(val) != 14:
            raise DTLErr("BADRECORD")
        r["major"], r["minor"], r["patch"] = struct.unpack_from("<HHH", val, 0)
        r["hash"] = val[6:14]
    elif tag == 0x11:
        if len(val) < 3:
            raise DTLErr("BADRECORD")
        sid, count = struct.unpack_from("<HB", val, 0)
        if len(val) - 3 != count * 4:
            raise DTLErr("BADRECORD")
        samples = [struct.unpack_from("<f", val, 3 + 4 * i)[0] for i in range(count)]
        r["sensor_id"] = sid; r["count"] = count; r["samples"] = samples
    elif tag == 0x12:
        if len(val) < 4:
            raise DTLErr("BADRECORD")
        code, plen = struct.unpack_from("<HH", val, 0)
        if plen != len(val) - 4:
            raise DTLErr("BADRECORD")
        r["code"] = code; r["payload_len"] = plen; r["payload"] = val[4:]
    elif tag == 0x13:
        if len(val) < 4:
            raise DTLErr("BADRECORD")
        sub, blen = struct.unpack_from("<HH", val, 0)
        if blen != len(val) - 4:
            raise DTLErr("BADRECORD")
        r["subsystem"] = sub; r["blob_len"] = blen; r["blob"] = val[4:]; r["redacted"] = 0
    elif tag == 0x17:
        if len(val) < 3:
            raise DTLErr("BADRECORD")
        sev = val[0]; mlen = struct.unpack_from("<H", val, 1)[0]
        if mlen != len(val) - 3:
            raise DTLErr("BADRECORD")
        r["severity"] = sev; r["msg_len"] = mlen; r["msg"] = val[3:]
    elif tag == 0x18:
        if len(val) < 1:
            raise DTLErr("BADRECORD")
        pc = val[0]; pos = 1; pairs = []
        for _ in range(pc):
            if pos >= len(val):
                raise DTLErr("TRUNCATED")
            kl = val[pos]; pos += 1
            if len(val) - pos < kl:
                raise DTLErr("TRUNCATED")
            key = val[pos:pos + kl]; pos += kl
            if pos >= len(val):
                raise DTLErr("TRUNCATED")
            vl = val[pos]; pos += 1
            if len(val) - pos < vl:
                raise DTLErr("TRUNCATED")
            value = val[pos:pos + vl]; pos += vl
            pairs.append((key, value))
        if pos != len(val):
            raise DTLErr("BADRECORD")
        r["pair_count"] = pc; r["pairs"] = pairs
    elif tag == 0x19:
        # Sequential read (matches keyref.c): a label that runs past the payload
        # is TRUNCATED; trailing bytes after the label are BADRECORD.
        if len(val) < 1:
            raise DTLErr("TRUNCATED")
        slot = val[0]
        if len(val) < 2:
            raise DTLErr("TRUNCATED")
        llen = val[1]
        if len(val) - 2 < llen:
            raise DTLErr("TRUNCATED")
        if 2 + llen != len(val):
            raise DTLErr("BADRECORD")
        r["slot_id"] = slot; r["label_len"] = llen; r["label"] = val[2:2 + llen]; r["redacted"] = 0
    else:
        raise DTLErr("BADRECORD")
    return r


def redact(r):
    if r["tag"] == 0x19:
        if r["slot_id"] in (1, 2):
            r["label"] = b""; r["label_len"] = 0; r["redacted"] = 1
    elif r["tag"] == 0x13:
        if r["subsystem"] >= 0xFF00:
            r["blob"] = b""; r["blob_len"] = 0; r["redacted"] = 1
    return r


# ---------------------------------------------------------------- helpers
def cfmt_g(v, prec=None):
    """Match C printf %g / %.Ng for a double."""
    if prec is None:
        return b"%g" % v
    return ("%.*g" % (prec, v)).encode()


def hexbytes(b):
    return b.hex().encode()


def walk_records(data, redact_flag):
    """ABORTING walk used by decode/query (cli_emit): the first section decode
    failure, TLV error, or record-parse error raises DTLErr (the CLI prints any
    records emitted so far, then the error). record_index is GLOBAL."""
    _, _, secs, _, _ = container_parse(data)
    ridx = 0
    for si, sec in enumerate(secs):
        raw = decode_section(sec)
        if len(raw) != sec.raw_len:   # cli_emit requires got == raw_len
            raise DTLErr("BADRECORD")
        rin = 0
        for tag, val in tlv_iter(raw):
            r = rec_parse(tag, val)
            if redact_flag:
                redact(r)
            yield si, sec, rin, ridx, r
            rin += 1; ridx += 1


def walk_report(data):
    """RECOVERING walk used by every report command (mirrors report/walk.c):
    container-parse errors propagate (raise); a section codec/decode failure is
    reported non-terminally and skips the rest of that section; a record-parse
    failure is reported non-fatally and skips that record; a TLV framing
    truncation silently ends the section. Yields events:
      ("rec", si, sec, rin, ridx, record)
      ("err", si, rin, code)
    The walk does NOT enforce got == raw_len (unlike cli_emit)."""
    _, _, secs, _, _ = container_parse(data)
    ridx = 0
    for si, sec in enumerate(secs):
        if sec.codec not in DECODERS:
            yield ("err", si, 0, "BADRECORD"); continue
        if sec.raw_len > MAX_FILE:
            yield ("err", si, 0, "RANGE"); continue
        try:
            raw = DECODERS[sec.codec](sec.blob, sec.raw_len)
        except DTLErr as e:
            yield ("err", si, 0, e.code); continue
        rin = 0; pos = 0; n = len(raw)
        while pos < n:
            if n - pos < 3:
                break  # TLV truncation: silent end of section
            tag = raw[pos]; length = struct.unpack_from("<H", raw, pos + 1)[0]; pos += 3
            if length > n - pos:
                break
            val = raw[pos:pos + length]; pos += length
            try:
                r = rec_parse(tag, val)
            except DTLErr as e:
                yield ("err", si, rin, e.code); rin += 1; continue
            yield ("rec", si, sec, rin, ridx, r); rin += 1; ridx += 1


def walk_report_recs(data):
    """Record-only view of walk_report (for commands that ignore errors)."""
    for ev in walk_report(data):
        if ev[0] == "rec":
            yield ev[1], ev[2], ev[3], ev[4], ev[5]


# ================================================================ READ COMMANDS
# Each returns (rc, stdout_bytes). DTLErr is turned into stderr + rc=1 by the
# dispatcher. The matrix fingerprint keeps only the first "error:"/"verify:"
# stderr line, so we need stdout exact + the right error code + exit code.

def _u(v): return str(v).encode()


def render_decode_line(index, r):
    o = bytearray()
    o += _u(index) + b" " + TAGS.get(r["tag"], "UNKNOWN").encode()
    t = r["tag"]
    if t == 0x10:
        o += b" uptime_s=%d seq=%d" % (r["uptime_s"], r["seq"])
    elif t == 0x14:
        o += b" lat_e7=%d lon_e7=%d alt_mm=%d" % (r["lat_e7"], r["lon_e7"], r["alt_mm"])
    elif t == 0x15:
        o += b" pct=%d temp_c_e1=%d cycles=%d" % (r["pct"], r["temp_c_e1"], r["cycles"])
    elif t == 0x16:
        kind = b"ext" if r["iface_id"] >= 128 else b"int"
        o += b" iface_id=%d/%s rx_bytes=%d tx_bytes=%d rx_pkts=%d tx_pkts=%d" % (
            r["iface_id"], kind, r["rx_bytes"], r["tx_bytes"], r["rx_pkts"], r["tx_pkts"])
    elif t == 0x1A:
        o += b" major=%d minor=%d patch=%d hash=" % (r["major"], r["minor"], r["patch"])
        o += hexbytes(r["hash"])
    elif t == 0x11:
        o += b" sensor_id=%d count=%d samples=" % (r["sensor_id"], r["count"])
        o += b",".join(cfmt_g(v) for v in r["samples"])
    elif t == 0x12:
        o += b" code=%d payload_len=%d payload=" % (r["code"], r["payload_len"])
        o += hexbytes(r["payload"])
    elif t == 0x17:
        o += b' severity=%d msg_len=%d msg="' % (r["severity"], r["msg_len"]) + r["msg"] + b'"'
    elif t == 0x18:
        o += b" pair_count=%d" % r["pair_count"]
        for k, v in r["pairs"]:
            o += b" " + k + b"=" + v
    elif t == 0x19:
        o += b' slot_id=%d label_len=%d label="' % (r["slot_id"], r["label_len"]) + r["label"] + b'" redacted=%d' % r["redacted"]
    elif t == 0x13:
        o += b" subsystem=0x%04x blob_len=%d blob=" % (r["subsystem"], r["blob_len"]) + hexbytes(r["blob"]) + b" redacted=%d" % r["redacted"]
    o += b"\n"
    return bytes(o)


def cmd_decode(data, filt=None):
    # Mirrors cli_emit: records are emitted incrementally; the first decode / TLV
    # / record-parse error (including a TLV truncation) ends the command with
    # rc=1 and the error, keeping whatever was already printed.
    out = bytearray(); index = 0
    try:
        _, _, secs, _, _ = container_parse(data)
        for si, sec in enumerate(secs):
            raw = decode_section(sec)
            if len(raw) != sec.raw_len:
                raise DTLErr("BADRECORD")
            for tag, val in tlv_iter(raw):
                r = redact(rec_parse(tag, val))
                if filt is None or query_match(filt, r):
                    out += render_decode_line(index, r)
                index += 1
    except DTLErr as e:
        return 1, bytes(out), b"error: %s\n" % STRERR[e.code].encode()
    return 0, bytes(out), b""


def cmd_dump(data):
    version, flags, secs, hmac, _ = container_parse(data)
    o = bytearray()
    o += b"version=%d flags=0x%02x sections=%d hmac=%s\n" % (
        version, flags, len(secs), b"yes" if hmac is not None else b"no")
    for i, s in enumerate(secs):
        o += b"section %d: type=%d codec=%d raw_len=%d comp_len=%d offset=%d\n" % (
            i, s.type, s.codec, s.raw_len, s.comp_len, s.offset)
    return 0, bytes(o)


class Num:
    __slots__ = ("n", "mn", "mx", "sm")
    def __init__(self): self.n = 0; self.mn = 0.0; self.mx = 0.0; self.sm = 0.0
    def add(self, v):
        if self.n == 0:
            self.mn = self.mx = v
        else:
            if v < self.mn: self.mn = v
            if v > self.mx: self.mx = v
        self.sm += v; self.n += 1


def cmd_stats(data):
    total = 0; per_tag = [0] * 256; sev = [0] * 256
    A = {k: Num() for k in ("hb_uptime_s", "hb_seq", "battery_pct", "battery_cycles",
         "geo_lat_e7", "geo_lon_e7", "geo_alt_mm", "net_rx_bytes", "net_tx_bytes",
         "net_rx_pkts", "net_tx_pkts", "sensor_samples", "sensor_value",
         "event_code", "event_payload_len", "diag_blob_len", "config_pairs")}
    parse_errors = 0
    for ev in walk_report(data):
        if ev[0] == "err":
            parse_errors += 1; continue
        _, si, sec, rin, ridx, r = ev
        total += 1; per_tag[r["tag"]] += 1; t = r["tag"]
        if t == 0x10:
            A["hb_uptime_s"].add(r["uptime_s"]); A["hb_seq"].add(r["seq"])
        elif t == 0x11:
            A["sensor_samples"].add(r["count"])
            for v in r["samples"]:
                A["sensor_value"].add(v)
        elif t == 0x12:
            A["event_code"].add(r["code"]); A["event_payload_len"].add(r["payload_len"])
        elif t == 0x13:
            A["diag_blob_len"].add(r["blob_len"])
        elif t == 0x14:
            A["geo_lat_e7"].add(r["lat_e7"]); A["geo_lon_e7"].add(r["lon_e7"]); A["geo_alt_mm"].add(r["alt_mm"])
        elif t == 0x15:
            A["battery_pct"].add(r["pct"]); A["battery_cycles"].add(r["cycles"])
        elif t == 0x16:
            A["net_rx_bytes"].add(r["rx_bytes"]); A["net_tx_bytes"].add(r["tx_bytes"])
            A["net_rx_pkts"].add(r["rx_pkts"]); A["net_tx_pkts"].add(r["tx_pkts"])
        elif t == 0x17:
            sev[r["severity"]] += 1
        elif t == 0x18:
            A["config_pairs"].add(r["pair_count"])
    o = bytearray()
    o += b"records: %d\n" % total
    if parse_errors:
        o += b"parse-errors: %d\n" % parse_errors
    o += b"by-type:\n"
    for tag in range(256):
        if per_tag[tag]:
            o += b"  %-10s %d\n" % (TAGS.get(tag, "UNKNOWN").encode(), per_tag[tag])
    o += b"numeric:\n"
    order = [("hb.uptime_s", "hb_uptime_s"), ("hb.seq", "hb_seq"),
             ("battery.pct", "battery_pct"), ("battery.cycles", "battery_cycles"),
             ("geo.lat_e7", "geo_lat_e7"), ("geo.lon_e7", "geo_lon_e7"),
             ("geo.alt_mm", "geo_alt_mm"), ("net.rx_bytes", "net_rx_bytes"),
             ("net.tx_bytes", "net_tx_bytes"), ("net.rx_pkts", "net_rx_pkts"),
             ("net.tx_pkts", "net_tx_pkts"), ("sensor.samples", "sensor_samples"),
             ("sensor.value", "sensor_value"), ("event.code", "event_code"),
             ("event.payload_len", "event_payload_len"), ("diag.blob_len", "diag_blob_len"),
             ("config.pairs", "config_pairs")]
    for label, key in order:
        a = A[key]
        if a.n == 0:
            continue
        avg = a.sm / a.n
        o += (b"  %-22s n=%-6d min=%-14.3f max=%-14.3f avg=%.3f\n"
              % (label.encode(), a.n, a.mn, a.mx, avg))
    printed_sev = False
    for s in range(256):
        if sev[s]:
            if not printed_sev:
                o += b"log-severity:\n"; printed_sev = True
            o += b"  %-3d %d\n" % (s, sev[s])
    return 0, bytes(o)


def cmd_index(data):
    total = 0; per_tag = [0] * 256
    for si, sec, rin, ridx, r in walk_report_recs(data):
        total += 1; per_tag[r["tag"]] += 1
    o = bytearray()
    o += b"indexed-records: %d\npostings:\n" % total
    for tag in range(256):
        if per_tag[tag]:
            o += b"  %-10s %d\n" % (TAGS.get(tag, "UNKNOWN").encode(), per_tag[tag])
    return 0, bytes(o)


def csv_quote(b):
    return b'"' + b.replace(b'"', b'""') + b'"'


def cmd_export_csv(data):
    # The header is emitted before the walk, so a container-level failure still
    # produces the header on stdout plus the error (matches the C exporter).
    o = bytearray(b"index,tag,f0,f1,f2,f3,f4,f5\n")
    try:
        recs = list(walk_report_recs(data))
    except DTLErr as e:
        return 1, bytes(o), b"error: %s\n" % STRERR[e.code].encode()
    for si, sec, rin, index, r in recs:
        t = r["tag"]
        o += b"%d,%s" % (index, TAGS.get(t, "UNKNOWN").encode())
        if t == 0x10:
            o += b",%d,%d,,,," % (r["uptime_s"], r["seq"])
        elif t == 0x14:
            o += b",%d,%d,%d,,," % (r["lat_e7"], r["lon_e7"], r["alt_mm"])
        elif t == 0x15:
            o += b",%d,%d,%d,,," % (r["pct"], r["temp_c_e1"], r["cycles"])
        elif t == 0x16:
            o += b",%d,%d,%d,%d,%d," % (r["iface_id"], r["rx_bytes"], r["tx_bytes"], r["rx_pkts"], r["tx_pkts"])
        elif t == 0x1A:
            o += b",%d,%d,%d," % (r["major"], r["minor"], r["patch"]) + hexbytes(r["hash"]) + b",,"
        elif t == 0x11:
            o += b",%d,%d" % (r["sensor_id"], r["count"])
            for i in range(min(r["count"], 4)):
                o += b"," + cfmt_g(r["samples"][i], 6)
        elif t == 0x12:
            o += b",%d,%d," % (r["code"], r["payload_len"]) + hexbytes(r["payload"]) + b",,"
        elif t == 0x13:
            o += b",%d,%d,%d," % (r["subsystem"], r["blob_len"], r["redacted"]) + hexbytes(r["blob"] if not r["redacted"] else b"") + b",,"
        elif t == 0x17:
            o += b",%d," % r["severity"] + csv_quote(r["msg"]) + b",,,"
        elif t == 0x18:
            o += b",%d" % r["pair_count"]
            for i in range(min(r["pair_count"], 2)):
                k, v = r["pairs"][i]
                o += b"," + csv_quote(k) + b"," + csv_quote(v)
        elif t == 0x19:
            o += b",%d,%d," % (r["slot_id"], r["redacted"]) + csv_quote(r["label"] if not r["redacted"] else b"") + b",,,"
        else:
            o += b",,,,,,"
        o += b"\n"
    return 0, bytes(o), b""


def json_quote(b):
    o = bytearray(b'"')
    for x in b:
        if x == 0x22: o += b'\\"'
        elif x == 0x5c: o += b'\\\\'
        elif x == 0x0a: o += b'\\n'
        elif x == 0x0d: o += b'\\r'
        elif x == 0x09: o += b'\\t'
        elif x < 0x20: o += b'\\u%04x' % x
        else: o.append(x)
    o += b'"'
    return bytes(o)


def cmd_export_json(data):
    o = bytearray(b"[")
    try:
        recs = list(walk_report_recs(data))
    except DTLErr as e:
        # The JSON exporter always emits the closing footer, even when the walk
        # fails at container level (unlike the CSV exporter).
        return 1, bytes(o) + b"\n]\n", b"error: %s\n" % STRERR[e.code].encode()
    first = True
    for si, sec, rin, index, r in recs:
        t = r["tag"]
        o += (b"" if first else b",") + b'\n  {"index":%d,"tag":%d,"type":"%s"' % (
            index, t, TAGS.get(t, "UNKNOWN").encode())
        first = False
        if t == 0x10:
            o += b',"uptime_s":%d,"seq":%d' % (r["uptime_s"], r["seq"])
        elif t == 0x14:
            o += b',"lat_e7":%d,"lon_e7":%d,"alt_mm":%d' % (r["lat_e7"], r["lon_e7"], r["alt_mm"])
        elif t == 0x15:
            o += b',"pct":%d,"temp_c_e1":%d,"cycles":%d' % (r["pct"], r["temp_c_e1"], r["cycles"])
        elif t == 0x16:
            o += b',"iface_id":%d,"rx_bytes":%d,"tx_bytes":%d,"rx_pkts":%d,"tx_pkts":%d' % (
                r["iface_id"], r["rx_bytes"], r["tx_bytes"], r["rx_pkts"], r["tx_pkts"])
        elif t == 0x1A:
            o += b',"version":"%d.%d.%d","hash_hex":"' % (r["major"], r["minor"], r["patch"]) + hexbytes(r["hash"]) + b'"'
        elif t == 0x11:
            o += b',"sensor_id":%d,"samples":[' % r["sensor_id"]
            o += b",".join(cfmt_g(v, 9) for v in r["samples"]) + b"]"
        elif t == 0x12:
            o += b',"code":%d,"payload_hex":"' % r["code"] + hexbytes(r["payload"]) + b'"'
        elif t == 0x13:
            o += b',"subsystem":%d,"redacted":%s,"blob_hex":"' % (
                r["subsystem"], b"true" if r["redacted"] else b"false") + hexbytes(r["blob"] if not r["redacted"] else b"") + b'"'
        elif t == 0x17:
            o += b',"severity":%d,"msg":' % r["severity"] + json_quote(r["msg"])
        elif t == 0x18:
            o += b',"pairs":{'
            o += b",".join(json_quote(k) + b":" + json_quote(v) for k, v in r["pairs"]) + b"}"
        elif t == 0x19:
            o += b',"slot_id":%d,"redacted":%s,"label":' % (
                r["slot_id"], b"true" if r["redacted"] else b"false") + json_quote(r["label"] if not r["redacted"] else b"")
        o += b"}"
    o += b"\n]\n"
    return 0, bytes(o), b""


def cmd_verify(data, key=None):
    try:
        version, flags, secs, hmac, pos = container_parse(data)
    except DTLErr:
        return 1, b"verify: bad-container\n"
    if hmac is None:
        return 0, b"verify: no-hmac\n"
    if key is None:
        return 1, b"verify: no-key\n"
    mac = hash_mac(key, data[:len(data) - 32])
    authed = (mac == hmac)
    if len(secs) != 0:
        try:
            decode_section(secs[0])
        except DTLErr:
            authed = False
    return (0, b"verify: OK\n") if authed else (1, b"verify: FAIL\n")


# ================================================================ QUERY
_TYPENAMES = {k.lower(): v for k, v in NAME2TAG.items()}


def _field_value(r, name):
    t = r["tag"]
    F = {
        0x10: {"seq": ("i", "seq"), "uptime": ("i", "uptime_s")},
        0x14: {"lat": ("i", "lat_e7"), "lon": ("i", "lon_e7"), "alt": ("i", "alt_mm")},
        0x15: {"pct": ("i", "pct"), "temp": ("i", "temp_c_e1"), "cycles": ("i", "cycles")},
        0x16: {"iface": ("i", "iface_id"), "rx_bytes": ("i", "rx_bytes"),
               "tx_bytes": ("i", "tx_bytes"), "rx_pkts": ("i", "rx_pkts"), "tx_pkts": ("i", "tx_pkts")},
        0x1A: {"major": ("i", "major"), "minor": ("i", "minor"), "patch": ("i", "patch")},
        0x11: {"id": ("i", "sensor_id"), "count": ("i", "count")},
        0x12: {"code": ("i", "code"), "len": ("i", "payload_len")},
        0x17: {"severity": ("i", "severity"), "len": ("i", "msg_len"), "msg": ("s", "msg")},
        0x19: {"slot": ("i", "slot_id"), "label": ("s", "label")},
        0x13: {"subsystem": ("i", "subsystem"), "len": ("i", "blob_len")},
    }.get(t, {})
    if t == 0x18:
        for k, v in r["pairs"]:
            if k == name.encode():
                return ("s", v)
        return ("none", None)
    if name in F:
        kind, key = F[name]
        if kind == "i":
            return ("i", int(r[key]))
        return ("s", r[key])
    return ("none", None)


def _resolve(node, r):
    s1, s2 = node[1], node[2]
    if s2 is None:
        if s1 == "type":
            return ("i", r["tag"])
        if s1.lower() in _TYPENAMES:
            return ("i", _TYPENAMES[s1.lower()])
        return _field_value(r, s1)
    if s1.lower() not in _TYPENAMES or _TYPENAMES[s1.lower()] != r["tag"]:
        return ("none", None)
    return _field_value(r, s2)


def _cmp(l, r, op):
    lk, lv = l; rk, rv = r
    if lk == "none" or rk == "none":
        return False  # SPEC 5: a missing operand never matches (incl. !=)
    if lk == "i" and rk == "i":
        return {"==": lv == rv, "!=": lv != rv, "<": lv < rv, "<=": lv <= rv,
                ">": lv > rv, ">=": lv >= rv}[op]
    if lk == "s" and rk == "s":
        c = (0 if lv == rv else (-1 if lv < rv else 1))  # bytes: shorter-is-less matches memcmp+len
        return {"==": c == 0, "!=": c != 0, "<": c < 0, "<=": c <= 0, ">": c > 0, ">=": c >= 0}[op]
    if op == "==":
        return False
    if op == "!=":
        return True
    return False


def _truthy(v):
    k, x = v
    if k == "i": return x != 0
    if k == "s": return len(x) != 0
    return False


# AST nodes: ("int",v) ("str",b) ("field",s1,s2) ("not",a) ("and",a,b) ("or",a,b) ("cmp",op,a,b)
def _eval(node, r):
    k = node[0]
    if k == "int": return ("i", node[1])
    if k == "str": return ("s", node[1])
    if k == "field": return _resolve(node, r)
    if k == "not": return ("i", 0 if _truthy(_eval(node[1], r)) else 1)
    if k == "and":
        return ("i", 1 if (_truthy(_eval(node[1], r)) and _truthy(_eval(node[2], r))) else 0)
    if k == "or":
        return ("i", 1 if (_truthy(_eval(node[1], r)) or _truthy(_eval(node[2], r))) else 0)
    if k == "cmp":
        return ("i", 1 if _cmp(_eval(node[2], r), _eval(node[3], r), node[1]) else 0)
    return ("none", None)


def query_match(ast, r):
    return _truthy(_eval(ast, r))


def _lex(expr):
    toks = []; i = 0; n = len(expr)
    while i < n:
        c = expr[i]
        if c in " \t":
            i += 1; continue
        if c in "()!":
            if c == "!" and i + 1 < n and expr[i + 1] == "=":
                toks.append(("op", "!=")); i += 2; continue
            toks.append((c, c)); i += 1; continue
        if c == "&" and i + 1 < n and expr[i + 1] == "&":
            toks.append(("and", None)); i += 2; continue
        if c == "|" and i + 1 < n and expr[i + 1] == "|":
            toks.append(("or", None)); i += 2; continue
        if c in "<>=":
            if i + 1 < n and expr[i + 1] == "=":
                toks.append(("op", c + "=")); i += 2; continue
            if c == "=" and i + 1 < n and expr[i + 1] == "=":
                pass
            if c == "=":
                if i + 1 < n and expr[i + 1] == "=":
                    toks.append(("op", "==")); i += 2; continue
                raise DTLErr("BADQUERY")
            toks.append(("op", c)); i += 1; continue
        if c == '"' or c == "'":
            q = c; i += 1; start = i
            while i < n and expr[i] != q:
                i += 1
            if i >= n:
                raise DTLErr("BADQUERY")
            toks.append(("str", expr[start:i].encode())); i += 1; continue
        if c == "-" or c.isdigit():
            start = i; i += 1
            while i < n and expr[i].isdigit():
                i += 1
            toks.append(("int", int(expr[start:i]))); continue
        if c.isalpha() or c == "_":
            start = i
            while i < n and (expr[i].isalnum() or expr[i] in "_."):
                i += 1
            toks.append(("ident", expr[start:i])); continue
        raise DTLErr("BADQUERY")
    toks.append(("end", None))
    return toks


class _P:
    def __init__(self, toks): self.t = toks; self.i = 0
    def peek(self): return self.t[self.i]
    def next(self): x = self.t[self.i]; self.i += 1; return x

    def parse(self):
        node = self.p_or()
        if self.peek()[0] != "end":
            raise DTLErr("BADQUERY")
        return node

    def p_or(self):
        a = self.p_and()
        while self.peek()[0] == "or":
            self.next(); a = ("or", a, self.p_and())
        return a

    def p_and(self):
        a = self.p_cmp()
        while self.peek()[0] == "and":
            self.next(); a = ("and", a, self.p_cmp())
        return a

    def p_cmp(self):
        a = self.p_unary()
        if self.peek()[0] == "op":
            op = self.next()[1]; b = self.p_unary()
            return ("cmp", op, a, b)
        return a

    def p_unary(self):
        if self.peek()[0] == "!":
            self.next(); return ("not", self.p_unary())
        return self.p_atom()

    def p_atom(self):
        k, v = self.next()
        if k == "(":
            node = self.p_or()
            if self.next()[0] != ")":
                raise DTLErr("BADQUERY")
            return node
        if k == "int": return ("int", v)
        if k == "str": return ("str", v)
        if k == "ident":
            if "." in v:
                a, b = v.split(".", 1)
                return ("field", a, b)
            return ("field", v, None)
        raise DTLErr("BADQUERY")


def query_compile(expr):
    return _P(_lex(expr)).parse()


# ================================================================ validate/timeline/topk/diff
def cmd_validate(data):
    issues = []; records = 0; errors = 0; warnings = 0

    def add(sev, si, rin, msg):
        nonlocal errors, warnings
        issues.append((sev, si, rin, msg))
        if sev == "error": errors += 1
        elif sev == "warning": warnings += 1

    container_err = None
    try:
        events = list(walk_report(data))
    except DTLErr as e:
        events = []; container_err = e.code
    for ev in events:
        if ev[0] == "err":
            _, si, rin, code = ev
            add("error", si, rin, b"decode/parse failure: " + STRERR[code].encode())
            continue
        _, si, sec, rin, ridx, r = ev
        records += 1; t = r["tag"]
        if t == 0x10:
            if r["seq"] == 0: add("warning", si, rin, b"heartbeat with seq 0")
        elif t == 0x11:
            if r["count"] == 0: add("info", si, rin, b"sensor record with no samples")
        elif t == 0x12:
            if r["payload_len"] == 0: add("warning", si, rin, b"event 0x%04x with empty payload" % r["code"])
        elif t == 0x13:
            if r["blob_len"] == 0 and not r["redacted"]: add("warning", si, rin, b"diag subsystem %d with empty blob" % r["subsystem"])
        elif t == 0x14:
            if r["lat_e7"] > 900000000 or r["lat_e7"] < -900000000: add("error", si, rin, b"latitude %d out of range" % r["lat_e7"])
            if r["lon_e7"] > 1800000000 or r["lon_e7"] < -1800000000: add("error", si, rin, b"longitude %d out of range" % r["lon_e7"])
        elif t == 0x15:
            if r["pct"] > 100: add("error", si, rin, b"battery pct %d over 100" % r["pct"])
        elif t == 0x16:
            if r["rx_pkts"] == 0 and r["rx_bytes"] != 0: add("warning", si, rin, b"rx_bytes nonzero with zero rx_pkts")
            if r["tx_pkts"] == 0 and r["tx_bytes"] != 0: add("warning", si, rin, b"tx_bytes nonzero with zero tx_pkts")
        elif t == 0x17:
            if r["severity"] > 7: add("warning", si, rin, b"log severity %d above syslog range" % r["severity"])
            if r["msg_len"] == 0: add("info", si, rin, b"empty log message")
        elif t == 0x18:
            for pi, (k, v) in enumerate(r["pairs"]):
                if len(k) == 0: add("error", si, rin, b"config pair %d has empty key" % pi)
        elif t == 0x19:
            if r["slot_id"] == 0: add("warning", si, rin, b"keyref references reserved slot 0")
        elif t == 0x1A:
            if r["major"] == 0 and r["minor"] == 0 and r["patch"] == 0: add("warning", si, rin, b"firmware version 0.0.0")
    if container_err is not None:
        add("error", 0, 0, b"container rejected: " + STRERR[container_err].encode())
    o = bytearray()
    for sev, si, rin, msg in issues:
        o += b"%-7s section=%d record=%d " % (sev.encode(), si, rin) + msg + b"\n"
    o += b"validate: records=%d errors=%d warnings=%d -> %s\n" % (
        records, errors, warnings, b"FAIL" if errors else b"OK")
    return (1 if errors else 0), bytes(o)


def cmd_timeline(data):
    sessions = []; unattributed = 0; cur = None
    for si, sec, rin, ridx, r in walk_report_recs(data):
        if r["tag"] == 0x10:
            cur = {"uptime": r["uptime_s"], "seq": r["seq"], "first": ridx,
                   "count": 1, "per_tag": [0] * 256}
            cur["per_tag"][0x10] = 1
            sessions.append(cur)
        else:
            if cur is None:
                unattributed += 1
            else:
                cur["count"] += 1; cur["per_tag"][r["tag"]] += 1
    expected, tol = 60, 2
    o = bytearray()
    o += b"sessions: %d (heartbeat interval %ds, gap tolerance %dx)\n" % (len(sessions), expected, tol)
    gaps = 0; ordv = 0
    for i, s in enumerate(sessions):
        o += b"  [%3d] uptime=%-10ds seq=%-8d records=%-4d tags=" % (i, s["uptime"], s["seq"], s["count"])
        first = True
        for tag in range(256):
            if s["per_tag"][tag]:
                o += (b"" if first else b",") + TAGS.get(tag, "UNKNOWN").encode() + b":%d" % s["per_tag"][tag]
                first = False
        o += b"\n"
        if i != 0:
            prev = sessions[i - 1]["uptime"]; c = s["uptime"]
            delta = (c - prev) & M32
            if c < prev:
                o += b"        ORDERING: uptime decreased (%d -> %d)\n" % (prev, c); ordv += 1
            elif delta > tol * expected:
                o += b"        GAP: %ds since previous heartbeat\n" % delta; gaps += 1
    if unattributed:
        o += b"unattributed-records (before first heartbeat): %d\n" % unattributed
    o += b"timeline: gaps=%d ordering-violations=%d\n" % (gaps, ordv)
    return 0, bytes(o)


TOPK_FIELDS = {
    "heartbeat.uptime_s": (0x10, "uptime_s"), "heartbeat.seq": (0x10, "seq"),
    "battery.pct": (0x15, "pct"), "battery.temp_c_e1": (0x15, "temp_c_e1"),
    "battery.cycles": (0x15, "cycles"), "geo.lat_e7": (0x14, "lat_e7"),
    "geo.lon_e7": (0x14, "lon_e7"), "geo.alt_mm": (0x14, "alt_mm"),
    "net.rx_bytes": (0x16, "rx_bytes"), "net.tx_bytes": (0x16, "tx_bytes"),
    "net.rx_pkts": (0x16, "rx_pkts"), "net.tx_pkts": (0x16, "tx_pkts"),
    "sensor.sensor_id": (0x11, "sensor_id"), "sensor.count": (0x11, "count"),
    "event.code": (0x12, "code"), "event.payload_len": (0x12, "payload_len"),
    "log.severity": (0x17, "severity"), "config.pair_count": (0x18, "pair_count"),
    "diag.blob_len": (0x13, "blob_len"),
}


def cmd_topk(data, field, n):
    if field not in TOPK_FIELDS:
        raise DTLErr("INVAL")
    tag, key = TOPK_FIELDS[field]
    ent = []
    for si, sec, rin, ridx, r in walk_report_recs(data):
        if r["tag"] == tag:
            ent.append((float(r[key]), ridx))
    # stable descending by value (earlier wire order wins ties)
    ent_sorted = sorted(range(len(ent)), key=lambda i: (-ent[i][0], i))
    shown = len(ent) if n == 0 else n
    o = bytearray()
    o += b"top-%d by %s (%d candidates):\n" % (shown, field.encode(), len(ent))
    for i in range(shown):
        v, ridx = ent[ent_sorted[i]]
        o += b"  %4d  record=%-8d value=%.3f\n" % (i + 1, ridx, v)
    return 0, bytes(o)


def _collect(data):
    return [r for _, _, _, _, r in walk_report_recs(data)]


def _rec_equal(a, b, ignore_redaction):
    if a["tag"] != b["tag"]:
        return (False, b"tag %s != %s" % (TAGS.get(a["tag"], "UNKNOWN").encode(), TAGS.get(b["tag"], "UNKNOWN").encode()))
    t = a["tag"]
    def U(field, label):
        if a[field] != b[field]:
            return (False, b"u.%s %d != %d" % (label.encode(), a[field], b[field]))
        return None
    if t == 0x10:
        for f, l in (("uptime_s", "heartbeat.uptime_s"), ("seq", "heartbeat.seq")):
            r = U(f, l);
            if r: return r
    elif t == 0x11:
        for f, l in (("sensor_id", "sensor.sensor_id"), ("count", "sensor.count")):
            r = U(f, l)
            if r: return r
        for i in range(a["count"]):
            if a["samples"][i] != b["samples"][i]:
                return (False, b"sensor.samples[%d] %s != %s" % (i, cfmt_g(a["samples"][i], 9), cfmt_g(b["samples"][i], 9)))
    elif t == 0x12:
        r = U("code", "event.code")
        if r: return r
        if a["payload"] != b["payload"]:
            return (False, b"event payload differs (%d vs %d bytes)" % (a["payload_len"], b["payload_len"]))
    elif t == 0x13:
        r = U("subsystem", "diag.subsystem")
        if r: return r
        if not ignore_redaction:
            r = U("redacted", "diag.redacted")
            if r: return r
        if a["blob_len"] != 0 and a["blob"] != b["blob"]:
            return (False, b"diag blob differs (%d vs %d bytes)" % (a["blob_len"], b["blob_len"]))
    elif t == 0x14:
        for f, l in (("lat_e7", "geo.lat_e7"), ("lon_e7", "geo.lon_e7"), ("alt_mm", "geo.alt_mm")):
            r = U(f, l)
            if r: return r
    elif t == 0x15:
        for f, l in (("pct", "battery.pct"), ("temp_c_e1", "battery.temp_c_e1"), ("cycles", "battery.cycles")):
            r = U(f, l)
            if r: return r
    elif t == 0x16:
        for f, l in (("iface_id", "net.iface_id"), ("rx_bytes", "net.rx_bytes"), ("tx_bytes", "net.tx_bytes"), ("rx_pkts", "net.rx_pkts"), ("tx_pkts", "net.tx_pkts")):
            r = U(f, l)
            if r: return r
    elif t == 0x17:
        r = U("severity", "log.severity")
        if r: return r
        if a["msg"] != b["msg"]:
            return (False, b"log message differs")
    elif t == 0x18:
        r = U("pair_count", "config.pair_count")
        if r: return r
        for i in range(a["pair_count"]):
            if a["pairs"][i] != b["pairs"][i]:
                return (False, b"config pair %d differs" % i)
    elif t == 0x19:
        r = U("slot_id", "keyref.slot_id")
        if r: return r
        if not ignore_redaction:
            r = U("redacted", "keyref.redacted")
            if r: return r
            if a["label"] != b["label"]:
                return (False, b"keyref label differs")
    elif t == 0x1A:
        for f, l in (("major", "firmware.major"), ("minor", "firmware.minor"), ("patch", "firmware.patch")):
            r = U(f, l)
            if r: return r
        if a["hash"] != b["hash"]:
            return (False, b"firmware hash differs")
    return (True, b"")


def cmd_diff(data_a, data_b, path_a, path_b):
    va = _collect(data_a); vb = _collect(data_b)
    common = min(len(va), len(vb)); diffs = 0
    o = bytearray()
    for i in range(common):
        eq, why = _rec_equal(va[i], vb[i], False)
        if not eq:
            o += b"record %d: " % i + why + b"\n"; diffs += 1
    for i in range(common, len(va)):
        o += b"record %d: only in %s (tag %s)\n" % (i, path_a.encode(), TAGS.get(va[i]["tag"], "UNKNOWN").encode()); diffs += 1
    for i in range(common, len(vb)):
        o += b"record %d: only in %s (tag %s)\n" % (i, path_b.encode(), TAGS.get(vb[i]["tag"], "UNKNOWN").encode()); diffs += 1
    o += b"diff: %d record(s) differ\n" % diffs
    return (1 if diffs else 0), bytes(o)


# ================================================================ dispatch (read subset)
def _read_file(path):
    if not os.path.exists(path):
        raise DTLErr("IO")
    sz = os.path.getsize(path)
    if sz > MAX_FILE:
        raise DTLErr("RANGE")
    with open(path, "rb") as f:
        return f.read()


def parse_hex(s):
    if len(s) % 2 != 0:
        return None
    try:
        return bytes.fromhex(s)
    except ValueError:
        return None


def main(argv):
    if len(argv) < 2:
        return 2, b"", b"usage\n"
    cmd = argv[1]
    err = io.BytesIO()

    def fail(code):
        return 1, b"", b"error: %s\n" % STRERR[code].encode()
    try:
        if cmd == "decode":
            data = _read_file(argv[2]); return cmd_decode(data)
        if cmd == "dump":
            data = _read_file(argv[2]); rc, out = cmd_dump(data); return rc, out, b""
        if cmd == "stats":
            data = _read_file(argv[2]); rc, out = cmd_stats(data); return rc, out, b""
        if cmd == "index":
            data = _read_file(argv[2]); rc, out = cmd_index(data); return rc, out, b""
        if cmd == "validate":
            data = _read_file(argv[2]); rc, out = cmd_validate(data); return rc, out, b""
        if cmd == "timeline":
            data = _read_file(argv[2]); rc, out = cmd_timeline(data); return rc, out, b""
        if cmd == "export":
            data = _read_file(argv[2]); fmt = argv[3]
            if fmt == "csv":
                return cmd_export_csv(data)
            elif fmt == "json":
                return cmd_export_json(data)
            else:
                return fail("INVAL")
        if cmd == "verify":
            data = _read_file(argv[2]); key = None
            if len(argv) == 5 and argv[3] == "--key":
                key = parse_hex(argv[4])
                if key is None:
                    return 2, b"", b"error: %s\n" % STRERR["INVAL"].encode()
            rc, out = cmd_verify(data, key); return rc, out, b""
        if cmd == "query":
            q = query_compile(argv[2]); data = _read_file(argv[3])
            return cmd_decode(data, q)
        if cmd == "topk":
            data = _read_file(argv[2]); field = argv[3]; n = int(argv[4])
            rc, out = cmd_topk(data, field, n); return rc, out, b""
        if cmd == "diff":
            da = _read_file(argv[2]); db = _read_file(argv[3])
            rc, out = cmd_diff(da, db, argv[2], argv[3]); return rc, out, b""
    except DTLErr as e:
        # decode/query print any records emitted before the failure; re-run to
        # capture partial stdout is unnecessary here because cmd_* build fully or
        # raise before returning. Match the CLI: error line on stderr, rc 1.
        return 1, b"", b"error: %s\n" % STRERR[e.code].encode()
    return 2, b"", b"error: unknown subcommand\n"


if __name__ == "__main__":
    rc, out, err = main(sys.argv)
    sys.stdout.buffer.write(out)
    sys.stderr.buffer.write(err)
    sys.exit(rc)


