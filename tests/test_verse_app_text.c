// tests/test_verse_app_text.c
// Host tests for the Verse Life screen layouts.
//
// The layouts are pure C so the text that reaches the 240x320 panel can be
// checked without an ESP32. These tests cover the copy, the cursor and the
// bounded-buffer behaviour.
#include "verse_app_text.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_entry(void)
{
    char buf[256];
    const size_t n = verse_text_entry(buf, sizeof(buf), "ABCD1234",
                                      "https://api.szbaolent.com/jobfair/entry");
    assert(n > 0u);
    assert(strstr(buf, "入场卡") != NULL);
    assert(strstr(buf, "ABCD1234") != NULL);
    assert(strstr(buf, "https://api.szbaolent.com/jobfair/entry") != NULL);
    assert(strstr(buf, "OK 继续") != NULL);
    assert(strstr(buf, "上滑换玩法") == NULL);

    // A missing short id falls back to a placeholder instead of an empty
    // field.
    const size_t m = verse_text_entry(buf, sizeof(buf), "", NULL);
    assert(m > 0u);
    assert(strstr(buf, "未设置") != NULL);
}

static void test_cover(void)
{
    char buf[256];
    const size_t n = verse_text_cover(buf, sizeof(buf), VERSE_MENU_SCROLL,
                                       true);
    assert(n > 0u);
    assert(strstr(buf, "诗行一生") != NULL);
    assert(strstr(buf, "新的一生") != NULL);
    assert(strstr(buf, "我的诗卷") != NULL);
    assert(strstr(buf, "设置") != NULL);
    // The cursor marker sits on the selected item only.
    assert(strstr(buf, ">我的诗卷") != NULL);

    // Without an archived life the cover says so.
    const size_t m = verse_text_cover(buf, sizeof(buf), VERSE_MENU_NEW_LIFE,
                                       false);
    assert(m > 0u);
    assert(strstr(buf, "还没有存过一世") != NULL);
}

static void test_prologue(void)
{
    char buf[256];
    const size_t n = verse_text_prologue(buf, sizeof(buf), 1u, 2u, 3u, "INTJ", 0u);
    assert(n > 0u);
    assert(strstr(buf, "朝代") != NULL);
    assert(strstr(buf, "宋") != NULL);
    assert(strstr(buf, "家世") != NULL);
    assert(strstr(buf, "手艺") != NULL);
    assert(strstr(buf, "天赋") != NULL);
    assert(strstr(buf, "性情") != NULL);
    assert(strstr(buf, "INTJ") != NULL);

    // An unset MBTI reads as "未定".
    const size_t m = verse_text_prologue(buf, sizeof(buf), 0u, 0u, 0u, "", 3u);
    assert(m > 0u);
    assert(strstr(buf, "未定") != NULL);
}

static void test_verse(void)
{
    const VlVerseEvent *event = vl_content_event(0u);
    assert(event != NULL);
    char buf[512];
    const size_t n = verse_text_verse(buf, sizeof(buf), event, 0u, "健康3 财货3");
    assert(n > 0u);
    assert(strstr(buf, event->title) != NULL);
    assert(strstr(buf, event->author) != NULL);
    assert(strstr(buf, event->poem) != NULL);
    assert(strstr(buf, event->options[0].label) != NULL);
    assert(strstr(buf, "健康3") != NULL);

    // The cursor marks the first option.
    assert(strstr(buf, ">") != NULL);

    // Prologue only marks the active row, not every available field.
    const size_t p = verse_text_prologue(buf, sizeof(buf), 1u, 2u, 3u, "INTJ", 1u);
    assert(p > 0u);
    assert(strstr(buf, ">家世") != NULL);
    assert(strstr(buf, ">朝代") == NULL);
    assert(strstr(buf, ">天赋") == NULL);
    assert(strstr(buf, ">性情") == NULL);

    // A missing event renders a placeholder instead of crashing.
    const size_t m = verse_text_verse(buf, sizeof(buf), NULL, 0u, NULL);
    assert(m > 0u);
    assert(strstr(buf, "无题") != NULL);
}

static void test_result(void)
{
    const VlVerseEvent *event = vl_content_event(1u);
    assert(event != NULL);
    char buf[256];
    const size_t n = verse_text_result(buf, sizeof(buf), event, 0u);
    assert(n > 0u);
    assert(strstr(buf, event->options[0].label) != NULL);
    assert(strstr(buf, event->options[0].result) != NULL);
    assert(strstr(buf, event->options[0].memory) != NULL);

    const size_t m = verse_text_result(buf, sizeof(buf), NULL, 0u);
    assert(m > 0u);
    assert(strstr(buf, "无题") != NULL);
}

static void test_ending(void)
{
    const VlPersonaCard *card = vl_persona_for_ending(0u);
    assert(card != NULL);
    char buf[384];
    const size_t n = verse_text_ending(buf, sizeof(buf), card, "INFP", "第1世 INFP");
    assert(n > 0u);
    assert(strstr(buf, card->poem) != NULL);
    assert(strstr(buf, card->author) != NULL);
    assert(strstr(buf, "INFP") != NULL);

    // A missing card still renders.
    const size_t m = verse_text_ending(buf, sizeof(buf), NULL, NULL, NULL);
    assert(m > 0u);
    assert(strstr(buf, "-") != NULL);
}

