// main/stance_app_text.c
#include "stance_app_text.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char *out;
    size_t cap;
    size_t len;
    bool overflow;
} text_buf_t;

static void buf_init(text_buf_t *buf, char *out, size_t cap)
{
    buf->out = out;
    buf->cap = cap;
    buf->len = 0;
    buf->overflow = false;
    if (out != NULL && cap > 0u) out[0] = '\0';
}

static void buf_puts(text_buf_t *buf, const char *text)
{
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

static size_t buf_finish(text_buf_t *buf)
{
    if (buf->overflow) {
        buf->out[0] = '\0';
        return 0u;
    }
    return buf->len;
}

// Wrap an ASCII prompt into at most two lines of `width` characters.
static void buf_put_wrapped(text_buf_t *buf, const char *text, size_t width)
{
    if (text == NULL || width == 0u) return;
    const size_t len = strlen(text);
    size_t start = 0u;
    for (unsigned line = 0u; line < 2u && start < len; line++) {
        size_t take = len - start;
        if (take > width) take = width;
        // Prefer breaking at a space when one is close to the end.
        if (line == 0u && take < len) {
            for (size_t back = take; back > 0u; back--) {
                if (text[start + back - 1u] == ' ') {
                    take = back;
                    break;
                }
            }
        }
        char chunk[80];
        const size_t copy = take < sizeof(chunk) - 1u ? take : sizeof(chunk) - 1u;
        memcpy(chunk, text + start, copy);
        chunk[copy] = '\0';
        buf_puts(buf, chunk);
        start += take;
        if (start < len) buf_puts(buf, "\n   ");
    }
}

size_t stance_text_today(char *out, size_t cap, const stance_question_t *question,
                          stance_choice_t cursor, bool time_unsynced)
{
    if (out == NULL || cap == 0u || question == NULL) return 0u;

    text_buf_t buf;
    buf_init(&buf, out, cap);

    char head[48];
    snprintf(head, sizeof(head), "TODAY Q%02u", (unsigned)question->question_id);
    buf_puts(&buf, head);
    buf_puts(&buf, "\n------------------------\nQ: ");
    buf_put_wrapped(&buf, question->text, 26u);

    for (unsigned opt = 0u; opt < STANCE_OPTION_COUNT; opt++) {
        char line[48];
        snprintf(line, sizeof(line), "\n[%c] %s%s", (char)('A' + opt),
                 question->opt[opt], opt == cursor ? "  <" : "");
        buf_puts(&buf, line);
    }

    buf_puts(&buf, "\n\nUP/DN MOVE  OK PICK");
    if (time_unsynced) {
        buf_puts(&buf, "\nTIME NOT SYNCED");
    }
    buf_puts(&buf, "\nHOLD OK HOME");
    return buf_finish(&buf);
}

size_t stance_text_my_stance(char *out, size_t cap, const stance_question_t *question,
                              stance_choice_t choice, bool picking)
{
    if (out == NULL || cap == 0u || question == NULL) return 0u;

    text_buf_t buf;
    buf_init(&buf, out, cap);

    buf_puts(&buf, "MY STANCE\n------------------------\n");
    if (choice >= STANCE_OPTION_COUNT) {
        buf_puts(&buf, "Q");
        char qid[16];
        snprintf(qid, sizeof(qid), "%02u", (unsigned)question->question_id);
        buf_puts(&buf, qid);
        buf_puts(&buf, " NOT ANSWERED YET\n\nPICK WITH UP/DN + OK");
    } else {
        char line[64];
        snprintf(line, sizeof(line), "Q%02u PICKED: [%c] %s",
                 (unsigned)question->question_id, (char)('A' + choice),
                 question->opt[choice]);
        buf_puts(&buf, line);
    }

    buf_puts(&buf, "\n\nCHANGE -> UP/DN + OK\n");
    if (picking) {
        buf_puts(&buf, "NOW TAP A BADGE:\nHOLD NEAR / PRESS OK\n");
    }
    buf_puts(&buf, "OK TAP   HOLD OK HOME");
    return buf_finish(&buf);
}

size_t stance_text_compass(char *out, size_t cap, const stance_question_t *question,
                            stance_choice_t self_choice, stance_choice_t peer_choice,
                            stance_relation_t relation, const char *peer_label)
{
    if (out == NULL || cap == 0u || question == NULL) return 0u;

    text_buf_t buf;
    buf_init(&buf, out, cap);

    char head[48];
    snprintf(head, sizeof(head), "COMPASS  PEER %s",
             (peer_label != NULL && peer_label[0] != '\0') ? peer_label : "?");
    buf_puts(&buf, head);
    buf_puts(&buf, "\n------------------------\n");

    if (self_choice < STANCE_OPTION_COUNT) {
        char line[48];
        snprintf(line, sizeof(line), "YOU  [%c] %s", (char)('A' + self_choice),
                 question->opt[self_choice]);
        buf_puts(&buf, line);
    } else {
        buf_puts(&buf, "YOU  -");
    }
    if (peer_choice < STANCE_OPTION_COUNT) {
        char line[48];
        snprintf(line, sizeof(line), "\nTHEM [%c] %s", (char)('A' + peer_choice),
                 question->opt[peer_choice]);
        buf_puts(&buf, line);
    } else {
        buf_puts(&buf, "\nTHEM -");
    }

    buf_puts(&buf, "\n\n-> ");
    buf_puts(&buf, stance_relation_label(relation));
    buf_puts(&buf, relation == STANCE_RELATION_DIVERGE
                  ? "\n   GOOD TO TALK"
                  : relation == STANCE_RELATION_COMPLEMENT
                        ? "\n   ROOM TO EXPLAIN"
                        : "\n   SAME DIRECTION");

    if (question->topic != NULL) {
        buf_puts(&buf, "\n\nTOPIC: ");
        buf_puts(&buf, question->topic);
    }
    buf_puts(&buf, "\nOK MORE  HOLD OK HOME");
    return buf_finish(&buf);
}

size_t stance_text_encounters(char *out, size_t cap, const stance_state_t *state,
                               const stance_question_t *question)
{
    if (out == NULL || cap == 0u || state == NULL) return 0u;

    text_buf_t buf;
    buf_init(&buf, out, cap);

    char head[48];
    snprintf(head, sizeof(head), "TODAY  %u TAPS",
             (unsigned)stance_log_count(state));
    buf_puts(&buf, head);
    buf_puts(&buf, "\n------------------------\n");

    const uint8_t count = stance_log_count(state);
    if (count == 0u) {
        buf_puts(&buf, "NO TAPS YET\n\nGO TO MY STANCE\nAND TAP A BADGE");
    } else {
        for (uint8_t i = 0u; i < count; i++) {
            const stance_encounter_t *e = stance_log_at(state, i);
            if (e == NULL) continue;
            char line[48];
            snprintf(line, sizeof(line), "%u Q%02u %c vs %c\n",
                     (unsigned)(i + 1u), (unsigned)e->question_id,
                     (char)('A' + e->self_choice), (char)('A' + e->peer_choice));
            buf_puts(&buf, line);
        }
        buf_puts(&buf, "\nLOCAL ONLY / NO UPLOAD");
    }
    buf_puts(&buf, "\nHOLD OK HOME");
    (void)question;
    return buf_finish(&buf);
}
