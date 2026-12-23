#pragma once

#include "identity_store.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t identity_persistence_init(void);
esp_err_t identity_persistence_load(identity_store_record_t *record);
esp_err_t identity_persistence_request_save(
    const char *short_id,
    uint32_t value_mask,
    uint32_t interest_mask);

#ifdef __cplusplus
}
#endif
