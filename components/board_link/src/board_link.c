/*
 * board-link-v1 板间链路实现。
 *
 * 见 board_link.h 的定位说明：这里只做传输无关的链路层，Wi-Fi STA 与 UDP 套接字
 * 由平台层提供。帧格式复用 device-link-v1，JSON 读取复用 device_link_json，
 * 分帧由平台层用 device_link 的分帧器完成。
 */

#include "board_link.h"

#include <stdio.h>
#include <string.h>

#include "device_link_json.h"

/* 序号比较（16 位回绕）：a 比 b 新返回 > 0 */
static int bl_seq_diff(uint16_t a, uint16_t b)
{
    return (int16_t)(uint16_t)(a - b);
}

/* epoch 比较（32 位回绕）：a 比 b 新返回 > 0 */
static int bl_epoch_diff(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b);
}

/* 截止时间判断（毫秒时钟回绕安全） */
static bool deadline_reached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

/*
 * 把字符串写进 JSON 字符串字面量：转义引号与反斜杠，控制字符换成空格。
 * 控制字符不穿过链路，避免接收端的行解析被破坏。
 */
static bool json_escape(const char *in, char *out, size_t cap)
{
    if (in == NULL || out == NULL || cap == 0) {
        return false;
    }
    size_t written = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p != 0; p++) {
        char c = (char)*p;
        if ((unsigned char)c < 0x20) {
            c = ' ';
        }
        if (c == '"' || c == '\\') {
            if (written + 2 >= cap) {
                return false;
            }
            out[written++] = '\\';
            out[written++] = c;
        } else {
            if (written + 1 >= cap) {
                return false;
            }
            out[written++] = c;
        }
    }
    out[written] = '\0';
    return true;
}

/* short_id 是路由键，只允许字母数字与下划线连字符 */
static void sanitize_id(char *out, size_t cap, const char *in)
{
    if (out == NULL || cap == 0) {
        return;
    }
    size_t w = 0;
    for (const char *p = in; p != NULL && *p != 0 && w + 1 < cap; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';
        out[w++] = ok ? c : '_';
    }
    out[w] = '\0';
}

/*
 * 拼一帧。d_body 里放 seq / epoch 之外的字段，可以为空。
 * 返回 true 表示帧已完整写入 out。
 */
static bool build_frame(char *out, size_t cap, const char *type, uint16_t seq,
                        uint32_t epoch, const char *d_body)
{
    const bool has_body = (d_body != NULL && d_body[0] != '\0');
    const int written = snprintf(
        out, cap,
        "{\"v\":%d,\"t\":\"%s\",\"m\":\"%08x\",\"d\":{\"seq\":%u,\"epoch\":%lu%s%s}}",
        BL_PROTO_VERSION, type, (unsigned)seq, (unsigned)seq,
        (unsigned long)epoch, has_body ? "," : "", has_body ? d_body : "");
    return written > 0 && (size_t)written < cap;
}

static void link_emit(bl_link_t *link, const char *type, const char *d_body)
{
    if (link == NULL || link->send == NULL) {
        return;
    }
    const uint16_t seq = (uint16_t)(link->tx_seq + 1);
    char frame[BL_FRAME_MAX_BYTES];
    if (!build_frame(frame, sizeof(frame), type, seq, link->epoch, d_body)) {
        link->errors++;
        return;
    }
    link->tx_seq = seq;
    link->tx_frames++;
    link->send(link->send_user, link->peer_addr, frame, strlen(frame));
}

/* 穿戴端发出的每一帧都带上 peer，网关据此把数据报归并到对应的牌 */
static void wearable_emit(bl_link_t *link, const char *type, const char *extra)
{
    char body[BL_FRAME_MAX_BYTES];
    const bool has_extra = (extra != NULL && extra[0] != '\0');
    const int written = snprintf(
        body, sizeof(body), "\"peer\":\"%s\"%s%s", link->short_id,
        has_extra ? "," : "", has_extra ? extra : "");
    if (written <= 0 || (size_t)written >= sizeof(body)) {
        link->errors++;
        return;
    }
    link_emit(link, type, body);
}

/* ------------------------------------------------------------------ 初始化 */

static void republish_view(bl_link_t *link, uint32_t now_ms);

