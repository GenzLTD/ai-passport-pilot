/*
 * device-link-v1 §3/§4 设备侧状态机（纯 C，不依赖 NimBLE / FreeRTOS）
 *
 * 与手机侧 ImartOS/entry/src/main/ets/device-link/DeviceLinkSession.ets 互为镜像：
 *   手机：IDLE → CONNECTED（发 hello）→ BOUND（收 hello_ack）→ SHOWING（收 result_ack）
 *   设备：IDLE → CONNECTED（等 hello）→ BOUND（发 hello_ack）→ SHOWING（发 result_ack）
 *
 * 时间由调用方传入，发送通过回调交给传输层，因此可在主机上确定性测试。
 */

#ifndef DEVICE_LINK_SESSION_H
#define DEVICE_LINK_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_PROTO_VERSION 1
#define DL_MAX_FAULTS 3
#define DL_MIN_MTU 64
#define DL_HELLO_TIMEOUT_MS 10000u
#define DL_PING_INTERVAL_MS 10000u
#define DL_PING_MISS_LIMIT 3u

#define DL_HEADLINE_MAX_CHARS 24
#define DL_LINE_MAX_CHARS 20
#define DL_MAX_LINES 3
#define DL_TTL_MIN_S 30
#define DL_TTL_MAX_S 600

#define DL_SHORT_ID_CAP 33
#define DL_FW_CAP 48
#define DL_ENTRY_URL_CAP 192

typedef enum {
    DL_STATE_IDLE = 0,
    DL_STATE_CONNECTED,
    DL_STATE_BOUND,
    DL_STATE_SHOWING,
    DL_STATE_FAULT
} dl_state_t;

typedef enum {
    DL_ERR_NONE = 0,
    DL_ERR_PROTO_UNSUPPORTED,
    DL_ERR_MTU_TOO_SMALL,
    DL_ERR_FRAME_TOO_LARGE,
    DL_ERR_NOT_READY,
    DL_ERR_UNKNOWN_TYPE,
    DL_ERR_BAD_JSON,
    DL_ERR_BUSY
} dl_err_t;

/* 设备自身身份，由各固件在启动时填好后传给会话 */
typedef struct {
    char short_id[DL_SHORT_ID_CAP];
    char fw[DL_FW_CAP];
    char entry_url[DL_ENTRY_URL_CAP];
    uint16_t screen_w;
    uint16_t screen_h;
    uint8_t keys;
    bool psram;
} dl_peer_config_t;

/* 当前要显示的内容（由 result_show 填充） */
typedef struct {
    bool valid;
    char headline[DL_HEADLINE_MAX_CHARS * 4 + 1];
    char lines[DL_MAX_LINES][DL_LINE_MAX_CHARS * 4 + 1];
    uint8_t line_count;
    char status[16];
    uint32_t ttl_s;
    uint32_t expires_at_ms;
} dl_display_t;

typedef void (*dl_send_fn)(const char *frame, size_t len, void *user);

typedef struct {
    dl_state_t state;
    dl_err_t last_error;
    dl_peer_config_t cfg;
    dl_display_t display;
    dl_send_fn send;
    void *send_user;
    uint32_t faults;
    uint32_t hello_at_ms;
    uint32_t last_ping_ms;
    uint32_t ping_missed;
    bool mtu_warned;
    uint16_t seq;
} dl_session_t;

void dl_session_init(dl_session_t *session,
                     const dl_peer_config_t *cfg,
                     dl_send_fn send,
                     void *send_user);

/* GATT 连接建立后调用：进入 CONNECTED，开始等 hello */
void dl_session_on_connected(dl_session_t *session, uint32_t now_ms);

/* GATT 断开后调用：回到 IDLE */
void dl_session_on_disconnected(dl_session_t *session);

/* 分帧器切出的一帧（不含 '\n'） */
void dl_session_handle_frame(dl_session_t *session,
                             const char *frame,
                             size_t len,
                             uint32_t now_ms);

/* 分帧器上报的协议错误（帧超长）：回 FRAME_TOO_LARGE */
void dl_session_handle_codec_error(dl_session_t *session, uint32_t now_ms);

/* MTU 协商结果；低于 64 时回 MTU_TOO_SMALL（每次连接只回一次） */
void dl_session_note_mtu(dl_session_t *session, uint16_t mtu, uint32_t now_ms);

/* 周期调用：hello 超时、保活、显示 TTL */
void dl_session_tick(dl_session_t *session, uint32_t now_ms);

/* 手机侧发起断开时置位，调用方负责真正断链 */
bool dl_session_wants_disconnect(const dl_session_t *session);
void dl_session_clear_disconnect(dl_session_t *session);

/* 供 UI 与测试读取当前显示内容；已过期则返回 false */
bool dl_session_display_valid(const dl_session_t *session, uint32_t now_ms);

/* 复制当前显示内容；已过期或 out 为空返回 false */
bool dl_session_display_copy(const dl_session_t *session, uint32_t now_ms,
                             dl_display_t *out);

const char *dl_session_state_name(dl_state_t state);
const char *dl_session_err_name(dl_err_t error);

#ifdef __cplusplus
}
#endif

#endif /* DEVICE_LINK_SESSION_H */
