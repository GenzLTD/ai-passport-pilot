#include "identity_store.h"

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

static uint32_t record_crc(const identity_store_record_t *record)
{
    return crc32(UINT32_MAX, record, offsetof(identity_store_record_t, crc))
           ^ UINT32_MAX;
}

bool identity_store_short_id_valid(const char *short_id)
{
    if (short_id == NULL) {
        return false;
    }
    const size_t len = strlen(short_id);
    if (len < 4u || len > IDENTITY_STORE_SHORT_ID_MAX) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        const char c = short_id[i];
        if (!((c >= '0' && c <= '9') ||
              (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z'))) {
            return false;
        }
    }
    return true;
}

bool identity_store_record_valid(const identity_store_record_t *record)
{
    if (record == NULL ||
        record->magic != IDENTITY_STORE_MAGIC ||
        record->version != IDENTITY_STORE_VERSION ||
        record->sequence == 0u ||
        record->short_id[IDENTITY_STORE_SHORT_ID_MAX] != '\0' ||
        !identity_store_short_id_valid(record->short_id)) {
        return false;
    }
    return record->crc == record_crc(record);
}

bool identity_store_sequence_newer(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

static identity_store_result_t read_slot(
    const identity_store_io_t *io,
    identity_store_slot_t slot,
    identity_store_record_t *record,
    bool *present)
{
    *present = false;
    const identity_store_io_result_t result = io->read(slot, record, io->user);
    if (result == IDENTITY_STORE_IO_ERROR) {
        return IDENTITY_STORE_ERROR;
    }
    if (result == IDENTITY_STORE_IO_OK && identity_store_record_valid(record)) {
        *present = true;
    }
    return IDENTITY_STORE_OK;
}

static identity_store_result_t resolve(
    const identity_store_record_t *a,
    bool a_present,
    const identity_store_record_t *b,
    bool b_present,
    identity_store_record_t *out,
    identity_store_slot_t *latest_slot)
{
    if (!a_present && !b_present) {
        return IDENTITY_STORE_NOT_FOUND;
    }
    if (a_present && (!b_present ||
                      identity_store_sequence_newer(a->sequence, b->sequence))) {
        *out = *a;
        *latest_slot = IDENTITY_STORE_SLOT_A;
    } else {
        *out = *b;
        *latest_slot = IDENTITY_STORE_SLOT_B;
    }
    return IDENTITY_STORE_OK;
}

identity_store_result_t identity_store_load(
    const identity_store_io_t *io,
    identity_store_record_t *out)
{
    if (io == NULL || io->read == NULL || out == NULL) {
        return IDENTITY_STORE_INVALID_ARGUMENT;
    }

    identity_store_record_t a;
    identity_store_record_t b;
    bool a_present;
    bool b_present;
    identity_store_result_t result = read_slot(io, IDENTITY_STORE_SLOT_A,
                                               &a, &a_present);
    if (result != IDENTITY_STORE_OK) {
        return result;
    }
    result = read_slot(io, IDENTITY_STORE_SLOT_B, &b, &b_present);
    if (result != IDENTITY_STORE_OK) {
        return result;
    }
    identity_store_slot_t latest_slot;
    return resolve(&a, a_present, &b, b_present, out, &latest_slot);
}

identity_store_result_t identity_store_save(
    const identity_store_io_t *io,
    const char *short_id,
    uint32_t value_mask,
    uint32_t interest_mask,
    identity_store_record_t *out)
{
    if (io == NULL || io->read == NULL || io->write == NULL ||
        out == NULL || !identity_store_short_id_valid(short_id)) {
        return IDENTITY_STORE_INVALID_ARGUMENT;
    }

    identity_store_record_t a;
    identity_store_record_t b;
    bool a_present;
    bool b_present;
    identity_store_result_t result = read_slot(io, IDENTITY_STORE_SLOT_A,
                                               &a, &a_present);
    if (result != IDENTITY_STORE_OK) {
        return result;
    }
    result = read_slot(io, IDENTITY_STORE_SLOT_B, &b, &b_present);
    if (result != IDENTITY_STORE_OK) {
        return result;
    }

    identity_store_record_t latest;
    identity_store_slot_t latest_slot;
    const identity_store_result_t resolved =
        resolve(&a, a_present, &b, b_present, &latest, &latest_slot);
    const uint32_t sequence =
        resolved == IDENTITY_STORE_OK
            ? (latest.sequence == UINT32_MAX ? 1u : latest.sequence + 1u)
            : 1u;
    const identity_store_slot_t slot =
        resolved != IDENTITY_STORE_OK
            ? IDENTITY_STORE_SLOT_A
            : (latest_slot == IDENTITY_STORE_SLOT_A
                   ? IDENTITY_STORE_SLOT_B
                   : IDENTITY_STORE_SLOT_A);

    identity_store_record_t next = {
        .magic = IDENTITY_STORE_MAGIC,
        .version = IDENTITY_STORE_VERSION,
        .sequence = sequence,
        .value_mask = value_mask,
        .interest_mask = interest_mask,
    };
    strncpy(next.short_id, short_id, sizeof(next.short_id) - 1u);
    next.short_id[sizeof(next.short_id) - 1u] = '\0';
    next.crc = record_crc(&next);

    if (io->write(slot, &next, io->user) != IDENTITY_STORE_IO_OK) {
        return IDENTITY_STORE_ERROR;
    }
    *out = next;
    return IDENTITY_STORE_OK;
}
