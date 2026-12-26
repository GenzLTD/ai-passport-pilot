// main/identity_card_text.c
#include "identity_card_text.h"

#include "consensus.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char *out;
    size_t cap;
    size_t len;
    bool overflow;
} card_buf_t;

static void buf_init(card_buf_t *buf, char *out, size_t cap) {
    buf->out = out;
    buf->cap = cap;
    buf->len = 0;
    buf->overflow = false;
    if (out != NULL && cap > 0u) out[0] = '\0';
}

static void buf_append(card_buf_t *buf, const char *text) {
    if (buf->overflow || text == NULL) return;
    const size_t remaining = buf->cap - buf->len;
    if (remaining == 0u) {
        buf->overflow = true;
        return;
    }
    const int wrote = snprintf(buf->out + buf->len, remaining, "%s", text);
    if (wrote < 0 || (size_t)wrote >= remaining) {
        buf->overflow = true;
        return;
    }
    buf->len += (size_t)wrote;
}

// Append up to `slots` tag names taken from `mask`, plus a "+N" marker for the
// tags that did not fit. Renders "-" when nothing is set.
static void append_tag_row(card_buf_t *buf, uint32_t mask,
                            const char *(*name_fn)(uint8_t), unsigned slots) {
    unsigned shown = 0;
    unsigned total = 0;
    for (uint8_t id = 0; id < CONSENSUS_TAG_COUNT; id++) {
        if ((mask & (UINT32_C(1) << id)) == 0u) continue;
        total++;
        if (shown >= slots) continue;
        if (shown > 0u) buf_append(buf, " ");
        buf_append(buf, name_fn(id));
        shown++;
    }
    if (total == 0u) {
        buf_append(buf, "-");
        return;
    }
    if (total > shown) {
        char extra[16];
        snprintf(extra, sizeof(extra), " +%u", total - shown);
        buf_append(buf, extra);
    }
}

size_t identity_card_text_render(char *out, size_t cap,
                                 const char *short_id,
                                 uint32_t value_mask,
                                 uint32_t interest_mask) {
    if (out == NULL || cap == 0u || short_id == NULL) return 0u;

    card_buf_t buf;
    buf_init(&buf, out, cap);

    buf_append(&buf, "ID   PASSPORT-");
    buf_append(&buf, short_id);
    buf_append(&buf, "\nLAYER 0 / PUBLIC SELF\n\nVALUES\n  ");
    append_tag_row(&buf, value_mask, consensus_value_name, IDENTITY_CARD_VALUE_SLOTS);
    buf_append(&buf, "\n\nINTERESTS\n  ");
    append_tag_row(&buf, interest_mask, consensus_interest_name, IDENTITY_CARD_INTEREST_SLOTS);
    buf_append(&buf, "\n\nOK    TAP / SIMULATE\nUP/DN CHANGE PAGE");

    if (buf.overflow) {
        out[0] = '\0';
        return 0u;
    }
    return buf.len;
}
