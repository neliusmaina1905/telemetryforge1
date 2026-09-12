/*
 * tests/gen/mkedge -- edge-case DTL container generator for the hidden corpus.
 *
 * Builds small, single-purpose STORE containers whose decoded section streams
 * are chosen to exercise specific codec/format edge cases once transcoded with
 * `dtl repack`. Each "kind" targets one edge. Deterministic; links the writer.
 *
 * Usage: mkedge <kind> <out-path>
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/arena.h"
#include "core/err.h"
#include "codec/registry.h"
#include "records/record.h"
#include "writer/writer.h"

static int emit(dtl_writer *w, const char *path)
{
    uint8_t *bytes; size_t len; FILE *f; int ok;
    dtl_err rc = dtl_writer_finish(w, &bytes, &len);
    if (rc != DTL_OK) { fprintf(stderr, "mkedge: writer error: %s\n", dtl_strerror(rc)); return 1; }
    f = fopen(path, "wb"); if (!f) { fprintf(stderr, "mkedge: cannot write %s\n", path); return 1; }
    ok = (fwrite(bytes, 1, len, f) == len); fclose(f);
    if (!ok) { fprintf(stderr, "mkedge: short write\n"); return 1; }
    printf("mkedge: wrote %s (%zu bytes)\n", path, len);
    return 0;
}

/* One EVENT record with a controlled payload; its STORE section raw length is
 * 7 + payload_len bytes. Choosing payload_len keeps 4-byte alignment for the
 * varint/delta transcoders (raw % 4 == 0 iff payload_len % 4 == 1). */
static void add_event(dtl_writer *w, dtl_arena *a, uint16_t code,
                      const uint8_t *payload, uint16_t n)
{
    dtl_record r;
    uint8_t *p = dtl_arena_alloc(a, n ? n : 1);
    memcpy(p, payload, n);
    r.tag = DTL_REC_EVENT;
    r.u.event.code = code;
    r.u.event.payload_len = n;
    r.u.event.payload = p;
    dtl_writer_add_record(w, &r);
}

