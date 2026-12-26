/*
 * board-link-v1 板间链路（穿戴终端 ↔ 高资源实验板）
 *
 * 纯 C，不依赖 ESP-IDF / LVGL / Arduino，可在主机上确定性测试。
 *
 * 定位（issue #12 已拍板）：高资源实验板作本地 hub，穿戴终端作为 Wi-Fi station
 * 加入实验板的局域网，两端在局域网上交换 UDP 数据报。本文件只负责
 * 「传输无关」的链路层：发现保活、序号去重、会话 epoch、视图版本与重发。
 * UDP 套接字与 Wi-Fi STA 由平台层提供，平台层只需要做两件事：
 *   1. 把收到的字节喂给 bl_link_handle_frame() / bl_hub_handle_frame()
 *   2. 把 send 回调里的 (地址, 字节) 发出去
 *
 * 帧格式复用 device-link-v1：一条 UTF-8 JSON 对象 + '\n'，单帧上限 1024 字节，
 * 半帧 2000 ms 超时。本文件用 components/device_link 的分帧器与 JSON 读取助手，
 * 不另起第二套编解码。
 *
 * 可靠性机制借鉴 limited-rps 的 kj_hubc.c / kj_net.c（发现保活、断线重连、
 * 单调序号去重、视图按版本重发直到确认），但**不搬 kj_hub 的权威状态机**：
 * 权威留在 106，本链路只让两端对「自己看到的视图」达成一致。
 */

#ifndef BOARD_LINK_H
#define BOARD_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_link_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BL_PROTO_VERSION 1

/* 帧上限与 device-link-v1 一致：同一套分帧器与向量门禁 */
#define BL_FRAME_MAX_BYTES DL_FRAME_MAX_BYTES

/*
 * 时序参数。数值取自 limited-rps 的 kj_hubc（DISCOVER 1 s、保活 5 s、
 * 失联 12 s），以便把那条链路的经验直接搬过来。
 */
#define BL_DISCOVER_MS      1000u  /* 找不到网关时的发现广播间隔 */
#define BL_KEEPALIVE_MS     5000u  /* 已绑定后的保活间隔 */
#define BL_LOST_MS         12000u  /* 多久没收到对端任何帧算失联 */
#define BL_HELLO_TIMEOUT_MS 6000u  /* 发出 hello 后多久没有 hello_ack */
#define BL_VIEW_RETRY_MS     300u  /* 视图未被确认时的重发间隔 */
#define BL_VIEW_RETRY_MAX      8u  /* 重发多少次后放弃并标记降级 */

/* 显示载荷上限，与 device-link-v1 的 result_show 一致 */
#define BL_HEADLINE_MAX_CHARS 24
#define BL_LINE_MAX_CHARS     20
#define BL_MAX_LINES          3
#define BL_TTL_MIN_S          30
#define BL_TTL_MAX_S         600

#define BL_SHORT_ID_CAP 33
#define BL_FW_CAP      48
#define BL_HUB_MAX_PEERS 8
#define BL_PEER_SLOT_NONE 0xFFu

/* 广播地址：平台层把它解释成「同网段广播」 */
#define BL_ADDR_BROADCAST 0xFFFFFFFFu

/* ------------------------------------------------------------------- 角色 */

typedef enum {
    BL_ROLE_WEARABLE = 0, /* 穿戴终端：加入实验板的 Wi-Fi，消费视图 */
    BL_ROLE_GATEWAY  = 1, /* 高资源实验板：本地 hub，聚合多张牌并对接 106 */
} bl_role_t;

typedef enum {
    BL_STATE_IDLE = 0,    /* 传输未就绪 */
    BL_STATE_SEARCHING,   /* 穿戴端正在找网关 */
    BL_STATE_HANDSHAKE,   /* 已收到 offer，已发出 hello，等待 hello_ack */
    BL_STATE_BOUND,       /* 链路可用 */
    BL_STATE_FAULT,       /* 连续错误，停止使用 */
} bl_state_t;

/* ------------------------------------------------------------- 视图载荷 */

typedef struct {
    char headline[BL_HEADLINE_MAX_CHARS * 4 + 1];
    char lines[BL_MAX_LINES][BL_LINE_MAX_CHARS * 4 + 1];
    uint8_t line_count;
    char status[16];
    uint32_t ttl_s;
} bl_view_content_t;

typedef struct {
    bool valid;
    uint32_t ver;
    bl_view_content_t content;
    uint32_t expires_at_ms;
    bool degraded; /* true：这不是当下的动态结果，界面必须显式标记 */
} bl_view_t;

/* ----------------------------------------------------------------- 传输 */

typedef void (*bl_send_fn)(void *user, uint32_t peer_addr, const char *frame,
                           size_t len);

/* --------------------------------------------------------------- 单条链路 */

