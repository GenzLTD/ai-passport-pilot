/*
 * coex_probe — ESP-NOW 与 NimBLE 在同一颗 ESP32-C3 上的共存预算探针。
 *
 * 目的：牌局决定（issue #23 第 4 点）要求「实施前先实测 ESP-NOW（WiFi）与
 * NimBLE 内存/共存预算」，因为 C3 没有 PSRAM，Wi-Fi 协议栈的常驻开销会直接
 * 吃掉牌机唯一的堆。本组件把该预算拆成四个可观测阶段：
 *
 *   1. BLE_ONLY   仅 NimBLE 在跑（现状基线）
 *   2. WIFI_UP    Wi-Fi 协议栈已初始化但 ESP-NOW 未启用
 *   3. NOW_UP     ESP-NOW 已初始化并注册收发回调
 *   4. TRAFFIC    稳态发包中（模拟牌局 beacon）
 *
 * 每个阶段记录空闲堆、最小空闲堆与 BLE 链路状态；相邻阶段的差值就是该
 * 阶段的增量开销。判定逻辑（是否还够用、能否同时承载）不依赖 ESP-IDF，
 * 可以在主机上确定性测试。
 *
 * 本组件只做测量，不做产品行为：它不改变牌机的广播策略、不改变链路层
 * 语义，也不在牌局期间自动关 BLE。
 */

#ifndef COEX_PROBE_H
#define COEX_PROBE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 探测阶段。顺序即执行顺序，数值只用于持久化兼容，不要重排。 */
typedef enum {
    COEX_STAGE_BLE_ONLY = 0, /* 基线：只有 NimBLE */
    COEX_STAGE_WIFI_UP = 1,  /* Wi-Fi 栈已起，ESP-NOW 未初始化 */
    COEX_STAGE_NOW_UP = 2,   /* ESP-NOW 已初始化 */
    COEX_STAGE_TRAFFIC = 3,  /* 稳态发包中 */
    COEX_STAGE_COUNT = 4,
} coex_stage_t;

/* 一次阶段采样的结果。 */
typedef struct {
    coex_stage_t stage;
    uint32_t free_heap;      /* 该阶段空闲堆字节数 */
    uint32_t min_free_heap;  /* 进程启动至今的最小空闲堆 */
    bool ble_connected;      /* 该阶段是否有 BLE 连接 */
    uint32_t tx_sent;        /* 累计 ESP-NOW 发包成功数 */
    uint32_t tx_failed;      /* 累计 ESP-NOW 发包失败数 */
    uint32_t rx_received;    /* 累计收到的 ESP-NOW 包数 */
} coex_sample_t;

/*
 * 预算判定阈值。
 *
 * COEX_HEAP_HEADROOM_BYTES 是绝对下限：剩下少于这个数，LVGL 一次文本换行
 * 就可能让 malloc 失败并触发 LVGL 断言（这块堆在 C3 上没有 PSRAM 兜底）。
 *
 * COEX_HEAP_CONSUMED_PERCENT_TIGHT 是相对下限：即使还剩够用的绝对字节数，
 * 如果 Wi-Fi + ESP-NOW 吃掉了基线空闲堆的大部分，余量也已经薄到不适合
 * 常态化运行。
 */
#define COEX_HEAP_HEADROOM_BYTES 8192u
#define COEX_HEAP_CONSUMED_PERCENT_TIGHT 60u

/* 判定结论。 */
typedef enum {
    COEX_VERDICT_UNMEASURED = 0, /* 采样不足，不能下结论 */
    COEX_VERDICT_FITS = 1,       /* 两者并存仍有安全余量 */
    COEX_VERDICT_TIGHT = 2,      /* 能并存但余量不足，不建议常态化 */
    COEX_VERDICT_DOES_NOT_FIT = 3, /* 两者并存不够用 */
} coex_verdict_t;

/*
 * 根据阶段采样判定共存是否可行。
 *
 * 规则：
 *   - 必须至少拿到 COEX_STAGE_BLE_ONLY 与 COEX_STAGE_TRAFFIC 两个采样，
 *     否则结论是 UNMEASURED（不允许用半截数据下结论）。
 *   - TRAFFIC 阶段的空闲堆低于 COEX_HEAP_HEADROOM_BYTES → DOES_NOT_FIT
 *     （绝对余量不够，LVGL 重绘没有安全垫）。
 *   - Wi-Fi + ESP-NOW 吃掉的空闲堆超过基线的 60% → TIGHT
 *     （还能跑，但余量已经薄，不适合常态化）。
 *   - 否则 → FITS。
 *   - 发包失败率超过 20% 时降一档：即使堆够，发包一直在失败也不能算可用。
 *
 * out_verdict 可为 NULL。
 */
coex_verdict_t coex_probe_verdict(const coex_sample_t *samples,
                                   size_t sample_count,
                                   coex_verdict_t *out_verdict);

/* 阶段名，供日志与测试使用。 */
const char *coex_stage_name(coex_stage_t stage);

/* 判定结论名，供日志与测试使用。 */
const char *coex_verdict_name(coex_verdict_t verdict);

/*
 * 计算两个阶段的堆增量（后 - 前）。stage 顺序必须递增，否则返回 0 并视为
 * 不可比较：增量只有在同一进程内、阶段严格递增时才有意义。
 */
uint32_t coex_probe_heap_delta(const coex_sample_t *samples,
                                size_t sample_count,
                                coex_stage_t from,
                                coex_stage_t to);

#ifdef __cplusplus
}
#endif

#endif /* COEX_PROBE_H */
