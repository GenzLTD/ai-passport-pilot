/*
 * board-link-v1 板间链路仿真：#12 的验收判据
 *
 * 判据（issue #12）：「Wi-Fi STA + UDP 中继完成发现保活、序号/epoch/视图同步；
 * 主机仿真 10% 丢包 + 1% 重复下视图一致」。
 *
 * 本文件跑的就是这条判据：链路上每一跳都可能丢包、重复、乱序，
 * 最后两端对「当前视图」的看法必须一致。
 *
 * 场景：
 *   1. 牌上线 → 发现 → 网关 offer → hello/hello_ack → 绑定
 *   2. 网关发布视图 v1，跑一段仿真，两端视图必须一致
 *   3. 网关发布视图 v2（内容变了），再跑一段，两端视图必须一致
 *   4. 网关掉线，牌必须显式降级，不能把旧结果当作当前动态回声
 *   5. 网关回来，牌自动重连并把视图追平
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "board_link.h"
#include "board_link_sim.h"
#include "device_link_frame.h"

#define GATEWAY_ADDR 0x0A000001u
#define WEARABLE_ADDR 0x0A000002u
#define STEP_MS 10u
#define LOSS_PCT 10
#define DUP_PCT 1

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

/* ------------------------------------------------------------- 仿真环境 */

typedef struct {
    bl_sim_t sim;
    uint32_t now_ms;
    uint32_t gateway_addr;
    uint32_t wearable_addr;
    bl_hub_t hub;
    bl_link_t wear;
    dl_framer_t hub_framer;
    dl_framer_t wear_framer;
    uint32_t hub_from_addr;
    uint32_t wear_from_addr;
    bool gw_muted; /* 网关掉线：它发的帧一律不进信道 */
} sim_env_t;

static void sim_send(void *user, uint32_t peer_addr, const char *frame,
                     size_t len)
{
    sim_env_t *env = (sim_env_t *)user;
    char line[BL_FRAME_MAX_BYTES + 2];
    if (len + 1 >= sizeof(line)) {
        return;
    }
    memcpy(line, frame, len);
    line[len] = '\n';
    bl_sim_send(&env->sim, env->now_ms, env->wear_from_addr, peer_addr, line,
                len + 1);
}

static void sim_send_gw(void *user, uint32_t peer_addr, const char *frame,
                        size_t len)
{
    sim_env_t *env = (sim_env_t *)user;
    if (env->gw_muted) {
        return;
    }
    char line[BL_FRAME_MAX_BYTES + 2];
    if (len + 1 >= sizeof(line)) {
        return;
    }
    memcpy(line, frame, len);
    line[len] = '\n';
    bl_sim_send(&env->sim, env->now_ms, env->hub_from_addr, peer_addr, line,
                len + 1);
}

static void hub_sink(const uint8_t *frame, size_t len, void *user)
{
    sim_env_t *env = (sim_env_t *)user;
    bl_hub_handle_frame(&env->hub, env->hub_from_addr, (const char *)frame, len,
                        env->now_ms);
}

static void wear_sink(const uint8_t *frame, size_t len, void *user)
{
    sim_env_t *env = (sim_env_t *)user;
    bl_link_handle_frame(&env->wear, (const char *)frame, len, env->now_ms);
}

static void env_init(sim_env_t *env, uint32_t seed)
{
    memset(env, 0, sizeof(*env));
    bl_sim_init(&env->sim, seed, LOSS_PCT, DUP_PCT);
    env->gateway_addr = GATEWAY_ADDR;
    env->wearable_addr = WEARABLE_ADDR;
    env->hub_from_addr = GATEWAY_ADDR;
    env->wear_from_addr = WEARABLE_ADDR;

    bl_hub_init(&env->hub, 7, 100, "gw-fw", sim_send_gw, env);
    bl_link_init(&env->wear, BL_ROLE_WEARABLE, 200, "badge01", "wear-fw",
                 GATEWAY_ADDR, sim_send, env);
    bl_link_on_transport_up(&env->wear, 0);
    dl_framer_init(&env->hub_framer, 0);
    dl_framer_init(&env->wear_framer, 0);
}

