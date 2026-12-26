// components/stance/src/stance_store.c
#include "stance_store.h"

#include <string.h>

static uint32_t crc32(uint32_t state, const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < size; i++) {
        state ^= bytes[i];
        for (unsigned bit = 0; bit < 8u; bit++) {
            state = (state >> 1) ^ ((0u - (state & 1u)) & 0xEDB88320u);
        }
    }
    return state;
}

static uint32_t record_crc(const stance_store_record_t *record)
{
    return crc32(UINT32_MAX, record, offsetof(stance_store_record_t, crc))
           ^ UINT32_MAX;
}

bool stance_store_sequence_newer(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

bool stance_store_record_valid(const stance_store_record_t *record)
{
    if (record == NULL ||
        record->magic != STANCE_STORE_MAGIC ||
        record->version != STANCE_STORE_VERSION ||
        record->sequence == 0u ||
        record->count > STANCE_ENCOUNTER_MAX ||
        record->head >= STANCE_ENCOUNTER_MAX) {
        return false;
    }
    if (record->today_choice != STANCE_NONE &&
        record->today_choice >= STANCE_OPTION_COUNT) {
        return false;
    }
    return record->crc == record_crc(record);
}

void stance_store_encode(const stance_state_t *state, uint32_t sequence,
                         stance_store_record_t *out)
{
    if (state == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->magic = STANCE_STORE_MAGIC;
    out->version = STANCE_STORE_VERSION;
    out->sequence = sequence;
    out->day_index = state->day_index;
    out->day_base_min = state->day_base_min;
    out->time_synced = state->time_synced ? 1u : 0u;
    out->today_choice = (uint8_t)state->today_answer.choice;
    out->today_question_id = state->today_answer.question_id;
    out->head = state->head;
    out->count = state->count;
    out->seq = state->seq;
    memcpy(out->log, state->log, sizeof(out->log));
    out->crc = record_crc(out);
}

bool stance_store_decode(const stance_store_record_t *record,
                         stance_state_t *out)
{
    if (record == NULL || out == NULL || !stance_store_record_valid(record)) {
        return false;
    }
    stance_state_init(out);
    out->day_index = (uint16_t)record->day_index;
    out->day_base_min = record->day_base_min;
    out->time_synced = record->time_synced != 0u;
    out->today_answer.question_id = record->today_question_id;
    out->today_answer.choice = (stance_choice_t)record->today_choice;
    out->head = record->head;
    out->count = record->count;
    out->seq = record->seq;
    memcpy(out->log, record->log, sizeof(out->log));
    return true;
}

static stance_store_result_t read_slot(const stance_store_io_t *io,
                                       stance_store_slot_t slot,
                                       stance_store_record_t *record,
                                       bool *present)
{
    *present = false;
    const stance_store_io_result_t result = io->read(slot, record, io->user);
    if (result == STANCE_STORE_IO_ERROR) {
        return STANCE_STORE_ERROR;
    }
    if (result == STANCE_STORE_IO_OK && stance_store_record_valid(record)) {
        *present = true;
    }
    return STANCE_STORE_OK;
}

static stance_store_result_t resolve(const stance_store_record_t *a,
                                     bool a_present,
                                     const stance_store_record_t *b,
                                     bool b_present,
                                     stance_store_record_t *out,
                                     stance_store_slot_t *latest_slot)
{
    if (!a_present && !b_present) {
        return STANCE_STORE_NOT_FOUND;
    }
    if (a_present && (!b_present ||
                      stance_store_sequence_newer(a->sequence, b->sequence))) {
        *out = *a;
        *latest_slot = STANCE_STORE_SLOT_A;
    } else {
        *out = *b;
        *latest_slot = STANCE_STORE_SLOT_B;
    }
    return STANCE_STORE_OK;
}

stance_store_result_t stance_store_load(const stance_store_io_t *io,
                                         stance_store_record_t *out)
{
    if (io == NULL || io->read == NULL || out == NULL) {
        return STANCE_STORE_INVALID_ARGUMENT;
    }

    stance_store_record_t a;
    stance_store_record_t b;
    bool a_present;
    bool b_present;
    stance_store_result_t result = read_slot(io, STANCE_STORE_SLOT_A, &a, &a_present);
    if (result != STANCE_STORE_OK) {
        return result;
    }
    result = read_slot(io, STANCE_STORE_SLOT_B, &b, &b_present);
    if (result != STANCE_STORE_OK) {
        return result;
    }
    stance_store_slot_t latest_slot;
    return resolve(&a, a_present, &b, b_present, out, &latest_slot);
}

stance_store_result_t stance_store_save(const stance_store_io_t *io,
                                         const stance_state_t *state,
                                         stance_store_record_t *out)
{
    if (io == NULL || io->read == NULL || io->write == NULL ||
        state == NULL || out == NULL) {
        return STANCE_STORE_INVALID_ARGUMENT;
    }

    stance_store_record_t a;
    stance_store_record_t b;
    bool a_present;
    bool b_present;
    stance_store_result_t result = read_slot(io, STANCE_STORE_SLOT_A, &a, &a_present);
    if (result != STANCE_STORE_OK) {
        return result;
    }
    result = read_slot(io, STANCE_STORE_SLOT_B, &b, &b_present);
    if (result != STANCE_STORE_OK) {
        return result;
    }

    stance_store_record_t latest;
    stance_store_slot_t latest_slot;
    const stance_store_result_t resolved =
        resolve(&a, a_present, &b, b_present, &latest, &latest_slot);
    const uint32_t sequence =
        resolved == STANCE_STORE_OK
            ? (latest.sequence == UINT32_MAX ? 1u : latest.sequence + 1u)
            : 1u;
    const stance_store_slot_t slot =
        resolved != STANCE_STORE_OK
            ? STANCE_STORE_SLOT_A
            : (latest_slot == STANCE_STORE_SLOT_A
                   ? STANCE_STORE_SLOT_B
                   : STANCE_STORE_SLOT_A);

    stance_store_record_t next;
    stance_store_encode(state, sequence, &next);

    if (io->write(slot, &next, io->user) != STANCE_STORE_IO_OK) {
        return STANCE_STORE_ERROR;
    }
    *out = next;
    return STANCE_STORE_OK;
}
