/*
 * coex_probe 平台层：驱动 ESP-NOW 与 NimBLE 并存的实测采样。
 *
 * 只做测量，不改变牌机的产品行为：
 *   - 不动 main/passport_link.c 的广播与连接策略；
 *   - 不动 components/device_link 的链路语义；
 *   - 不在牌局期间自动关闭 BLE。
 *
 * 测量方法（一次启动内完成，基线与实验态共用同一条 BLE 连接）：
 *
 *   等待 BLE 连接建立
 *     ↓
 *   阶段 BLE_ONLY   —— 采样基线：NimBLE 已连上、Wi-Fi 未初始化
 *     ↓
 *   阶段 WIFI_UP    —— 采样：Wi-Fi 协议栈已起、ESP-NOW 未初始化
 *     ↓
 *   阶段 NOW_UP     —— 采样：ESP-NOW 已初始化并注册收发回调
 *     ↓
 *   阶段 TRAFFIC    —— 稳态发包 N 秒，期间周期采样；BLE 连接是否存活
 *                      就是共存稳定性的答案
 *
 * 因为基线与实验态在同一条连接上对照，差值只反映「Wi-Fi + ESP-NOW」这一项
 * 的净增量，不会把「BLE 连接的占用」算进 Wi-Fi 头上。
 */

#include "coex_probe.h"
#include "coex_probe_platform.h"

#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

/*
 * 测量代码只在实验构建里编译。关闭时平台实现整体不参与编译，链接期也没有
 * 任何符号引用 ESP-NOW / Wi-Fi，产品镜像因此不受影响。
 */
#ifdef PASSPORT_COEX_PROBE

#define TAG "coex_probe"

/* 等 BLE 连接建立的上限；超时后按「无连接」继续，结论仍可用但要注明。 */
#define COEX_WAIT_BLE_MS 45000u

/* 稳态发包阶段的持续时长：足够覆盖牌机 10 s 一次保活 ping 的两个周期。 */
#define COEX_TRAFFIC_MS 60000u

/* 稳态发包期间的采样周期。 */
#define COEX_TRAFFIC_SAMPLE_MS 5000u

/* 发包周期。UNO 房间模型是 800 ms beacon，这里取更密的 200 ms，
 * 让 Wi-Fi 射频持续有负载，才能暴露共存下的掉线与丢包。 */
#define COEX_TRAFFIC_PERIOD_MS 200u

/* 阶段之间留出稳定窗口，让堆的高水位落到该阶段的真实值上再取样。 */
#define COEX_STAGE_SETTLE_MS 1500u

#define COEX_PAYLOAD_LEN 64u
#define COEX_WIFI_CHANNEL 1u

/* 广播地址 peer：ESP-NOW 允许以广播地址作为发送目标，探针只关心
 * 「共存下 BLE 链路是否稳定」，不关心房间协议。 */
static const uint8_t COEX_PEER_ADDR[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static coex_sample_t s_samples[COEX_STAGE_COUNT];
static size_t s_sample_count;
static volatile uint32_t s_tx_sent;
static volatile uint32_t s_tx_failed;
static volatile uint32_t s_rx_received;
static coex_link_state_fn s_link_state_provider;

static void record_sample(coex_stage_t stage)
{
    if (s_sample_count >= COEX_STAGE_COUNT) {
        return;
    }
    coex_sample_t *sample = &s_samples[s_sample_count];
    sample->stage = stage;
    sample->free_heap = (uint32_t)esp_get_free_heap_size();
    sample->min_free_heap = (uint32_t)esp_get_minimum_free_heap_size();
    sample->ble_connected = coex_probe_ble_connected();
    sample->tx_sent = s_tx_sent;
    sample->tx_failed = s_tx_failed;
    sample->rx_received = s_rx_received;
    s_sample_count++;

    ESP_LOGI(TAG, "sample stage=%s free_heap=%u min_free_heap=%u ble=%d tx_ok=%u tx_fail=%u rx=%u",
             coex_stage_name(stage),
             (unsigned)sample->free_heap,
             (unsigned)sample->min_free_heap,
             sample->ble_connected ? 1 : 0,
             (unsigned)sample->tx_sent,
             (unsigned)sample->tx_failed,
             (unsigned)sample->rx_received);
}

static void on_now_send(const esp_now_send_info_t *info, esp_now_send_status_t status)
{
    (void)info;
    if (status == ESP_NOW_SEND_SUCCESS) {
        s_tx_sent++;
    } else {
        s_tx_failed++;
    }
}

static void on_now_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    (void)data;
    if (len > 0) {
        s_rx_received++;
    }
}

