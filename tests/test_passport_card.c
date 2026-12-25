#include "passport_card.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_short_id_valid(void) {
    assert(passport_card_short_id_valid("defc"));
    assert(passport_card_short_id_valid("A1b2C3d4"));
    assert(passport_card_short_id_valid("abcd"));
    assert(!passport_card_short_id_valid("abc"));
    assert(!passport_card_short_id_valid(""));
    assert(!passport_card_short_id_valid(NULL));
    char long_id[PASSPORT_CARD_SHORT_ID_MAX + 2u];
    memset(long_id, 'a', sizeof(long_id) - 1u);
    long_id[sizeof(long_id) - 1u] = '\0';
    assert(!passport_card_short_id_valid(long_id));
    assert(!passport_card_short_id_valid("ab-c"));
    assert(!passport_card_short_id_valid("ab c"));
    assert(!passport_card_short_id_valid("ab&x"));
}

static void test_entry_url_valid(void) {
    assert(passport_card_entry_url_valid("https://api.szbolent.com"));
    assert(passport_card_entry_url_valid("http://example.org/jobfair"));
    assert(!passport_card_entry_url_valid("ftp://example.org"));
    assert(!passport_card_entry_url_valid("https://"));
    assert(!passport_card_entry_url_valid("https://a b.com"));
    assert(!passport_card_entry_url_valid(NULL));
}

static void test_build_and_parse_roundtrip(void) {
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const char *url = "https://api.szbolent.com";
    const char *id = "defc";
    const size_t n = passport_card_build_ndef(url, id, ndef, sizeof(ndef));
    assert(n > 0u && n <= PASSPORT_CARD_NDEF_CAPACITY);
    assert(ndef[0] == 0xD1u && ndef[1] == 0x01u && ndef[3] == 'U');

    char url_out[PASSPORT_CARD_URL_MAX + 1u];
    char id_out[PASSPORT_CARD_SHORT_ID_MAX + 1u];
    assert(passport_card_parse_ndef(ndef, n, url_out, sizeof(url_out),
                                    id_out, sizeof(id_out)));
    assert(strcmp(url_out, url) == 0);
    assert(strcmp(id_out, id) == 0);
}

static void test_url_with_existing_query(void) {
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const char *url = "https://api.szbolent.com/jobfair?event=1";
    const size_t n = passport_card_build_ndef(url, "a1b2", ndef, sizeof(ndef));
    assert(n > 0u);
    char url_out[PASSPORT_CARD_URL_MAX + 1u];
    char id_out[PASSPORT_CARD_SHORT_ID_MAX + 1u];
    assert(passport_card_parse_ndef(ndef, n, url_out, sizeof(url_out),
                                    id_out, sizeof(id_out)));
    assert(strcmp(url_out, url) == 0);
    assert(strcmp(id_out, "a1b2") == 0);
}

static void test_reject_forbidden_fields(void) {
    /* A hand-crafted NDEF URI record carrying a token alongside short_id must
     * be refused by the parser: only entry_url + short_id are allowed. */
    const char *body = "api.szbolent.com?short_id=defc&token=SECRET";
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const size_t body_len = strlen(body);
    ndef[0] = 0xD1u;
    ndef[1] = 0x01u;
    ndef[2] = (uint8_t)(1u + body_len);
    ndef[3] = 'U';
    ndef[4] = 0x04u; /* https:// */
    memcpy(ndef + 5u, body, body_len);

    char url_out[PASSPORT_CARD_URL_MAX + 1u];
    char id_out[PASSPORT_CARD_SHORT_ID_MAX + 1u];
    assert(!passport_card_parse_ndef(ndef, 5u + body_len, url_out, sizeof(url_out),
                                     id_out, sizeof(id_out)));

    /* Non-URI record type must be rejected too. */
    ndef[3] = 'T';
    assert(!passport_card_parse_ndef(ndef, 5u + body_len, url_out, sizeof(url_out),
                                     id_out, sizeof(id_out)));
}

static void test_capacity_and_bad_args(void) {
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    assert(passport_card_build_ndef("https://api.szbolent.com", "defc",
                                    ndef, 5u) == 0u);
    assert(passport_card_build_ndef("https://api.szbolent.com", "ab",
                                    ndef, sizeof(ndef)) == 0u);
    assert(passport_card_build_ndef("ftp://api.szbolent.com", "defc",
                                    ndef, sizeof(ndef)) == 0u);
    assert(passport_card_build_ndef("https://api.szbolent.com", "defc",
                                    NULL, sizeof(ndef)) == 0u);
}

int main(void) {
    test_short_id_valid();
    test_entry_url_valid();
    test_build_and_parse_roundtrip();
    test_url_with_existing_query();
    test_reject_forbidden_fields();
    test_capacity_and_bad_args();
    puts("passport_card: PASS");
    return 0;
}
