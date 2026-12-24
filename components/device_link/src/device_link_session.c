#include "device_link_session.h"

#include <stdio.h>
#include <string.h>

#include "device_link_frame.h"

#define DL_FRAME_CAP DL_FRAME_MAX_BYTES

/* ---------------------------------------------------------------- JSON 读取 */

static const char *find_sub(const char *hay, size_t hay_len, const char *needle)
{
    const size_t needle_len = strlen(needle);
    if (needle_len == 0 || hay_len < needle_len) {
        return NULL;
    }
    for (size_t i = 0; i + needle_len <= hay_len; i++) {
        if (memcmp(hay + i, needle, needle_len) == 0) {
            return hay + i;
        }
    }
    return NULL;
}

static const char *skip_spaces(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t')) {
        p++;
    }
    return p;
}

static bool json_get_string(const char *json, size_t len, const char *key,
                            char *out, size_t cap)
{
    if (json == NULL || out == NULL || cap == 0) {
        return false;
    }
    out[0] = '\0';

    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = find_sub(json, len, pattern);
    if (p == NULL) {
        return false;
    }
    const char *end = json + len;
    p += strlen(pattern);
    p = skip_spaces(p, end);
    if (p >= end || *p != ':') {
        return false;
    }
    p++;
    p = skip_spaces(p, end);
    if (p >= end || *p != '"') {
        return false;
    }
    p++;

    size_t written = 0;
    while (p < end && *p != '"') {
        if (*p == '\\' && p + 1 < end) {
            p++;
        }
        if (written + 1 < cap) {
            out[written++] = *p;
        }
        p++;
    }
    out[written] = '\0';
    return true;
}

static bool json_get_number(const char *json, size_t len, const char *key, long *out)
{
    if (json == NULL || out == NULL) {
        return false;
    }
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = find_sub(json, len, pattern);
    if (p == NULL) {
        return false;
    }
    const char *end = json + len;
    p += strlen(pattern);
    p = skip_spaces(p, end);
    if (p >= end || *p != ':') {
        return false;
    }
    p++;
    p = skip_spaces(p, end);

    bool negative = false;
    if (p < end && *p == '-') {
        negative = true;
        p++;
    }
    if (p >= end || *p < '0' || *p > '9') {
        return false;
    }
    long value = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        value = value * 10 + (*p - '0');
        p++;
    }
    *out = negative ? -value : value;
    return true;
}

/* "proto":[1] / "proto":[1,2] —— 只关心是否包含目标版本 */
static bool json_proto_contains(const char *json, size_t len, long want)
{
    const char *p = find_sub(json, len, "\"proto\"");
    if (p == NULL) {
        return false;
    }
    const char *end = json + len;
    p = skip_spaces(p + 7, end);
    if (p >= end || *p != ':') {
        return false;
    }
    p = skip_spaces(p + 1, end);
    if (p >= end || *p != '[') {
        return false;
    }
    p++;

    while (p < end && *p != ']') {
        if (*p >= '0' && *p <= '9') {
            long value = 0;
            while (p < end && *p >= '0' && *p <= '9') {
                value = value * 10 + (*p - '0');
                p++;
            }
            if (value == want) {
                return true;
            }
            continue;
        }
        p++;
    }
    return false;
}

static bool json_get_string_array(const char *json, size_t len, const char *key,
                                  char *out, size_t item_cap, uint8_t max_items,
                                  uint8_t *count)
{
    if (count == NULL) {
        return false;
    }
    *count = 0;

    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = find_sub(json, len, pattern);
    if (p == NULL) {
        return false;
    }
    const char *end = json + len;
    p = skip_spaces(p + strlen(pattern), end);
    if (p >= end || *p != ':') {
        return false;
    }
    p = skip_spaces(p + 1, end);
    if (p >= end || *p != '[') {
        return false;
    }
    p++;

    while (p < end && *p != ']') {
        p = skip_spaces(p, end);
        if (p < end && *p == ',') {
            p++;
            continue;
        }
        if (p < end && *p == '"') {
            p++;
            char *slot = (*count < max_items) ? (out + (*count) * item_cap) : NULL;
            size_t written = 0;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) {
                    p++;
                }
                if (slot != NULL && written + 1 < item_cap) {
                    slot[written++] = *p;
                }
                p++;
            }
            if (slot != NULL) {
                slot[written] = '\0';
                if (written + 1 < item_cap) {
                    slot[written] = '\0';
                }
            }
            if (*count < max_items) {
                (*count)++;
            }
            if (p < end) {
                p++;
            }
            continue;
        }
        p++;
    }
    return true;
}

