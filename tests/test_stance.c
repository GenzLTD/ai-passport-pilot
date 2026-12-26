// tests/test_stance.c
// Host coverage for the Stance Compass engine and its A/B persistence.
//
// Mirrors the four decisions taken in review issue #9:
//   1. persistence reuses the A1 A/B pattern in its own namespace;
//   2. "today" anchors on the first synced time, uptime otherwise;
//   3. encounters[] overwrites the oldest entry and never survives a day;
//   4. NVS is the single read source (encode/decode round trip).
#include "stance.h"
#include "stance_store.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Question bank
// ---------------------------------------------------------------------------
static void test_question_bank(void)
{
    for (uint16_t day = 0u; day < STANCE_DAY_COUNT; day++) {
        const stance_question_t *q = stance_question_by_day(day);
        assert(q != NULL);
        assert(q->question_id == day);
        assert(strlen(q->text) > 0u);
        assert(strlen(q->text) < STANCE_QUESTION_MAX);
        for (unsigned opt = 0u; opt < STANCE_OPTION_COUNT; opt++) {
            assert(strlen(q->opt[opt]) > 0u);
            assert(strlen(q->opt[opt]) < STANCE_OPTION_LABEL_MAX);
        }
        assert(q->topic != NULL);
        assert(strlen(q->topic) > 0u);
    }
    assert(stance_question_by_day(STANCE_DAY_COUNT) == NULL);
    assert(stance_question_by_id(STANCE_DAY_COUNT) == NULL);
    assert(stance_question_by_id(3u) != NULL);
}

// ---------------------------------------------------------------------------
// Comparison rules
// ---------------------------------------------------------------------------
static void test_compare(void)
{
    assert(stance_compare(STANCE_A, STANCE_A) == STANCE_RELATION_ALIGN);
    assert(stance_compare(STANCE_B, STANCE_B) == STANCE_RELATION_ALIGN);
    assert(stance_compare(STANCE_A, STANCE_B) == STANCE_RELATION_DIVERGE);
    assert(stance_compare(STANCE_B, STANCE_A) == STANCE_RELATION_DIVERGE);
    // The third option is the "depends" answer -> complementary.
    assert(stance_compare(STANCE_C, STANCE_A) == STANCE_RELATION_COMPLEMENT);
    assert(stance_compare(STANCE_A, STANCE_C) == STANCE_RELATION_COMPLEMENT);
    assert(stance_compare(STANCE_C, STANCE_C) == STANCE_RELATION_COMPLEMENT);

    assert(strcmp(stance_relation_label(STANCE_RELATION_ALIGN), "ALIGNED") == 0);
    assert(strcmp(stance_relation_label(STANCE_RELATION_DIVERGE), "DIFFERENT") == 0);
    assert(strcmp(stance_relation_label(STANCE_RELATION_COMPLEMENT), "COMPLEMENT") == 0);
    assert(strcmp(stance_choice_label(STANCE_A), "A") == 0);
    assert(strcmp(stance_choice_label(STANCE_C), "C") == 0);
    assert(strcmp(stance_choice_label(STANCE_NONE), "?") == 0);
}

// ---------------------------------------------------------------------------
// Decision 2: day basis
// ---------------------------------------------------------------------------
static void test_day_anchor_unsynced(void)
{
    stance_state_t st;
    stance_state_init(&st);
    assert(stance_state_time_unsynced(&st));

    // Unsynced: uptime only, no rollover before a full day.
    assert(stance_state_advance_time(&st, 100u, false) == false);
    assert(stance_state_advance_time(&st, 1439u, false) == false);
    assert(stance_state_time_unsynced(&st));
}

static void test_day_rollover_unsynced(void)
{
    stance_state_t st;
    stance_state_init(&st);

    stance_encounter_t e = {0};
    e.question_id = 0u;
    e.self_choice = STANCE_A;
    e.peer_choice = STANCE_B;
    e.relation = STANCE_RELATION_DIVERGE;
    stance_log_push(&st, &e);
    assert(stance_log_count(&st) == 1u);

    // 24 h of uptime -> rollover: the log is cleared, the day advances.
    assert(stance_state_advance_time(&st, STANCE_MINUTES_PER_DAY, false) == true);
    assert(stance_log_count(&st) == 0u);
    assert(st.day_index == 1u);
    assert(st.today_answer.choice == STANCE_NONE);
    assert(st.day_base_min == STANCE_MINUTES_PER_DAY);
}

