#include "passport_link.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "device_link_frame.h"
#include "identity_store.h"
#include "device_link_session.h"
#include "device_link_uuids.h"

#define TAG "passport_link"

#define LINK_MTU 247
#define LINK_MAX_WRITE 512
#define LINK_TICK_MS 1000

#define CONFIG_NAMESPACE "passport_id"
#define CONFIG_KEY_ENTRY_URL "entry_url"

/* 小端字节序由 ble_uuid128_t 规定；与 dl_uuid_*_le 的一致性在启动时校验。 */
static ble_uuid128_t s_svc_uuid = BLE_UUID128_INIT(0xbc, 0x39, 0x3f, 0x91, 0x17, 0xbf, 0x4f, 0x86,
                                                   0x34, 0x47, 0xa1, 0x31, 0x0b, 0xf7, 0x37, 0xf0);
static ble_uuid128_t s_rx_uuid = BLE_UUID128_INIT(0x55, 0xd5, 0xa0, 0xf5, 0xf1, 0xa8, 0xe0, 0x99,
                                                  0xe2, 0x46, 0xe3, 0xd3, 0x39, 0x9b, 0x28, 0x0c);
static ble_uuid128_t s_tx_uuid = BLE_UUID128_INIT(0x4e, 0x08, 0x7a, 0xd2, 0x33, 0xd1, 0xae, 0x91,
                                                  0xfb, 0x4e, 0xa2, 0x96, 0x6f, 0x6e, 0x53, 0x02);

static uint16_t s_tx_val_handle;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_advertising;
static bool s_started;

static dl_session_t s_session;
static dl_framer_t s_framer;
static dl_peer_config_t s_cfg;
static char s_adv_name[40];
static esp_timer_handle_t s_tick_timer;

/* GAP 事件回调前向声明：必须作为 ble_gap_adv_start 的事件回调注册，
 * 否则连接/断开事件收不到，s_conn_handle 永远为 NONE，notify 全部被丢弃。 */
static int gap_event(struct ble_gap_event *event, void *arg);

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void load_entry_url(char *out, size_t cap)
{
    out[0] = '\0';
    nvs_handle_t handle;
    if (nvs_open(CONFIG_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    size_t len = cap;
    if (nvs_get_str(handle, CONFIG_KEY_ENTRY_URL, out, &len) != ESP_OK) {
        out[0] = '\0';
    }
    nvs_close(handle);
}

static void short_id_suffix(const char *id, char out[5])
{
    const size_t len = strlen(id);
    const size_t start = len > 4u ? len - 4u : 0u;
    size_t n = 0;
    for (size_t i = start; i < len && n < 4u; i++) {
        char c = id[i];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        out[n++] = c;
    }
    out[n] = '\0';
}

/* ------------------------------------------------------------ 会话 → BLE */
/*
 * 会话的 handle_frame 运行在 GATT 写回调里；在回调内直接 notify 会在
 * NimBLE host 任务里同步发 ATT 通知，可能导致 hello_ack 发不出去。
 * 因此出站帧先入队，由独立的 tx 任务在回调之外 notify。
 */
typedef struct {
    uint16_t len;
    uint8_t data[DL_FRAME_MAX_BYTES];
} link_tx_item_t;

#define LINK_TX_QUEUE_DEPTH 8
static QueueHandle_t s_tx_queue;

static void tx_task(void *arg)
{
    (void)arg;
    link_tx_item_t item;
    for (;;) {
        if (xQueueReceive(s_tx_queue, &item, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || item.len == 0) {
            continue;
        }
        struct os_mbuf *om = ble_hs_mbuf_from_flat(item.data, item.len);
        if (om == NULL) {
            ESP_LOGW(TAG, "notify buffer alloc failed (%u B)", (unsigned)item.len);
            continue;
        }
        const int rc = ble_gatts_notify_custom(s_conn_handle, s_tx_val_handle, om);
        if (rc != 0) {
            ESP_LOGW(TAG, "notify failed rc=%d", rc);
        }
    }
}

static void link_send(const char *frame, size_t len, void *user)
{
    (void)user;
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || len == 0 || s_tx_queue == NULL) {
        return;
    }
    /* 协议要求「帧 + '\n'」；session 组出的 frame 不含终止符，这里统一补上，
     * 否则对端分帧器永远拼不出整帧（hello_ack/result_ack/pong 都会发不出去）。 */
    if (len + 1 > DL_FRAME_MAX_BYTES) {
        ESP_LOGW(TAG, "tx frame too large (%u B)", (unsigned)len);
        return;
    }
    link_tx_item_t item;
    item.len = (uint16_t)(len + 1);
    memcpy(item.data, frame, len);
    item.data[len] = '\n';
    if (xQueueSend(s_tx_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "tx queue full, drop %u B", (unsigned)len);
    }
}

/* ------------------------------------------------------------ BLE → 会话 */

static char s_frame_buf[DL_FRAME_MAX_BYTES];

static void frame_sink(const uint8_t *frame, size_t len, void *user)
{
    (void)user;
    if (len == 0 || len >= sizeof(s_frame_buf)) {
        return;
    }
    memcpy(s_frame_buf, frame, len);
    s_frame_buf[len] = '\0';
    dl_session_handle_frame(&s_session, s_frame_buf, len, now_ms());
}

static int rx_access(uint16_t conn_handle, uint16_t attr_handle,
                     struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    const uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len > LINK_MAX_WRITE) {
        ESP_LOGW(TAG, "reject write len=%u", (unsigned)len);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    uint8_t buffer[LINK_MAX_WRITE];
    if (os_mbuf_copydata(ctxt->om, 0, len, buffer) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    /* 半帧由 s_framer 跨写入累积，超时由 tick_cb 负责丢弃 */
    const dl_push_result_t pushed =
        dl_framer_push(&s_framer, buffer, len, now_ms(), frame_sink, NULL);
    if (pushed.too_large) {
        ESP_LOGW(TAG, "frame too large, dropped");
        dl_session_handle_codec_error(&s_session, now_ms());
    }
    return 0;
}

static int tx_access(uint16_t conn_handle, uint16_t attr_handle,
                     struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)ctxt;
    (void)arg;
    return BLE_ATT_ERR_UNLIKELY;
}

/* --------------------------------------------------------------- GATT 定义 */

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &s_rx_uuid.u,
                    .access_cb = rx_access,
                    .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
                },
                {
                    .uuid = &s_tx_uuid.u,
                    .access_cb = tx_access,
                    .flags = BLE_GATT_CHR_F_NOTIFY,
                    .val_handle = &s_tx_val_handle,
                },
                {0},
            },
    },
    {0},
};

