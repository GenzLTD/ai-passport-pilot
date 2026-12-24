/* mbedTLS 3.6 默认把 ecp_keypair 结构体成员私有化；本组件需要直取 grp/d/Q。 */
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include "device_cred.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"

#define TAG "device_cred"
#define NVS_NS "devcred"
#define KEY_SCALAR "d"
#define SCALAR_LEN 32
#define PUB_LEN 65

static int dc_rng(void *p_rng, unsigned char *buf, size_t len)
{
    (void)p_rng;
    esp_fill_random(buf, len);
    return 0;
}

static void hex_prefix(const unsigned char *in, size_t n, char *out)
{
    static const char *h = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = h[in[i] >> 4];
        out[2 * i + 1] = h[in[i] & 0x0F];
    }
    out[2 * n] = '\0';
}

static bool load_scalar(unsigned char out[SCALAR_LEN])
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t len = SCALAR_LEN;
    const esp_err_t err = nvs_get_blob(h, KEY_SCALAR, out, &len);
    nvs_close(h);
    return err == ESP_OK && len == SCALAR_LEN;
}

static esp_err_t save_scalar(const unsigned char in[SCALAR_LEN])
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, KEY_SCALAR, in, SCALAR_LEN);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t device_cred_selftest(void)
{
    mbedtls_ecp_keypair key;
    mbedtls_ecp_keypair_init(&key);

    int ret = mbedtls_ecp_group_load(&key.grp, MBEDTLS_ECP_DP_SECP256R1);
    if (ret != 0) {
        ESP_LOGE(TAG, "group_load=%d", ret);
        mbedtls_ecp_keypair_free(&key);
        return ESP_FAIL;
    }

    unsigned char scalar[SCALAR_LEN];
    const char *state;
    if (load_scalar(scalar)) {
        state = "LOADED";
        ret = mbedtls_mpi_read_binary(&key.d, scalar, SCALAR_LEN);
        if (ret == 0) {
            ret = mbedtls_ecp_mul(&key.grp, &key.Q, &key.d, &key.grp.G, dc_rng, NULL);
        }
        if (ret != 0) {
            ESP_LOGE(TAG, "load/derive ret=%d", ret);
            mbedtls_ecp_keypair_free(&key);
            return ESP_FAIL;
        }
    } else {
        state = "GENERATED";
        ret = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, &key, dc_rng, NULL);
        if (ret != 0) {
            ESP_LOGE(TAG, "genkey=%d", ret);
            mbedtls_ecp_keypair_free(&key);
            return ESP_FAIL;
        }
        if (mbedtls_mpi_write_binary(&key.d, scalar, SCALAR_LEN) == 0) {
            (void)save_scalar(scalar);
        }
    }

    unsigned char pub[PUB_LEN];
    size_t publen = 0;
    ret = mbedtls_ecp_point_write_binary(&key.grp, &key.Q, MBEDTLS_ECP_PF_UNCOMPRESSED,
                                         &publen, pub, sizeof(pub));
    if (ret != 0) {
        ESP_LOGE(TAG, "pub_write=%d", ret);
        mbedtls_ecp_keypair_free(&key);
        return ESP_FAIL;
    }

    unsigned char digest[32];
    mbedtls_sha256(pub, publen, digest, 0);
    char fp[17];
    hex_prefix(digest, 8, fp);

    const char *challenge = "device-link:challenge:0001";
    unsigned char hash[32];
    mbedtls_sha256((const unsigned char *)challenge, strlen(challenge), hash, 0);

    unsigned char sig[MBEDTLS_ECDSA_MAX_LEN];
    size_t siglen = 0;
    const int64_t t0 = esp_timer_get_time();
    ret = mbedtls_ecdsa_write_signature((mbedtls_ecdsa_context *)&key, MBEDTLS_MD_SHA256,
                                        hash, sizeof(hash), sig, sizeof(sig), &siglen,
                                        dc_rng, NULL);
    const int64_t dt = esp_timer_get_time() - t0;

    bool ok = false;
    if (ret == 0) {
        ok = mbedtls_ecdsa_read_signature((mbedtls_ecdsa_context *)&key, hash, sizeof(hash),
                                          sig, siglen) == 0;
    }

    ESP_LOGI(TAG, "P-256 %s fp=%s sign=%lldus siglen=%u verify=%s",
             state, fp, (long long)dt, (unsigned)siglen, ok ? "OK" : "FAIL");

    mbedtls_ecp_keypair_free(&key);
    return ok ? ESP_OK : ESP_FAIL;
}