/* UTF-8 码点计数：只数非续字节，用于「字符数」限制而非字节数 */
static size_t utf8_chars(const char *text)
{
    size_t chars = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p != 0; p++) {
        if ((*p & 0xC0) != 0x80) {
            chars++;
        }
    }
    return chars;
}

/* --------------------------------------------------------------- 状态与发送 */

const char *dl_session_state_name(dl_state_t state)
{
    switch (state) {
    case DL_STATE_IDLE:
        return "IDLE";
    case DL_STATE_CONNECTED:
        return "CONNECTED";
    case DL_STATE_BOUND:
        return "BOUND";
    case DL_STATE_SHOWING:
        return "SHOWING";
    case DL_STATE_FAULT:
        return "FAULT";
    default:
        return "?";
    }
}

const char *dl_session_err_name(dl_err_t error)
{
    switch (error) {
    case DL_ERR_NONE:
        return "NONE";
    case DL_ERR_PROTO_UNSUPPORTED:
        return "PROTO_UNSUPPORTED";
    case DL_ERR_MTU_TOO_SMALL:
        return "MTU_TOO_SMALL";
    case DL_ERR_FRAME_TOO_LARGE:
        return "FRAME_TOO_LARGE";
    case DL_ERR_NOT_READY:
        return "NOT_READY";
    case DL_ERR_UNKNOWN_TYPE:
        return "UNKNOWN_TYPE";
    case DL_ERR_BAD_JSON:
        return "BAD_JSON";
    case DL_ERR_BUSY:
        return "BUSY";
    default:
        return "?";
    }
}

static void session_send(dl_session_t *session, const char *frame, size_t len)
{
    if (session->send != NULL && len > 0) {
        session->send(frame, len, session->send_user);
    }
}

static uint16_t next_id(dl_session_t *session)
{
    session->seq = (uint16_t)(session->seq + 1);
    return session->seq;
}

static void send_err(dl_session_t *session, dl_err_t error)
{
    char frame[DL_FRAME_CAP];
    const int written = snprintf(frame, sizeof(frame),
                                 "{\"v\":%d,\"t\":\"err\",\"m\":\"%08x\","
                                 "\"d\":{\"code\":\"%s\",\"msg\":\"\"}}",
                                 DL_PROTO_VERSION, (unsigned)next_id(session),
                                 dl_session_err_name(error));
    if (written > 0 && (size_t)written < sizeof(frame)) {
        session_send(session, frame, (size_t)written);
    }
    session->last_error = error;
}

static void send_pong(dl_session_t *session, const char *reply_to)
{
    char frame[DL_FRAME_CAP];
    const int written = snprintf(frame, sizeof(frame),
                                 "{\"v\":%d,\"t\":\"pong\",\"m\":\"%s\",\"d\":{}}",
                                 DL_PROTO_VERSION, reply_to);
    if (written > 0 && (size_t)written < sizeof(frame)) {
        session_send(session, frame, (size_t)written);
    }
}

static void send_ping(dl_session_t *session)
{
    char frame[DL_FRAME_CAP];
    const int written = snprintf(frame, sizeof(frame),
                                 "{\"v\":%d,\"t\":\"ping\",\"m\":\"%08x\",\"d\":{}}",
                                 DL_PROTO_VERSION, (unsigned)next_id(session));
    if (written > 0 && (size_t)written < sizeof(frame)) {
        session_send(session, frame, (size_t)written);
    }
}

static void send_hello_ack(dl_session_t *session, const char *reply_to)
{
    char frame[DL_FRAME_CAP];
    const dl_peer_config_t *cfg = &session->cfg;
    const int written = snprintf(
        frame, sizeof(frame),
        "{\"v\":%d,\"t\":\"hello_ack\",\"m\":\"%s\",\"d\":{\"proto\":[%d],"
        "\"fw\":\"%s\",\"short_id\":\"%s\",\"entry_url\":\"%s\","
        "\"screen\":{\"w\":%u,\"h\":%u},\"keys\":%u,\"psram\":%s}}",
        DL_PROTO_VERSION, reply_to, DL_PROTO_VERSION, cfg->fw, cfg->short_id,
        cfg->entry_url, (unsigned)cfg->screen_w, (unsigned)cfg->screen_h,
        (unsigned)cfg->keys, cfg->psram ? "true" : "false");
    if (written > 0 && (size_t)written < sizeof(frame)) {
        session_send(session, frame, (size_t)written);
    }
}