void bl_link_init(bl_link_t *link, bl_role_t role, uint32_t epoch,
                  const char *short_id, const char *fw, uint32_t peer_addr,
                  bl_send_fn send, void *user)
{
    if (link == NULL) {
        return;
    }
    memset(link, 0, sizeof(*link));
    link->role = role;
    link->state = BL_STATE_IDLE;
    link->epoch = epoch;
    link->peer_addr = peer_addr;
    link->send = send;
    link->send_user = user;
    sanitize_id(link->short_id, sizeof(link->short_id), short_id);
    sanitize_id(link->peer_short_id, sizeof(link->peer_short_id), short_id);
    if (fw != NULL) {
        sanitize_id(link->fw, sizeof(link->fw), fw);
    }
}

void bl_link_on_transport_up(bl_link_t *link, uint32_t now_ms)
{
    if (link == NULL) {
        return;
    }
    link->state = (link->role == BL_ROLE_WEARABLE) ? BL_STATE_SEARCHING
                                                   : BL_STATE_IDLE;
    link->last_rx_ms = now_ms;
    link->next_discover_ms = now_ms;
    link->next_keepalive_ms = now_ms + BL_KEEPALIVE_MS;
    link->view.valid = false;
    link->view.degraded = true;
}

void bl_link_on_transport_down(bl_link_t *link)
{
    if (link == NULL) {
        return;
    }
    link->state = BL_STATE_IDLE;
    link->view.valid = false;
    link->view.degraded = true;
    link->rx_seq_valid = false;
    link->peer_epoch_valid = false;
}

/* -------------------------------------------------------------- 帧处理 */

static void send_offer(bl_link_t *link)
{
    char body[64];
    snprintf(body, sizeof(body), "\"hub_id\":%lu",
             (unsigned long)link->hub_id);
    link_emit(link, "offer", body);
}

static void send_hello_ack(bl_link_t *link)
{
    char body[64];
    snprintf(body, sizeof(body), "\"hub_id\":%lu",
             (unsigned long)link->hub_id);
    link_emit(link, "hello_ack", body);
}

static void send_pong(bl_link_t *link)
{
    link_emit(link, "pong", NULL);
}

static void send_view_ack(bl_link_t *link, uint32_t ver)
{
    char extra[48];
    snprintf(extra, sizeof(extra), "\"ver\":%lu", (unsigned long)ver);
    wearable_emit(link, "view_ack", extra);
}

static void handle_discover(bl_link_t *link, const char *frame, size_t len)
{
    if (link->role != BL_ROLE_GATEWAY) {
        return;
    }
    char peer[BL_SHORT_ID_CAP];
    if (!dl_json_get_string(frame, len, "peer", peer, sizeof(peer))) {
        return;
    }
    sanitize_id(link->peer_short_id, sizeof(link->peer_short_id), peer);
    send_offer(link);
}

static void handle_offer(bl_link_t *link, const char *frame, size_t len)
{
    if (link->role != BL_ROLE_WEARABLE) {
        return;
    }
    long hub_id = 0;
    if (dl_json_get_number(frame, len, "hub_id", &hub_id) && hub_id >= 0) {
        link->hub_id = (uint32_t)hub_id;
    }
    link->state = BL_STATE_HANDSHAKE;
    link->hello_at_ms = 0; /* 首次 hello 在下一次 tick 发出 */
    link->next_hello_ms = 0;
}

static void handle_hello(bl_link_t *link, const char *frame, size_t len)
{
    if (link->role != BL_ROLE_GATEWAY) {
        return;
    }
    char peer[BL_SHORT_ID_CAP];
    if (dl_json_get_string(frame, len, "peer", peer, sizeof(peer))) {
        sanitize_id(link->peer_short_id, sizeof(link->peer_short_id), peer);
    }
    send_hello_ack(link);
    link->state = BL_STATE_BOUND;
    link->next_keepalive_ms = link->last_rx_ms + BL_KEEPALIVE_MS;
    /* 牌刚绑定（或重新绑定）：把当前视图补给它，别让它空着手 */
    republish_view(link, link->last_rx_ms);
}

static void handle_hello_ack(bl_link_t *link)
{
    if (link->role != BL_ROLE_WEARABLE) {
        return;
    }
    link->state = BL_STATE_BOUND;
    link->view.valid = false;
    link->rx_view_ver = 0;
    link->next_keepalive_ms = link->last_rx_ms + BL_KEEPALIVE_MS;
}

