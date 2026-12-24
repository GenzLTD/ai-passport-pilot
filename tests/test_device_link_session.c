/*
 * device-link-v1 设备侧状态机主机测试
 *
 * 覆盖：hello 握手、result_show 校验与 ack、fault 累计、hello 超时、保活、
 * 显示 TTL、以及向量里的 4 条 err.code 用例（UNKNOWN_TYPE / NOT_READY /
 * PROTO_UNSUPPORTED / BAD_JSON）。
 *
 * 所有用例都走「字节 → 分帧器 → 会话」的真实路径，不直接注入字符串帧。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "device_link_frame.h"
#include "device_link_session.h"
#include "device_link_vectors.h"

#define OUT_SLOTS 16

typedef struct {
    size_t count;
    char frames[OUT_SLOTS][DL_FRAME_MAX_BYTES];
    size_t lens[OUT_SLOTS];
} outbox_t;

typedef struct {
    dl_session_t *session;
    uint32_t now_ms;
} feed_ctx_t;

static int g_checks = 0;
static int g_failures = 0;

static void expect_true(bool condition, const char *what, const char *detail)
{
    g_checks++;
    if (condition) {
        printf("  PASS  %s%s%s\n", what, detail[0] ? "  " : "", detail);
        return;
    }
    g_failures++;
    printf("  FAIL  %s%s%s\n", what, detail[0] ? "  " : "", detail);
}

static void capture_send(const char *frame, size_t len, void *user)
{
    outbox_t *out = (outbox_t *)user;
    if (out == NULL || out->count >= OUT_SLOTS || len >= DL_FRAME_MAX_BYTES) {
        return;
    }
    memcpy(out->frames[out->count], frame, len);
    out->frames[out->count][len] = '\0';
    out->lens[out->count] = len;
    out->count++;
}

static const char *last_of_type(const outbox_t *out, const char *type)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"t\":\"%s\"", type);
    for (size_t i = out->count; i > 0; i--) {
        if (strstr(out->frames[i - 1], pattern) != NULL) {
            return out->frames[i - 1];
        }
    }
    return NULL;
}

static const char *last_err_code(const outbox_t *out)
{
    static char code[32];
    for (size_t i = out->count; i > 0; i--) {
        const char *frame = out->frames[i - 1];
        if (strstr(frame, "\"t\":\"err\"") == NULL) {
            continue;
        }
        const char *p = strstr(frame, "\"code\":\"");
        if (p == NULL) {
            continue;
        }
        p += strlen("\"code\":\"");
        size_t n = 0;
        while (p[n] != '\0' && p[n] != '"' && n + 1 < sizeof(code)) {
            code[n] = p[n];
            n++;
        }
        code[n] = '\0';
        return code;
    }
    return "";
}

static void make_cfg(dl_peer_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->short_id, sizeof(cfg->short_id), "defc");
    snprintf(cfg->fw, sizeof(cfg->fw), "passport-pilot/e83048d");
    snprintf(cfg->entry_url, sizeof(cfg->entry_url),
             "https://api.szbolent.com/j/x?short_id=defc");
    cfg->screen_w = 240;
    cfg->screen_h = 320;
    cfg->keys = 3;
    cfg->psram = false;
}

static void feed_sink(const uint8_t *frame, size_t len, void *user)
{
    feed_ctx_t *ctx = (feed_ctx_t *)user;
    static char buffer[DL_FRAME_MAX_BYTES];
    if (ctx == NULL || ctx->session == NULL || len >= sizeof(buffer)) {
        return;
    }
    memcpy(buffer, frame, len);
    buffer[len] = '\0';
    dl_session_handle_frame(ctx->session, buffer, len, ctx->now_ms);
}

/* 按真实路径喂字节：分帧器 → 会话 */
static void feed(dl_session_t *session, dl_framer_t *framer,
                 const unsigned char *data, size_t len, uint32_t now_ms)
{
    feed_ctx_t ctx = {session, now_ms};
    dl_framer_push(framer, data, len, now_ms, feed_sink, &ctx);
}

static void setup(dl_session_t *session, dl_framer_t *framer, outbox_t *out)
{
    dl_peer_config_t cfg;
    make_cfg(&cfg);
    memset(out, 0, sizeof(*out));
    dl_session_init(session, &cfg, capture_send, out);
    dl_framer_init(framer, 0);
}

