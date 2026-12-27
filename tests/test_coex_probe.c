/*
 * coex_probe 判定逻辑的主机测试。纯 C，无 ESP-IDF 依赖。
 *
 * 覆盖：阶段增量计算、预算判定（余量充足/紧张/不够用）、
 * 半截数据不下结论、发包失败率降档。
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "coex_probe.h"

static coex_sample_t sample(coex_stage_t stage,
                             uint32_t free_heap,
                             uint32_t min_free,
                             bool ble_connected,
                             uint32_t tx_sent,
                             uint32_t tx_failed,
                             uint32_t rx)
{
    coex_sample_t s;
    s.stage = stage;
    s.free_heap = free_heap;
    s.min_free_heap = min_free;
    s.ble_connected = ble_connected;
    s.tx_sent = tx_sent;
    s.tx_failed = tx_failed;
    s.rx_received = rx;
    return s;
}

static void test_stage_names(void)
{
    assert(strcmp(coex_stage_name(COEX_STAGE_BLE_ONLY), "ble_only") == 0);
    assert(strcmp(coex_stage_name(COEX_STAGE_WIFI_UP), "wifi_up") == 0);
    assert(strcmp(coex_stage_name(COEX_STAGE_NOW_UP), "now_up") == 0);
    assert(strcmp(coex_stage_name(COEX_STAGE_TRAFFIC), "traffic") == 0);
    assert(strcmp(coex_stage_name((coex_stage_t)99), "unknown") == 0);
}

static void test_verdict_names(void)
{
    assert(strcmp(coex_verdict_name(COEX_VERDICT_UNMEASURED), "unmeasured") == 0);
    assert(strcmp(coex_verdict_name(COEX_VERDICT_FITS), "fits") == 0);
    assert(strcmp(coex_verdict_name(COEX_VERDICT_TIGHT), "tight") == 0);
    assert(strcmp(coex_verdict_name(COEX_VERDICT_DOES_NOT_FIT), "does_not_fit") == 0);
}

static void test_heap_delta(void)
{
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 90000, 85000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 88000, 85000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 87000, 85000, true, 100, 0, 0),
    };
    assert(coex_probe_heap_delta(samples, 4, COEX_STAGE_BLE_ONLY, COEX_STAGE_WIFI_UP) == 50000);
    assert(coex_probe_heap_delta(samples, 4, COEX_STAGE_WIFI_UP, COEX_STAGE_NOW_UP) == 2000);
    assert(coex_probe_heap_delta(samples, 4, COEX_STAGE_BLE_ONLY, COEX_STAGE_TRAFFIC) == 53000);

    /* 缺失的阶段不算增量。 */
    assert(coex_probe_heap_delta(samples, 4, COEX_STAGE_BLE_ONLY, (coex_stage_t)42) == 0);
    assert(coex_probe_heap_delta(NULL, 0, COEX_STAGE_BLE_ONLY, COEX_STAGE_TRAFFIC) == 0);
}