static void handle_view(bl_link_t *link, const char *frame, size_t len,
                        uint32_t now_ms)
{
    if (link->role != BL_ROLE_WEARABLE) {
        return;
    }
    long ver = 0;
    if (!dl_json_get_number(frame, len, "ver", &ver) || ver <= 0) {
        link->errors++;
        return;
    }
    const uint32_t version = (uint32_t)ver;

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    dl_json_get_string(frame, len, "headline", content.headline,
                       sizeof(content.headline));
    dl_json_get_string(frame, len, "status", content.status,
                       sizeof(content.status));
    dl_json_get_string_array(frame, len, "lines", &content.lines[0][0],
                              sizeof(content.lines[0]), BL_MAX_LINES,
                              &content.line_count);
    long ttl = 0;
    if (!dl_json_get_number(frame, len, "ttl_s", &ttl) || ttl <= 0) {
        link->errors++;
        return;
    }
    content.ttl_s = (uint32_t)ttl;

    const bool newer = version > link->rx_view_ver;
    if (version < link->rx_view_ver) {
        link->view_regressions++;
    }
    if (newer) {
        link->rx_view_ver = version;
        link->view.valid = true;
        link->view.ver = version;
        link->view.content = content;
        link->view.expires_at_ms = now_ms + content.ttl_s * 1000u;
        link->view.degraded = false;
    }
    /* 无论新旧都要回执：重复的视图帧也要确认，否则网关永远收不到确认 */
    send_view_ack(link, version);
}

static void handle_view_ack(bl_link_t *link, const char *frame, size_t len)
{
    if (link->role != BL_ROLE_GATEWAY) {
        return;
    }
    long ver = 0;
    if (!dl_json_get_number(frame, len, "ver", &ver)) {
        return;
    }
    if ((uint32_t)ver == link->tx_view_ver) {
        link->view_acked = true;
        link->view_pending = false;
        link->view_retries = 0;
    }
}

void bl_link_handle_frame(bl_link_t *link, const char *frame, size_t len,
                          uint32_t now_ms)
{
    if (link == NULL || frame == NULL || len == 0) {
        return;
    }
    link->rx_frames++;
    link->last_rx_ms = now_ms;

    long version = 0;
    char type[24];
    if (!dl_json_get_number(frame, len, "v", &version) ||
        !dl_json_get_string(frame, len, "t", type, sizeof(type))) {
        link->errors++;
        return;
    }
    if (version != BL_PROTO_VERSION) {
        link->errors++;
        return;
    }

    long seq = 0;
    long epoch = 0;
    if (!dl_json_get_number(frame, len, "seq", &seq) ||
        !dl_json_get_number(frame, len, "epoch", &epoch) || epoch < 0) {
        link->errors++;
        return;
    }

    /* 会话与序号去重：旧会话的迟到帧丢弃，重复帧不改变状态 */
    bool fresh = false;
    if (!link->peer_epoch_valid) {
        link->peer_epoch = (uint32_t)epoch;
        link->peer_epoch_valid = true;
        link->rx_seq = (uint16_t)seq;
        link->rx_seq_valid = true;
        fresh = true;
    } else {
        const int ed = bl_epoch_diff((uint32_t)epoch, link->peer_epoch);
        if (ed < 0) {
            link->stale_dropped++;
            return;
        }
        if (ed > 0) {
            /* 对端换了会话：序号与视图版本基线一起重置 */
            link->peer_epoch = (uint32_t)epoch;
            link->rx_seq = (uint16_t)seq;
            link->rx_seq_valid = true;
            link->rx_view_ver = 0;
            link->view_acked = false;
            link->view_failed = false;
            link->view_retries = 0;
            fresh = true;
        } else if (link->rx_seq_valid &&
                   bl_seq_diff((uint16_t)seq, link->rx_seq) <= 0) {
            link->dup_dropped++;
            fresh = false;
        } else {
            link->rx_seq = (uint16_t)seq;
            link->rx_seq_valid = true;
            fresh = true;
        }
    }

    if (strcmp(type, "discover") == 0) {
        if (fresh) {
            handle_discover(link, frame, len);
        }
        return;
    }
    if (strcmp(type, "offer") == 0) {
        if (fresh) {
            handle_offer(link, frame, len);
        }
        return;
    }
    if (strcmp(type, "hello") == 0) {
        if (fresh) {
            handle_hello(link, frame, len);
        }
        return;
    }
    if (strcmp(type, "hello_ack") == 0) {
        if (fresh) {
            handle_hello_ack(link);
        }
        return;
    }
    if (strcmp(type, "view") == 0) {
        handle_view(link, frame, len, now_ms);
        return;
    }
    if (strcmp(type, "view_ack") == 0) {
        handle_view_ack(link, frame, len);
        return;
    }
    if (strcmp(type, "ping") == 0) {
        send_pong(link);
        return;
    }
    if (strcmp(type, "pong") == 0) {
        return;
    }
    link->errors++;
}

