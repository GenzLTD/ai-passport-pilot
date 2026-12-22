#include "device_link_uuids.h"

#include <string.h>

/* f037f70b-31a1-4734-864f-bf17913f39bc（规范写法）*/
const uint8_t dl_uuid_service_le[16] = {0xbc, 0x39, 0x3f, 0x91, 0x17, 0xbf, 0x4f, 0x86,
                                        0x34, 0x47, 0xa1, 0x31, 0x0b, 0xf7, 0x37, 0xf0};

/* 0c289b39-d3e3-46e2-99e0-a8f1f5a0d555 */
const uint8_t dl_uuid_rx_le[16] = {0x55, 0xd5, 0xa0, 0xf5, 0xf1, 0xa8, 0xe0, 0x99,
                                   0xe2, 0x46, 0xe3, 0xd3, 0x39, 0x9b, 0x28, 0x0c};

/* 02536e6f-96a2-4efb-91ae-d133d27a084e */
const uint8_t dl_uuid_tx_le[16] = {0x4e, 0x08, 0x7a, 0xd2, 0x33, 0xd1, 0xae, 0x91,
                                   0xfb, 0x4e, 0xa2, 0x96, 0x6f, 0x6e, 0x53, 0x02};

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool dl_uuid_string_to_le(const char *canonical, uint8_t out[16])
{
    if (canonical == NULL || out == NULL) {
        return false;
    }
    if (strlen(canonical) != 36) {
        return false;
    }

    uint8_t be[16];
    size_t written = 0;
    for (size_t i = 0; i < 36;) {
        if (canonical[i] == '-') {
            if (i != 8 && i != 13 && i != 18 && i != 23) {
                return false;
            }
            i++;
            continue;
        }
        if (i + 1 >= 36 || written >= 16) {
            return false;
        }
        const int hi = hex_value(canonical[i]);
        const int lo = hex_value(canonical[i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        be[written++] = (uint8_t)((hi << 4) | lo);
        i += 2;
    }
    if (written != 16) {
        return false;
    }

    for (size_t i = 0; i < 16; i++) {
        out[i] = be[15 - i];
    }
    return true;
}