static const unsigned char *vector_raw(const char *id, size_t *len)
{
    for (size_t i = 0; i < dl_frame_vector_count; i++) {
        if (strcmp(dl_frame_vectors[i].id, id) == 0) {
            *len = dl_frame_vectors[i].len;
            return dl_frame_vectors[i].data;
        }
    }
    *len = 0;
    return NULL;
}

static const unsigned char *error_raw(const char *id, size_t *len)
{
    for (size_t i = 0; i < dl_error_vector_count; i++) {
        if (strcmp(dl_error_vectors[i].id, id) == 0) {
            *len = dl_error_vectors[i].len;
            return dl_error_vectors[i].data;
        }
    }
    *len = 0;
    return NULL;
}

/*
 * 按 id 取帧向量并喂入。
 * 注意不要写成 feed(..., vector_raw(id, &len), len, ...)：
 * C 的实参求值顺序未定义，len 可能在 vector_raw 之前就被读成 0。
 */
static void feed_frame_vector(dl_session_t *session, dl_framer_t *framer,
                              const char *id, uint32_t now_ms)
{
    size_t len = 0;
    const unsigned char *raw = vector_raw(id, &len);
    if (raw == NULL) {
        printf("  ERROR 向量缺失: %s\n", id);
        g_failures++;
        return;
    }
    feed(session, framer, raw, len, now_ms);
}

static void feed_error_vector(dl_session_t *session, dl_framer_t *framer,
                              const char *id, uint32_t now_ms)
{
    size_t len = 0;
    const unsigned char *raw = error_raw(id, &len);
    if (raw == NULL) {
        printf("  ERROR 向量缺失: %s\n", id);
        g_failures++;
        return;
    }
    feed(session, framer, raw, len, now_ms);
}

