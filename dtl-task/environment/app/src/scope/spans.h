#ifndef DTL_SCOPE_SPANS_H
#define DTL_SCOPE_SPANS_H

#include <stddef.h>
#include <stdint.h>

#include "core/arena.h"
#include "core/err.h"

/*
 * scope/spans -- a tokenizer that splits a text line into borrowed field spans.
 *
 * A line like "a,bb,ccc" is split on a delimiter into spans, each a (pointer,
 * length) view into a working buffer the tokenizer owns. The tokenizer copies
 * the input line into that working buffer once, then hands out spans that point
 * into it, so a caller can read the fields without per-field allocation.
 *
 * The working buffer is reused across lines: dtl_spanner_split can be called
 * again on the next line, which overwrites the buffer with the new line's
 * content. Spans from a previous split therefore stop being valid once the next
 * split runs -- a caller that needs field bytes past the next split copies them
 * out first. The spans of the CURRENT split stay valid until then.
 */

typedef struct dtl_span {
    const uint8_t *p;   /* -> field bytes in the working buffer              */
    uint32_t       len;
} dtl_span;

typedef struct dtl_spanner {
    dtl_arena *a;

    uint8_t   *work;    /* working buffer holding the current line           */
    size_t     work_cap;
    size_t     work_len;/* bytes of the current line                         */

    dtl_span  *spans;   /* span array for the current line                   */
    size_t     nspans;
    size_t     span_cap;
} dtl_spanner;

/* dtl_spanner_init -- bind a spanner to an arena for its span-array growth. */
void dtl_spanner_init(dtl_spanner *s, dtl_arena *a);

/*
 * dtl_spanner_split -- copy line[0..len) into the working buffer and split it on
 * `delim` into field spans. On success the spans are available via
 * dtl_spanner_count / dtl_spanner_at until the next split. Returns DTL_OK or
 * DTL_ERR_OOM.
 */
dtl_err dtl_spanner_split(dtl_spanner *s, const uint8_t *line, size_t len,
                          uint8_t delim);

/*
 * dtl_spanner_normalize -- rewrite the current line's working buffer in place to
 * strip a trailing run of `pad` bytes from each field, updating the field spans
 * to the trimmed lengths. Cheaper than re-splitting; used for fixed-width feeds
 * that pad fields. The spans stay valid (their pointers still address the
 * working buffer) with possibly shorter lengths.
 */
void dtl_spanner_normalize(dtl_spanner *s, uint8_t pad);

/* dtl_spanner_count -- number of fields in the current split. */
size_t dtl_spanner_count(const dtl_spanner *s);

/*
 * dtl_spanner_at -- the i-th field span of the current split, or a {NULL,0} span
 * if i is out of range.
 */
dtl_span dtl_spanner_at(const dtl_spanner *s, size_t i);

/* dtl_spanner_free -- release the working buffer. The arena is the caller's. */
void dtl_spanner_free(dtl_spanner *s);

#endif /* DTL_SCOPE_SPANS_H */