/* ------------------------------------------------------------ 周期驱动 */

void bl_link_tick(bl_link_t *link, uint32_t now_ms)
{
    if (link == NULL || link->state == BL_STATE_IDLE) {
        return;
    }

    /* 失联判定：超过 BL_LOST_MS 没收到对端任何帧 */
    if (link->state == BL_STATE_BOUND || link->state == BL_STATE_HANDSHAKE) {
        if ((uint32_t)(now_ms - link->last_rx_ms) >= BL_LOST_MS) {
            link->state = (link->role == BL_ROLE_WEARABLE) ? BL_STATE_SEARCHING
                                                           : BL_STATE_IDLE;
            link->rx_seq_valid = false;
            link->peer_epoch_valid = false;
            link->view.valid = false;
            link->view.degraded = true;
            link->next_discover_ms = now_ms;
        }
    }

    if (link->role == BL_ROLE_WEARABLE) {
        switch (link->state) {
        case BL_STATE_SEARCHING:
            if (deadline_reached(now_ms, link->next_discover_ms)) {
                wearable_emit(link, "discover", NULL);
                link->next_discover_ms = now_ms + BL_DISCOVER_MS;
            }
            break;
        case BL_STATE_HANDSHAKE:
            if (link->hello_at_ms == 0) {
                wearable_emit(link, "hello", NULL);
                link->hello_at_ms = now_ms;
                link->next_hello_ms = now_ms + BL_DISCOVER_MS;
            } else if ((uint32_t)(now_ms - link->hello_at_ms) >= BL_HELLO_TIMEOUT_MS) {
                link->state = BL_STATE_SEARCHING;
                link->next_discover_ms = now_ms;
            } else if (deadline_reached(now_ms, link->next_hello_ms)) {
                wearable_emit(link, "hello", NULL);
                link->hello_at_ms = now_ms;
                link->next_hello_ms = now_ms + BL_DISCOVER_MS;
            }
            break;
        case BL_STATE_BOUND:
            if (deadline_reached(now_ms, link->next_keepalive_ms)) {
                wearable_emit(link, "ping", NULL);
                link->next_keepalive_ms = now_ms + BL_KEEPALIVE_MS;
            }
            break;
        default:
            break;
        }
        return;
    }

    /* 网关端 */
    if (link->state != BL_STATE_BOUND) {
        return;
    }
    if (deadline_reached(now_ms, link->next_keepalive_ms)) {
        link_emit(link, "ping", NULL);
        link->next_keepalive_ms = now_ms + BL_KEEPALIVE_MS;
    }
    if (link->view_pending && !link->view_acked) {
        if (deadline_reached(now_ms, link->next_view_ms)) {
            if (link->view_frame_len > 0 && link->send != NULL) {
                /* 逐字节重发同一帧：序号不变，接收端据此识别为重复 */
                link->tx_frames++;
                link->send(link->send_user, link->peer_addr, link->view_frame,
                           link->view_frame_len);
            }
            link->view_retries++;
            link->next_view_ms = now_ms + BL_VIEW_RETRY_MS;
            if (link->view_retries > BL_VIEW_RETRY_MAX) {
                link->view_pending = false;
                link->view_failed = true;
            }
        }
    }
}

/* ------------------------------------------------------------ 视图发布 */

