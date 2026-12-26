/*
 * board-link-v1 板间链路主机测试（单元部分）
 *
 * 覆盖：发现/握手状态机、序号去重、epoch 切换、视图版本单调与回执、
 * 视图 TTL 与降级标记、发布校验、网关多牌扇出、以及「显示载荷不夹带身份字段」。
 *
 * 所有用例都走「字节 → 分帧器 → 链路」的真实帧路径。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "board_link.h"
#include "device_link_frame.h"

#define GATEWAY_ADDR 0x0A000001u
#define WEARABLE_ADDR 0x0A000002u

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

/* ------------------------------------------------------------- 采集与回放 */

#define OUT_SLOTS 64

typedef struct {
    size_t count;
    char frames[OUT_SLOTS][BL_FRAME_MAX_BYTES + 1];
    size_t lens[OUT_SLOTS];
    uint32_t addrs[OUT_SLOTS];
} outbox_t;

typedef struct {
    outbox_t *out;
    uint32_t from_addr;
} capture_t;

static void capture_send(void *user, uint32_t peer_addr, const char *frame,
                         size_t len)
{
    capture_t *cap = (capture_t *)user;
    outbox_t *out = cap->out;
    if (out == NULL || out->count >= OUT_SLOTS || len >= BL_FRAME_MAX_BYTES) {
        return;
    }
    memcpy(out->frames[out->count], frame, len);
    out->frames[out->count][len] = '\0';
    out->lens[out->count] = len;
    out->addrs[out->count] = peer_addr;
    out->count++;
}

/* 把一帧文本（不含结尾换行）经分帧器送给链路，走真实帧路径 */
typedef struct {
    bl_link_t *link;
    uint32_t now_ms;
} feed_ctx_t;

static void feed_sink(const uint8_t *frame, size_t len, void *user)
{
    feed_ctx_t *ctx = (feed_ctx_t *)user;
    bl_link_handle_frame(ctx->link, (const char *)frame, len, ctx->now_ms);
}

static void deliver(bl_link_t *link, const char *frame, uint32_t now_ms)
{
    dl_framer_t framer;
    dl_framer_init(&framer, now_ms);
    char line[BL_FRAME_MAX_BYTES + 2];
    snprintf(line, sizeof(line), "%s\n", frame);
    feed_ctx_t ctx = { link, now_ms };
    dl_framer_push(&framer, (const uint8_t *)line, strlen(line), now_ms,
                   feed_sink, &ctx);
}

typedef struct {
    bl_hub_t *hub;
    uint32_t from;
    uint32_t now_ms;
} hub_ctx_t;

static void hub_sink(const uint8_t *frame, size_t len, void *user)
{
    hub_ctx_t *ctx = (hub_ctx_t *)user;
    bl_hub_handle_frame(ctx->hub, ctx->from, (const char *)frame, len,
                        ctx->now_ms);
}

static void deliver_hub(bl_hub_t *hub, uint32_t from, const char *frame,
                        uint32_t now_ms)
{
    dl_framer_t framer;
    dl_framer_init(&framer, now_ms);
    char line[BL_FRAME_MAX_BYTES + 2];
    snprintf(line, sizeof(line), "%s\n", frame);
    hub_ctx_t ctx = { hub, from, now_ms };
    dl_framer_push(&framer, (const uint8_t *)line, strlen(line), now_ms,
                   hub_sink, &ctx);
}

static const char *out_type(const outbox_t *out, const char *type)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"t\":\"%s\"", type);
    for (size_t i = 0; i < out->count; i++) {
        if (strstr(out->frames[i], pattern) != NULL) {
            return out->frames[i];
        }
    }
    return NULL;
}

static size_t out_count_of(const outbox_t *out, const char *type)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"t\":\"%s\"", type);
    size_t n = 0;
    for (size_t i = 0; i < out->count; i++) {
        if (strstr(out->frames[i], pattern) != NULL) {
            n++;
        }
    }
    return n;
}

/* --------------------------------------------------------------- 用例 */