static void traffic_task(void *arg)
{
    (void)arg;
    uint8_t payload[COEX_PAYLOAD_LEN];
    memset(payload, 0xC0, sizeof(payload));
    uint32_t seq = 0;
    for (;;) {
        snprintf((char *)payload, sizeof(payload), "coex-probe seq=%u", (unsigned)seq++);
        const esp_err_t err = esp_now_send(COEX_PEER_ADDR, payload, sizeof(payload));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "esp_now_send failed: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(COEX_TRAFFIC_PERIOD_MS));
    }
}

bool coex_probe_ble_connected(void)
{
    if (s_link_state_provider == NULL) {
        return false;
    }
    return s_link_state_provider();
}

/*
 * Wi-Fi 初始化走最小路径：ESP-NOW 不需要 IP 栈，因此先不建 netif，
 * 只有在最小路径失败时才补上 lwIP/netif/event loop。这样测到的就是
 * 「ESP-NOW 真正需要的开销」，而不是顺带测了一整个 TCP/IP 栈。
 */
static esp_err_t wifi_init_minimal(void)
{
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_start();
    if (err != ESP_OK) {
        return err;
    }
    /* ESP-NOW 需要固定信道：STA 未关联 AP 时不锁信道，发包会直接失败。 */
    err = esp_wifi_set_channel(COEX_WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_set_channel failed: %s", esp_err_to_name(err));
    }
    return ESP_OK;
}

static esp_err_t wifi_init_with_netif(void)
{
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK && err != ESP_ERR_NVS_NO_FREE_PAGES) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event loop failed: %s", esp_err_to_name(err));
        return err;
    }
    return wifi_init_minimal();
}

/*
 * 探针任务绝不能返回：FreeRTOS 在任务退出时走 prvTaskExitError 的
 * configASSERT 分支，直接 abort，板子会重启。板子一重启，主机侧的 GATT
 * 服务发现会被取消（Windows 报 CancelledError），测量结果和连接状态
 * 一起作废。失败时改成停在原地并打一条机器可读的结果行。
 */
static void probe_park(void)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void probe_fail(const char *stage, esp_err_t err)
{
    const uint32_t free_heap = (uint32_t)esp_get_free_heap_size();
    ESP_LOGE(TAG, "probe failed stage=%s reason=%s free_heap=%u min_free_heap=%u",
             stage, esp_err_to_name(err), (unsigned)free_heap,
             (unsigned)esp_get_minimum_free_heap_size());
    /* 机器可读的一行：主机工具据此判定「这套配置根本装不下」。 */
    ESP_LOGE(TAG, "probe_result=unmeasurable stage=%s reason=%s free_heap=%u",
             stage, esp_err_to_name(err), (unsigned)free_heap);
    probe_park();
}

static void probe_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "probe start free_heap=%u min_free_heap=%u",
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size());

