// tests/test_stance_app_text.c
// Host coverage for the Stance Compass screen layouts.
#include "stance_app_text.h"

#include "stance.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_today_page(void)
{
    const stance_question_t *q = stance_question_by_day(0u);
    assert(q != NULL);

    char buf[512];
    const size_t n = stance_text_today(buf, sizeof(buf), q, STANCE_A, false);
    assert(n > 0u);
    assert(strstr(buf, "TODAY Q00") != NULL);
    assert(strstr(buf, "[A] CLOSER") != NULL);
    assert(strstr(buf, "[B] APART") != NULL);
    assert(strstr(buf, "[C] DEPENDS") != NULL);
    // The cursor marker is on the selected option only.
    assert(strstr(buf, "[A] CLOSER  <") != NULL);
    assert(strstr(buf, "TIME NOT SYNCED") == NULL);
    assert(strstr(buf, "HOLD OK HOME") != NULL);
}

static void test_today_page_unsynced(void)
{
    const stance_question_t *q = stance_question_by_day(5u);
    char buf[512];
    const size_t n = stance_text_today(buf, sizeof(buf), q, STANCE_B, true);
    assert(n > 0u);
    assert(strstr(buf, "TIME NOT SYNCED") != NULL);
    assert(strstr(buf, "[B] NO  <") != NULL);
}

static void test_my_stance_page(void)
{
    const stance_question_t *q = stance_question_by_day(3u);
    char buf[512];

    size_t n = stance_text_my_stance(buf, sizeof(buf), q, STANCE_NONE, false);
    assert(n > 0u);
    assert(strstr(buf, "NOT ANSWERED YET") != NULL);
    assert(strstr(buf, "PICK WITH UP/DN + OK") != NULL);

    n = stance_text_my_stance(buf, sizeof(buf), q, STANCE_C, true);
    assert(n > 0u);
    assert(strstr(buf, "PICKED: [C] DEPENDS") != NULL);
    assert(strstr(buf, "NOW TAP A BADGE") != NULL);
}

static void test_compass_page(void)
{
    const stance_question_t *q = stance_question_by_day(0u);
    char buf[512];

    size_t n = stance_text_compass(buf, sizeof(buf), q, STANCE_A, STANCE_B,
                                   STANCE_RELATION_DIVERGE, "a1b2");
    assert(n > 0u);
    assert(strstr(buf, "COMPASS  PEER a1b2") != NULL);
    assert(strstr(buf, "YOU  [A] CLOSER") != NULL);
    assert(strstr(buf, "THEM [B] APART") != NULL);
    assert(strstr(buf, "-> DIFFERENT") != NULL);
    assert(strstr(buf, "GOOD TO TALK") != NULL);
    assert(strstr(buf, "TOPIC: TRUST & TOOLS") != NULL);

    n = stance_text_compass(buf, sizeof(buf), q, STANCE_A, STANCE_A,
                             STANCE_RELATION_ALIGN, "c3d4");
    assert(n > 0u);
    assert(strstr(buf, "-> ALIGNED") != NULL);
    assert(strstr(buf, "SAME DIRECTION") != NULL);

    n = stance_text_compass(buf, sizeof(buf), q, STANCE_A, STANCE_C,
                             STANCE_RELATION_COMPLEMENT, "e5f6");
    assert(n > 0u);
    assert(strstr(buf, "-> COMPLEMENT") != NULL);
    assert(strstr(buf, "ROOM TO EXPLAIN") != NULL);
}

static void test_encounters_page(void)
{
    stance_state_t st;
    stance_state_init(&st);
    const stance_question_t *q = stance_question_by_day(0u);

    char buf[512];
    size_t n = stance_text_encounters(buf, sizeof(buf), &st, q);
    assert(n > 0u);
    assert(strstr(buf, "TODAY  0 TAPS") != NULL);
    assert(strstr(buf, "NO TAPS YET") != NULL);

    stance_encounter_t e = {0};
    e.question_id = 7u;
    e.self_choice = STANCE_A;
    e.peer_choice = STANCE_B;
    e.relation = STANCE_RELATION_DIVERGE;
    stance_log_push(&st, &e);

    n = stance_text_encounters(buf, sizeof(buf), &st, q);
    assert(n > 0u);
    assert(strstr(buf, "TODAY  1 TAPS") != NULL);
    assert(strstr(buf, "1 Q07 A vs B") != NULL);
    assert(strstr(buf, "LOCAL ONLY / NO UPLOAD") != NULL);
}

static void test_invalid_arguments(void)
{
    char buf[512];
    const stance_question_t *q = stance_question_by_day(0u);
    assert(stance_text_today(NULL, sizeof(buf), q, STANCE_A, false) == 0u);
    assert(stance_text_today(buf, 0u, q, STANCE_A, false) == 0u);
    assert(stance_text_today(buf, sizeof(buf), NULL, STANCE_A, false) == 0u);
    assert(stance_text_my_stance(buf, sizeof(buf), NULL, STANCE_A, false) == 0u);
    assert(stance_text_compass(buf, sizeof(buf), q, STANCE_A, STANCE_A,
                                STANCE_RELATION_ALIGN, NULL) > 0u);
    assert(stance_text_encounters(buf, sizeof(buf), NULL, q) == 0u);
}

static void test_small_buffer_is_rejected(void)
{
    const stance_question_t *q = stance_question_by_day(0u);
    char buf[16];
    buf[0] = 'X';
    assert(stance_text_today(buf, sizeof(buf), q, STANCE_A, false) == 0u);
    assert(buf[0] == '\0');
}

int main(void)
{
    test_today_page();
    test_today_page_unsynced();
    test_my_stance_page();
    test_compass_page();
    test_encounters_page();
    test_invalid_arguments();
    test_small_buffer_is_rejected();
    printf("stance app text: PASS\n");
    return 0;
}