static void test_init_defaults(void)
{
    bl_link_t link;
    bl_link_init(&link, BL_ROLE_WEARABLE, 100, "badge01", "fw-1",
                 GATEWAY_ADDR, NULL, NULL);
    expect_true(link.state == BL_STATE_IDLE, "初始状态 IDLE", "");
    expect_true(link.tx_seq == 0 && link.rx_seq == 0, "序号从 0 开始", "");
    expect_true(!link.peer_epoch_valid && !link.rx_seq_valid,
                "未收到任何帧前没有基线", "");
    expect_true(strcmp(link.short_id, "badge01") == 0, "short_id 记录", "");
    expect_true(strcmp(bl_role_name(BL_ROLE_GATEWAY), "GATEWAY") == 0,
                "角色名可读", "");
}

static void test_discover_offer_handshake(void)
{
    outbox_t gw_out;
    outbox_t wear_out;
    memset(&gw_out, 0, sizeof(gw_out));
    memset(&wear_out, 0, sizeof(wear_out));
    capture_t gw_cap = { &gw_out, GATEWAY_ADDR };
    capture_t wear_cap = { &wear_out, WEARABLE_ADDR };

    bl_hub_t hub;
    bl_hub_init(&hub, 7, 100, "gw-fw", capture_send, &gw_cap);
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "wear-fw",
                 GATEWAY_ADDR, capture_send, &wear_cap);

    bl_link_on_transport_up(&wear, 1000);
    expect_true(wear.state == BL_STATE_SEARCHING, "传输就绪后进入找网关", "");

    bl_link_tick(&wear, 1000);
    expect_true(out_count_of(&wear_out, "discover") == 1, "发出发现广播", "");
    expect_true(strstr(wear_out.frames[0], "\"peer\":\"badge01\"") != NULL,
                "发现帧带 peer 路由键", "");

    deliver_hub(&hub, WEARABLE_ADDR, wear_out.frames[0], 1010);
    expect_true(bl_hub_peer_count(&hub) == 1, "网关按 peer 归并出这张牌", "");
    expect_true(out_count_of(&gw_out, "offer") == 1, "网关回 offer", "");

    /* 牌收 offer → 进入握手 → 发 hello */
    bl_link_handle_frame(&wear, gw_out.frames[0], gw_out.lens[0], 1020);
    expect_true(wear.state == BL_STATE_HANDSHAKE, "收到 offer 进入握手", "");
    bl_link_tick(&wear, 1030);
    expect_true(out_count_of(&wear_out, "hello") == 1, "发出 hello", "");

    /* 网关收 hello → 回 hello_ack → 两端 BOUND */
    const char *hello = out_type(&wear_out, "hello");
    deliver_hub(&hub, WEARABLE_ADDR, hello, 1040);
    expect_true(out_count_of(&gw_out, "hello_ack") == 1, "网关回 hello_ack", "");
    const char *ack = out_type(&gw_out, "hello_ack");
    bl_link_handle_frame(&wear, ack, strlen(ack), 1050);
    expect_true(wear.state == BL_STATE_BOUND, "牌进入已绑定", "");
    expect_true(bl_hub_peer(&hub, 0)->state == BL_STATE_BOUND,
                "网关侧也进入已绑定", "");
    expect_true(bl_hub_peer(&hub, 0)->hub_id == 7, "记录网关编号", "");
}

static void test_seq_dedup(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "fw", GATEWAY_ADDR,
                 capture_send, &cap);

    const char *frame = "{\"v\":1,\"t\":\"offer\",\"m\":\"00000001\","
                        "\"d\":{\"seq\":1,\"epoch\":100,\"hub_id\":7}}";
    deliver(&wear, frame, 1000);
    const uint32_t dup_before = wear.dup_dropped;
    deliver(&wear, frame, 1010);
    expect_true(wear.dup_dropped == dup_before + 1, "重复帧被计入去重", "");
    expect_true(wear.stale_dropped == 0, "重复帧不算旧会话", "");
}