/* 推进仿真：交付到达的数据报，然后驱动两端 */
static void env_step(sim_env_t *env, uint32_t now_ms)
{
    env->now_ms = now_ms;
    bl_sim_pkt_t pkt;
    while (bl_sim_poll(&env->sim, now_ms, &pkt)) {
        if (pkt.to == GATEWAY_ADDR) {
            env->hub_from_addr = pkt.from;
            dl_framer_push(&env->hub_framer, (const uint8_t *)pkt.data, pkt.len,
                           now_ms, hub_sink, env);
        } else {
            env->wear_from_addr = pkt.from;
            dl_framer_push(&env->wear_framer, (const uint8_t *)pkt.data,
                           pkt.len, now_ms, wear_sink, env);
        }
    }
    bl_hub_tick(&env->hub, now_ms);
    bl_link_tick(&env->wear, now_ms);
}

static void env_run(sim_env_t *env, uint32_t from_ms, uint32_t duration_ms)
{
    for (uint32_t t = from_ms; t < from_ms + duration_ms; t += STEP_MS) {
        env_step(env, t);
    }
}

/* 把网关掉线：牌收不到任何帧 */
static void env_gateway_silent(sim_env_t *env, bool silent)
{
    env->gw_muted = silent;
}

/* 发布一版视图 */
static void publish(sim_env_t *env, const char *headline, uint32_t now_ms)
{
    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "%s", headline);
    content.line_count = 1;
    snprintf(content.lines[0], sizeof(content.lines[0]), "Line of %s",
             headline);
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 600;
    bl_hub_publish_view(&env->hub, &content, now_ms);
}

/* --------------------------------------------------------------- 断言工具 */

static bool views_match(const bl_view_t *a, const bl_view_t *b)
{
    if (a->ver != b->ver) {
        return false;
    }
    if (strcmp(a->content.headline, b->content.headline) != 0) {
        return false;
    }
    if (a->content.line_count != b->content.line_count) {
        return false;
    }
    for (uint8_t i = 0; i < a->content.line_count; i++) {
        if (strcmp(a->content.lines[i], b->content.lines[i]) != 0) {
            return false;
        }
    }
    return strcmp(a->content.status, b->content.status) == 0;
}

static const bl_link_t *gateway_peer(const sim_env_t *env)
{
    return bl_hub_peer(&env->hub, 0);
}

/* ------------------------------------------------------------------ 用例 */

static void test_converges_under_loss_and_dup(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE01u);

    /* 阶段一：发现保活与握手 */
    env_run(&env, 0, 4000);
    expect_true(env.wear.state == BL_STATE_BOUND, "牌完成绑定", "");
    expect_true(gateway_peer(&env) != NULL &&
                    gateway_peer(&env)->state == BL_STATE_BOUND,
                "网关侧也完成绑定", "");

    /*
     * 阶段二：连发多版视图，制造足够流量。
     * 第一个视图强制被丢一次（验证重发机制），第二个强制复制一次
     * （验证重复无害），其余走 10% 丢包 + 1% 复真的随机信道。
     */
    for (int i = 0; i < 8; i++) {
        char headline[32];
        snprintf(headline, sizeof(headline), "Verse %d", i + 1);
        if (i == 0) {
            bl_sim_force_loss(&env.sim, 1);
        } else if (i == 1) {
            bl_sim_force_dup(&env.sim, 1);
        }
        publish(&env, headline, 5000 + (uint32_t)i * 2000);
        env_run(&env, 5000 + (uint32_t)i * 2000, 2000);
    }

    char traffic[64];
    snprintf(traffic, sizeof(traffic), "共 %ld 帧", env.sim.sent);
    expect_true(env.sim.sent > 25, "链路上跑过了足够多的帧", traffic);
    expect_true(env.sim.dropped > 0, "信道确实丢了包", "");
    expect_true(env.sim.duplicated > 0, "信道确实复制了包", "");
    expect_true(env.wear.dup_dropped > 0, "重复帧被识别并丢弃", "");
    expect_true(env.wear.stale_dropped == 0, "没有把正常帧误判为旧会话", "");

    bl_view_t on_badge;
    bl_view_t on_gw;
    expect_true(bl_link_view(&env.wear, 21000, &on_badge), "牌拿到视图", "");
    expect_true(bl_link_view(gateway_peer(&env), 21000, &on_gw),
                "网关侧视图有效", "");
    expect_true(views_match(&on_badge, &on_gw), "两端视图一致", "");
    expect_true(on_badge.ver == 8, "版本号推进到最后一次发布", "");
    expect_true(strcmp(on_badge.content.headline, "Verse 8") == 0,
                "牌上显示的是最后一版", "");
    expect_true(!on_badge.degraded, "已绑定且未过期，不降级", "");
    expect_true(env.wear.view_regressions == 0, "视图版本没有倒退", "");
    expect_true(bl_link_view_acked(gateway_peer(&env)),
                "网关收到了视图确认", "");
}

