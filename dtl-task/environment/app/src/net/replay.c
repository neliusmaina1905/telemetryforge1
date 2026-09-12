#include "net/replay.h"

#include <stdlib.h>
#include <string.h>

/* Map a sequence number to its window slot. */
static uint32_t dtl_replay_index(const dtl_replay *r, uint32_t seq)
{
    (void)r;
    return seq % DTL_REPLAY_WINDOW;
}

void dtl_replay_init(dtl_replay *r, uint32_t start_seq)
{
    memset(r, 0, sizeof(*r));
    r->base = start_seq;
    r->next = start_seq;
}

dtl_err dtl_replay_store(dtl_replay *r, const uint8_t *payload, uint32_t len,
                         uint32_t *out_seq)
{
    uint32_t idx;
    dtl_replay_slot *slot;
    uint8_t *copy;

    if (r == NULL || (payload == NULL && len != 0))
        return DTL_ERR_INVAL;
    if (r->live >= DTL_REPLAY_WINDOW)
        return DTL_ERR_RANGE;

    idx = dtl_replay_index(r, r->next);
    slot = &r->slots[idx];

    copy = malloc(len ? len : 1u);
    if (copy == NULL)
        return DTL_ERR_OOM;
    if (len != 0)
        memcpy(copy, payload, len);

    slot->seq = r->next;
    slot->payload = copy;
    slot->len = len;
    slot->in_use = 1;

    if (out_seq != NULL)
        *out_seq = r->next;
    r->next++;
    r->live++;
    return DTL_OK;
}

dtl_err dtl_replay_get(const dtl_replay *r, uint32_t seq,
                       const uint8_t **out, uint32_t *out_len)
{
    uint32_t idx;
    const dtl_replay_slot *slot;

    if (r == NULL || out == NULL || out_len == NULL)
        return DTL_ERR_INVAL;
    if (seq < r->base || seq >= r->next)
        return DTL_ERR_RANGE;

    idx = dtl_replay_index(r, seq);
    slot = &r->slots[idx];
    if (!slot->in_use || slot->seq != seq)
        return DTL_ERR_RANGE;

    *out = slot->payload;
    *out_len = slot->len;
    return DTL_OK;
}

size_t dtl_replay_ack(dtl_replay *r, uint32_t seq)
{
    size_t released = 0;
    uint32_t s;

    if (r == NULL)
        return 0;
    if (seq < r->base)
        return 0;
    if (seq >= r->next)
        seq = r->next - 1u;

    for (s = r->base; s <= seq; s++) {
        uint32_t idx = dtl_replay_index(r, s);
        dtl_replay_slot *slot = &r->slots[idx];
        if (slot->in_use) {
            free(slot->payload);
            slot->payload = NULL;
            slot->in_use = 0;
            released++;
        }
    }

    r->base = seq + 1u;
    r->live -= released;
    return released;
}

dtl_err dtl_replay_drop(dtl_replay *r, uint32_t seq)
{
    uint32_t idx;
    dtl_replay_slot *slot;

    if (r == NULL)
        return DTL_ERR_INVAL;
    if (seq < r->base || seq >= r->next)
        return DTL_ERR_RANGE;

    idx = dtl_replay_index(r, seq);
    slot = &r->slots[idx];
    if (!slot->in_use || slot->seq != seq)
        return DTL_ERR_RANGE;

    /* Release the payload; the slot is reclaimed by the next ack that reaches
     * its sequence, which advances base past it. */
    free(slot->payload);
    r->live--;
    return DTL_OK;
}

void dtl_replay_free(dtl_replay *r)
{
    uint32_t i;

    if (r == NULL)
        return;

    for (i = 0; i < DTL_REPLAY_WINDOW; i++) {
        if (r->slots[i].in_use) {
            free(r->slots[i].payload);
            r->slots[i].payload = NULL;
            r->slots[i].in_use = 0;
        }
    }
    r->live = 0;
}