static void test_first_sync_anchors_day(void)
{
    stance_state_t st;
    stance_state_init(&st);

    // Unsynced calls must not move the anchor.
    stance_state_advance_time(&st, 500u, false);
    assert(st.day_base_min == 0u);

    // The first synced call anchors the day at the current uptime.
    assert(stance_state_advance_time(&st, 500u, true) == false);
    assert(st.time_synced);
    assert(st.day_base_min == 500u);
    assert(!stance_state_time_unsynced(&st));

    // A later unsynced call must not move a synced anchor backwards.
    assert(stance_state_advance_time(&st, 10u, false) == false);
    assert(st.day_base_min == 500u);

    // A synced call keeps advancing from the anchor.
    assert(stance_state_advance_time(&st, 500u + STANCE_MINUTES_PER_DAY, true) == true);
    assert(st.day_index == 1u);
    assert(st.day_base_min == 500u + STANCE_MINUTES_PER_DAY);
}

static void test_uptime_reset_reanchors(void)
{
    stance_state_t st;
    stance_state_init(&st);
    stance_state_advance_time(&st, 3000u, true);
    assert(st.day_base_min == 3000u);
    // Uptime counter reset after a reboot: re-anchor, no rollover.
    assert(stance_state_advance_time(&st, 5u, true) == false);
    assert(st.day_base_min == 5u);
    assert(st.day_index == 0u);
}

static void test_record_answer(void)
{
    stance_state_t st;
    stance_state_init(&st);
    assert(st.today_answer.choice == STANCE_NONE);
    assert(stance_state_record_answer(&st, 7u, STANCE_B));
    assert(st.today_answer.question_id == 7u);
    assert(st.today_answer.choice == STANCE_B);
    // Re-recording the same question replaces the answer.
    assert(stance_state_record_answer(&st, 7u, STANCE_C));
    assert(st.today_answer.choice == STANCE_C);
    // An invalid choice is rejected.
    assert(!stance_state_record_answer(&st, 7u, STANCE_NONE));
    assert(st.today_answer.choice == STANCE_C);
}

// ---------------------------------------------------------------------------
// Decision 3: ring buffer, overwrite oldest, no cross-day retention
// ---------------------------------------------------------------------------
static void test_ring_buffer_overwrites_oldest(void)
{
    stance_state_t st;
    stance_state_init(&st);

    for (uint8_t i = 0u; i < STANCE_ENCOUNTER_MAX; i++) {
        stance_encounter_t e = {0};
        e.question_id = i;
        e.self_choice = STANCE_A;
        e.peer_choice = (i % 2u == 0u) ? STANCE_A : STANCE_B;
        e.relation = stance_compare(e.self_choice, e.peer_choice);
        stance_log_push(&st, &e);
    }
    assert(stance_log_count(&st) == STANCE_ENCOUNTER_MAX);

    // One more push overwrites the oldest entry.
    stance_encounter_t extra = {0};
    extra.question_id = 99u;
    extra.self_choice = STANCE_A;
    extra.peer_choice = STANCE_C;
    extra.relation = STANCE_RELATION_COMPLEMENT;
    stance_log_push(&st, &extra);

    assert(stance_log_count(&st) == STANCE_ENCOUNTER_MAX);
    // Chronological order: index 0 is now question 1, the last is 99.
    const stance_encounter_t *first = stance_log_at(&st, 0u);
    const stance_encounter_t *last = stance_log_at(&st, STANCE_ENCOUNTER_MAX - 1u);
    assert(first != NULL && last != NULL);
    assert(first->question_id == 1u);
    assert(last->question_id == 99u);
    // Sequence numbers always increase.
    assert(last->seq > first->seq);
    assert(stance_log_at(&st, STANCE_ENCOUNTER_MAX) == NULL);
}