/* ------------------------------------------------------------------ 广播 */

static void advertise(void)
{
    if (ble_gap_adv_active()) {
        s_advertising = true;
        return;
    }
    if (s_advertising) {
        ESP_LOGW(TAG, "advertising flag stale (adv inactive); restarting");
        s_advertising = false;
    }

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &s_svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv fields rc=%d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp;
    memset(&rsp, 0, sizeof(rsp));
    rsp.name = (const uint8_t *)s_adv_name;
    rsp.name_len = (uint8_t)strlen(s_adv_name);
    rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) {
        ESP_LOGE(TAG, "scan rsp rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &params,
                           gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
        return;
    }
    s_advertising = true;
    ESP_LOGI(TAG, "advertising as %s with service %s", s_adv_name, DL_UUID_SERVICE_STR);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ensure_addr rc=%d", rc);
        return;
    }
    advertise();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "nimble reset reason=%d", reason);
    s_advertising = false;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_advertising = false;
            ESP_LOGI(TAG, "connected, mtu=%d", ble_att_mtu(s_conn_handle));
            dl_framer_reset(&s_framer);
            dl_session_on_connected(&s_session, now_ms());
        } else {
            advertise();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected reason=%d", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        dl_framer_reset(&s_framer);
        dl_session_on_disconnected(&s_session);
        advertise();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        s_advertising = false;
        advertise();
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "mtu updated: %d", event->mtu.value);
        dl_session_note_mtu(&s_session, event->mtu.value, now_ms());
        return 0;

    default:
        return 0;
    }
}

/* ------------------------------------------------------------------ 定时 */

static uint32_t s_last_state_log_ms;

/* BLE 连接/广播状态自愈：防止掉链或标志位残留后牌机不再广播。 */
static void heal_link_state(void)
{
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(s_conn_handle, &desc) != 0) {
            ESP_LOGW(TAG, "stale conn_handle=%u; treating as disconnected",
                     (unsigned)s_conn_handle);
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            dl_framer_reset(&s_framer);
            dl_session_on_disconnected(&s_session);
            s_advertising = false;
        }
    }
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE && !ble_gap_adv_active()) {
        if (s_advertising) {
            ESP_LOGW(TAG, "advertising flag stale; restarting adv");
        }
        s_advertising = false;
        advertise();
    }
}

