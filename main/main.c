// main/main.c — entry point for the Verse Life play.
// No demo menu: boot straight into the jobfair entry card, then the play.
#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "bsp_pins.h"
#include "identity_persistence.h"
#include "identity_store.h"
#include "verse_app.h"
#include "verse_persistence.h"
#include "device_cred.h"
#include "key_guard.h"
#include "lvgl.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#ifdef PASSPORT_COEX_PROBE
#include "coex_probe_platform.h"
#include "passport_link.h"
#endif
#include <stdio.h>
#include <string.h>

static const char *TAG = "app";

#define INPUT_QUEUE_DEPTH 8
#define KEY_GUARD_MAX_US (10LL * 1000 * 1000)

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static QueueHandle_t s_input_queue;
static TaskHandle_t s_input_task;
static TaskHandle_t s_link_task;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

static void input_task(void *arg) {
    (void)arg;
    input_event_t input;
    for (;;) {
        if (xQueueReceive(s_input_queue, &input, portMAX_DELAY) == pdTRUE) {
            verse_app_on_key(input.btn, input.event);
        }
    }
}

static void link_ui_task(void *arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (!s_input_ready) continue;
        if (bsp_lvgl_lock(100)) {
            verse_app_tick();
            bsp_lvgl_unlock();
        }
    }
}

static void provision_handle_line(char *line) {
    if (strcmp(line, "getid") == 0) {
        identity_store_record_t record;
        const esp_err_t err = identity_persistence_load(&record);
        if (err == ESP_OK) {
            printf("short_id=%s\n", record.short_id);
        } else if (err == ESP_ERR_NOT_FOUND) {
            printf("short_id=<unset>\n");
        } else {
            printf("short_id read failed err=%d\n", (int)err);
        }
        return;
    }
    if (strncmp(line, "setid ", 6) == 0) {
        const char *id = line + 6;
        while (*id == ' ') id++;
        if (!identity_store_short_id_valid(id)) {
            printf("ERROR invalid short_id (4-32 ASCII alnum required)\n");
            return;
        }
        identity_store_record_t record;
        uint32_t value_mask = 0u;
        uint32_t interest_mask = 0u;
        if (identity_persistence_load(&record) == ESP_OK) {
            value_mask = record.value_mask;
            interest_mask = record.interest_mask;
        }
        const esp_err_t err = identity_persistence_request_save(
            id, value_mask, interest_mask);
        if (err != ESP_OK) {
            printf("ERROR save failed err=%d\n", (int)err);
            return;
        }
        printf("OK short_id=%s saving, rebooting...\n", id);
        vTaskDelay(pdMS_TO_TICKS(1200));
        esp_restart();
        return;
    }
    if (strcmp(line, "help") == 0) {
        printf("commands: setid <4-32 alnum> | getid | help\n");
        return;
    }
    if (line[0] != '\0') {
        printf("unknown command; try: help\n");
    }
}

static void provision_serial_task(void *arg) {
    (void)arg;
    char line[80];
    size_t len = 0;
    for (;;) {
        uint8_t byte = 0;
        const int got = usb_serial_jtag_read_bytes(
            &byte, 1, pdMS_TO_TICKS(200));
        if (got <= 0) continue;
        if (byte == '\r') continue;
        if (byte == '\n') {
            line[len] = '\0';
            provision_handle_line(line);
            len = 0;
            continue;
        }
        if (len < sizeof(line) - 1u) {
            line[len++] = (char)byte;
        } else {
            len = 0;
            printf("ERROR line too long\n");
        }
    }
}

static void provision_serial_start(void) {
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size = 512;
    config.tx_buffer_size = 512;
    if (usb_serial_jtag_driver_install(&config) == ESP_OK) {
        usb_serial_jtag_vfs_use_driver();
    }
    xTaskCreate(provision_serial_task, "provision_cli", 4096, NULL, 3, NULL);
}

static esp_err_t input_dispatch_init(void) {
    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (!s_input_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(input_task, "identity_input", 4096, NULL, 5, &s_input_task) != pdPASS) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

// Button callbacks run on the shared esp_timer task: only enqueue, never touch LVGL.
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user) {
    (void)user;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        return;
    }
    if (!s_input_ready || !s_input_queue) return;
    const input_event_t input = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &input, 0);
}

void app_main(void) {
    ESP_LOGI(TAG, "AI Passport Verse Life play 启动");
    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
        ESP_LOGI(TAG, "按键唤醒:先屏蔽按键动作直到松手");
    }

    esp_err_t err = identity_persistence_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "身份持久化初始化失败: %s", esp_err_to_name(err));
        return;
    }
    provision_serial_start();

    err = verse_persistence_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "诗卷归档持久化初始化失败: %s", esp_err_to_name(err));
        return;
    }

    /* ADR 0017 D3 spike：P-256 设备凭证自测（不改变 line 协议，可整段移除）。 */
    (void)device_cred_selftest();

    bsp_i2c_init();
    bsp_i2c_scan();

    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "显示/LVGL 初始化失败，应用停止。"
                      "检查 SPI(MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    bsp_display_backlight(100);

    err = input_dispatch_init();
    if (err == ESP_OK) {
        err = bsp_button_init(on_key, NULL);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "按键初始化失败: %s", esp_err_to_name(err));
        if (s_input_task) vTaskDelete(s_input_task);
        if (s_input_queue) vQueueDelete(s_input_queue);
        s_input_task = NULL;
        s_input_queue = NULL;
        return;
    }

    if (s_key_guard.armed) {
        const bool released = bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN;
        key_guard_sync_released(&s_key_guard, released);
    }

    if (bsp_lvgl_lock(1000)) {
        err = verse_app_start();
        bsp_lvgl_unlock();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "诗行一生应用启动失败: %s", esp_err_to_name(err));
            return;
        }
        s_input_ready = true;
        if (xTaskCreate(link_ui_task, "verse_ui", 4096, NULL, 4, &s_link_task) != pdPASS) {
            ESP_LOGW(TAG, "verse UI task create failed");
            s_link_task = NULL;
        }
#ifdef PASSPORT_COEX_PROBE
        /* 共存测量只在实验构建里启用：它会拉起 Wi-Fi 协议栈并持续发 ESP-NOW，
         * 这是测量行为，不是产品行为，因此不进主固件的默认路径。 */
        coex_probe_set_link_state_provider(passport_link_connected);
        const esp_err_t probe_err = coex_probe_start();
        if (probe_err != ESP_OK) {
            ESP_LOGE(TAG, "coex probe start failed: %s", esp_err_to_name(probe_err));
        }
#endif
    } else {
        ESP_LOGE(TAG, "LVGL 锁超时，应用未就绪");
    }
}
