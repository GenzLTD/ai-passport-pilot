/*
 * device-link-v1 GATT UUID 的主机测试
 *
 * 作用：保证「规范字符串」与「NimBLE 需要的小端字节数组」一致。
 * 这类错误在设备上表现为「手机扫不到服务」，且没有任何编译期提示，
 * 所以必须在主机上锁死。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "device_link_uuids.h"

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

static void check_uuid(const char *label, const char *canonical, const uint8_t expected[16])
{
    uint8_t le[16];
    const bool ok = dl_uuid_string_to_le(canonical, le);

    char detail[64];
    snprintf(detail, sizeof(detail), "%s", canonical);
    expect_true(ok, "可解析", label);

    if (!ok) {
        return;
    }
    expect_true(memcmp(le, expected, 16) == 0, "小端字节与数组一致", detail);

    printf("        LE:");
    for (size_t i = 0; i < 16; i++) {
        printf(" %02x", le[i]);
    }
    printf("\n");
}

int main(void)
{
    printf("device-link-v1 UUID 主机测试\n\n");

    check_uuid("service", DL_UUID_SERVICE_STR, dl_uuid_service_le);
    check_uuid("rx", DL_UUID_RX_STR, dl_uuid_rx_le);
    check_uuid("tx", DL_UUID_TX_STR, dl_uuid_tx_le);

    printf("\n[格式校验]\n");
    uint8_t scratch[16];
    expect_true(!dl_uuid_string_to_le("", scratch), "空串被拒", "");
    expect_true(!dl_uuid_string_to_le("f037f70b31a14734864fbf17913f39bc", scratch),
                "缺少连字符被拒", "");
    expect_true(!dl_uuid_string_to_le("f037f70b-31a1-4734-864f-bf17913f39bz", scratch),
                "非法十六进制被拒", "");
    expect_true(!dl_uuid_string_to_le("f037f70b-31a1-4734-864f-bf17913f39b", scratch),
                "长度不足被拒", "");

    /* 首尾字节位置：规范串第一个字节应落在小端数组末位 */
    uint8_t le[16];
    dl_uuid_string_to_le(DL_UUID_SERVICE_STR, le);
    expect_true(le[15] == 0xf0 && le[0] == 0xbc, "首尾字节位置正确", "");

    printf("\n合计 %d 项检查，失败 %d 项\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