static void test_forced_loss_is_recovered(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE11u);
    env_run(&env, 0, 4000);

    /* 第一版视图的帧全部丢掉：靠重发补回来 */
    bl_sim_force_loss(&env.sim, 4);
    publish(&env, "Lost Then Recovered", 5000);
    env_run(&env, 5000, 8000);

    bl_view_t on_badge;
    expect_true(bl_link_view(&env.wear, 13000, &on_badge),
                "丢包后靠重发把视图补回来了", "");
    expect_true(strcmp(on_badge.content.headline, "Lost Then Recovered") == 0,
                "补回来的正是那一版", "");
    expect_true(bl_link_view_acked(gateway_peer(&env)),
                "网关最终收到确认", "");
}

static void test_forced_dup_is_harmless(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE12u);
    env_run(&env, 0, 4000);

    /* 同一帧复制若干次：状态不能被带偏 */
    bl_sim_force_dup(&env.sim, 4);
    publish(&env, "Duplicated", 5000);
    env_run(&env, 5000, 8000);

    bl_view_t on_badge;
    bl_link_view(&env.wear, 13000, &on_badge);
    expect_true(strcmp(on_badge.content.headline, "Duplicated") == 0,
                "重复帧没有改坏内容", "");
    expect_true(on_badge.ver == 1, "版本没有被重复帧推高", "");
    expect_true(env.wear.view_regressions == 0, "重复帧不算版本倒退", "");
}

static void test_view_change_converges(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE02u);
    env_run(&env, 0, 8000);

    bl_view_content_t first;
    memset(&first, 0, sizeof(first));
    snprintf(first.headline, sizeof(first.headline), "Version One");
    first.line_count = 1;
    snprintf(first.lines[0], sizeof(first.lines[0]), "First line");
    snprintf(first.status, sizeof(first.status), "live");
    first.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &first, 9000);
    env_run(&env, 9000, 6000);

    bl_view_content_t second;
    memset(&second, 0, sizeof(second));
    snprintf(second.headline, sizeof(second.headline), "Version Two");
    second.line_count = 1;
    snprintf(second.lines[0], sizeof(second.lines[0]), "Second line");
    snprintf(second.status, sizeof(second.status), "live");
    second.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &second, 16000);
    env_run(&env, 16000, 8000);

    bl_view_t on_badge;
    bl_view_t on_gw;
    bl_link_view(&env.wear, 24000, &on_badge);
    bl_link_view(gateway_peer(&env), 24000, &on_gw);
    expect_true(views_match(&on_badge, &on_gw), "改内容后两端仍然一致", "");
    expect_true(on_badge.ver == 2, "版本号推进到 2", "");
    expect_true(strcmp(on_badge.content.headline, "Version Two") == 0,
                "牌上显示的是新内容", "");
    expect_true(env.wear.view_regressions == 0, "全程没有版本倒退", "");
}

