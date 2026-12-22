#include "device_link_frame.h"

#include <string.h>

void dl_framer_init(dl_framer_t *framer, uint32_t now_ms)
{
    if (framer == NULL) {
        return;
    }
    framer->len = 0;
    framer->last_ms = now_ms;
}

void dl_framer_reset(dl_framer_t *framer)
{
    if (framer == NULL) {
        return;
    }
    framer->len = 0;
}

dl_push_result_t dl_framer_push(dl_framer_t *framer,
                               const uint8_t *bytes,
                               size_t len,
                               uint32_t now_ms,
                               dl_frame_sink_t sink,
                               void *user)
{
    dl_push_result_t result = {0, false};

    if (framer == NULL || (bytes == NULL && len > 0)) {
        return result;
    }

    framer->last_ms = now_ms;

    for (size_t i = 0; i < len; i++) {
        const uint8_t byte = bytes[i];

        if (byte == DL_FRAME_TERMINATOR) {
            if (framer->len > 0) {
                if (sink != NULL) {
                    sink(framer->data, framer->len, user);
                }
                result.frames++;
            }
            framer->len = 0;
            continue;
        }

        framer->data[framer->len] = byte;
        framer->len++;

        /*
         * 缓冲达到上限仍未见终止符：本帧已不可能合法，丢弃整段并停止处理
         * 本批剩余字节，与手机侧 FrameCodec 的 "break" 语义保持一致。
         */
        if (framer->len >= DL_FRAME_MAX_BYTES) {
            framer->len = 0;
            result.too_large = true;
            break;
        }
    }

    return result;
}

bool dl_framer_expire(dl_framer_t *framer, uint32_t now_ms)
{
    if (framer == NULL || framer->len == 0) {
        return false;
    }

    if ((uint32_t)(now_ms - framer->last_ms) < DL_PARTIAL_TIMEOUT_MS) {
        return false;
    }

    framer->len = 0;
    return true;
}

size_t dl_framer_pending(const dl_framer_t *framer)
{
    if (framer == NULL) {
        return 0;
    }
    return framer->len;
}