static void send_result_ack(dl_session_t *session, const char *reply_to, bool shown)
{
    char frame[DL_FRAME_CAP];
    const int written = snprintf(
        frame, sizeof(frame),
        "{\"v\":%d,\"t\":\"result_ack\",\"m\":\"%s\",\"d\":{\"shown\":%s}}",
        DL_PROTO_VERSION, reply_to, shown ? "true" : "false");
    if (written > 0 && (size_t)written < sizeof(frame)) {
        session_send(session, frame, (size_t)written);
    }
}

static void set_state(dl_session_t *session, dl_state_t next)
{
    session->state = next;
}

static void fault(dl_session_t *session)
{
    session->faults++;
    if (session->faults >= DL_MAX_FAULTS) {
        session->faults = 0;
        set_state(session, DL_STATE_FAULT);
        session->hello_at_ms = 0;
        session->display.valid = false;
    }
}

/* ---------------------------------------------------------------- 消息处理 */

static void handle_hello(dl_session_t *session, const char *frame, size_t len)
{
    char id[16];
    json_get_string(frame, len, "m", id, sizeof(id));
    session->faults = 0;
    send_hello_ack(session, id);
    set_state(session, DL_STATE_BOUND);
}

static bool result_payload_valid(dl_session_t *session, const char *frame, size_t len)
{
    char kind[32];
    if (!json_get_string(frame, len, "kind", kind, sizeof(kind))) {
        return false;
    }
    if (strcmp(kind, "jobfair.checkin") != 0 && strcmp(kind, "jobfair.nearby") != 0 &&
        strcmp(kind, "device.status") != 0) {
        return false;
    }

    if (utf8_chars(session->display.headline) > DL_HEADLINE_MAX_CHARS) {
        return false;
    }
    if (session->display.line_count > DL_MAX_LINES) {
        return false;
    }
    for (uint8_t i = 0; i < session->display.line_count; i++) {
        if (utf8_chars(session->display.lines[i]) > DL_LINE_MAX_CHARS) {
            return false;
        }
    }
    if (session->display.ttl_s < DL_TTL_MIN_S || session->display.ttl_s > DL_TTL_MAX_S) {
        return false;
    }
    return true;
}

static void handle_result_show(dl_session_t *session, const char *frame, size_t len,
                               uint32_t now_ms)
{
    char id[16];
    json_get_string(frame, len, "m", id, sizeof(id));

    if (session->state == DL_STATE_SHOWING) {
        send_err(session, DL_ERR_BUSY);
        return;
    }

    if (session->state != DL_STATE_BOUND) {
        send_err(session, DL_ERR_NOT_READY);
        fault(session);
        return;
    }

    dl_display_t next;
    memset(&next, 0, sizeof(next));
    json_get_string(frame, len, "headline", next.headline, sizeof(next.headline));
    json_get_string(frame, len, "status", next.status, sizeof(next.status));
    json_get_string_array(frame, len, "lines", &next.lines[0][0],
                          sizeof(next.lines[0]), DL_MAX_LINES, &next.line_count);

    long ttl = 0;
    if (!json_get_number(frame, len, "ttl_s", &ttl)) {
        ttl = 0;
    }
    next.ttl_s = ttl > 0 ? (uint32_t)ttl : 0;

    session->display = next;
    if (!result_payload_valid(session, frame, len)) {
        session->display.valid = false;
        send_result_ack(session, id, false);
        send_err(session, DL_ERR_BAD_JSON);
        fault(session);
        return;
    }

    session->display.valid = true;
    session->display.expires_at_ms = now_ms + session->display.ttl_s * 1000u;
    send_result_ack(session, id, true);
    set_state(session, DL_STATE_SHOWING);
}

static void handle_err(dl_session_t *session)
{
    session->last_error = DL_ERR_NONE;
    fault(session);
}

/* -------------------------------------------------------------------- 对外 */

void dl_session_init(dl_session_t *session, const dl_peer_config_t *cfg,
                     dl_send_fn send, void *send_user)
{
    if (session == NULL) {
        return;
    }
    memset(session, 0, sizeof(*session));
    if (cfg != NULL) {
        session->cfg = *cfg;
    }
    session->send = send;
    session->send_user = send_user;
    session->state = DL_STATE_IDLE;
    session->last_error = DL_ERR_NONE;
}

void dl_session_on_connected(dl_session_t *session, uint32_t now_ms)
{
    if (session == NULL) {
        return;
    }
    session->faults = 0;
    session->ping_missed = 0;
    session->seq = 0;
    session->mtu_warned = false;
    session->hello_at_ms = now_ms;
    session->last_ping_ms = now_ms;
    session->display.valid = false;
    set_state(session, DL_STATE_CONNECTED);
}

