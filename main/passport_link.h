/*
 * passport_link —— device-link-v1 的 NimBLE GATT 适配层
 *
 * 职责边界：本文件只做「蓝牙怎么连、怎么收发」，协议全在 components/device_link：
 *   - device_link_frame   分帧
 *   - device_link_session 状态机（hello/hello_ack/result_show/ping/err）
 * 因此这里出问题一定是传输层问题，协议问题在主机测试里就能拦住。
 */

#ifndef PASSPORT_LINK_H
#define PASSPORT_LINK_H

#include "esp_err.h"
#include "device_link_session.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 广播名与 short_id 的后缀：Passport-<short_id> */
#ifndef PASSPORT_LINK_SHORT_ID
#define PASSPORT_LINK_SHORT_ID "defc"
#endif

/* 入场入口 URL（NTAG213 写卡与屏幕显示共用）。
 * 契约 contracts/jobfair-checkin-v1.json 未钉死具体签到页路径，
 * 这里给出 looma-zervi 106 真机基址作为默认；发行前可由编译期
 * -DPASSPORT_ENTRY_URL="https://..." 覆盖为最终签到入口。 */
#ifndef PASSPORT_ENTRY_URL
#define PASSPORT_ENTRY_URL "https://api.szbolent.com"
#endif

#ifndef PASSPORT_LINK_FW_TAG
#define PASSPORT_LINK_FW_TAG "passport-pilot/device-link-v1"
#endif

/* 启动 GATT 服务与广播。重复调用是安全的，只会在第一次真正初始化。 */
esp_err_t passport_link_start(const char *short_id);

/* 当前链路状态，供 UI 查询 */
dl_state_t passport_link_state(void);

/* 当前是否有一条已建立的 BLE 连接。共存探针用它把堆采样与链路状态对齐。 */
bool passport_link_connected(void);

/* 最近一次显示内容是否仍在 TTL 内 */
bool passport_link_display_valid(void);

/* 复制最近一次显示内容（headline / lines / ttl）；过期返回 false */
bool passport_link_display_copy(dl_display_t *out);

#ifdef __cplusplus
}
#endif

#endif /* PASSPORT_LINK_H */
