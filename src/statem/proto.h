#ifndef DTL_STATEM_PROTO_H
#define DTL_STATEM_PROTO_H
#include <stddef.h>
#include <stdint.h>
#include "core/arena.h"
#include "core/err.h"
/*
 * statem/proto -- a mode-switched record stream.
 *
 * The stream carries records in one of two modes, toggled by a control record:
 *   COMPACT mode: each record is  tag u8, val u8         (2 bytes)
 *   WIDE    mode: each record is  tag u8, val u32        (5 bytes)
 * A control byte 0xFF switches modes. The parser tracks the current mode and
 * decodes each record with the field widths of the active mode.
 */
typedef struct dtl_proto_rec { uint8_t tag; uint32_t val; } dtl_proto_rec;
typedef dtl_err (*dtl_proto_fn)(const dtl_proto_rec *r, void *user);
dtl_err dtl_proto_run(const uint8_t *in, size_t in_len,
                      dtl_proto_fn on_rec, void *user);

/*
 * dtl_proto_echo -- decode the stream and re-emit each record's value bytes into
 * `echo` (capacity echo_cap), in the width of the record's mode. Sets *echo_len.
 * The echo buffer is pre-sized from the record count; returns DTL_ERR_RANGE if
 * it would overflow.
 */
dtl_err dtl_proto_echo(const uint8_t *in, size_t in_len,
                       uint8_t *echo, size_t echo_cap, size_t *echo_len);
#endif
