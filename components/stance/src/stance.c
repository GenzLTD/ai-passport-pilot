// components/stance/src/stance.c
#include "stance.h"

#include <string.h>

// ---------------------------------------------------------------------------
// Question bank — 30-day rotation. ASCII only: the default Montserrat font has
// no Chinese glyphs, and the card is a small 240x320 screen.
// ---------------------------------------------------------------------------
static const stance_question_t STANCE_QUESTIONS[STANCE_DAY_COUNT] = {
    { 0u, "WILL AI MAKE US CLOSER OR APART?", { "CLOSER", "APART", "DEPENDS" }, "TRUST & TOOLS" },
    { 1u, "SHOULD A BADGE SHOW YOUR JOB TITLE?", { "YES", "NO", "DEPENDS" }, "IDENTITY & WORK" },
    { 2u, "IS BUSYNESS A SIGN OF GOOD WORK?", { "YES", "NO", "DEPENDS" }, "WORK RHYTHM" },
    { 3u, "WOULD YOU SHARE YOUR LOCATION LIVE?", { "YES", "NO", "DEPENDS" }, "PRIVACY" },
    { 4u, "DOES SPEED MATTER MORE THAN QUALITY?", { "SPEED", "QUALITY", "DEPENDS" }, "CRAFT" },
    { 5u, "SHOULD THE FIRST TAP ALWAYS BE FREE?", { "YES", "NO", "DEPENDS" }, "TRUST & TOOLS" },
    { 6u, "CAN A SMALL SCREEN CARRY A BIG IDEA?", { "YES", "NO", "DEPENDS" }, "CRAFT" },
    { 7u, "IS SOLO WORK LONELY OR FREE?", { "LONELY", "FREE", "DEPENDS" }, "WORK RHYTHM" },
    { 8u, "DOES EVERY IDEA NEED A CO-FOUNDER?", { "YES", "NO", "DEPENDS" }, "TEAM" },
    { 9u, "WOULD YOU READ THE RULES BEFORE TAPPING?", { "YES", "NO", "DEPENDS" }, "TRUST & TOOLS" },
    { 10u, "IS CROWDED BETTER THAN EMPTY?", { "CROWDED", "EMPTY", "DEPENDS" }, "CITIES" },
    { 11u, "SHOULD TOOLS HIDE THEIR OWN LIMITS?", { "YES", "NO", "DEPENDS" }, "TRUST & TOOLS" },
    { 12u, "DOES A BADGE NEED A SCORE TO MATTER?", { "YES", "NO", "DEPENDS" }, "IDENTITY & WORK" },
    { 13u, "CAN A DIFFERENT VIEW BE USEFUL?", { "YES", "NO", "DEPENDS" }, "DIALOGUE" },
    { 14u, "WOULD YOU PAY TO KEEP YOUR DATA?", { "YES", "NO", "DEPENDS" }, "PRIVACY" },
    { 15u, "IS OFFLINE MORE VALUABLE THAN ONLINE?", { "OFFLINE", "ONLINE", "DEPENDS" }, "TRUST & TOOLS" },
    { 16u, "DOES EVERY MEETING NEED A MINUTE?", { "YES", "NO", "DEPENDS" }, "WORK RHYTHM" },
    { 17u, "SHOULD A TAP MEAN ANYTHING BY ITSELF?", { "YES", "NO", "DEPENDS" }, "DIALOGUE" },
    { 18u, "CAN CURIOSITY REPLACE CERTAINTY?", { "YES", "NO", "DEPENDS" }, "LEARNING" },
    { 19u, "WOULD YOU TRADE BATTERY FOR SIGNAL?", { "YES", "NO", "DEPENDS" }, "CRAFT" },
    { 20u, "IS A BADGE AN IDENTITY OR A KEY?", { "IDENTITY", "KEY", "DEPENDS" }, "IDENTITY & WORK" },
    { 21u, "DOES YOUR NETWORK EARN YOUR TRUST?", { "YES", "NO", "DEPENDS" }, "TRUST & TOOLS" },
    { 22u, "SHOULD A DAY END WHEN THE BATTERY DIES?", { "YES", "NO", "DEPENDS" }, "CRAFT" },
    { 23u, "CAN TWO DISAGREEING PEOPLE STAY FRIENDS?", { "YES", "NO", "DEPENDS" }, "DIALOGUE" },
    { 24u, "DOES YOUR PORTFOLIO TELL THE TRUTH?", { "YES", "NO", "DEPENDS" }, "IDENTITY & WORK" },
    { 25u, "SHOULD A MEETING START WITH A QUESTION?", { "YES", "NO", "DEPENDS" }, "DIALOGUE" },
    { 26u, "IS NOTHING TO SHARE STILL A CHOICE?", { "YES", "NO", "DEPENDS" }, "PRIVACY" },
    { 27u, "DOES SIMPLE MEAN LACK OF DEPTH?", { "YES", "NO", "DEPENDS" }, "LEARNING" },
    { 28u, "WOULD YOU KEEP A BADGE WITH NO APP?", { "YES", "NO", "DEPENDS" }, "TRUST & TOOLS" },
    { 29u, "IS A DIFFERENT ANSWER A GOOD ENDING?", { "YES", "NO", "DEPENDS" }, "DIALOGUE" },
};