void dl_session_on_disconnected(dl_session_t *session)
{
    if (session == NULL) {
        return;
    }
    session->display.valid = false;
    session->faults = 0;
    session->ping_missed = 0;
    set_state(session, DL_STATE_IDLE);
}

void dl_session_handle_codec_error(dl_session_t *session, uint32_t now_ms)
{
    (void)now_ms;
    if (session == NULL) {
        return;
    }
    send_err(session, DL_ERR_FRAME_TOO_LARGE);
    fault(session);
}

void dl_session_note_mtu(dl_session_t *session, uint16_t mtu, uint32_t now_ms)
{
    (void)now_ms;
    if (session == NULL || session->mtu_warned) {
        return;
    }
    if (session->state != DL_STATE_CONNECTED && session->state != DL_STATE_BOUND &&
        session->state != DL_STATE_SHOWING) {
        return;
    }
    if (mtu < DL_MIN_MTU) {
        send_err(session, DL_ERR_MTU_TOO_SMALL);
        session->mtu_warned = true;
    }
}

void dl_session_handle_frame(dl_session_t *session, const char *frame, size_t len,
                             uint32_t now_ms)
{
    if (session == NULL || frame == NULL || len == 0) {
        return;
    }

    long version = 0;
    char type[24];
    if (!json_get_number(frame, len, "v", &version) ||
        !json_get_string(frame, len, "t", type, sizeof(type))) {
        send_err(session, DL_ERR_BAD_JSON);
        fault(session);
        return;
    }

    if (version != DL_PROTO_VERSION) {
        send_err(session, DL_ERR_PROTO_UNSUPPORTED);
        set_state(session, DL_STATE_FAULT);
        return;
    }

    if (strcmp(type, "hello") == 0) {
        if (!json_proto_contains(frame, len, DL_PROTO_VERSION)) {
            send_err(session, DL_ERR_PROTO_UNSUPPORTED);
            set_state(session, DL_STATE_FAULT);
            return;
        }
        handle_hello(session, frame, len);
        return;
    }

    if (strcmp(type, "result_show") == 0) {
        handle_result_show(session, frame, len, now_ms);
        return;
    }

    if (strcmp(type, "ping") == 0) {
        char id[16];
        json_get_string(frame, len, "m", id, sizeof(id));
        send_pong(session, id);
        return;
    }

    if (strcmp(type, "pong") == 0) {
        session->ping_missed = 0;
        return;
    }

    if (strcmp(type, "err") == 0) {
        handle_err(session);
        return;
    }

    send_err(session, DL_ERR_UNKNOWN_TYPE);
    fault(session);
}

void dl_session_tick(dl_session_t *session, uint32_t now_ms)
{
    if (session == NULL) {
        return;
    }

    if (session->state == DL_STATE_CONNECTED &&
        (uint32_t)(now_ms - session->hello_at_ms) >= DL_HELLO_TIMEOUT_MS) {
        set_state(session, DL_STATE_FAULT);
        return;
    }

    if (session->state != DL_STATE_BOUND && session->state != DL_STATE_SHOWING) {
        return;
    }

    if (session->state == DL_STATE_SHOWING && session->display.valid &&
        (int32_t)(now_ms - session->display.expires_at_ms) >= 0) {
        session->display.valid = false;
        set_state(session, DL_STATE_BOUND);
    }

    if ((uint32_t)(now_ms - session->last_ping_ms) < DL_PING_INTERVAL_MS) {
        return;
    }
    session->last_ping_ms = now_ms;

    if (session->ping_missed >= DL_PING_MISS_LIMIT) {
        set_state(session, DL_STATE_FAULT);
        return;
    }
    session->ping_missed++;
    send_ping(session);
}

bool dl_session_display_valid(const dl_session_t *session, uint32_t now_ms)
{
    if (session == NULL || !session->display.valid) {
        return false;
    }
    return (int32_t)(now_ms - session->display.expires_at_ms) < 0;
}

bool dl_session_display_copy(const dl_session_t *session, uint32_t now_ms,
                             dl_display_t *out)
{
    if (out == NULL || !dl_session_display_valid(session, now_ms)) {
        return false;
    }
    *out = session->display;
    return true;
}

bool dl_session_wants_disconnect(const dl_session_t *session)
{
    return session != NULL && session->state == DL_STATE_FAULT;
}

void dl_session_clear_disconnect(dl_session_t *session)
{
    if (session == NULL) {
        return;
    }
    if (session->state == DL_STATE_FAULT) {
        set_state(session, DL_STATE_IDLE);
    }
}