#ifndef PASSPORT_NO_BLE
    /* 等 BLE 连接建立，这样基线与实验态共用同一条连接。 */
    const uint32_t wait_deadline = esp_timer_get_time() / 1000 + COEX_WAIT_BLE_MS;
    while (!coex_probe_ble_connected()) {
        if (esp_timer_get_time() / 1000 >= wait_deadline) {
            ESP_LOGW(TAG, "no BLE connection after %u ms; continuing without it",
                     (unsigned)COEX_WAIT_BLE_MS);
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
#else
    /* 「牌局期间关闭 BLE」变体：NimBLE 根本没启动，基线直接采。 */
    ESP_LOGW(TAG, "PASSPORT_NO_BLE build: NimBLE is not started; baseline is BLE-free");
#endif

    /* 阶段 1：基线 —— NimBLE 已连上，Wi-Fi 未初始化。 */
    vTaskDelay(pdMS_TO_TICKS(COEX_STAGE_SETTLE_MS));
    record_sample(COEX_STAGE_BLE_ONLY);

    /* 阶段 2：Wi-Fi 协议栈已起。 */
    esp_err_t err = wifi_init_minimal();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "minimal Wi-Fi path failed (%s); retrying with netif/event loop",
                 esp_err_to_name(err));
        err = wifi_init_with_netif();
        if (err != ESP_OK) {
            probe_fail("wifi_up", err);
        }
    }
    vTaskDelay(pdMS_TO_TICKS(COEX_STAGE_SETTLE_MS));
    record_sample(COEX_STAGE_WIFI_UP);

    /* 阶段 3：ESP-NOW 本身。 */
    err = esp_now_init();
    if (err != ESP_OK) {
        probe_fail("now_up", err);
    }
    err = esp_now_register_recv_cb(on_now_recv);
    if (err != ESP_OK) {
        probe_fail("now_up", err);
    }
    err = esp_now_register_send_cb(on_now_send);
    if (err != ESP_OK) {
        probe_fail("now_up", err);
    }

    esp_now_peer_info_t peer;
    memset(&peer, 0, sizeof(peer));
    memcpy(peer.peer_addr, COEX_PEER_ADDR, sizeof(COEX_PEER_ADDR));
    peer.channel = COEX_WIFI_CHANNEL;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    err = esp_now_add_peer(&peer);
    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) {
        probe_fail("now_up", err);
    }

    vTaskDelay(pdMS_TO_TICKS(COEX_STAGE_SETTLE_MS));
    record_sample(COEX_STAGE_NOW_UP);

    /* 阶段 4：稳态发包，期间周期采样。 */
    if (xTaskCreate(traffic_task, "coex_traffic", 3072, NULL, 4, NULL) != pdPASS) {
        probe_fail("traffic", ESP_ERR_NO_MEM);
    }
    uint32_t elapsed = 0;
    while (elapsed < COEX_TRAFFIC_MS) {
        vTaskDelay(pdMS_TO_TICKS(COEX_TRAFFIC_SAMPLE_MS));
        elapsed += COEX_TRAFFIC_SAMPLE_MS;
        ESP_LOGI(TAG, "traffic t=%u/%u ms free_heap=%u min_free_heap=%u ble=%d tx_ok=%u tx_fail=%u",
                 (unsigned)elapsed,
                 (unsigned)COEX_TRAFFIC_MS,
                 (unsigned)esp_get_free_heap_size(),
                 (unsigned)esp_get_minimum_free_heap_size(),
                 coex_probe_ble_connected() ? 1 : 0,
                 (unsigned)s_tx_sent,
                 (unsigned)s_tx_failed);
    }
    record_sample(COEX_STAGE_TRAFFIC);

    coex_verdict_t verdict = COEX_VERDICT_UNMEASURED;
    (void)coex_probe_verdict(s_samples, s_sample_count, &verdict);
    ESP_LOGI(TAG, "verdict=%s wifi_delta=%u now_delta=%u total_delta=%u",
             coex_verdict_name(verdict),
             (unsigned)coex_probe_heap_delta(s_samples, s_sample_count,
                                             COEX_STAGE_BLE_ONLY, COEX_STAGE_WIFI_UP),
             (unsigned)coex_probe_heap_delta(s_samples, s_sample_count,
                                             COEX_STAGE_WIFI_UP, COEX_STAGE_NOW_UP),
             (unsigned)coex_probe_heap_delta(s_samples, s_sample_count,
                                             COEX_STAGE_BLE_ONLY, COEX_STAGE_TRAFFIC));
    ESP_LOGI(TAG, "probe_result=measured verdict=%s", coex_verdict_name(verdict));

    /* 测量结束，任务不退出。 */
    probe_park();
}

void coex_probe_set_link_state_provider(coex_link_state_fn provider)
{
    s_link_state_provider = provider;
}

esp_err_t coex_probe_start(void)
{
    if (s_sample_count > 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(probe_task, "coex_probe", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "probe task create failed");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

#else /* PASSPORT_COEX_PROBE */

/*
 * 未启用测量时的空实现。产品构建不会引用这些符号，因此不会进入镜像。
 */

void coex_probe_set_link_state_provider(coex_link_state_fn provider)
{
    (void)provider;
}

bool coex_probe_ble_connected(void)
{
    return false;
}

esp_err_t coex_probe_start(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

#endif /* PASSPORT_COEX_PROBE */
