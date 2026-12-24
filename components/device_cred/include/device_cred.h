#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * device_cred — 设备凭证 spike（ADR 0017 D3，P-256）。
 *
 * 首次调用生成 ECDSA P-256 私钥并持久化到 NVS（生产需开 Flash 加密）；
 * 之后加载复用。自测：对固定 challenge 做 SHA-256 ECDSA 签名并自验，
 * 打印公钥指纹 / 签名耗时 / 验签结果。仅为可行性验证，不改变 device-link 线协议。
 */
esp_err_t device_cred_selftest(void);

#ifdef __cplusplus
}
#endif
