/*
 * coex_probe 平台入口。测量动作由 coex_probe_start() 驱动。
 */

#ifndef COEX_PROBE_PLATFORM_H
#define COEX_PROBE_PLATFORM_H

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * BLE 链路状态提供者。探针用它把每次堆采样与链路状态对齐：基线与实验态
 * 共用同一条 BLE 连接，差值才只反映 Wi-Fi + ESP-NOW 的净增量。
 */
typedef bool (*coex_link_state_fn)(void);

/*
 * 注册 BLE 链路状态提供者。必须在 coex_probe_start() 之前调用。
 */
void coex_probe_set_link_state_provider(coex_link_state_fn provider);

/*
 * 当前是否有 BLE 连接。无 provider 时恒为 false。
 */
bool coex_probe_ble_connected(void);

/*
 * 启动共存测量：依次推进 BLE_ONLY / WIFI_UP / NOW_UP / TRAFFIC 四个阶段并采样。
 * 采样结果与判定结论打在串口日志里。
 *
 * 返回 ESP_OK 表示测量任务已启动；测量在后台任务里跑完。
 */
esp_err_t coex_probe_start(void);

#ifdef __cplusplus
}
#endif

#endif /* COEX_PROBE_PLATFORM_H */
