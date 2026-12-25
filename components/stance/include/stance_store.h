// components/stance/include/stance_store.h
// Stance Compass persistence.
//
// Review decision #9.1: reuse the A1 identity_store pattern (magic / version /
// sequence / CRC32 + alternating A/B slots) instead of inventing a second
// persistence framework, but keep the data in its own NVS namespace
// (`passport_stance`) so it never collides with `passport_id`.
//
// The stored blob covers exactly the state the play needs to restore: the day
// anchor, today's answer and today's encounters. Review decision #9.4: this
// NVS blob is the single read source; the JSONL event log is append-only and
// is never used to restore state.
//
// Pure C99 with injected IO callbacks, so it is host-testable.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "stance.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STANCE_STORE_MAGIC   0x53A5C001u
#define STANCE_STORE_VERSION 1u

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    uint32_t day_index;
    uint32_t day_base_min;
    uint8_t  time_synced;
    uint8_t  today_choice;
    uint16_t today_question_id;
    uint8_t  head;
    uint8_t  count;
    uint32_t seq;
    stance_encounter_t log[STANCE_ENCOUNTER_MAX];
    uint32_t crc;
} stance_store_record_t;

typedef enum {
    STANCE_STORE_SLOT_A = 0,
    STANCE_STORE_SLOT_B = 1,
} stance_store_slot_t;

typedef enum {
    STANCE_STORE_IO_OK = 0,
    STANCE_STORE_IO_NOT_FOUND,
    STANCE_STORE_IO_INVALID,
    STANCE_STORE_IO_ERROR,
} stance_store_io_result_t;

typedef stance_store_io_result_t (*stance_store_read_cb_t)(
    stance_store_slot_t slot,
    stance_store_record_t *record,
    void *user);

typedef stance_store_io_result_t (*stance_store_write_cb_t)(
    stance_store_slot_t slot,
    const stance_store_record_t *record,
    void *user);

typedef struct {
    stance_store_read_cb_t read;
    stance_store_write_cb_t write;
    void *user;
} stance_store_io_t;

typedef enum {
    STANCE_STORE_OK = 0,
    STANCE_STORE_NOT_FOUND,
    STANCE_STORE_ERROR,
    STANCE_STORE_INVALID_ARGUMENT,
} stance_store_result_t;

bool stance_store_record_valid(const stance_store_record_t *record);
bool stance_store_sequence_newer(uint32_t a, uint32_t b);

// Load the newest valid record. Returns STANCE_STORE_NOT_FOUND when no slot
// holds a valid record (the caller then starts a fresh day).
stance_store_result_t stance_store_load(const stance_store_io_t *io,
                                         stance_store_record_t *out);

// Persist `state` into the slot that is not the current newest one, then
// return the written record.
stance_store_result_t stance_store_save(const stance_store_io_t *io,
                                         const stance_state_t *state,
                                         stance_store_record_t *out);

// Convert between the runtime state and the stored record.
void stance_store_encode(const stance_state_t *state, uint32_t sequence,
                         stance_store_record_t *out);
bool stance_store_decode(const stance_store_record_t *record,
                         stance_state_t *out);

#ifdef __cplusplus
}
#endif