// ---------------------------------------------------------------------------
// Wire frame
// ---------------------------------------------------------------------------
static void test_wire_roundtrip(void)
{
    uint8_t frame[STANCE_WIRE_SIZE];
    uint32_t packed = 0u;
    assert(stance_short_id_pack("a1b2", &packed));
    assert(packed == 0x61316232u);
    assert(!stance_short_id_pack("ab", &packed));
    assert(!stance_short_id_pack(NULL, &packed));
    assert(!stance_short_id_pack("a!b2", &packed));

    assert(stance_wire_encode(7u, STANCE_B, packed, frame));
    uint16_t question_id = 0u;
    stance_choice_t choice = STANCE_NONE;
    uint32_t short_id = 0u;
    assert(stance_wire_decode(frame, &question_id, &choice, &short_id));
    assert(question_id == 7u);
    assert(choice == STANCE_B);
    assert(short_id == packed);
    assert(STANCE_WIRE_SIZE == 10u);
}

static void test_wire_rejects_corruption(void)
{
    uint8_t frame[STANCE_WIRE_SIZE];
    uint32_t packed = 0u;
    assert(stance_short_id_pack("defc", &packed));
    assert(stance_wire_encode(3u, STANCE_A, packed, frame));

    // Bad magic.
    uint8_t bad[STANCE_WIRE_SIZE];
    memcpy(bad, frame, sizeof(frame));
    bad[0] = 0x00u;
    assert(!stance_wire_decode(bad, NULL, NULL, NULL));

    // Unsupported version.
    memcpy(bad, frame, sizeof(frame));
    bad[0] = (uint8_t)((STANCE_WIRE_MAGIC << 4) | 0x0Fu);
    assert(!stance_wire_decode(bad, NULL, NULL, NULL));

    // CRC mismatch.
    memcpy(bad, frame, sizeof(frame));
    bad[5] = (uint8_t)(bad[5] ^ 0xFFu);
    assert(!stance_wire_decode(bad, NULL, NULL, NULL));

    // Invalid choice byte.
    memcpy(bad, frame, sizeof(frame));
    bad[3] = 0x09u;
    assert(!stance_wire_decode(bad, NULL, NULL, NULL));

    assert(!stance_wire_decode(NULL, NULL, NULL, NULL));
    assert(!stance_wire_encode(1u, STANCE_NONE, packed, frame));
}

// ---------------------------------------------------------------------------
// Decision 1 + 4: A/B persistence with the A1 pattern
// ---------------------------------------------------------------------------
typedef struct {
    stance_store_record_t slots[2];
    bool present[2];
    bool fail_write;
    int writes;
} mock_store_t;

static stance_store_io_result_t mock_read(stance_store_slot_t slot,
                                           stance_store_record_t *record,
                                           void *user)
{
    mock_store_t *store = (mock_store_t *)user;
    if (!store->present[slot]) {
        return STANCE_STORE_IO_NOT_FOUND;
    }
    *record = store->slots[slot];
    return STANCE_STORE_IO_OK;
}

static stance_store_io_result_t mock_write(stance_store_slot_t slot,
                                            const stance_store_record_t *record,
                                            void *user)
{
    mock_store_t *store = (mock_store_t *)user;
    store->writes++;
    if (store->fail_write) {
        return STANCE_STORE_IO_ERROR;
    }
    store->slots[slot] = *record;
    store->present[slot] = true;
    return STANCE_STORE_IO_OK;
}

static void test_store_roundtrip(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };

    stance_state_t st;
    stance_state_init(&st);
    stance_state_advance_time(&st, 42u, true);
    stance_state_record_answer(&st, 4u, STANCE_C);
    stance_encounter_t e = {0};
    e.question_id = 4u;
    e.self_choice = STANCE_C;
    e.peer_choice = STANCE_A;
    e.relation = STANCE_RELATION_COMPLEMENT;
    e.ts_min = 42u;
    stance_log_push(&st, &e);

    stance_store_record_t written;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);
    assert(written.sequence == 1u);
    assert(stance_store_record_valid(&written));

    stance_store_record_t loaded;
    assert(stance_store_load(&io, &loaded) == STANCE_STORE_OK);
    assert(loaded.sequence == 1u);

    stance_state_t restored;
    assert(stance_store_decode(&loaded, &restored));
    assert(restored.day_index == st.day_index);
    assert(restored.day_base_min == st.day_base_min);
    assert(restored.time_synced == st.time_synced);
    assert(restored.today_answer.question_id == 4u);
    assert(restored.today_answer.choice == STANCE_C);
    assert(stance_log_count(&restored) == 1u);
    const stance_encounter_t *first = stance_log_at(&restored, 0u);
    assert(first != NULL);
    assert(first->question_id == 4u);
    assert(first->relation == STANCE_RELATION_COMPLEMENT);
}