/* 把载荷内容转义后拼成 d 体的视图字段 */
static bool build_view_body(const bl_view_content_t *content, uint32_t ver,
                            char *body, size_t cap)
{
    char headline[BL_HEADLINE_MAX_CHARS * 4 * 2 + 1];
    char lines[BL_MAX_LINES][BL_LINE_MAX_CHARS * 4 * 2 + 1];
    char status[16 * 2 + 1];
    if (!json_escape(content->headline, headline, sizeof(headline)) ||
        !json_escape(content->status, status, sizeof(status))) {
        return false;
    }
    for (uint8_t i = 0; i < content->line_count; i++) {
        if (!json_escape(content->lines[i], lines[i], sizeof(lines[i]))) {
            return false;
        }
    }

    int written = snprintf(body, cap, "\"ver\":%lu,\"headline\":\"%s\",\"lines\":[",
                           (unsigned long)ver, headline);
    if (written <= 0 || (size_t)written >= cap) {
        return false;
    }
    size_t used = (size_t)written;
    for (uint8_t i = 0; i < content->line_count; i++) {
        written = snprintf(body + used, cap - used, "%s\"%s\"", i ? "," : "",
                           lines[i]);
        if (written <= 0 || (size_t)written >= cap - used) {
            return false;
        }
        used += (size_t)written;
    }
    written = snprintf(body + used, cap - used, "],\"status\":\"%s\",\"ttl_s\":%lu",
                       status, (unsigned long)content->ttl_s);
    return written > 0 && (size_t)written < cap - used;
}

/*
 * 重发当前视图：版本不变，换一个新序号。
 * 牌重新绑定（例如网关重启后）时用它把当前内容补下去。
 */
static void republish_view(bl_link_t *link, uint32_t now_ms)
{
    if (link == NULL || link->tx_view_ver == 0) {
        return;
    }
    char body[BL_FRAME_MAX_BYTES];
    if (!build_view_body(&link->view.content, link->tx_view_ver, body,
                         sizeof(body))) {
        return;
    }
    const uint16_t seq = (uint16_t)(link->tx_seq + 1);
    char frame[BL_FRAME_MAX_BYTES];
    if (!build_frame(frame, sizeof(frame), "view", seq, link->epoch, body)) {
        return;
    }
    link->tx_seq = seq;
    memcpy(link->view_frame, frame, strlen(frame) + 1);
    link->view_frame_len = strlen(frame);
    link->view_pending = true;
    link->view_acked = false;
    link->view_failed = false;
    link->view_retries = 0;
    link->next_view_ms = now_ms + BL_VIEW_RETRY_MS;
    if (link->send != NULL) {
        link->tx_frames++;
        link->send(link->send_user, link->peer_addr, frame, link->view_frame_len);
    }
}

bool bl_link_publish_view(bl_link_t *link, const bl_view_content_t *content,
                          uint32_t now_ms)
{
    if (link == NULL || content == NULL || link->role != BL_ROLE_GATEWAY) {
        return false;
    }
    if (content->line_count > BL_MAX_LINES) {
        return false;
    }
    if (content->ttl_s < BL_TTL_MIN_S || content->ttl_s > BL_TTL_MAX_S) {
        return false;
    }

    const uint32_t ver = link->tx_view_ver + 1;
    const uint16_t seq = (uint16_t)(link->tx_seq + 1);

    char body[BL_FRAME_MAX_BYTES];
    if (!build_view_body(content, ver, body, sizeof(body))) {
        return false;
    }
    char frame[BL_FRAME_MAX_BYTES];
    if (!build_frame(frame, sizeof(frame), "view", seq, link->epoch, body)) {
        return false;
    }

    /* 全部就绪后再提交状态：中途失败不留下半发布的版本 */
    link->tx_seq = seq;
    link->tx_view_ver = ver;
    memcpy(link->view_frame, frame, strlen(frame) + 1);
    link->view_frame_len = strlen(frame);
    link->view.ver = ver;
    link->view.content = *content;
    link->view.valid = true;
    link->view.degraded = false;
    link->view.expires_at_ms = now_ms + content->ttl_s * 1000u;
    link->view_pending = true;
    link->view_acked = false;
    link->view_failed = false;
    link->view_retries = 0;
    link->next_view_ms = now_ms + BL_VIEW_RETRY_MS;

    if (link->send != NULL) {
        link->tx_frames++;
        link->send(link->send_user, link->peer_addr, frame, link->view_frame_len);
    }
    return true;
}