static void test_hello_handshake(void)
{
    printf("[hello] 握手\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);

    dl_session_on_connected(&session, 1000);
    expect_true(session.state == DL_STATE_CONNECTED, "连接后 CONNECTED", "");

    feed_frame_vector(&session, &framer, "hello_basic", 1100);

    expect_true(session.state == DL_STATE_BOUND, "hello 后 BOUND",
                dl_session_state_name(session.state));

    const char *ack = last_of_type(&out, "hello_ack");
    expect_true(ack != NULL, "回 hello_ack", "");
    if (ack != NULL) {
        expect_true(strstr(ack, "\"short_id\":\"defc\"") != NULL, "short_id 正确", "");
        expect_true(strstr(ack, "\"proto\":[1]") != NULL, "proto=[1]", "");
        expect_true(strstr(ack, "\"m\":\"a1b2c3d4\"") != NULL, "m 回显", "");
        expect_true(strstr(ack, "\"psram\":false") != NULL, "psram=false", "");
        expect_true(strlen(ack) < DL_FRAME_MAX_BYTES, "帧不超过 1024B", "");
    }
}

static void test_result_show(void)
{
    printf("[result_show] 下发与 ack\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);

    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);
    feed_frame_vector(&session, &framer, "result_show_codecare", 1200);

    expect_true(session.state == DL_STATE_SHOWING, "下发后 SHOWING",
                dl_session_state_name(session.state));
    expect_true(strstr(session.display.headline, "签到成功") != NULL,
                "headline 解析正确", session.display.headline);
    expect_true(session.display.line_count == 2, "lines 数量=2", "");
    expect_true(session.display.ttl_s == 120, "ttl_s=120", "");

    const char *ack = last_of_type(&out, "result_ack");
    expect_true(ack != NULL && strstr(ack, "\"shown\":true") != NULL,
                "result_ack shown=true", "");
    expect_true(dl_session_display_valid(&session, 1200), "TTL 内可见", "");

    dl_display_t copy;
    expect_true(dl_session_display_copy(&session, 1200, &copy), "可复制显示内容", "");
    expect_true(strcmp(copy.headline, session.display.headline) == 0,
                "复制内容一致", copy.headline);
}

static void test_result_busy(void)
{
    printf("[busy] SHOWING 期间再次下发\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);

    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);
    feed_frame_vector(&session, &framer, "result_show_codecare", 1200);

    const size_t acks_before = out.count;
    feed_frame_vector(&session, &framer, "result_show_codecare", 1300);

    expect_true(strcmp(last_err_code(&out), "BUSY") == 0, "回 BUSY",
                last_err_code(&out));
    expect_true(out.count == acks_before + 1, "只新增 err 帧", "");
    expect_true(session.state == DL_STATE_SHOWING, "保持 SHOWING",
                dl_session_state_name(session.state));
    expect_true(dl_session_display_valid(&session, 1300), "原有内容不丢失", "");
}

static void test_error_vectors(void)
{
    printf("[errors] 向量 err.code\n");

    {
        dl_session_t session;
        dl_framer_t framer;
        outbox_t out;
        setup(&session, &framer, &out);
        dl_session_on_connected(&session, 1000);
        feed_frame_vector(&session, &framer, "hello_basic", 1100);
        feed_error_vector(&session, &framer, "unknown_type", 1200);
        expect_true(strcmp(last_err_code(&out), "UNKNOWN_TYPE") == 0, "UNKNOWN_TYPE",
                    last_err_code(&out));
        expect_true(session.state != DL_STATE_FAULT, "单次错误不断链", "");
    }

    {
        dl_session_t session;
        dl_framer_t framer;
        outbox_t out;
        setup(&session, &framer, &out);
        dl_session_on_connected(&session, 1000);
        feed_error_vector(&session, &framer, "not_ready_before_hello", 1100);
        expect_true(strcmp(last_err_code(&out), "NOT_READY") == 0, "NOT_READY",
                    last_err_code(&out));
    }

    {
        dl_session_t session;
        dl_framer_t framer;
        outbox_t out;
        setup(&session, &framer, &out);
        dl_session_on_connected(&session, 1000);
        feed_error_vector(&session, &framer, "proto_unsupported", 1100);
        expect_true(strcmp(last_err_code(&out), "PROTO_UNSUPPORTED") == 0,
                    "PROTO_UNSUPPORTED", last_err_code(&out));
        expect_true(session.state == DL_STATE_FAULT, "版本不交集直接 FAULT", "");
        expect_true(dl_session_wants_disconnect(&session), "请求断链", "");
    }

    {
        dl_session_t session;
        dl_framer_t framer;
        outbox_t out;
        setup(&session, &framer, &out);
        dl_session_on_connected(&session, 1000);
        feed_error_vector(&session, &framer, "bad_json", 1100);
        expect_true(strcmp(last_err_code(&out), "BAD_JSON") == 0, "BAD_JSON",
                    last_err_code(&out));
    }
}

static void test_fault_limit(void)
{
    printf("[fault] 三次错误后进入 FAULT\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);

    uint32_t now = 1200;
    for (int i = 0; i < 3; i++) {
        feed_error_vector(&session, &framer, "unknown_type", now);
        now += 10;
    }
    expect_true(session.state == DL_STATE_FAULT, "第三次后 FAULT",
                dl_session_state_name(session.state));
    expect_true(dl_session_wants_disconnect(&session), "请求断链", "");
}

static void test_hello_timeout(void)
{
    printf("[timeout] 未收到 hello\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);

    dl_session_tick(&session, 1000 + DL_HELLO_TIMEOUT_MS - 1);
    expect_true(session.state == DL_STATE_CONNECTED, "9999ms 仍等待", "");

    dl_session_tick(&session, 1000 + DL_HELLO_TIMEOUT_MS);
    expect_true(session.state == DL_STATE_FAULT, "10000ms 超时 FAULT", "");
}

static void test_ping_keepalive(void)
{
    printf("[keepalive] 保活\n");

    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);

    const size_t before = out.count;
    dl_session_tick(&session, 1100 + DL_PING_INTERVAL_MS);
    expect_true(out.count == before + 1 && last_of_type(&out, "ping") != NULL,
                "空闲 10s 发 ping", "");

    uint32_t now = 1100 + DL_PING_INTERVAL_MS;
    for (uint32_t i = 0; i < DL_PING_MISS_LIMIT; i++) {
        now += DL_PING_INTERVAL_MS;
        dl_session_tick(&session, now);
    }
    expect_true(session.state == DL_STATE_FAULT, "连续丢 pong 后 FAULT",
                dl_session_state_name(session.state));

    dl_session_t session2;
    dl_framer_t framer2;
    outbox_t out2;
    setup(&session2, &framer2, &out2);
    dl_session_on_connected(&session2, 1000);
    feed_frame_vector(&session2, &framer2, "hello_basic", 1100);
    dl_session_tick(&session2, 1100 + DL_PING_INTERVAL_MS);
    dl_session_tick(&session2, 1100 + 2 * DL_PING_INTERVAL_MS);
    static const unsigned char pong[] =
        "{\"v\":1,\"t\":\"pong\",\"m\":\"00000001\",\"d\":{}}\n";
    feed(&session2, &framer2, pong, sizeof(pong) - 1, 1100 + 3 * DL_PING_INTERVAL_MS);
    expect_true(session2.ping_missed == 0, "pong 清零丢包计数", "");
}

static void test_display_ttl(void)
{
    printf("[ttl] 显示过期回落 BOUND\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);
    feed_frame_vector(&session, &framer, "result_show_codecare", 1200);

    dl_session_tick(&session, 1200 + 119000);
    expect_true(dl_session_display_valid(&session, 1200 + 119000), "119s 内仍显示", "");

    dl_session_tick(&session, 1200 + 120000);
    expect_true(!dl_session_display_valid(&session, 1200 + 120000), "120s 后清除", "");
    expect_true(session.state == DL_STATE_BOUND, "回落 BOUND",
                dl_session_state_name(session.state));
}

static void test_err_codes(void)
{
    printf("[errors] FRAME_TOO_LARGE / MTU_TOO_SMALL\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);

    dl_session_handle_codec_error(&session, 1200);
    expect_true(strcmp(last_err_code(&out), "FRAME_TOO_LARGE") == 0,
                "帧超长回 FRAME_TOO_LARGE", last_err_code(&out));

    size_t before = out.count;
    dl_session_note_mtu(&session, 23, 1300);
    expect_true(out.count == before + 1 &&
                strcmp(last_err_code(&out), "MTU_TOO_SMALL") == 0,
                "MTU<64 回 MTU_TOO_SMALL", last_err_code(&out));

    before = out.count;
    dl_session_note_mtu(&session, 23, 1400);
    dl_session_note_mtu(&session, 247, 1500);
    expect_true(out.count == before, "MTU 告警只发一次", "");
}

static void test_invalid_payload(void)
{
    printf("[validate] 越界内容被拒\n");
    dl_session_t session;
    dl_framer_t framer;
    outbox_t out;
    setup(&session, &framer, &out);
    dl_session_on_connected(&session, 1000);
    feed_frame_vector(&session, &framer, "hello_basic", 1100);

    static const unsigned char too_long[] =
        "{\"v\":1,\"t\":\"result_show\",\"m\":\"00000010\",\"d\":{\"kind\":\"jobfair.checkin\","
        "\"status\":\"ok\",\"headline\":\"这是一个明显超过二十四个字符上限的标题内容用来验证\","
        "\"lines\":[],\"ttl_s\":60}}\n";
    feed(&session, &framer, too_long, sizeof(too_long) - 1, 1200);

    const char *ack = last_of_type(&out, "result_ack");
    expect_true(ack != NULL && strstr(ack, "\"shown\":false") != NULL, "ack shown=false", "");
    expect_true(strcmp(last_err_code(&out), "BAD_JSON") == 0, "报 BAD_JSON",
                last_err_code(&out));
    expect_true(!dl_session_display_valid(&session, 1200), "不显示越界内容", "");

    static const unsigned char bad_ttl[] =
        "{\"v\":1,\"t\":\"result_show\",\"m\":\"00000011\",\"d\":{\"kind\":\"jobfair.checkin\","
        "\"status\":\"ok\",\"headline\":\"ok\",\"lines\":[\"1\"],\"ttl_s\":5}}\n";
    feed(&session, &framer, bad_ttl, sizeof(bad_ttl) - 1, 1300);
    expect_true(!dl_session_display_valid(&session, 1300), "ttl 越界不显示", "");
}

int main(void)
{
    printf("device-link-v1 设备侧状态机主机测试\n\n");

    test_hello_handshake();
    printf("\n");
    test_result_show();
    printf("\n");
    test_result_busy();
    printf("\n");
    test_error_vectors();
    printf("\n");
    test_fault_limit();
    printf("\n");
    test_hello_timeout();
    printf("\n");
    test_ping_keepalive();
    printf("\n");
    test_display_ttl();
    printf("\n");
    test_invalid_payload();
    printf("\n");
    test_err_codes();

    printf("\n合计 %d 项检查，失败 %d 项\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
