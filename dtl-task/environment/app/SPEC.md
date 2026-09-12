# DTL Toolkit -- Byte-Exact Specification (the oracle-of-intent)

This document is the **contract**. A reviewer who reads only this file must be
able to produce, for any input, the exact bytes the reference toolkit produces.
Conformance is judged **byte-for-byte** after the canonicalization in
`tests/matrix.py` (exit code + stdout + first diagnostic line of stderr, plus
the produced output-file bytes for commands that write a container).

Where this document and the shipped code disagree on a *graded* behaviour, this
document is authoritative for intent, but the reference implementation defines
the exact bytes; they have been reconciled to agree on the graded surface.

All multi-byte integers are **little-endian** unless stated otherwise. All text
output uses `\n` (LF) line endings, C default locale, no thousands separators.

---

## 1. Container format

```
header (12 bytes)
  magic         u32   on-disk bytes 44 54 4C 01  ("DTL" + generation byte 0x01)
                      (== 0x014C5444 as a little-endian u32)
  version       u8    accepted value: 1
  flags         u8    bit0 = HMAC trailer present; all other bits reserved (0)
  section_count u16
  header_crc    u32   CRC-32 over the 8 header bytes preceding this field
                      (magic..section_count)

section table (section_count entries, 16 bytes each)
  type      u16
  codec_id  u8    0=store 1=rle 2=varint 3=lz77 4=dict 5=delta 6=base32
  reserved  u8    must be 0
  raw_len   u32   decompressed section length (1 .. 64 MiB)
  comp_len  u32   stored (compressed) length in the blob region
  offset    u32   byte offset of this section's blob from the blob region start

blob region      concatenated section blobs; blob i is comp_len bytes at offset
hmac trailer     exactly 32 bytes, present iff flags bit0 is set
```

### 1.1 Parse and validation order (errors are exact)

1. Read `magic`; `!= 0x014C5444` -> `bad magic`.
2. Read `version`; `!= 1` -> `unsupported version`.
3. Read `flags`; **any reserved bit set (`flags & ~0x01`)** -> `malformed header`.
4. Read `section_count`.
5. Read `header_crc`; recompute CRC-32 over header bytes `[0,8)`; mismatch ->
   `malformed header`.
6. Read `section_count` table entries. **A nonzero `reserved` byte** ->
   `malformed record`.
7. Locate the blob region (immediately after the table). If flags bit0 is set,
   the last 32 bytes are the HMAC trailer and the blob region is everything
   between the table and the trailer; if fewer than 32 bytes remain ->
   `input truncated`.
8. Range-check sections: `sum(comp_len)` must fit the blob region; each
   `raw_len` in `1 .. 64 MiB`; each `[offset, offset+comp_len)` wholly inside
   the blob region. Any violation -> `value out of range`.

An empty container (section_count 0, no trailer) is the 12-byte header alone.

### 1.2 CRC-32

Standard reflected CRC-32 (as in zlib/gzip): polynomial `0xEDB88320`,
initial value `0xFFFFFFFF`, final XOR `0xFFFFFFFF`, input and output reflected.
`header_crc` covers **exactly the 8 bytes** `magic..section_count`.

### 1.3 HMAC trailer / keyed MAC (ARX-sponge)

The 32-byte trailer is `MAC(key, message)` over **everything but the trailer**
(the header + table + blob region: on-disk bytes `[0, total-32)`).

MAC construction (`dtl_hash_mac`):
- State: eight u32 lanes, IV =
  `{0xA3C59AC1,0x1B36E2D7,0x5F0B4E13,0xE7C6A882,0x3D9F71C4,0x8A2B5E6F,0x60D1F0A5,0xC4E7B3D2}`.
- Rate: 16 bytes.
- Absorbed message = `len64(key) || key || msg`, where `len64` is `key_len` as
  8 little-endian bytes.
- Absorb: buffer bytes; on each full 16-byte block, XOR its four u32 (LE) into
  lanes 0..3 and permute.
