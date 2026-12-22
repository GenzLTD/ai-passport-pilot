/*
 * device-link-v1 §2.1 的 GATT UUID（D 类 · 协议常量）
 *
 * 规范字符串采用标准大端书写法；NimBLE 的 ble_uuid128_t 要求小端字节序，
 * 因此这里同时给出数组形式与字符串形式，并由主机测试保证两者一致。
 */

#ifndef DEVICE_LINK_UUIDS_H
#define DEVICE_LINK_UUIDS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_UUID_SERVICE_STR "f037f70b-31a1-4734-864f-bf17913f39bc"
#define DL_UUID_RX_STR "0c289b39-d3e3-46e2-99e0-a8f1f5a0d555"
#define DL_UUID_TX_STR "02536e6f-96a2-4efb-91ae-d133d27a084e"

/* 小端 16 字节，可直接喂给 BLE_UUID128_INIT / ble_uuid128_t.value */
extern const uint8_t dl_uuid_service_le[16];
extern const uint8_t dl_uuid_rx_le[16];
extern const uint8_t dl_uuid_tx_le[16];

/* 把 "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" 转成小端 16 字节；格式错误返回 false */
bool dl_uuid_string_to_le(const char *canonical, uint8_t out[16]);

#ifdef __cplusplus
}
#endif

#endif /* DEVICE_LINK_UUIDS_H */
