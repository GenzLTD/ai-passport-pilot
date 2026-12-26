/*
 * device-link-v1 JSON 读取助手（纯 C，不依赖 ESP-IDF / Arduino / NimBLE）
 *
 * device-link-v1 的帧是 UTF-8 JSON 对象。本文件提供帧内字段的最小读取能力，
 * 供设备侧会话层与板间链路层共用，避免同一份解析逻辑出现第二套实现。
 *
 * 助手不做完整 JSON 解析：它按「键名 → 冒号 → 值」的线性扫描取值。
 * 帧由本仓自己产生，键名与结构受控，因此这种取舍是安全的；
 * 但它不适用于任意外部 JSON。
 */

#ifndef DEVICE_LINK_JSON_H
#define DEVICE_LINK_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 读取字符串字段。找到键且值为字符串时返回 true（out 以 NUL 结尾，按 cap 截断）；
 * 键不存在或值不是字符串时返回 false，out 被清空。
 */
bool dl_json_get_string(const char *json, size_t len, const char *key,
                        char *out, size_t cap);

/*
 * 读取整数字段。找到键且值为整数时返回 true；否则返回 false，out 不被修改。
 */
bool dl_json_get_number(const char *json, size_t len, const char *key, long *out);

/*
 * 读取字符串数组字段。找到键且值为数组时返回 true，out 中按 item_cap 步长填入，
 * 最多 max_items 项，count 写入实际取到的项数；键不存在或值不是数组时返回 false。
 */
bool dl_json_get_string_array(const char *json, size_t len, const char *key,
                              char *out, size_t item_cap, uint8_t max_items,
                              uint8_t *count);

/*
 * 判断 "proto":[...] 数组里是否包含指定版本号。
 */
bool dl_json_proto_contains(const char *json, size_t len, long want);

/* UTF-8 码点计数：只数非续字节，用于「字符数」限制而非字节数 */
size_t dl_json_utf8_chars(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* DEVICE_LINK_JSON_H */