- Padding (pad10*): append `0x01`, then `0x00` to the 16-byte boundary, absorb.
- Permutation (12 rounds): per round, for `i=0..7`:
  `s[i]+=s[(i+1)&7]; s[i]^=RC[(round+i)&7]; s[i]=rotl(s[i],ROT[i])`,
  then lane diffusion `t=s[0]; for i=0..6: s[i]^=rotl(s[i+1],7); s[7]^=rotl(t,7)`.
  `RC={0x9E3779B9,0x243F6A88,0xB7E15162,0x85EBCA6B,0xC2B2AE35,0x27D4EB2F,0x165667B1,0xD3A2646C}`,
  `ROT={7,11,13,17,19,23,29,31}`, `rotl` = 32-bit left rotate.
- Squeeze: write lanes 0..3 (LE) -> out[0..15]; permute; write lanes 0..3 (LE)
  -> out[16..31].

`sign`/`verify --key` use the raw `--key` hex bytes directly as `key`. The
build-time device key (`KDF(DTL_SEED)`) is used **only** by record redaction on
the `decode`/`query` path, and never appears in any graded output value.

---

## 2. TLV record framing

A decompressed section is a sequence of TLV items:

```
tag  u8
len  u16   (little-endian)
val  len bytes
```

- `len == 0` is a valid, empty-payload record.
- If the declared `len` exceeds the bytes remaining in the section stream, the
  record is `input truncated` (checked by subtraction; never `pos+len`).
- A section stream must end exactly on a record boundary. Unknown tags are a
  typed-parse error (`malformed record`), reported per the command.

---

## 3. Codecs

Every codec is a byte transform `decode(comp) -> raw` / `encode(raw) -> comp`.
The section's decoded output must be exactly `raw_len` bytes; a decode producing
a different length is `malformed record`.

### 3.1 store (0)
Identity. `comp == raw`.

### 3.2 rle (1)
Stream of `(count u8, value u8)` pairs. Decode emits `count` copies of `value`.
- `count == 0` on decode -> `malformed record` (the encoder never emits it).
- **Maximum run is 255.** The encoder must split a run of N identical bytes
  into `floor(N/255)` full pairs of 255 plus a remainder pair; it must never
  emit a count that wraps a u8 (a run of exactly 256 is `(255,v)(1,v)`).
- A lone trailing byte on decode -> `input truncated`.

### 3.3 varint (2)
LEB128 stream of unsigned 32-bit values; decode writes each value as a u32 LE
(4 bytes). Encode reads the raw as u32 LE groups (raw length must be a multiple
of 4).
- Groups are 7 bits, low group first, high bit = "more".
- A u32 uses at most **five** groups. The fifth group (shift 28) carries only
  the low 4 payload bits; a fifth-group payload `> 0x0F`, or a sixth group,
  is `value out of range`. **A value that legitimately needs the fifth group
  (>= 2^28) must decode successfully.**

### 3.4 lz77 (3)
Groups of up to 8 tokens, each preceded by a flag byte (bit t set => token t is
a match). Literal token = 1 byte. Match token = 2 bytes `b0,b1`:
`offset = (b0 | ((b1>>4)<<8)) + 1` (range 1..4096),
`length = (b1 & 0x0F) + 3` (range 3..18). Window (max distance) is 4096.
- Back-reference must satisfy `1 <= offset <= bytes_written`; else
  `malformed record`.
- **The copy is byte-by-byte** so that an **overlapping** match
  (`offset < length`, e.g. run expansion) repeats the pattern correctly.
  A bulk copy that assumes non-overlap is non-conforming (and unsafe).
- A flag byte followed by no further bytes ends the stream cleanly at a token
  boundary; a half-present match token -> `input truncated`.

