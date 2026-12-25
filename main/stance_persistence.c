// main/stance_persistence.c
#include "stance_persistence.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <string.h>

#define TAG "stance_persistence"

// Own namespace: never share a namespace with the A1 identity store.
#define NVS_NAMESPACE "passport_stance"
#define NVS_KEY_A "slot_a"
#define NVS_KEY_B "slot_b"

static QueueHandle_t s_save_queue;
static bool s_initialized;

static const char *slot_key(stance_store_slot_t slot)
{
    return slot == STANCE_STORE_SLOT_A ? NVS_KEY_A : NVS_KEY_B;
}

static stance_store_io_result_t read_slot(stance_store_slot_t slot,
                                           stance_store_record_t *record,
                                           void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return STANCE_STORE_IO_NOT_FOUND;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot open failed: %s", esp_err_to_name(err));
        return STANCE_STORE_IO_ERROR;
    }

    size_t size = sizeof(*record);
    err = nvs_get_blob(handle, slot_key(slot), record, &size);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return STANCE_STORE_IO_NOT_FOUND;
    }
    if (err == ESP_ERR_NVS_INVALID_LENGTH || size != sizeof(*record)) {
        return STANCE_STORE_IO_INVALID;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? STANCE_STORE_IO_OK : STANCE_STORE_IO_ERROR;
}

static stance_store_io_result_t write_slot(stance_store_slot_t slot,
                                            const stance_store_record_t *record,
                                            void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot open failed: %s", esp_err_to_name(err));
        return STANCE_STORE_IO_ERROR;
    }
    err = nvs_set_blob(handle, slot_key(slot), record, sizeof(*record));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? STANCE_STORE_IO_OK : STANCE_STORE_IO_ERROR;
}

static stance_store_io_t io(void)
{
    stance_store_io_t result = {
        .read = read_slot,
        .write = write_slot,
        .user = NULL,
    };
    return result;
}

static void save_task(void *arg)
{
    (void)arg;
    stance_state_t state;
    for (;;) {
        if (xQueueReceive(s_save_queue, &state, portMAX_DELAY) == pdTRUE) {
            stance_store_io_t storage = io();
            stance_store_record_t record;
            const stance_store_result_t result =
                stance_store_save(&storage, &state, &record);
            if (result != STANCE_STORE_OK) {
                ESP_LOGW(TAG, "stance_store_save result=%d", (int)result);
            }
        }
    }
}

esp_err_t stance_persistence_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    const esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(nvs_err));
        return nvs_err;
    }

    s_save_queue = xQueueCreate(1, sizeof(stance_state_t));
    if (s_save_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(save_task, "stance_save", 4096, NULL, 4, NULL) != pdPASS) {
        vQueueDelete(s_save_queue);
        s_save_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t stance_persistence_load(stance_state_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    stance_store_io_t storage = io();
    stance_store_record_t record;
    const stance_store_result_t result = stance_store_load(&storage, &record);
    if (result == STANCE_STORE_OK) {
        if (!stance_store_decode(&record, out)) {
            return ESP_FAIL;
        }
        return ESP_OK;
    }
    if (result == STANCE_STORE_NOT_FOUND) {
        return ESP_ERR_NOT_FOUND;
    }
    if (result == STANCE_STORE_INVALID_ARGUMENT) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_FAIL;
}

esp_err_t stance_persistence_request_save(const stance_state_t *state)
{
    if (state == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    xQueueOverwrite(s_save_queue, state);
    return ESP_OK;
}
