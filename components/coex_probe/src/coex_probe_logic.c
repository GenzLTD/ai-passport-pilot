/*
 * coex_probe 判定逻辑。纯 C，不依赖 ESP-IDF，可在主机上确定性测试。
 */

#include "coex_probe.h"

#include <string.h>

const char *coex_stage_name(coex_stage_t stage)
{
    switch (stage) {
    case COEX_STAGE_BLE_ONLY:
        return "ble_only";
    case COEX_STAGE_WIFI_UP:
        return "wifi_up";
    case COEX_STAGE_NOW_UP:
        return "now_up";
    case COEX_STAGE_TRAFFIC:
        return "traffic";
    case COEX_STAGE_COUNT:
        break;
    }
    return "unknown";
}

const char *coex_verdict_name(coex_verdict_t verdict)
{
    switch (verdict) {
    case COEX_VERDICT_UNMEASURED:
        return "unmeasured";
    case COEX_VERDICT_FITS:
        return "fits";
    case COEX_VERDICT_TIGHT:
        return "tight";
    case COEX_VERDICT_DOES_NOT_FIT:
        return "does_not_fit";
    }
    return "unknown";
}

static const coex_sample_t *find_stage(const coex_sample_t *samples,
                                        size_t sample_count,
                                        coex_stage_t stage)
{
    if (samples == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < sample_count; i++) {
        if (samples[i].stage == stage) {
            return &samples[i];
        }
    }
    return NULL;
}

uint32_t coex_probe_heap_delta(const coex_sample_t *samples,
                                size_t sample_count,
                                coex_stage_t from,
                                coex_stage_t to)
{
    const coex_sample_t *before = find_stage(samples, sample_count, from);
    const coex_sample_t *after = find_stage(samples, sample_count, to);
    if (before == NULL || after == NULL) {
        return 0;
    }
    if (before->free_heap <= after->free_heap) {
        /* 后一阶段的空闲堆不应大于前一阶段；出现这种数据说明采样无效。 */
        return 0;
    }
    return before->free_heap - after->free_heap;
}

coex_verdict_t coex_probe_verdict(const coex_sample_t *samples,
                                   size_t sample_count,
                                   coex_verdict_t *out_verdict)
{
    const coex_sample_t *baseline = find_stage(samples, sample_count, COEX_STAGE_BLE_ONLY);
    const coex_sample_t *traffic = find_stage(samples, sample_count, COEX_STAGE_TRAFFIC);

    /* 半截数据不能下结论：没有基线就没有对照，没有 TRAFFIC 就不知道稳态。 */
    if (baseline == NULL || traffic == NULL) {
        if (out_verdict != NULL) {
            *out_verdict = COEX_VERDICT_UNMEASURED;
        }
        return COEX_VERDICT_UNMEASURED;
    }

    if (traffic->free_heap >= baseline->free_heap) {
        /* Wi-Fi 起来之后空闲堆没有减少，说明采样顺序或数据有问题，
         * 但无论如何不能据此声称「并存可行」。 */
        if (out_verdict != NULL) {
            *out_verdict = COEX_VERDICT_DOES_NOT_FIT;
        }
        return COEX_VERDICT_DOES_NOT_FIT;
    }

    const uint32_t consumed = baseline->free_heap - traffic->free_heap;
    coex_verdict_t verdict;
    if (traffic->free_heap < COEX_HEAP_HEADROOM_BYTES) {
        /* 绝对余量不够：LVGL 重绘没有安全垫。 */
        verdict = COEX_VERDICT_DOES_NOT_FIT;
    } else {
        /* 相对余量：Wi-Fi + ESP-NOW 吃掉了基线空闲堆的大部分。 */
        const uint32_t consumed_percent = (consumed * 100u) / baseline->free_heap;
        verdict = consumed_percent > COEX_HEAP_CONSUMED_PERCENT_TIGHT
                      ? COEX_VERDICT_TIGHT
                      : COEX_VERDICT_FITS;
    }

    /* 发包一直失败时，堆再空也不是可用状态。 */
    const uint32_t attempted = traffic->tx_sent + traffic->tx_failed;
    if (attempted > 0) {
        const uint32_t failure_percent = (traffic->tx_failed * 100u) / attempted;
        if (failure_percent > 20u && verdict == COEX_VERDICT_FITS) {
            verdict = COEX_VERDICT_TIGHT;
        }
    }

    if (out_verdict != NULL) {
        *out_verdict = verdict;
    }
    return verdict;
}