static void test_loss_of_gateway_degrades_visibly(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE03u);
    env_run(&env, 0, 8000);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Poem");
    content.line_count = 0;
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &content, 9000);
    env_run(&env, 9000, 6000);

    /* 网关掉线：它不再发帧，牌只能靠超时判定失联 */
    env_gateway_silent(&env, true);
    const bl_link_t *peer = gateway_peer(&env);
    (void)peer;
    env_run(&env, 15000, 20000);

    expect_true(env.wear.state == BL_STATE_SEARCHING, "失联后回到寻找", "");
    bl_view_t on_badge;
    bl_link_view(&env.wear, 35000, &on_badge);
    expect_true(on_badge.degraded, "失联后内容被标记为降级", "");
    expect_true(!bl_link_view(&env.wear, 35000, &on_badge),
                "失联后不再当成实时内容", "");
}

static void test_reconnect_resyncs(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE04u);
    env_run(&env, 0, 8000);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Before");
    content.line_count = 0;
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &content, 9000);
    env_run(&env, 9000, 6000);

    /* 断线 20 秒：牌降级并进入寻找 */
    env_gateway_silent(&env, true);
    env_run(&env, 15000, 20000);
    expect_true(env.wear.state == BL_STATE_SEARCHING, "断线后牌在找网关", "");

    /* 网关回来：继续用同一个 epoch（未重启），牌应重新绑定并追平视图 */
    env_gateway_silent(&env, false);
    env_run(&env, 35000, 20000);
    expect_true(env.wear.state == BL_STATE_BOUND, "网关回来后牌自动重连", "");

    bl_view_t on_badge;
    bl_view_t on_gw;
    bl_link_view(&env.wear, 55000, &on_badge);
    bl_link_view(gateway_peer(&env), 55000, &on_gw);
    expect_true(views_match(&on_badge, &on_gw), "重连后两端视图重新一致", "");
    expect_true(!on_badge.degraded, "重连后不再降级", "");
}

static void test_gateway_restart_resets_epoch(void)
{
    sim_env_t env;
    env_init(&env, 0xC0FFEE05u);
    env_run(&env, 0, 8000);

    bl_view_content_t content;
    memset(&content, 0, sizeof(content));
    snprintf(content.headline, sizeof(content.headline), "Before Restart");
    content.line_count = 0;
    snprintf(content.status, sizeof(content.status), "live");
    content.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &content, 9000);
    env_run(&env, 9000, 6000);

    /* 网关重启：epoch 变大，牌必须把旧会话的帧当作过期 */
    env.hub.epoch = 101;
    for (uint8_t i = 0; i < env.hub.count; i++) {
        env.hub.links[i].epoch = 101;
    }
    env_run(&env, 15000, 20000);
    expect_true(env.wear.state == BL_STATE_BOUND, "重启后牌重新绑定", "");
    expect_true(env.wear.peer_epoch == 101, "牌接受了新 epoch", "");

    bl_view_content_t after;
    memset(&after, 0, sizeof(after));
    snprintf(after.headline, sizeof(after.headline), "After Restart");
    after.line_count = 0;
    snprintf(after.status, sizeof(after.status), "live");
    after.ttl_s = 600;
    bl_hub_publish_view(&env.hub, &after, 36000);
    env_run(&env, 36000, 10000);

    bl_view_t on_badge;
    bl_link_view(&env.wear, 46000, &on_badge);
    expect_true(strcmp(on_badge.content.headline, "After Restart") == 0,
                "重启后的新内容送达", "");
    expect_true(env.wear.view_regressions == 0, "换会话不算版本倒退", "");
}

int main(void)
{
    printf("board-link-v1 板间链路仿真（10%% 丢包 + 1%% 重复）\n\n");

    test_converges_under_loss_and_dup();
    printf("\n");
    test_forced_loss_is_recovered();
    printf("\n");
    test_forced_dup_is_harmless();
    printf("\n");
    test_view_change_converges();
    printf("\n");
    test_loss_of_gateway_degrades_visibly();
    printf("\n");
    test_reconnect_resyncs();
    printf("\n");
    test_gateway_restart_resets_epoch();

    printf("\n合计 %d 项检查，失败 %d 项\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
