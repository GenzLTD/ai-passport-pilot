// tests/test_identity_card_text.c
// Host coverage for the Layer-0 public-self card renderer.
//
// Regression target: the card used to hardcode consensus_value_name(0/2/3)
// and consensus_interest_name(0/1), so after editing tags the ID CARD page
// still showed the boot-time labels.
#include "identity_card_text.h"

#include "consensus.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_default_profile(void)
{
    char buf[320];
    const size_t n = identity_card_text_render(buf, sizeof(buf), "defc",
                                               0x000Du, 0x0003u);
    assert(n > 0u);
    assert(strstr(buf, "PASSPORT-defc") != NULL);
    assert(strstr(buf, "VALUES") != NULL);
    assert(strstr(buf, "OPEN BUILD LEARN") != NULL);
    assert(strstr(buf, "INTERESTS") != NULL);
    assert(strstr(buf, "AI CODE") != NULL);
}

static void test_reflects_edited_masks(void)
{
    char buf[320];
    // Edit case from issue #7: OPEN cleared, HONEST set -> mask 0x000E.
    const size_t n = identity_card_text_render(buf, sizeof(buf), "defc",
                                               0x000Eu, 0x0003u);
    assert(n > 0u);
    assert(strstr(buf, "HONEST BUILD LEARN") != NULL);
    assert(strstr(buf, "OPEN") == NULL);
    assert(strstr(buf, "AI CODE") != NULL);
}

static void test_single_tag(void)
{
    char buf[320];
    const size_t n = identity_card_text_render(buf, sizeof(buf), "abcd",
                                               0x0002u, 0u);
    assert(n > 0u);
    assert(strstr(buf, "HONEST") != NULL);
    assert(strstr(buf, "OPEN") == NULL);
    // No interest set -> "-" placeholder.
    assert(strstr(buf, "INTERESTS\n  -") != NULL);
}

static void test_empty_masks(void)
{
    char buf[320];
    const size_t n = identity_card_text_render(buf, sizeof(buf), "x1y2", 0u, 0u);
    assert(n > 0u);
    assert(strstr(buf, "VALUES\n  -") != NULL);
    assert(strstr(buf, "INTERESTS\n  -") != NULL);
    assert(strstr(buf, "PASSPORT-x1y2") != NULL);
}

static void test_overflow_marker(void)
{
    char buf[320];
    // All 16 value tags set -> 3 shown plus "+13".
    const size_t n = identity_card_text_render(buf, sizeof(buf), "ffff",
                                               0xFFFFu, 0xFFFFu);
    assert(n > 0u);
    assert(strstr(buf, "OPEN HONEST BUILD") != NULL);
    assert(strstr(buf, "+13") != NULL);
}

static void test_invalid_arguments(void)
{
    char buf[320];
    assert(identity_card_text_render(NULL, sizeof(buf), "defc", 1u, 1u) == 0u);
    assert(identity_card_text_render(buf, 0u, "defc", 1u, 1u) == 0u);
    assert(identity_card_text_render(buf, sizeof(buf), NULL, 1u, 1u) == 0u);
}

static void test_small_buffer(void)
{
    char buf[16];
    buf[0] = 'X';
    const size_t n = identity_card_text_render(buf, sizeof(buf), "defc",
                                               0x000Du, 0x0003u);
    assert(n == 0u);
    assert(buf[0] == '\0');
}

static void test_exact_fit(void)
{
    char buf[320];
    const size_t n = identity_card_text_render(buf, sizeof(buf), "defc",
                                               0x000Du, 0x0003u);
    // Buffer must be exactly sized: n bytes plus NUL.
    char exact[320];
    memcpy(exact, buf, n + 1u);
    char tight[321];
    memset(tight, 0, sizeof(tight));
    const size_t m = identity_card_text_render(tight, n + 1u, "defc",
                                               0x000Du, 0x0003u);
    assert(m == n);
    assert(strcmp(tight, exact) == 0);
}

int main(void)
{
    test_default_profile();
    test_reflects_edited_masks();
    test_single_tag();
    test_empty_masks();
    test_overflow_marker();
    test_invalid_arguments();
    test_small_buffer();
    test_exact_fit();
    printf("identity card text: PASS\n");
    return 0;
}
