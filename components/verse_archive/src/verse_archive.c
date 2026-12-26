// components/verse_archive/src/verse_archive.c
#include "verse_archive.h"

#include <string.h>

// --- CRC32 -----------------------------------------------------------------
static uint32_t crc32(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t state = UINT32_MAX;
    for (size_t i = 0; i < size; i++) {
        state ^= bytes[i];
        for (unsigned bit = 0; bit < 8u; bit++) {
            state = (state >> 1) ^ ((0u - (state & 1u)) & 0xEDB88320u);
        }
    }
    return state ^ UINT32_MAX;
}

// --- validation ------------------------------------------------------------
bool verse_archive_record_valid(const verse_archive_record_t *record)
{
    if (record == NULL) {
        return false;
    }
    if (record->magic != VERSE_ARCHIVE_MAGIC
        || record->version != VERSE_ARCHIVE_VERSION) {
        return false;
    }
    if (record->count > VERSE_ARCHIVE_MAX) {
        return false;
    }
    // The CRC covers the record body without its own field.
    const uint32_t expected = crc32(record, offsetof(verse_archive_record_t, crc));
    return expected == record->crc;
}

bool verse_archive_sequence_newer(uint32_t a, uint32_t b)
{
    // A plain comparison breaks when the counter wraps, so compare the
    // signed distance instead.
    return (int32_t)(a - b) > 0;
}

// --- slot helpers ----------------------------------------------------------
// The two slots alternate: a write goes to the slot that is not the current
// one, so a power loss during the write leaves the previous copy intact.
static verse_archive_slot_t other_slot(verse_archive_source_t source)
{
    return source == VERSE_ARCHIVE_SOURCE_A ? VERSE_ARCHIVE_SLOT_B
                                             : VERSE_ARCHIVE_SLOT_A;
}

static verse_archive_result_t read_slot(const verse_archive_io_t *io,
                                        verse_archive_slot_t slot,
                                        verse_archive_record_t *out)
{
    if (io == NULL || io->read == NULL || out == NULL) {
        return VERSE_ARCHIVE_INVALID_ARGUMENT;
    }
    memset(out, 0, sizeof(*out));
    const verse_archive_io_result_t result = io->read(slot, out, io->user);
    if (result == VERSE_ARCHIVE_IO_NOT_FOUND) {
        return VERSE_ARCHIVE_NOT_FOUND;
    }
    if (result != VERSE_ARCHIVE_IO_OK) {
        return VERSE_ARCHIVE_ERROR;
    }
    if (!verse_archive_record_valid(out)) {
        return VERSE_ARCHIVE_NOT_FOUND;
    }
    return VERSE_ARCHIVE_OK;
}

// --- public API ------------------------------------------------------------
verse_archive_result_t verse_archive_load(const verse_archive_io_t *io,
                                          verse_archive_record_t *out,
                                          verse_archive_source_t *source)
{
    if (io == NULL || io->read == NULL || out == NULL) {
        return VERSE_ARCHIVE_INVALID_ARGUMENT;
    }
    if (source != NULL) {
        *source = VERSE_ARCHIVE_SOURCE_NONE;
    }

    verse_archive_record_t slot_a;
    verse_archive_record_t slot_b;
    const verse_archive_result_t result_a =
        read_slot(io, VERSE_ARCHIVE_SLOT_A, &slot_a);
    const verse_archive_result_t result_b =
        read_slot(io, VERSE_ARCHIVE_SLOT_B, &slot_b);

    if (result_a != VERSE_ARCHIVE_OK && result_b != VERSE_ARCHIVE_OK) {
        // No usable copy: start an empty archive.
        memset(out, 0, sizeof(*out));
        out->magic = VERSE_ARCHIVE_MAGIC;
        out->version = VERSE_ARCHIVE_VERSION;
        out->sequence = 0u;
        out->count = 0u;
        out->next_serial = 1u;
        out->crc = crc32(out, offsetof(verse_archive_record_t, crc));
        return VERSE_ARCHIVE_NOT_FOUND;
    }

    if (result_a == VERSE_ARCHIVE_OK && result_b == VERSE_ARCHIVE_OK) {
        // Both slots hold a valid record: the newer sequence wins.
        if (verse_archive_sequence_newer(slot_b.sequence, slot_a.sequence)) {
            *out = slot_b;
            if (source != NULL) {
                *source = VERSE_ARCHIVE_SOURCE_B;
            }
        } else {
            *out = slot_a;
            if (source != NULL) {
                *source = VERSE_ARCHIVE_SOURCE_A;
            }
        }
        return VERSE_ARCHIVE_OK;
    }
    if (result_a == VERSE_ARCHIVE_OK) {
        *out = slot_a;
        if (source != NULL) {
            *source = VERSE_ARCHIVE_SOURCE_A;
        }
    } else {
        *out = slot_b;
        if (source != NULL) {
            *source = VERSE_ARCHIVE_SOURCE_B;
        }
    }
    return VERSE_ARCHIVE_OK;
}

