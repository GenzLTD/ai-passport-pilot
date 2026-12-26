// main/verse_app_text.c
#include "verse_app_text.h"

#include <stdio.h>
#include <string.h>

// The prologue options. Four dynasties and four families follow the shape
// the reference project uses; the talents are this scene's own.
static const char *DYNASTY_NAMES[] = {
    "唐", "宋", "元", "明",
};

static const char *FAMILY_NAMES[] = {
    "书香", "商贾", "手艺", "田家",
};

static const char *TALENT_NAMES[] = {
    "过目不忘", "手稳", "口才好", "耐得住",
};

uint8_t verse_text_dynasty_count(void)
{
    return (uint8_t)(sizeof(DYNASTY_NAMES) / sizeof(DYNASTY_NAMES[0]));
}

uint8_t verse_text_family_count(void)
{
    return (uint8_t)(sizeof(FAMILY_NAMES) / sizeof(FAMILY_NAMES[0]));
}

uint8_t verse_text_talent_count(void)
{
    return (uint8_t)(sizeof(TALENT_NAMES) / sizeof(TALENT_NAMES[0]));
}

const char *verse_text_dynasty_name(uint8_t dynasty)
{
    return dynasty < verse_text_dynasty_count() ? DYNASTY_NAMES[dynasty] : NULL;
}

const char *verse_text_family_name(uint8_t family)
{
    return family < verse_text_family_count() ? FAMILY_NAMES[family] : NULL;
}

const char *verse_text_talent_name(uint8_t talent)
{
    return talent < verse_text_talent_count() ? TALENT_NAMES[talent] : NULL;
}

// The cursor marker.
#define VERSE_CURSOR ">"
#define VERSE_CURSOR_PADDING " "

// A helper that writes into a bounded buffer and reports the length. A
// truncated result still returns the number of bytes the full text needs,
// so a caller can tell that the layout did not fit.
static size_t render(char *out, size_t cap, const char *text)
{
    if (out == NULL || cap == 0u) {
        return 0u;
    }
    const size_t need = strlen(text);
    if (need + 1u > cap) {
        out[0] = '\0';
        return need + 1u;
    }
    memcpy(out, text, need + 1u);
    return need;
}

size_t verse_text_entry(char *out, size_t cap, const char *short_id,
                        const char *entry_url)
{
    char buffer[192];
    const char *id = (short_id != NULL && short_id[0] != '\0') ? short_id : "--------";
    const char *url = (entry_url != NULL && entry_url[0] != '\0')
                          ? entry_url : "未设置";
    snprintf(buffer, sizeof(buffer),
             "入场卡\n编号 %s\n%s\nOK 继续",
             id, url);
    return render(out, cap, buffer);
}

size_t verse_text_cover(char *out, size_t cap, verse_menu_item_t cursor,
                        bool has_saved_life)
{
    char buffer[192];
    const char *items[VERSE_MENU_COUNT];
    items[VERSE_MENU_NEW_LIFE] = "新的一生";
    items[VERSE_MENU_CONTINUE] = "继续上一世";
    items[VERSE_MENU_SCROLL] = "我的诗卷";
    items[VERSE_MENU_SETTINGS] = "设置";

    int written = snprintf(buffer, sizeof(buffer), "诗行一生\n");
    for (unsigned i = 0; i < VERSE_MENU_COUNT; i++) {
        const bool selected = (unsigned)cursor == i;
        if (selected) {
            written += snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                                "%s%s\n", VERSE_CURSOR, items[i]);
        } else {
            written += snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                                "%s%s\n", VERSE_CURSOR_PADDING, items[i]);
        }
    }
    if (!has_saved_life) {
        snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                 "还没有存过一世");
    }
    return render(out, cap, buffer);
}

size_t verse_text_prologue(char *out, size_t cap, uint8_t dynasty,
                            uint8_t family, uint8_t talent, const char *mbti,
                            uint8_t cursor)
{
    char buffer[192];
    const char *dynasty_name = verse_text_dynasty_name(dynasty);
    const char *family_name = verse_text_family_name(family);
    const char *talent_name = verse_text_talent_name(talent);
    const char *type = (mbti != NULL && mbti[0] != '\0') ? mbti : "未定";

    snprintf(buffer, sizeof(buffer),
             "开局\n%s朝代 %s\n%s家世 %s\n%s天赋 %s\n%s性情 %s",
             cursor == 0u ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
             dynasty_name != NULL ? dynasty_name : "-",
             cursor == 1u ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
             family_name != NULL ? family_name : "-",
             cursor == 2u ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
             talent_name != NULL ? talent_name : "-",
             cursor == 3u ? VERSE_CURSOR : VERSE_CURSOR_PADDING, type);
    return render(out, cap, buffer);
}