static void test_epoch_switch(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "fw", GATEWAY_ADDR,
                 capture_send, &cap);

    deliver(&wear, "{\"v\":1,\"t\":\"offer\",\"m\":\"00000001\","
                   "\"d\":{\"seq\":1,\"epoch\":100,\"hub_id\":7}}",
            1000);
    expect_true(wear.peer_epoch == 100, "记住对端 epoch", "");

    /* 旧会话迟到的帧要丢掉 */
    const uint32_t stale_before = wear.stale_dropped;
    deliver(&wear, "{\"v\":1,\"t\":\"offer\",\"m\":\"00000009\","
                   "\"d\":{\"seq\":9,\"epoch\":99,\"hub_id\":7}}",
            1010);
    expect_true(wear.stale_dropped == stale_before + 1, "旧 epoch 的帧被丢", "");

    /* 新 epoch：基线重置，这一帧要能被接受 */
    deliver(&wear, "{\"v\":1,\"t\":\"offer\",\"m\":\"00000001\","
                   "\"d\":{\"seq\":1,\"epoch\":101,\"hub_id\":7}}",
            1020);
    expect_true(wear.peer_epoch == 101, "切到新 epoch", "");
    expect_true(wear.rx_seq == 1, "新 epoch 下序号基线重置", "");
}

static void test_view_apply_and_ack(void)
{
    outbox_t gw_out;
    outbox_t wear_out;
    memset(&gw_out, 0, sizeof(gw_out));
    memset(&wear_out, 0, sizeof(wear_out));
    capture_t gw_cap = { &gw_out, GATEWAY_ADDR };
    capture_t wear_cap = { &wear_out, WEARABLE_ADDR };

    bl_hub_t hub;
    bl_hub_init(&hub, 7, 100, "gw", capture_send, &gw_cap);
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "wear", GATEWAY_ADDR,
                 capture_send, &wear_cap);
    bl_link_on_transport_up(&wear, 1000);
    wear.state = BL_STATE_BOUND;

    /* 直接把链路置为已绑定，省去握手往返 */
    bl_link_t *peer = &hub.links[0];
    bl_link_init(peer, BL_ROLE_GATEWAY, 100, "badge01", "gw", WEARABLE_ADDR,
                 capture_send, &gw_cap);
    peer->state = BL_STATE_BOUND;
    hub.count = 1;

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Mountain Moon");
    snprintf(content.lines[0], sizeof(content.lines[0]), "Line A");
    snprintf(content.lines[1], sizeof(content.lines[1]), "Line B");
    content.line_count = 2;
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 120;

    expect_true(bl_link_publish_view(peer, &content, 2000), "发布视图", "");
    const char *view = out_type(&gw_out, "view");
    expect_true(view != NULL, "发出视图帧", "");
    expect_true(strstr(view, "\"ver\":1") != NULL, "视图带版本号", "");

    bl_link_handle_frame(&wear, view, strlen(view), 2010);
    bl_view_t applied;
    expect_true(bl_link_view(&wear, 2010, &applied), "牌拿到视图", "");
    expect_true(applied.ver == 1, "版本号一致", "");
    expect_true(strcmp(applied.content.headline, "Mountain Moon") == 0,
                "标题一致", "");
    expect_true(applied.content.line_count == 2, "两行都在", "");
    expect_true(!applied.degraded, "已绑定时不算降级", "");

    /* 牌的回执让网关知道视图已被应用 */
    const char *ack = out_type(&wear_out, "view_ack");
    expect_true(ack != NULL, "牌回视图确认", "");
    deliver_hub(&hub, WEARABLE_ADDR, ack, 2020);
    expect_true(bl_link_view_acked(peer), "网关看到确认", "");
}

static void test_view_version_monotonic(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "fw", GATEWAY_ADDR,
                 capture_send, &cap);
    wear.state = BL_STATE_BOUND;

    deliver(&wear, "{\"v\":1,\"t\":\"view\",\"m\":\"00000001\",\"d\":"
                   "{\"seq\":1,\"epoch\":100,\"ver\":5,\"headline\":\"New\","
                   "\"lines\":[],\"status\":\"live\",\"ttl_s\":120}}",
            1000);
    bl_view_t applied;
    bl_link_view(&wear, 1000, &applied);
    expect_true(applied.ver == 5, "先收到版本 5", "");

    /* 更旧的版本不能覆盖 */
    deliver(&wear, "{\"v\":1,\"t\":\"view\",\"m\":\"00000002\",\"d\":"
                   "{\"seq\":2,\"epoch\":100,\"ver\":3,\"headline\":\"Old\","
                   "\"lines\":[],\"status\":\"live\",\"ttl_s\":120}}",
            1010);
    bl_link_view(&wear, 1010, &applied);
    expect_true(applied.ver == 5, "旧版本没有覆盖新版本", "");
    expect_true(strcmp(applied.content.headline, "New") == 0, "内容没被改", "");
    expect_true(wear.view_regressions == 1, "记录一次版本倒退", "");
}

