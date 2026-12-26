// main/verse_persistence.c
#include "verse_persistence.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <string.h>

#define TAG "verse_persistence"

// Own namespace: never share a namespace with the A1 identity store or with
// the Stance Compass store.
#define NVS_NAMESPACE VERSE_PERSISTENCE_NAMESPACE
#define NVS_KEY_A "slot_a"
#define NVS_KEY_B "slot_b"

static QueueHandle_t s_save_queue;
static volatile bool s_busy;
static bool s_initialized;

static const char *slot_key(verse_archive_slot_t slot)
{
    return slot == VERSE_ARCHIVE_SLOT_A ? NVS_KEY_A : NVS_KEY_B;
}

static verse_archive_io_result_t read_slot(verse_archive_slot_t slot,
                                           verse_archive_record_t *record,
                                           void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return VERSE_ARCHIVE_IO_NOT_FOUND;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot open failed: %s", esp_err_to_name(err));
        return VERSE_ARCHIVE_IO_ERROR;
    }

    size_t size = sizeof(*record);
    err = nvs_get_blob(handle, slot_key(slot), record, &size);
    nvs_close(handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return VERSE_ARCHIVE_IO_NOT_FOUND;
    }
    if (err == ESP_ERR_NVS_INVALID_LENGTH || size != sizeof(*record)) {
        return VERSE_ARCHIVE_IO_INVALID;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? VERSE_ARCHIVE_IO_OK : VERSE_ARCHIVE_IO_ERROR;
}

static verse_archive_io_result_t write_slot(verse_archive_slot_t slot,
                                            const verse_archive_record_t *record,
                                            void *user)
{
    (void)user;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot open failed: %s", esp_err_to_name(err));
        return VERSE_ARCHIVE_IO_ERROR;
    }
    err = nvs_set_blob(handle, slot_key(slot), record, sizeof(*record));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write slot failed: %s", esp_err_to_name(err));
    }
    return err == ESP_OK ? VERSE_ARCHIVE_IO_OK : VERSE_ARCHIVE_IO_ERROR;
}

static verse_archive_io_t io(void)
{
    verse_archive_io_t result = {
        .read = read_slot,
        .write = write_slot,
        .user = NULL,
    };
    return result;
}

static void save_task(void *arg)
{
    (void)arg;
    verse_archive_entry_t entry;
    for (;;) {
        if (xQueueReceive(s_save_queue, &entry, portMAX_DELAY) == pdTRUE) {
            s_busy = true;
            verse_archive_io_t storage = io();
            verse_archive_record_t record;
            const verse_archive_result_t result =
                verse_archive_append(&storage, &entry, &record);
            if (result != VERSE_ARCHIVE_OK) {
                ESP_LOGW(TAG, "verse_archive_append result=%d", (int)result);
            }
            s_busy = false;
        }
    }
}

esp_err_t verse_persistence_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    const esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(nvs_err));
        return nvs_err;
    }

    s_save_queue = xQueueCreate(1, sizeof(verse_archive_entry_t));
    if (s_save_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(save_task, "verse_save", 4096, NULL, 4, NULL) != pdPASS) {
        vQueueDelete(s_save_queue);
        s_save_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_initialized = true;
    return ESP_OK;
}

esp_err_t verse_persistence_load(verse_archive_record_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    verse_archive_io_t storage = io();
    verse_archive_source_t source = VERSE_ARCHIVE_SOURCE_NONE;
    const verse_archive_result_t result =
        verse_archive_load(&storage, out, &source);
    if (result == VERSE_ARCHIVE_OK) {
        return ESP_OK;
    }
    if (result == VERSE_ARCHIVE_NOT_FOUND) {
        // An empty archive is a valid state, not an error.
        return ESP_OK;
    }
    if (result == VERSE_ARCHIVE_INVALID_ARGUMENT) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_FAIL;
}

esp_err_t verse_persistence_append(const verse_archive_entry_t *entry)
{
    if (entry == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_initialized || s_save_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    xQueueOverwrite(s_save_queue, entry);
    return ESP_OK;
}

bool verse_persistence_busy(void)
{
    return s_busy;
}