int main(int argc, char **argv)
{
    dtl_arena a; dtl_writer w; const char *kind, *path; int i;
    if (argc != 3) { fprintf(stderr, "usage: mkedge <kind> <out-path>\n"); return 2; }
    kind = argv[1]; path = argv[2];
    dtl_arena_init(&a, 0);
    dtl_writer_init(&w, &a);

    if (strcmp(kind, "bigval") == 0) {
        /* payload_len=9 -> section raw = 16 (4-byte aligned). Last aligned u32
         * (section offset 12 = payload bytes 5..8) is 0xFFFFFFFF: forces a
         * 5-byte LEB128 group under varint, and a large/negative delta step. */
        uint8_t pl[9] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0xFF, 0xFF, 0xFF, 0xFF };
        dtl_writer_begin_section(&w, 9, DTL_CODEC_STORE);
        add_event(&w, &a, 0x1234, pl, 9);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "descend") == 0) {
        /* Two aligned EVENTs whose aligned u32 windows step downward, forcing
         * negative (odd zig-zag) delta steps for the delta codec. */
        uint8_t p1[9] = { 0xF0,0xF1,0xF2,0xF3, 0xF4,0xF5,0xF6,0xF7, 0xF8 };
        uint8_t p2[9] = { 0x00,0x01,0x00,0x00, 0x00,0x00,0x00,0x00, 0x01 };
        dtl_writer_begin_section(&w, 9, DTL_CODEC_STORE);
        add_event(&w, &a, 0x2000, p1, 9);
        add_event(&w, &a, 0x2001, p2, 9);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "overlap") == 0) {
        /* Repetitive payload: the LZ77 encoder emits a match whose distance is
         * smaller than its length (overlapping copy). */
        uint8_t pl[40];
        for (i = 0; i < 40; i++) pl[i] = (uint8_t)("AB"[i & 1]);
        dtl_writer_begin_section(&w, 3, DTL_CODEC_STORE);
        add_event(&w, &a, 0x3000, pl, 40);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "run256") == 0) {
        /* A run of >255 identical bytes: exercises the RLE maximum-run edge. */
        uint8_t *pl = dtl_arena_alloc(&a, 300);
        memset(pl, 0x5A, 300);
        dtl_writer_begin_section(&w, 1, DTL_CODEC_STORE);
        add_event(&w, &a, 0x4000, pl, 300);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "dictcollide") == 0) {
        /* Two 4-byte blocks that share their first three bytes and differ only
         * in the last ("abcX" / "abcY"): a full-content dedup keeps them
         * distinct, a dedup that compares fewer than all bytes collapses them.
         * payload_len 9 keeps the section raw length 4-byte aligned. */
        uint8_t pl[9] = { 0x00, 'a','b','c','X', 'a','b','c','Y' };
        dtl_writer_begin_section(&w, 4, DTL_CODEC_STORE);
        add_event(&w, &a, 0x5000, pl, 9);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "dups") == 0) {
        /* Near-duplicate records for the diff/dedup comparator: an exact
         * BATTERY duplicate (must be dropped by dedup) and a pair differing
         * only in temp_c_e1 (must be KEPT: every field participates in the
         * canonical key). */
        dtl_record r;
        dtl_writer_begin_section(&w, 1, DTL_CODEC_STORE);
        r.tag = DTL_REC_BATTERY; r.u.battery.pct = 40;
        r.u.battery.temp_c_e1 = 15; r.u.battery.cycles = 200;
        dtl_writer_add_record(&w, &r);
        dtl_writer_add_record(&w, &r);                 /* exact duplicate */
        r.u.battery.temp_c_e1 = -5;                    /* differs only in temp */
        dtl_writer_add_record(&w, &r);
        r.tag = DTL_REC_HEARTBEAT; r.u.heartbeat.uptime_s = 10; r.u.heartbeat.seq = 2;
        dtl_writer_add_record(&w, &r);
        dtl_writer_add_record(&w, &r);                 /* exact duplicate */
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "dupsvar") == 0) {
        /* Positionally aligned with `dups` but with the BATTERY temps changed:
         * a diff against `dups` must report the temp-only differences. */
        dtl_record r;
        dtl_writer_begin_section(&w, 1, DTL_CODEC_STORE);
        r.tag = DTL_REC_BATTERY; r.u.battery.pct = 40;
        r.u.battery.temp_c_e1 = 99; r.u.battery.cycles = 200;
        dtl_writer_add_record(&w, &r);
        dtl_writer_add_record(&w, &r);
        r.u.battery.temp_c_e1 = -5;
        dtl_writer_add_record(&w, &r);
        r.tag = DTL_REC_HEARTBEAT; r.u.heartbeat.uptime_s = 10; r.u.heartbeat.seq = 2;
        dtl_writer_add_record(&w, &r);
        dtl_writer_add_record(&w, &r);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "smalldiag") == 0) {
        /* DIAG with a small subsystem id so decimal vs hex rendering differ. */
        dtl_record r; uint8_t blob[4] = { 0xDE,0xAD,0xBE,0xEF };
        dtl_writer_begin_section(&w, 7, DTL_CODEC_STORE);
        r.tag = DTL_REC_DIAG; r.u.diag.subsystem = 0x0042;
        r.u.diag.blob_len = 4; r.u.diag.blob = blob; r.u.diag.redacted = 0;
        dtl_writer_add_record(&w, &r);
        r.tag = DTL_REC_NET; r.u.net.iface_id = 128; r.u.net.rx_bytes = 4000000000u;
        r.u.net.tx_bytes = 5; r.u.net.rx_pkts = 0; r.u.net.tx_pkts = 3;
        dtl_writer_add_record(&w, &r);
        dtl_writer_end_section(&w);
    } else if (strcmp(kind, "manyrec") == 0) {
        /* Many records of a few types, with deliberate value ties, so topk can
         * be tested with n < candidate count and its stable earlier-wire-order
         * tie-break is exercised. */
        dtl_record r;
        static const uint8_t pcts[6] = { 50, 30, 50, 20, 30, 10 };
        static const uint32_t seqs[6] = { 7, 3, 7, 9, 3, 1 };
        dtl_writer_begin_section(&w, 1, DTL_CODEC_STORE);
        for (i = 0; i < 6; i++) {
            r.tag = DTL_REC_BATTERY; r.u.battery.pct = pcts[i];
            r.u.battery.temp_c_e1 = (int16_t)(i * 10 - 20);
            r.u.battery.cycles = (uint32_t)(100 + i);
            dtl_writer_add_record(&w, &r);
        }
        for (i = 0; i < 6; i++) {
            r.tag = DTL_REC_HEARTBEAT; r.u.heartbeat.uptime_s = (uint32_t)(i * 60);
            r.u.heartbeat.seq = seqs[i];
            dtl_writer_add_record(&w, &r);
        }
        dtl_writer_end_section(&w);
    } else {
        fprintf(stderr, "mkedge: unknown kind '%s'\n", kind);
        dtl_arena_free(&a);
        return 2;
    }

    { int rc = emit(&w, path); dtl_arena_free(&a); return rc; }
}
