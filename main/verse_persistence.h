// main/verse_persistence.h
// NVS glue for the Verse Life archive.
//
// Review decision (issue #10): the archive keeps its own NVS namespace and
// never shares a key with `identity_store`, so a damaged archive can never
// take the identity record down with it.
//
// The writes happen on a worker task: NVS writes are slow, and a button
// callback must never block.
#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "verse_archive.h"

#ifdef __cplusplus
extern "C" {
#endif

// The NVS namespace the archive lives in.
#define VERSE_PERSISTENCE_NAMESPACE "passport_verse"

// Opens the namespace and starts the write worker.
esp_err_t verse_persistence_init(void);

// Loads the archive into `out`. Returns OK with an empty archive when
// nothing has been stored yet.
esp_err_t verse_persistence_load(verse_archive_record_t *out);

// Queues an entry for writing. Returns ESP_OK when the write was queued.
esp_err_t verse_persistence_append(const verse_archive_entry_t *entry);

// True while a write is still queued or running.
bool verse_persistence_busy(void);

#ifdef __cplusplus
}
#endif