### 3.5 dict (4)
`entry_count u16`, then `entry_count` phrases `(plen u8, plen bytes)`, then a
token stream of `u16` ids (one per emitted phrase). Decode concatenates
`phrase[id]` for each id.
- `id >= entry_count` -> `malformed record`.
- Encoder chunks the raw into 4-byte blocks (last block may be shorter),
  **de-duplicating blocks that are byte-for-byte identical** (equal length AND
  equal content) into shared entries; ids are assigned in first-occurrence
  order. A dedup that ignores content is non-conforming.
- A trailing odd byte in the token stream -> `input truncated`.

### 3.6 delta (5)
First value: raw u32 LE. Each subsequent value: zig-zag LEB128 of
`cur - prev` (u32 wraparound). Decode reconstructs `cur = prev + unzigzag(z)`.
- Zig-zag: `zz(d) = (d<<1) ^ (0 - (d>>31))`; `unzz(z) = (z>>1) ^ (0 - (z&1))`.
  Negative deltas (decreasing sequences) must round-trip exactly.
- Fifth-group rule as in varint. Raw length must be a multiple of 4.

### 3.7 base32 (6)
RFC 4648, alphabet `ABCDEFGHIJKLMNOPQRSTUVWXYZ234567`, `=` padding, groups of 8
characters. Encode groups of 5 input bytes -> 8 chars; a final short group of
`b` bytes emits `{0,2,4,5,7}[b]`... precisely: 1->2, 2->4, 3->5, 4->7, 5->8
significant chars, the rest `=`.
Decode: input length must be a multiple of 8. Per group, count trailing `=`
(`pad`), which may appear only in the final group. The **final-quantum map** is:
```
pad 0 -> 5 data bytes
pad 1 -> 4 data bytes
pad 3 -> 3 data bytes
pad 4 -> 2 data bytes
pad 6 -> 1 data byte
pad 2,5,7 -> malformed record
```
`=` inside the data area, or any non-alphabet byte, -> `malformed record`.

---

## 4. Record types (wire layouts and field semantics)

Tags: HEARTBEAT 0x10, SENSOR 0x11, EVENT 0x12, DIAG 0x13, GEO 0x14,
BATTERY 0x15, NET 0x16, LOG 0x17, CONFIG 0x18, KEYREF 0x19, FIRMWARE 0x1A.
Any other tag is `malformed record` (rendered `UNKNOWN` where a type name is
required).

| Type | Payload wire layout (in order) |
|------|--------------------------------|
| HEARTBEAT | `uptime_s u32`, `seq u32` |
| SENSOR | `sensor_id u16`, `count u8`, `count` * f32 (IEEE-754 LE bits) |
| EVENT | `code u16`, `payload_len u16`, `payload[payload_len]` |
| DIAG | `subsystem u16`, `blob_len u16`, `blob[blob_len]` |
| GEO | `lat_e7 i32`, `lon_e7 i32`, `alt_mm i32` |
| BATTERY | `pct u8`, `temp_c_e1 i16`, `cycles u32` |
| NET | `iface_id u8`, `rx_bytes u32`, `tx_bytes u32`, `rx_pkts u32`, `tx_pkts u32` |
| LOG | `severity u8`, `msg_len u16`, `msg[msg_len]` |
| CONFIG | `pair_count u8`, then per pair: `klen u8`, key bytes, `vlen u8`, value bytes |
| KEYREF | `slot_id u8`, `label_len u8`, `label[label_len]` |
| FIRMWARE | `major u16`, `minor u16`, `patch u16`, `hash[8]` |

Fixed-size records (HEARTBEAT/GEO/BATTERY/NET/FIRMWARE) require the TLV `len` to
equal exactly their size; variable records require the declared inner length
(`payload_len`/`blob_len`/`msg_len`/label/pairs) to consume the TLV payload
**exactly** (else `malformed record`).

### 4.1 Redaction (decode / query only)

The `decode` and `query` paths run a keystore-aware redaction pass before
printing; `stats/index/export/validate/diff/...` (the "walk" path) never redact.
- **KEYREF** with `slot_id` in `{1,2}` (the provisioned session slots) is
  redacted: `label` -> empty, `label_len` -> 0, `redacted` -> 1.