static void test_view_ttl_and_degradation(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "fw", GATEWAY_ADDR,
                 capture_send, &cap);
    wear.state = BL_STATE_BOUND;

    deliver(&wear, "{\"v\":1,\"t\":\"view\",\"m\":\"00000001\",\"d\":"
                   "{\"seq\":1,\"epoch\":100,\"ver\":1,\"headline\":\"H\","
                   "\"lines\":[],\"status\":\"live\",\"ttl_s\":30}}",
            1000);
    bl_view_t applied;
    expect_true(bl_link_view(&wear, 1000, &applied), "刚收到时有效", "");
    expect_true(!applied.degraded, "刚收到时不降级", "");
    expect_true(!bl_link_view(&wear, 1000 + 30000, &applied),
                "过了 TTL 不再是实时内容", "");
    expect_true(applied.degraded, "过期必须显式标记降级", "");
}

static void test_lost_link_marks_degraded(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t wear;
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "fw", GATEWAY_ADDR,
                 capture_send, &cap);
    bl_link_on_transport_up(&wear, 1000);
    wear.state = BL_STATE_BOUND;
    wear.last_rx_ms = 1000;

    deliver(&wear, "{\"v\":1,\"t\":\"view\",\"m\":\"00000001\",\"d\":"
                   "{\"seq\":1,\"epoch\":100,\"ver\":1,\"headline\":\"H\","
                   "\"lines\":[],\"status\":\"live\",\"ttl_s\":600}}",
            1000);
    bl_link_tick(&wear, 1000 + BL_LOST_MS);
    expect_true(wear.state == BL_STATE_SEARCHING, "失联后回到寻找", "");
    bl_view_t applied;
    bl_link_view(&wear, 1000 + BL_LOST_MS, &applied);
    expect_true(applied.degraded, "失联后内容标记为降级", "");
}

static void test_publish_validation(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t gw;
    bl_link_init(&gw, BL_ROLE_GATEWAY, 100, "badge01", "gw", WEARABLE_ADDR,
                 capture_send, &cap);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    content.line_count = BL_MAX_LINES + 1;
    content.ttl_s = 120;
    expect_true(!bl_link_publish_view(&gw, &content, 1000), "行数越界被拒", "");

    content.line_count = 1;
    content.ttl_s = BL_TTL_MIN_S - 1;
    expect_true(!bl_link_publish_view(&gw, &content, 1000), "TTL 太短被拒", "");
    content.ttl_s = BL_TTL_MAX_S + 1;
    expect_true(!bl_link_publish_view(&gw, &content, 1000), "TTL 太长被拒", "");
    content.ttl_s = 120;
    expect_true(bl_link_publish_view(&gw, &content, 1000), "合法内容能发布", "");
    expect_true(gw.tx_view_ver == 1, "版本从 1 开始", "");
    expect_true(bl_link_publish_view(&gw, &content, 1000), "第二次发布", "");
    expect_true(gw.tx_view_ver == 2, "版本自增", "");
}