static void test_store_alternates_slots(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };

    stance_state_t st;
    stance_state_init(&st);

    stance_store_record_t written;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);
    assert(written.sequence == 1u);
    assert(store.present[STANCE_STORE_SLOT_A]);

    stance_state_record_answer(&st, 1u, STANCE_A);
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);
    assert(written.sequence == 2u);
    // The second write lands in the other slot.
    assert(store.present[STANCE_STORE_SLOT_A]);
    assert(store.present[STANCE_STORE_SLOT_B]);

    stance_store_record_t loaded;
    assert(stance_store_load(&io, &loaded) == STANCE_STORE_OK);
    assert(loaded.sequence == 2u);
    assert(loaded.today_choice == STANCE_A);
}

static void test_store_falls_back_to_valid_slot(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };

    stance_state_t st;
    stance_state_init(&st);
    stance_store_record_t written;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);

    // Corrupt the newest slot (B, sequence 2).
    store.slots[STANCE_STORE_SLOT_B].crc ^= 0xFFFFu;

    stance_store_record_t loaded;
    assert(stance_store_load(&io, &loaded) == STANCE_STORE_OK);
    assert(loaded.sequence == 1u);
}

static void test_store_both_corrupt(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };

    stance_state_t st;
    stance_state_init(&st);
    stance_store_record_t written;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);

    store.slots[STANCE_STORE_SLOT_A].crc ^= 0xFFFFu;
    store.slots[STANCE_STORE_SLOT_B].crc ^= 0xFFFFu;

    stance_store_record_t loaded;
    assert(stance_store_load(&io, &loaded) == STANCE_STORE_NOT_FOUND);
}

static void test_store_write_failure_keeps_previous(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };

    stance_state_t st;
    stance_state_init(&st);
    stance_store_record_t written;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_OK);

    store.fail_write = true;
    assert(stance_store_save(&io, &st, &written) == STANCE_STORE_ERROR);

    store.fail_write = false;
    stance_store_record_t loaded;
    assert(stance_store_load(&io, &loaded) == STANCE_STORE_OK);
    assert(loaded.sequence == 1u);
}

static void test_store_invalid_arguments(void)
{
    mock_store_t store = {0};
    stance_store_io_t io = { mock_read, mock_write, &store };
    stance_state_t st;
    stance_state_init(&st);
    stance_store_record_t written;

    assert(stance_store_save(NULL, &st, &written) == STANCE_STORE_INVALID_ARGUMENT);
    assert(stance_store_save(&io, NULL, &written) == STANCE_STORE_INVALID_ARGUMENT);
    assert(stance_store_save(&io, &st, NULL) == STANCE_STORE_INVALID_ARGUMENT);
    assert(stance_store_load(NULL, &written) == STANCE_STORE_INVALID_ARGUMENT);
    assert(stance_store_load(&io, NULL) == STANCE_STORE_INVALID_ARGUMENT);
    assert(!stance_store_record_valid(NULL));
}

static void test_store_sequence_wrap(void)
{
    // A record with sequence 1 must be treated as newer than UINT32_MAX.
    assert(stance_store_sequence_newer(1u, UINT32_MAX));
    assert(!stance_store_sequence_newer(UINT32_MAX, 1u));
    assert(!stance_store_sequence_newer(5u, 5u));
}

int main(void)
{
    test_question_bank();
    test_compare();
    test_day_anchor_unsynced();
    test_day_rollover_unsynced();
    test_first_sync_anchors_day();
    test_uptime_reset_reanchors();
    test_record_answer();
    test_ring_buffer_overwrites_oldest();
    test_wire_roundtrip();
    test_wire_rejects_corruption();
    test_store_roundtrip();
    test_store_alternates_slots();
    test_store_falls_back_to_valid_slot();
    test_store_both_corrupt();
    test_store_write_failure_keeps_previous();
    test_store_invalid_arguments();
    test_store_sequence_wrap();
    printf("stance compass: PASS\n");
    return 0;
}
