// components/verse_archive/include/verse_archive.h
// "My Verse Scroll" — the archive of finished lives.
//
// Pure C99, no ESP-IDF dependency: the record layout, the A/B rotation and
// the CRC are host-testable.
//
// Review decision (issue #10): the archive keeps its own NVS namespace and
// never shares a key with `identity_store`, so a corrupt archive can never
// take the identity record down with it.
//
// The archive stores one entry per finished life. Each entry keeps the seed,
// the MBTI type, the ending index and a short summary line, so a past life
// can be listed without replaying it. The deterministic seed lets the same
// life be replayed on demand.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VERSE_ARCHIVE_MAGIC   0x56415201u   /* "VAR" + version */
#define VERSE_ARCHIVE_VERSION 1u

// The number of finished lives the archive keeps.
#define VERSE_ARCHIVE_MAX 12u

// The summary line kept per entry, including the terminator.
#define VERSE_ARCHIVE_SUMMARY_MAX 48u

// The MBTI type kept per entry, including the terminator.
#define VERSE_ARCHIVE_MBTI_MAX 5u

typedef struct {
    uint32_t seed;                                 // the replay seed
    uint32_t serial;                               // never reused, monotonic
    uint16_t ending;                               // the persona index
    uint8_t  turn;                                 // how many turns were played
    uint8_t  reserved;
    char     mbti[VERSE_ARCHIVE_MBTI_MAX];
    char     summary[VERSE_ARCHIVE_SUMMARY_MAX];
    uint32_t crc;                                  // CRC over the entry body
} verse_archive_entry_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;                             // monotonic write counter
    uint32_t count;                                // entries in use
    uint32_t next_serial;                          // the serial for the next life
    verse_archive_entry_t entries[VERSE_ARCHIVE_MAX];
    uint32_t crc;                                  // CRC over the record body
} verse_archive_record_t;

typedef enum {
    VERSE_ARCHIVE_SLOT_A = 0,
    VERSE_ARCHIVE_SLOT_B = 1,
} verse_archive_slot_t;

typedef enum {
    VERSE_ARCHIVE_IO_OK = 0,
    VERSE_ARCHIVE_IO_NOT_FOUND,
    VERSE_ARCHIVE_IO_INVALID,
    VERSE_ARCHIVE_IO_ERROR,
} verse_archive_io_result_t;

typedef verse_archive_io_result_t (*verse_archive_read_cb_t)(
    verse_archive_slot_t slot,
    verse_archive_record_t *record,
    void *user);

typedef verse_archive_io_result_t (*verse_archive_write_cb_t)(
    verse_archive_slot_t slot,
    const verse_archive_record_t *record,
    void *user);

typedef struct {
    verse_archive_read_cb_t read;
    verse_archive_write_cb_t write;
    void *user;
} verse_archive_io_t;

typedef enum {
    VERSE_ARCHIVE_OK = 0,
    VERSE_ARCHIVE_NOT_FOUND,
    VERSE_ARCHIVE_ERROR,
    VERSE_ARCHIVE_INVALID_ARGUMENT,
    VERSE_ARCHIVE_FULL,
} verse_archive_result_t;

// Which slot the loaded record came from. The next write goes to the other
// slot, so a power loss during the write leaves the previous copy intact.
typedef enum {
    VERSE_ARCHIVE_SOURCE_NONE = -1,
    VERSE_ARCHIVE_SOURCE_A = 0,
    VERSE_ARCHIVE_SOURCE_B = 1,
} verse_archive_source_t;

// True when the record header and CRC are intact.
bool verse_archive_record_valid(const verse_archive_record_t *record);

// True when `a` is a newer write than `b`, treating the counter as wrapping.
bool verse_archive_sequence_newer(uint32_t a, uint32_t b);

// Read the archive. Returns NOT_FOUND when neither slot holds a valid
// record, and OK with an empty archive when no life has been stored yet.
// `source` may be NULL; when given, it reports which slot the record came
// from so the next write can target the other one.
verse_archive_result_t verse_archive_load(
    const verse_archive_io_t *io,
    verse_archive_record_t *out,
    verse_archive_source_t *source);

// Append a finished life. The oldest entry is dropped once the archive is
// full. Returns FULL when the entry cannot be stored at all.
verse_archive_result_t verse_archive_append(
    const verse_archive_io_t *io,
    const verse_archive_entry_t *entry,
    verse_archive_record_t *out);

// Remove every entry and write the empty archive back.
verse_archive_result_t verse_archive_clear(
    const verse_archive_io_t *io,
    verse_archive_record_t *out);

#ifdef __cplusplus
}
#endif
