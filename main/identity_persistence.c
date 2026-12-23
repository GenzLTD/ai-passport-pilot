#include "identity_persistence.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <string.h>

#define TAG "identity_persistence"
#define NVS_NAMESPACE "passport_id"
#define NVS_KEY_A "slot_a"
#define NVS_KEY_B "slot_b"

typedef struct {
    char short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u];
    uint32_t value_mask;
    uint32_t interest_mask;
} save_request_t;

static QueueHandle_t s_save_queue;
static bool s_initialized;

static const char *slot_key(identity_store_slot_t slot)
{
    return slot == IDENTITY_STORE_SLOT_A ? NVS_KEY_A : NVS_KEY_B;
}

static identity_store_io_result_t read_slot(
    identity_store_slot_t slot,
    identity_store_record_t *record,
    void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return IDENTITY_STORE_IO_NOT_FOUND;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot open failed: %s", esp_err_to_name(err));
        return IDENTITY_STORE_IO_ERROR;
    }

    size_t size = sizeof(*record);
    err = nvs_get_blob(handle, slot_key(slot), record, &size);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return IDENTITY_STORE_IO_NOT_FOUND;
    }
    if (err == ESP_ERR_NVS_INVALID_LENGTH || size != sizeof(*record)) {
        return IDENTITY_STORE_IO_INVALID;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? IDENTITY_STORE_IO_OK : IDENTITY_STORE_IO_ERROR;
}

static identity_store_io_result_t write_slot(
    identity_store_slot_t slot,
    const identity_store_record_t *record,
    void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot open failed: %s", esp_err_to_name(err));
        return IDENTITY_STORE_IO_ERROR;
    }
    err = nvs_set_blob(handle, slot_key(slot), record, sizeof(*record));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? IDENTITY_STORE_IO_OK : IDENTITY_STORE_IO_ERROR;
}

static identity_store_io_t io(void)
{
    identity_store_io_t result = {
        .read = read_slot,
        .write = write_slot,
        .user = NULL,
    };
    return result;
}

static esp_err_t save_now(const save_request_t *request)
{
    identity_store_record_t record;
    identity_store_io_t storage = io();
    const identity_store_result_t result =
        identity_store_save(&storage, request->short_id,
                            request->value_mask, request->interest_mask,
                            &record);
    if (result == IDENTITY_STORE_OK) {
        return ESP_OK;
    }
    if (result == IDENTITY_STORE_INVALID_ARGUMENT) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_LOGW(TAG, "identity_store_save result=%d", (int)result);
    return ESP_FAIL;
}

static void save_task(void *arg)
{
    (void)arg;
    save_request_t request;
    for (;;) {
        if (xQueueReceive(s_save_queue, &request, portMAX_DELAY) == pdTRUE) {
            const esp_err_t err = save_now(&request);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "identity save failed: %s", esp_err_to_name(err));
            }
        }
    }
}

esp_err_t identity_persistence_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    const esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(nvs_err));
        return nvs_err;
    }

    s_save_queue = xQueueCreate(1, sizeof(save_request_t));
    if (s_save_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(save_task, "identity_save", 4096, NULL, 4, NULL) != pdPASS) {
        vQueueDelete(s_save_queue);
        s_save_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t identity_persistence_load(identity_store_record_t *record)
{
    if (record == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    identity_store_io_t storage = io();
    const identity_store_result_t result =
        identity_store_load(&storage, record);
    if (result == IDENTITY_STORE_OK) {
        return ESP_OK;
    }
    if (result == IDENTITY_STORE_NOT_FOUND) {
        return ESP_ERR_NOT_FOUND;
    }
    if (result == IDENTITY_STORE_INVALID_ARGUMENT) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_FAIL;
}

esp_err_t identity_persistence_request_save(
    const char *short_id,
    uint32_t value_mask,
    uint32_t interest_mask)
{
    if (!identity_store_short_id_valid(short_id)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    save_request_t request;
    memset(&request, 0, sizeof(request));
    strncpy(request.short_id, short_id, sizeof(request.short_id) - 1u);
    request.value_mask = value_mask;
    request.interest_mask = interest_mask;
    xQueueOverwrite(s_save_queue, &request);
    return ESP_OK;
}
