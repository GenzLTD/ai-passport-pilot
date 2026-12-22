/*
 * device-link-v1 分帧器主机测试
 *
 * 不依赖 ESP-IDF / LVGL / NimBLE：直接用 cc -std=c11 编译，
 * 向量来自 tests/vectors/device-link-v1.vectors.json（经 tools/vectors2h.py 转头文件）。
 *
 * 覆盖范围：分帧、重组、超长帧、半帧超时、边界长度、空行、切片边界。
 * 状态机（hello/result_show/err.code）的行为在手机侧 ImartOS 自检里覆盖，
 * 固件侧状态机尚未实现，故此处不含相应断言。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "device_link_frame.h"
#include "device_link_vectors.h"

#define CAPTURE_SLOTS 8

typedef struct {
    size_t count;
    size_t lens[CAPTURE_SLOTS];
    unsigned char payload[CAPTURE_SLOTS][DL_FRAME_MAX_BYTES];
} capture_t;

static int g_checks = 0;
static int g_failures = 0;

static void capture_cb(const uint8_t *frame, size_t len, void *user)
{
    capture_t *capture = (capture_t *)user;
    if (capture == NULL || capture->count >= CAPTURE_SLOTS || len > DL_FRAME_MAX_BYTES) {
        return;
    }
    memcpy(capture->payload[capture->count], frame, len);
    capture->lens[capture->count] = len;
    capture->count++;
}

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

/* 把捕获到的各帧用 '\n' 重新拼接，用于和原始字节流逐字节比对 */
static size_t capture_join(const capture_t *capture, unsigned char *out, size_t capacity)
{
    size_t used = 0;
    for (size_t i = 0; i < capture->count; i++) {
        if (used + capture->lens[i] + 1 > capacity) {
            return 0;
        }
        memcpy(out + used, capture->payload[i], capture->lens[i]);
        used += capture->lens[i];
        out[used] = DL_FRAME_TERMINATOR;
        used++;
    }
    return used;
}

static void test_frame_vectors(void)
{
    printf("[frames] 逐条向量单次写入\n");
    for (size_t i = 0; i < dl_frame_vector_count; i++) {
        const dl_vec_blob_t *vector = &dl_frame_vectors[i];
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);

        dl_push_result_t result =
            dl_framer_push(&framer, vector->data, vector->len, 1000, capture_cb, &capture);

        char detail[128];
        snprintf(detail, sizeof(detail), "%s (%zuB)", vector->id, vector->len);
        expect_true(result.frames == 1 && capture.count == 1 && !result.too_large,
                    "单帧切出", detail);

        bool has_terminator = vector->len > 0 &&
                              vector->data[vector->len - 1] == DL_FRAME_TERMINATOR;
        if (has_terminator && capture.count == 1) {
            const size_t want = vector->len - 1;
            expect_true(capture.lens[0] == want &&
                            memcmp(capture.payload[0], vector->data, want) == 0,
                        "负载逐字节一致", vector->id);
        }
    }
}

static void test_reassembly_vectors(void)
{
    printf("[reassembly] 分片写入重组\n");
    unsigned char joined[DL_FRAME_MAX_BYTES * 2];

    for (size_t i = 0; i < dl_reassembly_vector_count; i++) {
        const dl_vec_reassembly_t *vector = &dl_reassembly_vectors[i];
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);

        const size_t chunk = vector->chunk == 0 ? vector->len : vector->chunk;
        size_t offset = 0;
        size_t frames = 0;
        bool too_large = false;
        uint32_t now = 1000;

        while (offset < vector->len) {
            size_t take = vector->len - offset;
            if (take > chunk) {
                take = chunk;
            }
            dl_push_result_t result =
                dl_framer_push(&framer, vector->data + offset, take, now, capture_cb, &capture);
            frames += result.frames;
            too_large = too_large || result.too_large;
            offset += take;
            now += 5;
        }

        char detail[160];
        snprintf(detail, sizeof(detail), "%s (%zuB, chunk=%zu)", vector->id, vector->len, chunk);
        expect_true(frames == vector->expect_frames && capture.count == vector->expect_frames &&
                        !too_large,
                    "帧数符合预期", detail);

        const size_t joined_len = capture_join(&capture, joined, sizeof(joined));
        expect_true(joined_len == vector->len && memcmp(joined, vector->data, vector->len) == 0,
                    "重组后与原字节流一致", vector->id);
        expect_true(dl_framer_pending(&framer) == 0, "无残留半帧", vector->id);
    }
}

static void test_frame_too_large(void)
{
    printf("[error] FRAME_TOO_LARGE\n");
    bool covered = false;

    for (size_t i = 0; i < dl_error_vector_count; i++) {
        const dl_vec_error_t *vector = &dl_error_vectors[i];
        if (strcmp(vector->code, "FRAME_TOO_LARGE") != 0) {
            continue;
        }
        covered = true;

        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);

        dl_push_result_t result =
            dl_framer_push(&framer, vector->data, vector->len, 1000, capture_cb, &capture);

        char detail[128];
        snprintf(detail, sizeof(detail), "%s (%zuB)", vector->id, vector->len);
        expect_true(result.too_large && result.frames == 0 && capture.count == 0,
                    "报超长且不产出帧", detail);
        expect_true(dl_framer_pending(&framer) == 0, "缓冲已清空", vector->id);

        /* 超长帧之后必须还能正常解析，不能进入永久错误态 */
        static const unsigned char recovery[] =
            "{\"v\":1,\"t\":\"ping\",\"m\":\"00000001\",\"d\":{}}\n";
        dl_push_result_t after = dl_framer_push(&framer, recovery, sizeof(recovery) - 1,
                                                1100, capture_cb, &capture);
        expect_true(after.frames == 1 && capture.count == 1, "超长后可恢复", vector->id);
    }

    expect_true(covered, "向量含 FRAME_TOO_LARGE 用例", "error_cases");
}