bool bl_link_view(const bl_link_t *link, uint32_t now_ms, bl_view_t *out)
{
    if (link == NULL || out == NULL) {
        return false;
    }
    *out = link->view;
    const bool expired = (int32_t)(now_ms - out->expires_at_ms) >= 0;
    const bool bound = (link->state == BL_STATE_BOUND);
    /*
     * 只有「链路可用、内容没过期」才算实时内容。降级时函数返回 false，
     * 调用方因此不可能把离线结果当成 106 的动态回声；out 仍然填好了内容，
     * 界面想灰显缓存内容时也能拿到。
     */
    out->degraded = expired || !out->valid || !bound;
    return out->valid && !expired && bound;
}

bool bl_link_view_acked(const bl_link_t *link)
{
    return link != NULL && link->view_acked;
}

const char *bl_state_name(bl_state_t state)
{
    switch (state) {
    case BL_STATE_IDLE:
        return "IDLE";
    case BL_STATE_SEARCHING:
        return "SEARCHING";
    case BL_STATE_HANDSHAKE:
        return "HANDSHAKE";
    case BL_STATE_BOUND:
        return "BOUND";
    case BL_STATE_FAULT:
        return "FAULT";
    default:
        return "?";
    }
}

const char *bl_role_name(bl_role_t role)
{
    switch (role) {
    case BL_ROLE_WEARABLE:
        return "WEARABLE";
    case BL_ROLE_GATEWAY:
        return "GATEWAY";
    default:
        return "?";
    }
}

/* --------------------------------------------------------------- 网关容器 */

static bl_link_t *hub_find_or_add(bl_hub_t *hub, const char *peer,
                                   uint32_t from_addr)
{
    for (uint8_t i = 0; i < hub->count; i++) {
        if (strcmp(hub->links[i].peer_short_id, peer) == 0) {
            hub->links[i].peer_addr = from_addr;
            return &hub->links[i];
        }
    }
    if (hub->count >= BL_HUB_MAX_PEERS) {
        return NULL;
    }
    bl_link_t *link = &hub->links[hub->count];
    bl_link_init(link, BL_ROLE_GATEWAY, hub->epoch, peer, hub->fw, from_addr,
                 hub->send, hub->send_user);
    link->hub_id = hub->hub_id;
    link->next_keepalive_ms = 0;
    hub->count++;
    return link;
}

void bl_hub_init(bl_hub_t *hub, uint32_t hub_id, uint32_t epoch, const char *fw,
                 bl_send_fn send, void *user)
{
    if (hub == NULL) {
        return;
    }
    memset(hub, 0, sizeof(*hub));
    hub->hub_id = hub_id;
    hub->epoch = epoch;
    hub->send = send;
    hub->send_user = user;
    if (fw != NULL) {
        sanitize_id(hub->fw, sizeof(hub->fw), fw);
    }
}

void bl_hub_handle_frame(bl_hub_t *hub, uint32_t from_addr, const char *frame,
                         size_t len, uint32_t now_ms)
{
    if (hub == NULL || frame == NULL || len == 0) {
        return;
    }
    char peer[BL_SHORT_ID_CAP];
    if (!dl_json_get_string(frame, len, "peer", peer, sizeof(peer))) {
        /* 没有 peer 字段的帧无法归并到某张牌 */
        return;
    }
    bl_link_t *link = hub_find_or_add(hub, peer, from_addr);
    if (link == NULL) {
        return;
    }
    bl_link_handle_frame(link, frame, len, now_ms);
}

void bl_hub_tick(bl_hub_t *hub, uint32_t now_ms)
{
    if (hub == NULL) {
        return;
    }
    for (uint8_t i = 0; i < hub->count; i++) {
        bl_link_tick(&hub->links[i], now_ms);
    }
}

bool bl_hub_publish_view(bl_hub_t *hub, const bl_view_content_t *content,
                         uint32_t now_ms)
{
    if (hub == NULL) {
        return false;
    }
    bool any = false;
    for (uint8_t i = 0; i < hub->count; i++) {
        if (hub->links[i].state == BL_STATE_BOUND &&
            bl_link_publish_view(&hub->links[i], content, now_ms)) {
            any = true;
        }
    }
    return any;
}

uint8_t bl_hub_peer_count(const bl_hub_t *hub)
{
    return hub == NULL ? 0 : hub->count;
}

const bl_link_t *bl_hub_peer(const bl_hub_t *hub, uint8_t slot)
{
    if (hub == NULL || slot >= hub->count) {
        return NULL;
    }
    return &hub->links[slot];
}