static void test_scroll(void)
{
    verse_archive_record_t archive;
    memset(&archive, 0, sizeof(archive));
    char buf[640];

    // An empty archive says so.
    const size_t empty = verse_text_scroll(buf, sizeof(buf), &archive, 0u);
    assert(empty > 0u);
    assert(strstr(buf, "还是空的") != NULL);

    // Two entries, newest first.
    archive.count = 2u;
    memset(&archive.entries[0], 0, sizeof(archive.entries[0]));
    memset(&archive.entries[1], 0, sizeof(archive.entries[1]));
    archive.entries[0].serial = 1u;
    snprintf(archive.entries[0].summary, sizeof(archive.entries[0].summary),
             "%s", "第1世 INFP");
    archive.entries[1].serial = 2u;
    snprintf(archive.entries[1].summary, sizeof(archive.entries[1].summary),
             "%s", "第2世 ENFP");
    const size_t n = verse_text_scroll(buf, sizeof(buf), &archive, 0u);
    assert(n > 0u);
    assert(strstr(buf, "我的诗卷") != NULL);
    // The newest serial appears first.
    const char *newest = strstr(buf, "2 第2世");
    const char *oldest = strstr(buf, "1 第1世");
    assert(newest != NULL && oldest != NULL);
    assert(newest < oldest);

    // A NULL archive is handled.
    const size_t m = verse_text_scroll(buf, sizeof(buf), NULL, 0u);
    assert(m > 0u);
}

static void test_settings(void)
{
    char buf[256];
    const size_t n = verse_text_settings(buf, sizeof(buf), VERSE_SETTING_SYNC,
                                          false, 80u, 60u, false);
    assert(n > 0u);
    assert(strstr(buf, "立即同步诗库") != NULL);
    assert(strstr(buf, "未联网") != NULL);
    assert(strstr(buf, ">立即同步诗库") != NULL);
    assert(strstr(buf, "音量 80%") != NULL);
    assert(strstr(buf, "息屏 60s") != NULL);

    const size_t m = verse_text_settings(buf, sizeof(buf), VERSE_SETTING_VOLUME,
                                          true, 50u, 0u, false);
    assert(m > 0u);
    assert(strstr(buf, "已联网") != NULL);
    assert(strstr(buf, ">音量 50%") != NULL);
    assert(strstr(buf, "息屏 常亮") != NULL);

    const size_t c = verse_text_settings(buf, sizeof(buf), VERSE_SETTING_SYNC,
                                          false, 80u, 30u, true);
    assert(c > 0u);
    assert(strstr(buf, ">立即同步诗库 按OK确认") != NULL);
}

static void test_stats_line(void)
{
    int16_t stats[4] = { 3, 4, 5, 2 };
    char buf[128];
    const size_t n = verse_text_stats(buf, sizeof(buf), stats);
    assert(n > 0u);
    assert(strstr(buf, "健康3") != NULL);
    assert(strstr(buf, "财货4") != NULL);
    assert(strstr(buf, "学问5") != NULL);
    assert(strstr(buf, "情谊2") != NULL);

    const size_t m = verse_text_stats(buf, sizeof(buf), NULL);
    assert(m == 0u);
}

static void test_prologue_option_names(void)
{
    assert(verse_text_dynasty_count() >= 4u);
    assert(verse_text_family_count() >= 4u);
    assert(verse_text_talent_count() >= 4u);
    for (uint8_t i = 0; i < verse_text_dynasty_count(); i++) {
        assert(verse_text_dynasty_name(i) != NULL);
    }
    for (uint8_t i = 0; i < verse_text_family_count(); i++) {
        assert(verse_text_family_name(i) != NULL);
    }
    for (uint8_t i = 0; i < verse_text_talent_count(); i++) {
        assert(verse_text_talent_name(i) != NULL);
    }
    assert(verse_text_dynasty_name(verse_text_dynasty_count()) == NULL);
    assert(verse_text_family_name(verse_text_family_count()) == NULL);
    assert(verse_text_talent_name(verse_text_talent_count()) == NULL);
}

static void test_small_buffer_is_reported(void)
{
    char small[8];
    const size_t n = verse_text_cover(small, sizeof(small), VERSE_MENU_NEW_LIFE,
                                       false);
    // The layout does not fit, so the buffer is emptied and the caller learns
    // that the text did not fit.
    assert(n > sizeof(small));
    assert(small[0] == '\0');
}

int main(void)
{
    test_entry();
    test_cover();
    test_prologue();
    test_verse();
    test_result();
    test_ending();
    test_scroll();
    test_settings();
    test_stats_line();
    test_prologue_option_names();
    test_small_buffer_is_reported();
    printf("verse app text: PASS\n");
    return 0;
}
