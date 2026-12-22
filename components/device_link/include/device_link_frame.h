/*
 * device-link-v1 §2.2 分帧器（纯 C，不依赖 ESP-IDF / Arduino / NimBLE）
 *
 * 契约来源：ImartOS/docs/device-link-v1.md（v1.1）
 * 与手机侧 ImartOS/entry/src/main/ets/device-link/FrameCodec.ets 逐条对齐：
 *   1. 帧 = 一个 UTF-8 JSON 对象 + '\n'（0x0A）
 *   2. 单帧上限 1024 字节（含换行），即负载最多 1023 字节
 *   3. 累积缓冲，遇 0x0A 切帧；缓冲达上限仍无终止符 → 丢弃整段 + 报 FRAME_TOO_LARGE
 *   4. 半帧 2000ms 无新增字节 → 丢弃
 *   5. 帧内不得出现裸 '\n'
 *
 * 时间由调用方传入，不调用任何时钟，因此可在主机上以确定性方式测试。
 */

#ifndef DEVICE_LINK_FRAME_H
#define DEVICE_LINK_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_FRAME_MAX_BYTES 1024u
#define DL_FRAME_TERMINATOR 0x0Au
#define DL_PARTIAL_TIMEOUT_MS 2000u

typedef struct {
    uint8_t data[DL_FRAME_MAX_BYTES];
    size_t len;
    uint32_t last_ms;
} dl_framer_t;

typedef struct {
    size_t frames;
    bool too_large;
} dl_push_result_t;

/*
 * 每切出一帧调用一次。frame 指向分帧器内部缓冲，仅在回调期间有效，
 * 且 len 恒大于 0（空行不产生帧）。
 */
typedef void (*dl_frame_sink_t)(const uint8_t *frame, size_t len, void *user);

void dl_framer_init(dl_framer_t *framer, uint32_t now_ms);
void dl_framer_reset(dl_framer_t *framer);

dl_push_result_t dl_framer_push(dl_framer_t *framer,
                               const uint8_t *bytes,
                               size_t len,
                               uint32_t now_ms,
                               dl_frame_sink_t sink,
                               void *user);

/* 返回 true 表示本次调用丢弃了一段半帧 */
bool dl_framer_expire(dl_framer_t *framer, uint32_t now_ms);

size_t dl_framer_pending(const dl_framer_t *framer);

#ifdef __cplusplus
}
#endif

#endif /* DEVICE_LINK_FRAME_H */
