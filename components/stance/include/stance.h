// components/stance/include/stance.h
// Stance Compass — AI Passport's first original play.
//
// Compare "how we think about the same question right now" instead of a
// static identity profile: tap to meet, give a topic, no judgment.
//
// Pure C99, no ESP-IDF / LVGL dependency: every rule below is host-testable.
//
// Design decisions taken in review issue #9:
//   1. Persistence reuses the A1 identity_store pattern (magic / version /
//      sequence / CRC32 + alternating A/B slots) in a separate NVS namespace,
//      never a second persistence framework.
//   2. "Today" is anchored on the first BLE sync; before that the device
//      falls back to uptime minutes and reports time_unsynced instead of
//      pretending the clock is calibrated.
//   3. encounters[] is a 16-entry ring buffer that overwrites the oldest
//      entry; a day rollover clears it, so nothing survives across days.
//   4. NVS is the single read source for state; the JSONL event log is
//      append-only and never used to restore state.
//
// Privacy: a stance carries a bounded option ID (A/B/C) and a 4-byte short
// ID. No free text, no names, avatars, phone numbers or talent profiles.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STANCE_QUESTION_MAX      64u
#define STANCE_OPTION_COUNT      3u
#define STANCE_OPTION_LABEL_MAX  24u
#define STANCE_DAY_COUNT         30u
#define STANCE_ENCOUNTER_MAX     16u
#define STANCE_WIRE_SIZE         10u
#define STANCE_WIRE_MAGIC         0x53u /* 'S' */
#define STANCE_WIRE_VERSION       1u
#define STANCE_MINUTES_PER_DAY    1440u

typedef enum {
    STANCE_A = 0,
    STANCE_B = 1,
    STANCE_C = 2,
    STANCE_NONE = 0xFFu,
} stance_choice_t;

typedef enum {
    STANCE_RELATION_ALIGN      = 0,  // same stance
    STANCE_RELATION_DIVERGE    = 1,  // different stance, good to talk
    STANCE_RELATION_COMPLEMENT = 2,  // one side picked the "depends" option
} stance_relation_t;

typedef struct {
    uint16_t question_id;
    char     text[STANCE_QUESTION_MAX];
    char     opt[STANCE_OPTION_COUNT][STANCE_OPTION_LABEL_MAX];
    const char *topic;
} stance_question_t;

typedef struct {
    uint16_t        question_id;
    stance_choice_t choice;
} stance_answer_t;

typedef struct {
    uint32_t        seq;
    uint16_t        question_id;
    stance_choice_t self_choice;
    stance_choice_t peer_choice;
    uint32_t        peer_short_id;
    stance_relation_t relation;
    uint32_t        ts_min;
} stance_encounter_t;

typedef struct {
    uint16_t        day_index;      // rotation index of the current day
    uint32_t        day_base_min;   // uptime minutes at the day anchor
    bool            time_synced;    // false => uptime-based, flagged unsynced
    stance_answer_t today_answer;
    stance_encounter_t log[STANCE_ENCOUNTER_MAX];
    uint8_t         head;           // next write position in the ring buffer
    uint8_t         count;          // entries currently held
    uint32_t        seq;            // next encounter sequence
} stance_state_t;

// --- question bank ---------------------------------------------------------

// Question for a rotation day (0 .. STANCE_DAY_COUNT-1); NULL when out of range.
const stance_question_t *stance_question_by_day(uint16_t day_index);

// Question by absolute question ID (0 .. STANCE_DAY_COUNT-1); NULL when unknown.
const stance_question_t *stance_question_by_id(uint16_t question_id);

// --- comparison rules ------------------------------------------------------

// Same stance -> ALIGN, different stance -> DIVERGE, and either side picking
// the "depends" option (C) -> COMPLEMENT.
stance_relation_t stance_compare(stance_choice_t self, stance_choice_t peer);

// Human label for a relation: "ALIGNED" / "DIFFERENT" / "COMPLEMENT".
const char *stance_relation_label(stance_relation_t rel);

// Label for a choice: "A" / "B" / "C"; "?" for an unset or invalid choice.
const char *stance_choice_label(stance_choice_t choice);

// --- state -----------------------------------------------------------------

// Reset to an empty, unsynced day-0 state.
void stance_state_init(stance_state_t *st);

// Record the stance for the given question. Re-recording the same question
// replaces the answer; a different question starts a fresh answer.
bool stance_state_record_answer(stance_state_t *st, uint16_t question_id,
                                stance_choice_t choice);

// Advance the day anchor from the current uptime. `synced` reports whether a
// BLE time reference is available; the first synced call anchors the day.
// Returns true when a day rollover happened (the encounter log was cleared).
bool stance_state_advance_time(stance_state_t *st, uint32_t uptime_min,
                               bool synced);

// True when the device has never received a usable time reference.
bool stance_state_time_unsynced(const stance_state_t *st);

// --- encounter log (ring buffer) -------------------------------------------

// Append one encounter. When the buffer is full the oldest entry is
// overwritten; the sequence number always increases.
void stance_log_push(stance_state_t *st, const stance_encounter_t *e);

uint8_t stance_log_count(const stance_state_t *st);

// Chronological access: index 0 is the oldest retained encounter.
const stance_encounter_t *stance_log_at(const stance_state_t *st, uint8_t index);

// --- wire frame (10 bytes, no free text) ----------------------------------

// Encode a stance frame: magic/version, question ID, choice, 4-byte short ID
// and CRC16. The short ID is packed from its first four ASCII characters.
bool stance_wire_encode(uint16_t question_id, stance_choice_t choice,
                        uint32_t short_id, uint8_t out[STANCE_WIRE_SIZE]);

// Decode and verify a stance frame. Returns false on a bad magic, an
// unsupported version, a truncated buffer or a CRC mismatch.
bool stance_wire_decode(const uint8_t in[STANCE_WIRE_SIZE],
                        uint16_t *question_id, stance_choice_t *choice,
                        uint32_t *short_id);

// Pack the first four characters of an ASCII short ID into a 32-bit value.
bool stance_short_id_pack(const char *short_id, uint32_t *out);

#ifdef __cplusplus
}
#endif