typedef struct {
    bl_role_t role;
    bl_state_t state;

    uint32_t epoch;     /* 本端 epoch，必须跨重启单调递增 */
    uint32_t peer_addr; /* 对端传输地址 */

    uint16_t tx_seq;    /* 本端发送序号 */
    uint16_t rx_seq;    /* 已应用的对端序号 */
    bool rx_seq_valid;
    uint32_t peer_epoch; /* 对端 epoch，用于判断会话是否切换 */
    bool peer_epoch_valid;

    uint32_t tx_view_ver; /* 网关端：当前视图版本 */
    uint32_t rx_view_ver; /* 穿戴端：已应用视图版本 */
    bool view_pending;     /* 网关端：视图还没被确认 */
    bool view_acked;
    bool view_failed;      /* 网关端：重发到上限仍未确认 */
    uint32_t view_retries;

    uint32_t next_discover_ms;
    uint32_t next_hello_ms;
    uint32_t next_keepalive_ms;
    uint32_t next_view_ms;
    uint32_t hello_at_ms;
    uint32_t last_rx_ms;

    uint32_t hub_id;
    char peer_short_id[BL_SHORT_ID_CAP];
    char short_id[BL_SHORT_ID_CAP];
    char fw[BL_FW_CAP];

    bl_view_t view; /* 网关端：当前发布的视图；穿戴端：已应用的视图 */

    char view_frame[BL_FRAME_MAX_BYTES]; /* 网关端：待重发的视图帧，逐字节相同 */
    size_t view_frame_len;

    bl_send_fn send;
    void *send_user;

    /* 统计计数：主机仿真据此断言「重复无害」「版本不倒退」 */
    uint32_t tx_frames;
    uint32_t rx_frames;
    uint32_t dup_dropped;
    uint32_t stale_dropped;
    uint32_t view_regressions;
    uint32_t errors;
} bl_link_t;

/*
 * 初始化一条链路。
 *
 * epoch 必须跨重启单调递增（平台层在 NVS 里持久化后加一）。本层只用它判断
 * 「对端是不是换了一次会话」：对端 epoch 变大说明它重启过，序号与视图版本的
 * 基线随之重置；变小则说明是旧会话迟到的帧，直接丢弃。
 */
void bl_link_init(bl_link_t *link, bl_role_t role, uint32_t epoch,
                  const char *short_id, const char *fw, uint32_t peer_addr,
                  bl_send_fn send, void *user);

/* 传输就绪（穿戴端：已关联实验板的 Wi-Fi；网关端：局域网上可用） */
void bl_link_on_transport_up(bl_link_t *link, uint32_t now_ms);

/* 传输断开 */
void bl_link_on_transport_down(bl_link_t *link);

/* 收到一帧（不含结尾换行） */
void bl_link_handle_frame(bl_link_t *link, const char *frame, size_t len,
                          uint32_t now_ms);

/* 周期调用：产生发现、保活与视图重发 */
void bl_link_tick(bl_link_t *link, uint32_t now_ms);

/*
 * 网关端发布一个新视图（版本自增）。失败返回 false（载荷越界或帧装不下）。
 */
bool bl_link_publish_view(bl_link_t *link, const bl_view_content_t *content,
                          uint32_t now_ms);

/*
 * 读取当前视图。out->degraded 表示这份内容不是当下的动态结果：
 * 链路未处于 BOUND、或视图已过 TTL、或网关重发到上限仍未被确认。
 */
bool bl_link_view(const bl_link_t *link, uint32_t now_ms, bl_view_t *out);

/* 网关端：视图是否已经被穿戴端确认 */
bool bl_link_view_acked(const bl_link_t *link);

const char *bl_state_name(bl_state_t state);
const char *bl_role_name(bl_role_t role);

/* ------------------------------------------------------------- 网关容器 */

/*
 * 网关侧的本地 hub：一台实验板同时服务多张牌。
 * 每张牌一条 bl_link_t，按 short_id 归并；视图一次发布扇出给全部在线牌。
 */
typedef struct {
    bl_link_t links[BL_HUB_MAX_PEERS];
    uint8_t count;
    uint32_t hub_id;
    uint32_t epoch;
    char fw[BL_FW_CAP];
    bl_send_fn send;
    void *send_user;
} bl_hub_t;

void bl_hub_init(bl_hub_t *hub, uint32_t hub_id, uint32_t epoch, const char *fw,
                 bl_send_fn send, void *user);

/* 收到一个数据报：按帧里的 peer 字段归并到对应的牌 */
void bl_hub_handle_frame(bl_hub_t *hub, uint32_t from_addr, const char *frame,
                         size_t len, uint32_t now_ms);

void bl_hub_tick(bl_hub_t *hub, uint32_t now_ms);

/* 发布视图给全部在线的牌 */
bool bl_hub_publish_view(bl_hub_t *hub, const bl_view_content_t *content,
                         uint32_t now_ms);

uint8_t bl_hub_peer_count(const bl_hub_t *hub);
const bl_link_t *bl_hub_peer(const bl_hub_t *hub, uint8_t slot);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_LINK_H */