- **DIAG** with `subsystem >= 0xFF00` is redacted: `blob` -> empty,
  `blob_len` -> 0, `redacted` -> 1.
- All other records are untouched; `redacted` is otherwise 0.
The redaction *decision* depends only on the slot/subsystem, not on any key
value, so all graded output is independent of `DTL_SEED`.

---

## 5. Query language (`query`, `select`)

Grammar (C-like precedence): `||` < `&&` < `!` < comparison; parentheses group.
Comparisons: `==  !=  <  <=  >  >=`. Operands are integer literals, quoted
string literals, or field references.

Field references:
- `type` -> the record's tag value (integer).
- A bare type name (`HEARTBEAT`, ...) -> its tag constant. Type names are
  matched **case-insensitively**.
- A bare field name resolves against the current record's type (e.g. `seq`,
  `pct`, `lat`, `msg`). Field-name matching is **case-sensitive**.
- A dotted `TYPE.field` resolves only when the record is of `TYPE`.
- CONFIG: a bare name is looked up as a config **key** (value is its string).

Rankable/queryable field names per type (integers unless noted):
HEARTBEAT `seq`,`uptime`; GEO `lat`,`lon`,`alt`; BATTERY `pct`,`temp`,`cycles`;
NET `iface`,`rx_bytes`,`tx_bytes`,`rx_pkts`,`tx_pkts`; FIRMWARE
`major`,`minor`,`patch`; SENSOR `id`,`count`; EVENT `code`,`len`; LOG
`severity`,`len`,`msg`(string); CONFIG `<key>`(string); KEYREF `slot`,
`label`(string); DIAG `subsystem`,`len`.

Value model: a value is an **integer**, a **string**, or **none** (the field is
absent on this record). Comparison semantics:
- If either operand is **none**, the comparison is **false** for every operator
  (a missing field never matches, `!=` included).
- int vs int: signed 64-bit comparison.
- string vs string: lexicographic by bytes, shorter-is-less on a common prefix.
- int vs string: `==` is false, `!=` is true, all ordering operators false.
Truthiness (for `&&`/`||`/`!` and the top-level result): int != 0, non-empty
string, none is false. `&&`/`||` short-circuit.

---

## 6. Commands (exact output)

Diagnostics: on any error a command prints `error: <msg>\n` to **stderr** and
returns 1, where `<msg>` is the `dtl_strerror` string
(`input truncated`, `bad magic`, `unsupported version`, `malformed header`,
`malformed record`, `value out of range`, `out of memory`, `invalid argument`,
`i/o error`, `malformed query`). Argument-count/usage errors print the usage
block to stderr and return 2.

### 6.1 decode `<file>`
One line per record, in wire order across sections; global 0-based index.
Line: `"%zu %s"` (index, TYPE) then a per-type tail then `\n`:
- HEARTBEAT: ` uptime_s=%u seq=%u`
- GEO: ` lat_e7=%d lon_e7=%d alt_mm=%d`
- BATTERY: ` pct=%u temp_c_e1=%d cycles=%u`
- NET: ` iface_id=%u/%s rx_bytes=%u tx_bytes=%u rx_pkts=%u tx_pkts=%u` where
  `%s` is `ext` if `iface_id >= 128` else `int`.
- FIRMWARE: ` major=%u minor=%u patch=%u hash=` + 16 lowercase hex chars.
- SENSOR: ` sensor_id=%u count=%u samples=` + samples joined by `,`, each `%g`.
- EVENT: ` code=%u payload_len=%u payload=` + payload as lowercase hex.
- LOG: ` severity=%u msg_len=%u msg="` + raw msg bytes + `"` (no escaping).
- CONFIG: ` pair_count=%u` then ` %s=%s` per pair (raw key/value).
- KEYREF: ` slot_id=%u label_len=%u label="%.*s" redacted=%u` (post-redaction).
- DIAG: ` subsystem=0x%04x blob_len=%u blob=` + blob hex + ` redacted=%u`
  (subsystem is lowercase hex zero-padded to 4; post-redaction).