static void test_heap_delta_rejects_backwards(void)
{
    /* 后一阶段空闲堆反而更大，说明采样无效，增量记 0。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 80000, 80000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 90000, 80000, true, 10, 0, 0),
    };
    assert(coex_probe_heap_delta(samples, 2, COEX_STAGE_BLE_ONLY, COEX_STAGE_TRAFFIC) == 0);
}

static void test_verdict_fits(void)
{
    /* Wi-Fi 吃掉 40 KiB，占基线的 30%，仍留 98 KiB 绝对余量。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 100000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 99000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 98000, 95000, true, 250, 0, 0),
    };
    coex_verdict_t verdict = COEX_VERDICT_UNMEASURED;
    assert(coex_probe_verdict(samples, 4, &verdict) == COEX_VERDICT_FITS);
    assert(verdict == COEX_VERDICT_FITS);
}

static void test_verdict_does_not_fit_when_absolute_headroom_short(void)
{
    /* 空闲堆只剩 2 KiB，低于 8 KiB 绝对余量线，LVGL 重绘没有安全垫。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 135000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 3000, 2500, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 2500, 2000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 2000, 1500, true, 100, 0, 0),
    };
    assert(coex_probe_verdict(samples, 4, NULL) == COEX_VERDICT_DOES_NOT_FIT);
}

static void test_verdict_tight_when_most_of_the_heap_is_taken(void)
{
    /* 绝对余量仍有 20 KiB（高于余量线），但 Wi-Fi 吃掉了基线的 86%，
     * 属于「能跑但不该常态化」。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 145000, 140000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 21000, 20000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 20500, 20000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 20000, 19500, true, 100, 0, 0),
    };
    assert(coex_probe_verdict(samples, 4, NULL) == COEX_VERDICT_TIGHT);
}

static void test_verdict_unmeasured_without_traffic(void)
{
    /* 只有基线与 Wi-Fi，没有稳态采样，不允许下结论。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 100000, 95000, false, 0, 0, 0),
    };
    coex_verdict_t verdict = COEX_VERDICT_FITS;
    assert(coex_probe_verdict(samples, 2, &verdict) == COEX_VERDICT_UNMEASURED);
    assert(verdict == COEX_VERDICT_UNMEASURED);
}

static void test_verdict_unmeasured_without_baseline(void)
{
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_TRAFFIC, 90000, 85000, true, 100, 0, 0),
    };
    assert(coex_probe_verdict(samples, 1, NULL) == COEX_VERDICT_UNMEASURED);
    assert(coex_probe_verdict(NULL, 0, NULL) == COEX_VERDICT_UNMEASURED);
}

static void test_verdict_does_not_fit_when_heap_shrank(void)
{
    /* Wi-Fi 起来之后空闲堆不降反升，采样顺序可疑，不能声称可行。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 80000, 80000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 90000, 80000, true, 100, 0, 0),
    };
    assert(coex_probe_verdict(samples, 2, NULL) == COEX_VERDICT_DOES_NOT_FIT);
}

static void test_verdict_accepts_a_healthy_heap_drop(void)
{
    /* 正常情形：Wi-Fi 起来之后空闲堆下降，判定必须走正常路径而不是
     * 误判为「数据无效」。这条用例守住判定里的方向性。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 98000, 95000, true, 250, 0, 0),
    };
    assert(coex_probe_verdict(samples, 2, NULL) == COEX_VERDICT_FITS);
}

static void test_verdict_downgrades_on_send_failures(void)
{
    /* 堆很宽裕，但 50% 的发包失败：不能算「可用」。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 100000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 99000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 98000, 95000, true, 50, 50, 0),
    };
    assert(coex_probe_verdict(samples, 4, NULL) == COEX_VERDICT_TIGHT);
}

static void test_verdict_keeps_fits_on_small_failure_rate(void)
{
    /* 10% 失败率未超过 20% 阈值，结论不变。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 100000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 99000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 98000, 95000, true, 90, 10, 0),
    };
    assert(coex_probe_verdict(samples, 4, NULL) == COEX_VERDICT_FITS);
}

static void test_verdict_ignores_failure_rate_when_no_traffic_attempted(void)
{
    /* 一包都没发：失败率无从谈起，不应降档。 */
    const coex_sample_t samples[] = {
        sample(COEX_STAGE_BLE_ONLY, 140000, 130000, false, 0, 0, 0),
        sample(COEX_STAGE_WIFI_UP, 100000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_NOW_UP, 99000, 95000, false, 0, 0, 0),
        sample(COEX_STAGE_TRAFFIC, 98000, 95000, true, 0, 0, 0),
    };
    assert(coex_probe_verdict(samples, 4, NULL) == COEX_VERDICT_FITS);
}

int main(void)
{
    test_stage_names();
    test_verdict_names();
    test_heap_delta();
    test_heap_delta_rejects_backwards();
    test_verdict_fits();
    test_verdict_does_not_fit_when_absolute_headroom_short();
    test_verdict_tight_when_most_of_the_heap_is_taken();
    test_verdict_unmeasured_without_traffic();
    test_verdict_unmeasured_without_baseline();
    test_verdict_does_not_fit_when_heap_shrank();
    test_verdict_accepts_a_healthy_heap_drop();
    test_verdict_downgrades_on_send_failures();
    test_verdict_keeps_fits_on_small_failure_rate();
    test_verdict_ignores_failure_rate_when_no_traffic_attempted();
    printf("test_coex_probe: PASS\n");
    return 0;
}