const stance_question_t *stance_question_by_day(uint16_t day_index)
{
    if (day_index >= STANCE_DAY_COUNT) {
        return NULL;
    }
    return &STANCE_QUESTIONS[day_index];
}

const stance_question_t *stance_question_by_id(uint16_t question_id)
{
    if (question_id >= STANCE_DAY_COUNT) {
        return NULL;
    }
    return &STANCE_QUESTIONS[question_id];
}

// ---------------------------------------------------------------------------
// Comparison rules
// ---------------------------------------------------------------------------
stance_relation_t stance_compare(stance_choice_t self, stance_choice_t peer)
{
    if (self >= STANCE_OPTION_COUNT || peer >= STANCE_OPTION_COUNT) {
        return STANCE_RELATION_DIVERGE;
    }
    // The third option is the "depends" answer: meeting it is complementary
    // rather than a plain disagreement.
    if (self == STANCE_C || peer == STANCE_C) {
        return STANCE_RELATION_COMPLEMENT;
    }
    return self == peer ? STANCE_RELATION_ALIGN : STANCE_RELATION_DIVERGE;
}

const char *stance_relation_label(stance_relation_t rel)
{
    switch (rel) {
        case STANCE_RELATION_ALIGN:      return "ALIGNED";
        case STANCE_RELATION_DIVERGE:    return "DIFFERENT";
        case STANCE_RELATION_COMPLEMENT: return "COMPLEMENT";
        default:                         return "?";
    }
}

const char *stance_choice_label(stance_choice_t choice)
{
    switch (choice) {
        case STANCE_A: return "A";
        case STANCE_B: return "B";
        case STANCE_C: return "C";
        default:       return "?";
    }
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
void stance_state_init(stance_state_t *st)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->day_index = 0u;
    st->day_base_min = 0u;
    st->time_synced = false;
    st->today_answer.question_id = 0u;
    st->today_answer.choice = STANCE_NONE;
    st->head = 0u;
    st->count = 0u;
    st->seq = 1u;
}

bool stance_state_record_answer(stance_state_t *st, uint16_t question_id,
                                stance_choice_t choice)
{
    if (st == NULL || choice >= STANCE_OPTION_COUNT) {
        return false;
    }
    st->today_answer.question_id = question_id;
    st->today_answer.choice = choice;
    return true;
}

bool stance_state_advance_time(stance_state_t *st, uint32_t uptime_min,
                               bool synced)
{
    if (st == NULL) {
        return false;
    }

    if (synced) {
        if (!st->time_synced) {
            // First usable time reference: anchor today on it.
            st->time_synced = true;
            st->day_base_min = uptime_min;
            return false;
        }
    } else if (st->time_synced) {
        // A synced device keeps the synced anchor; an unsynced call must not
        // move it backwards.
        return false;
    }

    if (uptime_min < st->day_base_min) {
        // Uptime counter reset (reboot): re-anchor without a rollover.
        st->day_base_min = uptime_min;
        return false;
    }

    const uint32_t elapsed = uptime_min - st->day_base_min;
    if (elapsed < STANCE_MINUTES_PER_DAY) {
        return false;
    }

    // Day rollover: clear the log (privacy: nothing survives across days) and
    // advance the rotation.
    st->day_index = (uint16_t)((st->day_index + 1u) % STANCE_DAY_COUNT);
    st->day_base_min += STANCE_MINUTES_PER_DAY;
    st->head = 0u;
    st->count = 0u;
    st->today_answer.question_id = st->day_index;
    st->today_answer.choice = STANCE_NONE;
    return true;
}

bool stance_state_time_unsynced(const stance_state_t *st)
{
    return st == NULL || !st->time_synced;
}