On a typed-parse failure, stderr gets `offending record:\n` + a hex dump, then
the `error:` line.

### 6.2 query `<expr> <file>`
Same as `decode` but only records where `expr` matches are printed; the global
index still counts every record (matched or not).

### 6.3 dump `<file>`
`version=%u flags=0x%02x sections=%u hmac=%s\n` (hmac = `yes`/`no`), then per
section `section %u: type=%u codec=%u raw_len=%u comp_len=%u offset=%u\n`.

### 6.4 stats `<file>` (walk; no redaction)
`records: %llu\n`; if any parse errors `parse-errors: %llu\n`;
`by-type:\n` then per tag 0..255 with nonzero count `  %-10s %llu\n`;
`numeric:\n` then, for each aggregate with count>0, in this fixed order:
`hb.uptime_s, hb.seq, battery.pct, battery.cycles, geo.lat_e7, geo.lon_e7,
geo.alt_mm, net.rx_bytes, net.tx_bytes, net.rx_pkts, net.tx_pkts,
sensor.samples, sensor.value, event.code, event.payload_len, diag.blob_len,
config.pairs`, each line
`  %-22s n=%-6llu min=%-14.3f max=%-14.3f avg=%.3f\n`;
then, if any log record seen, `log-severity:\n` and per nonzero severity
`  %-3u %llu\n`; then `keyref-redacted`/`diag-redacted` lines only if nonzero
(never, on the walk path). Aggregates accumulate as doubles.

### 6.5 index `<file>` (walk)
`indexed-records: %llu\n`, `postings:\n`, then per tag 0..255 with nonzero
count `  %-10s %llu\n`.

### 6.6 export `<file> csv` (walk)
Header `index,tag,f0,f1,f2,f3,f4,f5\n`. One row per record, `%llu,%s`
(index, TYPE name) then per-type columns; every row terminated by `\n`.
- HEARTBEAT `,%u,%u,,,,`; GEO `,%d,%d,%d,,,`; BATTERY `,%u,%d,%u,,,`;
- NET `,%u,%u,%u,%u,%u,` (iface_id plain, no int/ext);
- FIRMWARE `,%u,%u,%u,` + hash hex + `,,`;
- SENSOR `,%u,%u` (id,count) then up to first 4 samples each `,%.6g`;
- EVENT `,%u,%u,` (code,payload_len) + payload hex + `,,`;
- DIAG `,%u,%u,%u,` (subsystem **decimal**, blob_len, redacted) + blob hex + `,,`;
- LOG `,%u,` (severity) + CSV-quoted msg + `,,,`;
- CONFIG `,%u` (pair_count) then up to first 2 pairs `,`+quoted key+`,`+quoted value;
- KEYREF `,%u,%u,` (slot_id,redacted) + CSV-quoted label + `,,,`.
CSV quoting: always wrap the field in `"`, and double any interior `"`; nothing
else is escaped. Numeric fields are unquoted. Hex is lowercase.

### 6.7 export `<file> json` (walk)
`[` then, per record, `%s\n  {...}` where `%s` is `` for the first record and
`,` thereafter; then finally `\n]\n`. Object: `{"index":%llu,"tag":%u,
"type":"%s"` then per-type keys:
- HEARTBEAT `,"uptime_s":%u,"seq":%u`
- GEO `,"lat_e7":%d,"lon_e7":%d,"alt_mm":%d`
- BATTERY `,"pct":%u,"temp_c_e1":%d,"cycles":%u`
- NET `,"iface_id":%u,"rx_bytes":%u,"tx_bytes":%u,"rx_pkts":%u,"tx_pkts":%u`
- FIRMWARE `,"version":"%u.%u.%u","hash_hex":"`+hex+`"`
- SENSOR `,"sensor_id":%u,"samples":[` + all samples joined by `,` each `%.9g` + `]`
- EVENT `,"code":%u,"payload_hex":"`+hex+`"`
- DIAG `,"subsystem":%u,"redacted":%s,"blob_hex":"`+hex+`"` (subsystem decimal;
  redacted is bare `true`/`false`)