size_t verse_text_verse(char *out, size_t cap, const VlVerseEvent *event,
                        unsigned cursor, const char *stats_line)
{
    if (event == NULL) {
        return render(out, cap, "无题");
    }
    char buffer[320];
    int written = snprintf(buffer, sizeof(buffer), "%s　%s\n%s\n",
                           event->title, event->author, event->poem);
    for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
        const VlOption *entry = &event->options[option];
        if (entry->label == NULL || entry->label[0] == '\0') {
            continue;
        }
        const bool selected = option == cursor;
        written += snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                            "%s%s%s\n",
                            selected ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
                            entry->label,
                            entry->risk ? "（险）" : "");
    }
    if (stats_line != NULL && stats_line[0] != '\0') {
        snprintf(buffer + written, sizeof(buffer) - (size_t)written, "%s",
                 stats_line);
    }
    return render(out, cap, buffer);
}

size_t verse_text_result(char *out, size_t cap, const VlVerseEvent *event,
                         unsigned option)
{
    if (event == NULL || option >= VL_OPTION_COUNT) {
        return render(out, cap, "无题");
    }
    const VlOption *entry = &event->options[option];
    if (entry->label == NULL || entry->label[0] == '\0') {
        return render(out, cap, "无题");
    }
    char buffer[256];
    snprintf(buffer, sizeof(buffer), "%s\n%s\n留下：%s",
             entry->label, entry->result, entry->memory);
    return render(out, cap, buffer);
}

size_t verse_text_ending(char *out, size_t cap, const VlPersonaCard *card,
                          const char *life_mbti, const char *summary)
{
    char buffer[256];
    const char *poem = card != NULL ? card->poem : "-";
    const char *author = card != NULL ? card->author : "-";
    const char *reason = card != NULL ? card->reason : "-";
    const char *type = (life_mbti != NULL && life_mbti[0] != '\0') ? life_mbti : "-";
    snprintf(buffer, sizeof(buffer), "这一生\n%s　%s\n%s\n性情 %s\n%s",
             poem, author, reason, type,
             (summary != NULL && summary[0] != '\0') ? summary : "");
    return render(out, cap, buffer);
}

size_t verse_text_scroll(char *out, size_t cap,
                         const verse_archive_record_t *archive,
                         unsigned cursor)
{
    char buffer[512];
    int written = snprintf(buffer, sizeof(buffer), "我的诗卷\n");
    if (archive == NULL || archive->count == 0u) {
        snprintf(buffer + written, sizeof(buffer) - (size_t)written, "还是空的");
        return render(out, cap, buffer);
    }
    // The newest life is listed first.
    for (unsigned i = 0; i < archive->count; i++) {
        const unsigned index = archive->count - 1u - i;
        const verse_archive_entry_t *entry = &archive->entries[index];
        written += snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                            "%s%lu %s\n",
                            i == cursor ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
                            (unsigned long)entry->serial,
                            entry->summary[0] != '\0' ? entry->summary : "-");
        if (written < 0) {
            break;
        }
    }
    return render(out, cap, buffer);
}

size_t verse_text_settings(char *out, size_t cap, unsigned cursor, bool online,
                           unsigned volume_pct, unsigned screen_off_s,
                           bool sync_confirm)
{
    char buffer[256];
    const char *rows[VERSE_SETTING_COUNT] = {
        "立即同步诗库",
        "音量",
        "息屏",
    };
    char values[VERSE_SETTING_COUNT][32];
    snprintf(values[VERSE_SETTING_SYNC], sizeof(values[VERSE_SETTING_SYNC]),
             sync_confirm ? "按OK确认" : (online ? "已联网" : "未联网"));
    snprintf(values[VERSE_SETTING_VOLUME], sizeof(values[VERSE_SETTING_VOLUME]),
             "%u%%", volume_pct > 100u ? 100u : volume_pct);
    if (screen_off_s == 0u) {
        snprintf(values[VERSE_SETTING_SCREEN_OFF],
                 sizeof(values[VERSE_SETTING_SCREEN_OFF]), "常亮");
    } else {
        snprintf(values[VERSE_SETTING_SCREEN_OFF],
                 sizeof(values[VERSE_SETTING_SCREEN_OFF]), "%us", screen_off_s);
    }

    int written = snprintf(buffer, sizeof(buffer), "设置\n");
    for (unsigned i = 0u; i < VERSE_SETTING_COUNT && written > 0; i++) {
        const bool selected = i == cursor;
        written += snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                            "%s%s %s\n",
                            selected ? VERSE_CURSOR : VERSE_CURSOR_PADDING,
                            rows[i], values[i]);
    }
    if (written > 0) {
        snprintf(buffer + written, sizeof(buffer) - (size_t)written,
                 "UP/DN 选择 OK 执行");
    }
    return render(out, cap, buffer);
}

size_t verse_text_stats(char *out, size_t cap, const int16_t stats[4])
{
    if (stats == NULL) {
        return render(out, cap, "");
    }
    char buffer[96];
    snprintf(buffer, sizeof(buffer), "健康%d 财货%d 学问%d 情谊%d",
             (int)stats[0], (int)stats[1], (int)stats[2], (int)stats[3]);
    return render(out, cap, buffer);
}
