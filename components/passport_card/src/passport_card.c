#include "passport_card.h"

#include <string.h>

/* NFC Forum URI scheme prefix codes (Well-Known Type "U"). */
#define URI_PREFIX_HTTP  0x03u  /* "http://"  */
#define URI_PREFIX_HTTPS 0x04u  /* "https://" */
#define NDEF_TB_HEADER   0xD1u  /* MB|ME|SR|TNF=well-known */
#define NDEF_TYPE_URI    0x55u  /* 'U' */

static const char *scheme_prefix(const char *url, uint8_t *code) {
    if (strncmp(url, "https://", 8u) == 0) {
        *code = URI_PREFIX_HTTPS;
        return url + 8u;
    }
    if (strncmp(url, "http://", 7u) == 0) {
        *code = URI_PREFIX_HTTP;
        return url + 7u;
    }
    return NULL;
}

bool passport_card_short_id_valid(const char *short_id) {
    if (short_id == NULL) return false;
    const size_t len = strlen(short_id);
    if (len < PASSPORT_CARD_SHORT_ID_MIN || len > PASSPORT_CARD_SHORT_ID_MAX) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)short_id[i];
        const bool alnum = (c >= '0' && c <= '9') ||
                           (c >= 'a' && c <= 'z') ||
                           (c >= 'A' && c <= 'Z');
        if (!alnum) return false;
    }
    return true;
}

bool passport_card_entry_url_valid(const char *entry_url) {
    if (entry_url == NULL) return false;
    uint8_t code;
    const char *body = scheme_prefix(entry_url, &code);
    if (body == NULL || body[0] == '\0') return false;
    const size_t len = strlen(entry_url);
    if (len > PASSPORT_CARD_URL_MAX) return false;
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)entry_url[i];
        if (c <= 0x20u || c >= 0x7Fu) return false; /* no whitespace/control/non-ASCII */
    }
    return true;
}

size_t passport_card_build_ndef(const char *entry_url, const char *short_id,
                                uint8_t *out, size_t cap) {
    if (!passport_card_entry_url_valid(entry_url) ||
        !passport_card_short_id_valid(short_id) || out == NULL || cap < 6u) {
        return 0u;
    }

    uint8_t code;
    const char *body = scheme_prefix(entry_url, &code);
    const char *sep = (strchr(entry_url, '?') != NULL) ? "&" : "?";

    /* payload = scheme_code + body + sep + "short_id=" + short_id */
    static const char kv[] = "short_id=";
    const size_t body_len = strlen(body);
    const size_t payload_len = 1u + body_len + strlen(sep) +
                               (sizeof(kv) - 1u) + strlen(short_id);
    if (payload_len > 255u || payload_len + 4u > cap ||
        payload_len + 4u > PASSPORT_CARD_NDEF_CAPACITY) {
        return 0u;
    }

    size_t p = 0u;
    out[p++] = NDEF_TB_HEADER;
    out[p++] = 0x01u;                              /* type length */
    out[p++] = (uint8_t)payload_len;               /* payload length */
    out[p++] = NDEF_TYPE_URI;
    out[p++] = code;
    memcpy(out + p, body, body_len);              p += body_len;
    memcpy(out + p, sep, strlen(sep));            p += strlen(sep);
    memcpy(out + p, kv, sizeof(kv) - 1u);         p += sizeof(kv) - 1u;
    memcpy(out + p, short_id, strlen(short_id));  p += strlen(short_id);
    return p;
}

bool passport_card_parse_ndef(const uint8_t *data, size_t size,
                              char *url_out, size_t url_cap,
                              char *id_out, size_t id_cap) {
    if (data == NULL || size < 6u || url_out == NULL || id_out == NULL) {
        return false;
    }
    if (data[0] != NDEF_TB_HEADER || data[1] != 0x01u ||
        data[3] != NDEF_TYPE_URI) {
        return false; /* only a single short well-known URI record is allowed */
    }
    const size_t payload_len = data[2];
    if (payload_len + 4u != size || payload_len < 2u) return false;

    const uint8_t code = data[4];
    const char *scheme;
    if (code == URI_PREFIX_HTTPS) scheme = "https://";
    else if (code == URI_PREFIX_HTTP) scheme = "http://";
    else return false;

    char body[PASSPORT_CARD_URL_MAX + 1u];
    memcpy(body, data + 5u, payload_len - 1u);
    body[payload_len - 1u] = '\0';

    /* The ONLY field appended to entry_url is short_id=<valid>.
     * entry_url may itself carry a query, so locate "short_id=" as a delimited
     * parameter and require the id to run cleanly to the end of the string.
     * short_id_valid rejects '&', '=' and any extra query field, so a payload
     * carrying token/resume/aggregate fields is refused. */
    static const char kv[] = "short_id=";
    char *kv_pos = strstr(body, kv);
    if (kv_pos == NULL) return false;
    if (kv_pos == body) return false;
    const char before = *(kv_pos - 1u);
    if (before != '?' && before != '&') return false;
    const char *id = kv_pos + (sizeof(kv) - 1u);
    if (!passport_card_short_id_valid(id)) return false;

    /* Strip the leading '?' or '&' delimiter to recover the original entry_url. */
    *(kv_pos - 1u) = '\0';

    const size_t url_len = strlen(scheme) + strlen(body);
    if (url_len + 1u > url_cap || strlen(id) + 1u > id_cap) return false;
    memcpy(url_out, scheme, strlen(scheme));
    memcpy(url_out + strlen(scheme), body, strlen(body) + 1u);
    memcpy(id_out, id, strlen(id) + 1u);
    return true;
}
