/*
 * device-link-v1 JSON 读取助手的实现。
 *
 * 从设备侧会话层抽出的公共部分：会话层与板间链路层共用同一份解析逻辑，
 * 帧的字段读法只有一处定义，改一处不会漏另一处。
 */

#include "device_link_json.h"

#include <stdio.h>
#include <string.h>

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

bool dl_json_get_string(const char *json, size_t len, const char *key,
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

bool dl_json_get_number(const char *json, size_t len, const char *key, long *out)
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

bool dl_json_get_string_array(const char *json, size_t len, const char *key,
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

bool dl_json_proto_contains(const char *json, size_t len, long want)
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

size_t dl_json_utf8_chars(const char *text)
{
    size_t chars = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p != 0; p++) {
        if ((*p & 0xC0) != 0x80) {
            chars++;
        }
    }
    return chars;
}