// ---------------------------------------------------------------------------
// Encounter log (ring buffer)
// ---------------------------------------------------------------------------
void stance_log_push(stance_state_t *st, const stance_encounter_t *e)
{
    if (st == NULL || e == NULL) {
        return;
    }

    stance_encounter_t entry = *e;
    entry.seq = st->seq;
    st->seq = (st->seq == UINT32_MAX) ? 1u : st->seq + 1u;

    st->log[st->head] = entry;
    st->head = (uint8_t)((st->head + 1u) % STANCE_ENCOUNTER_MAX);
    if (st->count < STANCE_ENCOUNTER_MAX) {
        st->count++;
    }
}

uint8_t stance_log_count(const stance_state_t *st)
{
    return st == NULL ? 0u : st->count;
}

const stance_encounter_t *stance_log_at(const stance_state_t *st, uint8_t index)
{
    if (st == NULL || index >= st->count) {
        return NULL;
    }
    // The oldest retained entry sits just before the write head.
    const uint8_t start = (uint8_t)((st->head + STANCE_ENCOUNTER_MAX - st->count)
                                    % STANCE_ENCOUNTER_MAX);
    const uint8_t slot = (uint8_t)((start + index) % STANCE_ENCOUNTER_MAX);
    return &st->log[slot];
}

// ---------------------------------------------------------------------------
// Wire frame
// ---------------------------------------------------------------------------
static uint16_t crc16_ccitt(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (unsigned bit = 0; bit < 8u; bit++) {
            if ((crc & 0x8000u) != 0u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

bool stance_short_id_pack(const char *short_id, uint32_t *out)
{
    if (short_id == NULL || out == NULL) {
        return false;
    }
    const size_t len = strlen(short_id);
    if (len < 4u) {
        return false;
    }
    uint32_t packed = 0u;
    for (size_t i = 0; i < 4u; i++) {
        const char c = short_id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z'))) {
            return false;
        }
        packed = (packed << 8) | (uint32_t)(uint8_t)c;
    }
    *out = packed;
    return true;
}

bool stance_wire_encode(uint16_t question_id, stance_choice_t choice,
                        uint32_t short_id, uint8_t out[STANCE_WIRE_SIZE])
{
    if (out == NULL || choice >= STANCE_OPTION_COUNT) {
        return false;
    }
    out[0] = (uint8_t)((STANCE_WIRE_MAGIC << 4) | (STANCE_WIRE_VERSION & 0x0Fu));
    out[1] = (uint8_t)((question_id >> 8) & 0xFFu);
    out[2] = (uint8_t)(question_id & 0xFFu);
    out[3] = (uint8_t)choice;
    out[4] = (uint8_t)((short_id >> 24) & 0xFFu);
    out[5] = (uint8_t)((short_id >> 16) & 0xFFu);
    out[6] = (uint8_t)((short_id >> 8) & 0xFFu);
    out[7] = (uint8_t)(short_id & 0xFFu);
    const uint16_t crc = crc16_ccitt(out, 8u);
    out[8] = (uint8_t)((crc >> 8) & 0xFFu);
    out[9] = (uint8_t)(crc & 0xFFu);
    return true;
}

bool stance_wire_decode(const uint8_t in[STANCE_WIRE_SIZE],
                        uint16_t *question_id, stance_choice_t *choice,
                        uint32_t *short_id)
{
    if (in == NULL) {
        return false;
    }
    if (((in[0] >> 4) & 0x0Fu) != (STANCE_WIRE_MAGIC & 0x0Fu)) {
        return false;
    }
    if ((in[0] & 0x0Fu) != (STANCE_WIRE_VERSION & 0x0Fu)) {
        return false;
    }
    const uint16_t crc = (uint16_t)(((uint16_t)in[8] << 8) | (uint16_t)in[9]);
    if (crc != crc16_ccitt(in, 8u)) {
        return false;
    }
    const stance_choice_t decoded = (stance_choice_t)in[3];
    if (decoded >= STANCE_OPTION_COUNT) {
        return false;
    }
    if (question_id != NULL) {
        *question_id = (uint16_t)(((uint16_t)in[1] << 8) | (uint16_t)in[2]);
    }
    if (choice != NULL) {
        *choice = decoded;
    }
    if (short_id != NULL) {
        *short_id = ((uint32_t)in[4] << 24) | ((uint32_t)in[5] << 16) |
                    ((uint32_t)in[6] << 8) | (uint32_t)in[7];
    }
    return true;
}