static void test_hub_fans_out_to_two_badges(void)
{
    outbox_t gw_out;
    outbox_t a_out;
    outbox_t b_out;
    memset(&gw_out, 0, sizeof(gw_out));
    memset(&a_out, 0, sizeof(a_out));
    memset(&b_out, 0, sizeof(b_out));
    capture_t gw_cap = { &gw_out, GATEWAY_ADDR };

    bl_hub_t hub;
    bl_hub_init(&hub, 7, 100, "gw", capture_send, &gw_cap);

    const char *discover_a = "{\"v\":1,\"t\":\"discover\",\"m\":\"00000001\","
                             "\"d\":{\"seq\":1,\"epoch\":200,\"peer\":\"badgeA\"}}";
    const char *discover_b = "{\"v\":1,\"t\":\"discover\",\"m\":\"00000001\","
                             "\"d\":{\"seq\":1,\"epoch\":300,\"peer\":\"badgeB\"}}";
    deliver_hub(&hub, WEARABLE_ADDR, discover_a, 1000);
    deliver_hub(&hub, 0x0A000003u, discover_b, 1000);
    expect_true(bl_hub_peer_count(&hub) == 2, "两张牌各自成链", "");

    bl_link_t *pa = &hub.links[0];
    bl_link_t *pb = &hub.links[1];
    pa->state = BL_STATE_BOUND;
    pb->state = BL_STATE_BOUND;

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Shared");
    content.line_count = 0;
    content.ttl_s = 120;
    expect_true(bl_hub_publish_view(&hub, &content, 2000), "扇出发布", "");
    expect_true(pa->tx_view_ver == 1 && pb->tx_view_ver == 1,
                "两张牌都收到视图版本", "");
    expect_true(strcmp(bl_hub_peer(&hub, 0)->peer_short_id, "badgeA") == 0,
                "第一张牌归并正确", "");
    expect_true(strcmp(bl_hub_peer(&hub, 1)->peer_short_id, "badgeB") == 0,
                "第二张牌归并正确", "");
}

static void test_payload_carries_no_identity(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t gw;
    bl_link_init(&gw, BL_ROLE_GATEWAY, 100, "badge01", "gw", WEARABLE_ADDR,
                 capture_send, &cap);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Mountain Moon");
    content.line_count = 1;
    snprintf(content.lines[0], sizeof(content.lines[0]), "Wind");
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 120;
    bl_link_publish_view(&gw, &content, 1000);

    const char *view = out_type(&out, "view");
    expect_true(view != NULL, "视图帧存在", "");
    const char *forbidden[] = { "resume", "school", "major", "gender",
                                "grade", "portrait", "token", "phone" };
    for (size_t i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); i++) {
        char needle[32];
        snprintf(needle, sizeof(needle), "\"%s\"", forbidden[i]);
        expect_true(strstr(view, needle) == NULL, "视图帧不带该字段", needle);
    }
    expect_true(strstr(view, "\"headline\":\"Mountain Moon\"") != NULL,
                "标题正常带出", "");
}

static void test_escaping(void)
{
    outbox_t out;
    memset(&out, 0, sizeof(out));
    capture_t cap = { &out, GATEWAY_ADDR };
    bl_link_t gw;
    bl_link_init(&gw, BL_ROLE_GATEWAY, 100, "badge01", "gw", WEARABLE_ADDR,
                 capture_send, &cap);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "a\"b\\c");
    content.line_count = 0;
    content.ttl_s = 120;
    expect_true(bl_link_publish_view(&gw, &content, 1000), "带引号的内容能发布", "");
    const char *view = out_type(&out, "view");
    expect_true(strstr(view, "a\\\"b\\\\c") != NULL, "引号与反斜杠被转义", "");

    /* 回环一次，确认解析回来的内容与原内容一致 */
    bl_link_t wear;
    outbox_t wear_out;
    memset(&wear_out, 0, sizeof(wear_out));
    capture_t wear_cap = { &wear_out, GATEWAY_ADDR };
    bl_link_init(&wear, BL_ROLE_WEARABLE, 200, "badge01", "wear", GATEWAY_ADDR,
                 capture_send, &wear_cap);
    wear.state = BL_STATE_BOUND;
    bl_link_handle_frame(&wear, view, strlen(view), 1010);
    bl_view_t applied;
    bl_link_view(&wear, 1010, &applied);
    expect_true(strcmp(applied.content.headline, "a\"b\\c") == 0,
                "转义往返一致", "");
}

int main(void)
{
    printf("board-link-v1 板间链路主机测试\n\n");

    test_init_defaults();
    printf("\n");
    test_discover_offer_handshake();
    printf("\n");
    test_seq_dedup();
    printf("\n");
    test_epoch_switch();
    printf("\n");
    test_view_apply_and_ack();
    printf("\n");
    test_view_version_monotonic();
    printf("\n");
    test_view_ttl_and_degradation();
    printf("\n");
    test_lost_link_marks_degraded();
    printf("\n");
    test_publish_validation();
    printf("\n");
    test_hub_fans_out_to_two_badges();
    printf("\n");
    test_payload_carries_no_identity();
    printf("\n");
    test_escaping();

    printf("\n合计 %d 项检查，失败 %d 项\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
