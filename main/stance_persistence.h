// main/stance_persistence.h
// Stance Compass NVS persistence.
//
// Review decision #9.1: reuse the A1 A/B slot pattern but keep the data in its
// own namespace (`passport_stance`) so it never collides with `passport_id`.
// Review decision #9.4: this NVS blob is the single read source for state; the
// JSONL event log is append-only and never used to restore state.
#pragma once

#include "esp_err.h"
#include "stance.h"
#include "stance_store.h"

#ifdef __cplusplus
extern "C" {
#endif

// Start the background save worker. Safe to call once at boot.
esp_err_t stance_persistence_init(void);

// Load the stored state. Returns ESP_ERR_NOT_FOUND when no valid slot exists.
esp_err_t stance_persistence_load(stance_state_t *out);

// Queue an asynchronous save of `state`.
esp_err_t stance_persistence_request_save(const stance_state_t *state);

#ifdef __cplusplus
}
#endif