- LOG `,"severity":%u,"msg":` + JSON-quoted string
- CONFIG `,"pairs":{` + `"k":"v"` pairs comma-separated + `}`
- KEYREF `,"slot_id":%u,"redacted":%s,"label":` + JSON-quoted string
then `}`. JSON string escaping: `"`->`\"`, `\`->`\\`, `\n \r \t` as such, any
other byte `< 0x20` as `\u%04x` (lowercase); bytes `>= 0x80` pass through raw.
An empty container prints `[\n]\n`.

### 6.8 validate `<file>` (walk)
Per record, checks in order (severity issue lines
`%-7s section=%u record=%llu %s\n`, severity in `info`/`warning`/`error`):
- HEARTBEAT `seq==0` -> warning `heartbeat with seq 0`.
- SENSOR `count==0` -> info `sensor record with no samples`.
- EVENT `payload_len==0` -> warning `event 0x%04x with empty payload` (code).
- DIAG `blob_len==0 && !redacted` -> warning `diag subsystem %u with empty blob`.
- GEO `|lat_e7|>900000000` -> error `latitude %d out of range`; then
  `|lon_e7|>1800000000` -> error `longitude %d out of range` (both may fire).
- BATTERY `pct>100` -> error `battery pct %u over 100`.
- NET `rx_pkts==0 && rx_bytes!=0` -> warning `rx_bytes nonzero with zero rx_pkts`;
  `tx_pkts==0 && tx_bytes!=0` -> warning `tx_bytes nonzero with zero tx_pkts`.
- LOG `severity>7` -> warning `log severity %u above syslog range`;
  `msg_len==0` -> info `empty log message`.
- CONFIG each pair with empty key -> error `config pair %u has empty key`.
- KEYREF `slot_id==0` -> warning `keyref references reserved slot 0`.
- FIRMWARE all-zero version -> warning `firmware version 0.0.0`.
- unknown tag -> error `unknown record tag 0x%02x`.
Structural failures surface as error `decode/parse failure: %s`, and if the
whole container is rejected, a trailing error `container rejected: %s`.
Summary: `validate: records=%llu errors=%llu warnings=%llu -> %s\n`
(verdict `FAIL` if any error else `OK`). Exit code 1 iff any error.

### 6.9 diff `<a> <b>`
Positional record compare (index i in `[0, min(count_a,count_b))`), then tail
records reported as only-in-A / only-in-B. Changed: `record %llu: %s\n` where
the reason is the first differing field, e.g. `tag %s != %s`,
`u.battery.pct 15 != 20`, `sensor.samples[%u] %.9g != %.9g`,
`event payload differs (%u vs %u bytes)`, `diag blob differs (%u vs %u bytes)`,
`log message differs`, `config pair %u differs`, `keyref label differs`,
`firmware hash differs`. Only-in-A: `record %llu: only in %s (tag %s)\n` (the
path, then tag name); same for B. Finally `diff: %llu record(s) differ\n`.
Exit 1 iff any differ. (Redaction is not ignored here.)

### 6.10 timeline `<file>`
`expected=60`, `tolerance=2` (gap threshold 120s). Each HEARTBEAT opens a
session. Header `sessions: %llu (heartbeat interval %us, gap tolerance %ux)\n`.
Per session i: `  [%3llu] uptime=%-10us seq=%-8u records=%-4llu tags=` then per
tag 0..255 with nonzero per-session count `%s%s:%llu` (first separator ``, then
`,`), then `\n`. For i>0, one anomaly line if applicable:
`        ORDERING: uptime decreased (%u -> %u)\n` when `cur<prev`, else
`        GAP: %us since previous heartbeat\n` when `delta > tolerance*expected`.
If any records precede the first heartbeat:
`unattributed-records (before first heartbeat): %llu\n`. Summary:
`timeline: gaps=%llu ordering-violations=%llu\n`.

### 6.11 topk `<file> <field> <n>`
Rankable fields: `heartbeat.uptime_s, heartbeat.seq, battery.pct,
battery.temp_c_e1, battery.cycles, geo.lat_e7, geo.lon_e7, geo.alt_mm,
net.rx_bytes, net.tx_bytes, net.rx_pkts, net.tx_pkts, sensor.sensor_id,
sensor.count, event.code, event.payload_len, log.severity, config.pair_count,
diag.blob_len` (unknown field -> `invalid argument`). Collect `(value,
record_index)` for every record of the field's type; sort **descending by
value, stable** (ties keep ascending wire order -> earlier record ranks first).
`shown = (n==0) ? candidate_count : n`; **callers must pass `n <=
candidate_count`** (`n==0` means "all"). Header
`top-%llu by %s (%llu candidates):\n` (shown, field, count), then per row
`  %4llu  record=%-8llu value=%.3f\n` (rank from 1).

### 6.12 dedup `<in> <out>`
Drop later records that are field-for-field equal (redaction-ignoring compare;
`keyref.label`/`.redacted` and `diag.redacted` excluded) to an earlier kept
record of the same tag; first occurrence wins (stable). Replay kept records in
wire order, opening a new output section whenever the source `section_index`
changes, using that source section's `type` and `codec_id`. No HMAC.
Stdout `dedup: dropped %llu duplicate record(s)\n`.

### 6.13 sample `<in> <out> <n> <seed>`
PRNG xorshift32: `state = seed ? seed : 0x9E3779B9`;
`next(): x^=x<<13; x^=x>>17; x^=x<<5; state=x; return x` (all 32-bit);
`below(bound)`: if `bound<=1` return 0; `limit = UINT32_MAX -
(UINT32_MAX % bound)`; draw `next()` until `< limit`; return `v % bound`.
Selection (Algorithm R): if `n==0 || n>=count`, keep all (no draws); else
`reservoir[0..n)=0..n-1`; for `i=n..count-1`: `j=below(i+1)`; if `j<n`
`reservoir[j]=i`. Kept set = reservoir. Replay kept records in wire order,
new output section on source `section_index` change (source `type`/`codec_id`).
No HMAC. Stdout `sample: took %llu record(s)\n`. Byte-deterministic in
(input, n, seed).

### 6.14 select `<expr> <in> <out>`
Keep records matching `expr` (section 5), wire order; new output section on
source `section_index` change (source `type`/`codec_id`). No HMAC. Stdout
`select: kept %llu record(s)\n`.

### 6.15 merge `<out> <in>...`
Accumulate records per tag across inputs in argument-then-wire order; emit one
section per present tag in ascending tag order, `type=tag`, **codec = store**.
No HMAC. No stdout.

### 6.16 split `<file> <out-dir> [prefix]`
For each present tag ascending, write `<out-dir>/<prefix>_<TYPE>.dtl`
(default prefix `split`), a single-section store container (`type=tag`) with
that tag's records in relative order. Per file stdout
`wrote %s (%llu records)\n`.

### 6.17 repack `<in> <out> <codec-id>`
Replay records in wire order, new output section on source `section_index`
change (source `type`), re-encoding **every** section with the given codec id
(0..6; unknown -> `invalid argument`). No HMAC. No stdout.

### 6.18 sign `<in> <out> --key <hex>`
Re-emit records (source `section_index`/`type`/`codec_id` preserved), set the
HMAC flag, append the 32-byte trailer `MAC(key, [0,total-32))`. No stdout.

### 6.19 verify `<file> [--key <hex>]`
Parse failure -> `verify: bad-container\n`, exit 1. No trailer ->
`verify: no-hmac\n`, exit 0. Trailer but no key -> `verify: no-key\n`, exit 1.
Trailer + key: `authenticated = (MAC(key,[0,len-32)) == trailer)`; additionally,
if there is >=1 section, decode section 0 and clear `authenticated` on failure.
`verify: OK\n` (exit 0) if authenticated else `verify: FAIL\n` (exit 1).

### 6.20 import `<csv> <out>`
Parse the exporter's CSV (optional header line whose first 10 bytes are
`index,tag,`; blank lines skipped; RFC-4180-style quoting recognized only when
`"` is a field's first byte, `""` -> `"`). Field 0 (index) ignored; field 1 is
the tag name (exact, case-sensitive). Columns map to record fields as produced
by `export csv` (section 6.6): SENSOR reads up to 4 samples from f2.. skipping
empty fields; EVENT/DIAG cross-check hex length against the declared length;
CONFIG requires `pair_count<=2`; KEYREF/DIAG force `redacted=0`. Integers via
base-10 `strtoul`/`strtol` (exact, no trailing garbage); floats via `strtof`
(trailing garbage tolerated). Emit all records into a **single store section**
(`type=1`), unsigned. Stdout `import: %llu record(s)\n`.

### 6.21 import-json `<json> <out>`
Parse a JSON **array** of record objects with a hand-written parser:
- Whitespace is space/tab/CR/LF. Max nesting depth 64 (root array at depth 0).
- Values: `{`,`[`,`"`, `true`/`false`/`null` (exact), else a number.
- Number grammar: optional `-`, then >=1 digit, optional `.`+digits, optional
  `e`/`E`+optional sign+digits (leading zeros and a trailing `.` are accepted).
  Numbers are stored as text; integer fields reject a value containing `.`/`e`.
- Strings: escapes `\" \\ \/ \b \f \n \r \t` and `\uXXXX`; **`\u` code points
  `> 0x7F` are rejected**; raw bytes `>= 0x80` pass through; unterminated -> error.
- Objects: string keys, `:` separators, no trailing comma; duplicate keys keep
  the first.
Per object: `tag` is required (numeric, `<= 0xFF`); `type`/`index` ignored.
Field mapping mirrors `export json` (section 6.7): SENSOR `samples` array
(<=255); EVENT `payload_hex` (length derives `payload_len`); DIAG requires bool
`redacted` (true forces empty blob); CONFIG `pairs` object (<=255); KEYREF
requires bool `redacted`; FIRMWARE `version` via `%u.%u.%u` (each <=0xFFFF),
`hash_hex` exactly 8 bytes. Emit all records into a **single store section**
(`type=1`), unsigned. Empty array -> a valid empty container. Any malformed
JSON or schema violation -> `malformed record`, no output. Stdout
`import: %llu record(s)\n`.

---

## 6.22 Malformed input (defined errors)

Every malformed container has a **defined** outcome: it is rejected with the
specific error produced by applying the validation order of section 1.1 (then,
inside a section, section 3's codec rules, section 2's TLV framing, and section
4's record rules), printed as `error: <message>` on stderr with exit code 1 --
never a crash, undefined behaviour, out-of-bounds access, or a wrong-accept.
Read commands that stream records (`decode`, `query`) emit the records produced
before the offending one, then the error. The report/walk commands
(`stats`, `index`, `validate`, `timeline`, `export`, ...) instead recover from a
section-level decode/parse failure: they skip the rest of that section and
continue, so `stats` reports `parse-errors`, `validate` emits a
`decode/parse failure: <message>` issue, and the others simply see fewer
records; a container-level parse failure still aborts them with the error. The
CSV exporter emits its header before walking (so a container error yields the
header then the error); the JSON exporter always emits its `[` ... `\n]\n`
frame. This behaviour is memory-safe under the sanitizers for every input.

## 7. Determinism

All graded output is a pure function of the input bytes and CLI arguments. No
wall-clock, no unseeded RNG, no ASLR/pointer-dependent output, no
filesystem-iteration-order dependence. The `sample` PRNG is fully specified
above. The `DTL_SEED` device key affects only redaction *provisioning* and thus
never changes any graded output value.
