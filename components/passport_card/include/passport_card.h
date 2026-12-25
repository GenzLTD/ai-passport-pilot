/* passport_card —— NTAG213 入场接入卡 NDEF 载荷生成（纯 C，可主机单测）
 *
 * 硬件事实（docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md）：
 *   NTAG213 是被动 NFC 标签，不提供 MCU 侧 BSP API。固件不能写标签。
 *   本模块供发行/写卡侧工具链复用，生成/校验「只含 entry_url + short_id」的
 *   NDEF 载荷，确保不把 token、简历、画像等违禁字段写进标签。
 *
 * 契约（contracts/jobfair-checkin-v1.json）：
 *   passport.role = middle_access_card
 *   ntag_allows   = ["entry_url", "short_id"]
 *   ntag_forbids  = ["token", "resume", "school", "major", "gender", "grade", "portrait"]
 *   short_id 格式 = ^[A-Za-z0-9]{4,32}$（关联句柄，非认证凭证）
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* NTAG213 用户数据区 144 字节（NDEF TLV 可用上限）。 */
#define PASSPORT_CARD_NDEF_CAPACITY 144u
#define PASSPORT_CARD_SHORT_ID_MIN 4u
#define PASSPORT_CARD_SHORT_ID_MAX 32u
#define PASSPORT_CARD_URL_MAX      96u

/* short_id 只许 ASCII 字母数字，长度 4..32，与 identity_store 一致。 */
bool passport_card_short_id_valid(const char *short_id);

/* entry_url 只许 http:// 或 https:// 开头，且不含空白与控制字符。 */
bool passport_card_entry_url_valid(const char *entry_url);

/* 生成单条 NDEF URI 记录：URL 形式 "<entry_url>?short_id=<short_id>"。
 * 若 entry_url 已含 '?' 则用 '&' 追加。返回写入 out 的字节数；
 * 参数非法或超出 PASSPORT_CARD_NDEF_CAPACITY 时返回 0。
 *
 * NDEF URI 记录布局（短记录，NFC Forum Well-Known URI prefix：
 *   https:// = 0x04, http:// = 0x03）：
 *   [MB|ME|CF=0|SR=1|TNF=1]  = 0xD1
 *   [type_length]            = 0x01
 *   [payload_length]         = 1 + uri_body_len
 *   [type]                   = 'U' (0x55)
 *   [payload]                = scheme_prefix(1) + uri_body
 */
size_t passport_card_build_ndef(const char *entry_url, const char *short_id,
                                uint8_t *out, size_t cap);

/* 从 NDEF 载荷中提取 entry_url 与 short_id。
 * 仅接受本模块生成的单条 URI 记录；任何其它记录类型或额外记录一律拒绝。
 * 成功返回 true，并填充 url_out / id_out（调用方提供缓冲区）。
 * 用于写卡工具在写入前复核：标签里只有这两个字段。 */
bool passport_card_parse_ndef(const uint8_t *data, size_t size,
                              char *url_out, size_t url_cap,
                              char *id_out, size_t id_cap);

#ifdef __cplusplus
}
#endif