static void test_boundary_lengths(void)
{
    printf("[boundary] 1023 / 1024 字节边界\n");

    static unsigned char payload[DL_FRAME_MAX_BYTES + 2];
    memset(payload, 'a', sizeof(payload));

    /* 负载 1023 + '\n' = 1024 字节（含换行）= 合法上限 */
    payload[1023] = DL_FRAME_TERMINATOR;
    {
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);
        dl_push_result_t result =
            dl_framer_push(&framer, payload, 1024, 1000, capture_cb, &capture);
        expect_true(result.frames == 1 && !result.too_large && capture.lens[0] == 1023,
                    "1023+换行 通过", "1024B");
    }

    /* 负载 1024 无换行 → 超限（先把上一段写入的终止符还原成普通字节） */
    payload[1023] = 'a';
    {
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);
        dl_push_result_t result =
            dl_framer_push(&framer, payload, 1024, 1000, capture_cb, &capture);
        expect_true(result.too_large && result.frames == 0, "1024 无换行 超限", "");
        expect_true(dl_framer_pending(&framer) == 0, "缓冲已清空", "");
    }
}

static void test_partial_timeout(void)
{
    printf("[timeout] 半帧超时\n");

    static const unsigned char half[] = "{\"v\":1,\"t\":\"pi";
    const size_t half_len = sizeof(half) - 1;

    dl_framer_t framer;
    capture_t capture = {0};
    dl_framer_init(&framer, 1000);
    dl_framer_push(&framer, half, half_len, 1000, capture_cb, &capture);

    expect_true(dl_framer_pending(&framer) == half_len, "半帧已缓存", "");
    expect_true(!dl_framer_expire(&framer, 1000 + DL_PARTIAL_TIMEOUT_MS - 1),
                "1999ms 未丢弃", "");
    expect_true(dl_framer_expire(&framer, 1000 + DL_PARTIAL_TIMEOUT_MS), "2000ms 丢弃", "");
    expect_true(dl_framer_pending(&framer) == 0, "缓冲已清空", "");
    expect_true(!dl_framer_expire(&framer, 1000 + DL_PARTIAL_TIMEOUT_MS * 4),
                "空缓冲不重复报丢弃", "");

    static const unsigned char full[] = "{\"v\":1,\"t\":\"ping\",\"m\":\"00000009\",\"d\":{}}\n";
    dl_push_result_t result =
        dl_framer_push(&framer, full, sizeof(full) - 1, 9000, capture_cb, &capture);
    expect_true(result.frames == 1 && capture.count == 1, "超时后新帧仍可解析", "");
}

static void test_empty_and_edge_chunks(void)
{
    printf("[edge] 空行与切片边界\n");

    /* 连续换行不产生帧，与手机侧 FrameCodec 一致 */
    {
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);
        static const unsigned char newlines[] = "\n\n\n";
        dl_push_result_t result =
            dl_framer_push(&framer, newlines, sizeof(newlines) - 1, 1000, capture_cb, &capture);
        expect_true(result.frames == 0 && capture.count == 0, "空行不产帧", "");
    }

    /* 终止符正好落在切片边界：第一片以 '\n' 结尾 */
    {
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);
        static const unsigned char two[] =
            "{\"v\":1,\"t\":\"ping\",\"m\":\"00000001\",\"d\":{}}\n"
            "{\"v\":1,\"t\":\"ping\",\"m\":\"00000002\",\"d\":{}}\n";
        const size_t first = strlen("{\"v\":1,\"t\":\"ping\",\"m\":\"00000001\",\"d\":{}}") + 1;
        dl_push_result_t r1 =
            dl_framer_push(&framer, two, first, 1000, capture_cb, &capture);
        dl_push_result_t r2 = dl_framer_push(&framer, two + first, sizeof(two) - 1 - first,
                                             1010, capture_cb, &capture);
        expect_true(r1.frames == 1 && r2.frames == 1 && capture.count == 2,
                    "终止符切在边界", "");
        expect_true(capture.lens[0] + capture.lens[1] + 2 == sizeof(two) - 1,
                    "两帧长度合计正确", "");
    }

    /* 零长度写入不应改变状态 */
    {
        dl_framer_t framer;
        capture_t capture = {0};
        dl_framer_init(&framer, 1000);
        dl_push_result_t result = dl_framer_push(&framer, NULL, 0, 1000, capture_cb, &capture);
        expect_true(result.frames == 0 && !result.too_large && capture.count == 0,
                    "零长度写入无副作用", "");
    }
}

int main(void)
{
    printf("device-link-v1 分帧器主机测试\n");
    printf("向量：frames=%zu reassembly=%zu errors=%zu\n\n",
           dl_frame_vector_count, dl_reassembly_vector_count, dl_error_vector_count);

    test_frame_vectors();
    printf("\n");
    test_reassembly_vectors();
    printf("\n");
    test_frame_too_large();
    printf("\n");
    test_boundary_lengths();
    printf("\n");
    test_partial_timeout();
    printf("\n");
    test_empty_and_edge_chunks();

    printf("\n合计 %d 项检查，失败 %d 项\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