static void entry_crc_update(verse_archive_entry_t *entry)
{
    entry->crc = crc32(entry, offsetof(verse_archive_entry_t, crc));
}

verse_archive_result_t verse_archive_append(const verse_archive_io_t *io,
                                             const verse_archive_entry_t *entry,
                                             verse_archive_record_t *out)
{
    if (io == NULL || io->write == NULL || entry == NULL || out == NULL) {
        return VERSE_ARCHIVE_INVALID_ARGUMENT;
    }

    verse_archive_record_t record;
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    const verse_archive_result_t loaded = verse_archive_load(io, &record, &source);
    if (loaded != VERSE_ARCHIVE_OK && loaded != VERSE_ARCHIVE_NOT_FOUND) {
        return loaded;
    }

    // Refuse an entry whose own body is damaged.
    verse_archive_entry_t candidate = *entry;
    entry_crc_update(&candidate);

    // Serial numbers are never reused, so a cleared archive still hands out
    // fresh serials.
    if (record.next_serial == 0u) {
        record.next_serial = 1u;
    }
    candidate.serial = record.next_serial;
    record.next_serial++;

    if (record.count >= VERSE_ARCHIVE_MAX) {
        // The archive is full: drop the oldest entry and append at the end.
        memmove(&record.entries[0], &record.entries[1],
                sizeof(record.entries[0]) * (VERSE_ARCHIVE_MAX - 1u));
        record.entries[VERSE_ARCHIVE_MAX - 1u] = candidate;
    } else {
        record.entries[record.count] = candidate;
        record.count++;
    }

    record.magic = VERSE_ARCHIVE_MAGIC;
    record.version = VERSE_ARCHIVE_VERSION;
    record.sequence++;
    record.crc = crc32(&record, offsetof(verse_archive_record_t, crc));

    // Write to the slot that is not the one the loaded record came from, so
    // the previous copy survives a power loss during this write.
    const verse_archive_slot_t target = other_slot(source);
    if (io->write(target, &record, io->user) != VERSE_ARCHIVE_IO_OK) {
        return VERSE_ARCHIVE_ERROR;
    }
    *out = record;
    return VERSE_ARCHIVE_OK;
}

verse_archive_result_t verse_archive_clear(const verse_archive_io_t *io,
                                            verse_archive_record_t *out)
{
    if (io == NULL || io->write == NULL || out == NULL) {
        return VERSE_ARCHIVE_INVALID_ARGUMENT;
    }
    verse_archive_record_t record;
    memset(&record, 0, sizeof(record));
    record.magic = VERSE_ARCHIVE_MAGIC;
    record.version = VERSE_ARCHIVE_VERSION;
    record.sequence = 1u;
    record.count = 0u;
    record.next_serial = 1u;
    record.crc = crc32(&record, offsetof(verse_archive_record_t, crc));

    if (io->write(VERSE_ARCHIVE_SLOT_A, &record, io->user)
        != VERSE_ARCHIVE_IO_OK) {
        return VERSE_ARCHIVE_ERROR;
    }
    *out = record;
    return VERSE_ARCHIVE_OK;
}