static void tick_cb(void *arg)
{
    (void)arg;
    const uint32_t now = now_ms();

    if (dl_framer_expire(&s_framer, now)) {
        ESP_LOGW(TAG, "partial frame dropped after %u ms", (unsigned)DL_PARTIAL_TIMEOUT_MS);
    }
    dl_session_tick(&s_session, now);

    if (dl_session_wants_disconnect(&s_session) && s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGW(TAG, "session requested disconnect");
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        dl_session_clear_disconnect(&s_session);
    }

    heal_link_state();

    if (s_last_state_log_ms == 0 || now - s_last_state_log_ms >= 10000u) {
        s_last_state_log_ms = now;
        ESP_LOGI(TAG, "link state conn=%u adv_flag=%d adv_active=%d",
                 (unsigned)s_conn_handle, s_advertising ? 1 : 0,
                 ble_gap_adv_active() ? 1 : 0);
    }
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

/* -------------------------------------------------------------------- 对外 */

esp_err_t passport_link_start(const char *short_id)
{
#ifdef PASSPORT_NO_BLE
    /* 「牌局期间关闭 BLE」实验变体：完全不启动 NimBLE，把射频与堆都留给
     * Wi-Fi / ESP-NOW。只在实验构建里生效（-DPASSPORT_NO_BLE=ON）。
     * 注意：BLE 协议栈的静态占用仍在镜像里，这里省掉的是它的运行期开销。 */
    (void)short_id;
    ESP_LOGW(TAG, "PASSPORT_NO_BLE build: BLE link layer is disabled");
    return ESP_OK;
#endif

    if (s_started) {
        return ESP_OK;
    }
    if (!identity_store_short_id_valid(short_id)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (memcmp(s_svc_uuid.value, dl_uuid_service_le, sizeof(dl_uuid_service_le)) != 0 ||
        memcmp(s_rx_uuid.value, dl_uuid_rx_le, sizeof(dl_uuid_rx_le)) != 0 ||
        memcmp(s_tx_uuid.value, dl_uuid_tx_le, sizeof(dl_uuid_tx_le)) != 0) {
        ESP_LOGE(TAG, "UUID byte order mismatch with device_link_uuids");
        return ESP_ERR_INVALID_STATE;
    }

    memset(&s_cfg, 0, sizeof(s_cfg));
    snprintf(s_cfg.short_id, sizeof(s_cfg.short_id), "%s", short_id);
    snprintf(s_cfg.fw, sizeof(s_cfg.fw), "%s", PASSPORT_LINK_FW_TAG);
    load_entry_url(s_cfg.entry_url, sizeof(s_cfg.entry_url));
    s_cfg.screen_w = 240;
    s_cfg.screen_h = 320;
    s_cfg.keys = 3;
    s_cfg.psram = false;

    char suffix[5];
    short_id_suffix(s_cfg.short_id, suffix);
    snprintf(s_adv_name, sizeof(s_adv_name), "Passport-%s", suffix);

    dl_session_init(&s_session, &s_cfg, link_send, NULL);
    dl_framer_init(&s_framer, now_ms());

    s_tx_queue = xQueueCreate(LINK_TX_QUEUE_DEPTH, sizeof(link_tx_item_t));
    if (s_tx_queue == NULL) {
        ESP_LOGE(TAG, "tx queue create failed");
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(tx_task, "passport_tx", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "tx task create failed");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return err;
    }

    ble_att_set_preferred_mtu(LINK_MTU);
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(s_adv_name);

    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "gatts_count_cfg rc=%d", rc);
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "gatts_add_svcs rc=%d", rc);
        return ESP_FAIL;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = tick_cb,
        .name = "passport_link_tick",
    };
    err = esp_timer_create(&timer_args, &s_tick_timer);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "timer create failed: %s", esp_err_to_name(err));
        return err;
    }
    esp_timer_start_periodic(s_tick_timer, LINK_TICK_MS * 1000);

    nimble_port_freertos_init(host_task);

    s_started = true;
    ESP_LOGI(TAG, "device-link-v1 ready, short_id=%s, adv=%s", s_cfg.short_id, s_adv_name);
    return ESP_OK;
}

dl_state_t passport_link_state(void)
{
    return s_session.state;
}

bool passport_link_connected(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
}

bool passport_link_display_valid(void)
{
    return dl_session_display_valid(&s_session, now_ms());
}

bool passport_link_display_copy(dl_display_t *out)
{
    return dl_session_display_copy(&s_session, now_ms(), out);
}
