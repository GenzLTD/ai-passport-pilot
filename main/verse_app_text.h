// main/verse_app_text.h
// Verse Life screen text rendering.
//
// Pure C99, no ESP-IDF / LVGL dependency, so every page layout is host
// testable (AGENTS.md: keep layout calculations independent from LVGL).
//
// The pages use the CJK 16 font, so the Chinese copy here is checked against
// the bundled font by tools/check_glyphs.py.
//
// Privacy: the pages show the MBTI type code and the verse text only. No
// free text, names, avatars, phone numbers or talent profiles reach the
// screen, and the NTAG213 payload stays entry_url + short_id.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "verse_archive.h"
#include "verse_life.h"

#ifdef __cplusplus
extern "C" {
#endif

// The cover menu items.
typedef enum {
    VERSE_MENU_NEW_LIFE = 0,
    VERSE_MENU_CONTINUE = 1,
    VERSE_MENU_SCROLL = 2,
    VERSE_MENU_SETTINGS = 3,
    VERSE_MENU_COUNT = 4,
} verse_menu_item_t;

// ENTRY page: the check-in card, the short id and the entry URL.
size_t verse_text_entry(char *out, size_t cap, const char *short_id,
                        const char *entry_url);

// COVER page: the menu with the cursor on it.
size_t verse_text_cover(char *out, size_t cap, verse_menu_item_t cursor,
                         bool has_saved_life);

// PROLOGUE page: the dynasty, family and talent picks, plus the MBTI hint.
size_t verse_text_prologue(char *out, size_t cap, uint8_t dynasty,
                            uint8_t family, uint8_t talent, const char *mbti,
                            uint8_t cursor);

// VERSE page: the current verse, the title, the author and the options.
size_t verse_text_verse(char *out, size_t cap, const VlVerseEvent *event,
                         unsigned cursor, const char *stats_line);

// RESULT page: the chosen option and its consequence.
size_t verse_text_result(char *out, size_t cap, const VlVerseEvent *event,
                          unsigned option);

// ENDING page: the persona verse and the life MBTI.
size_t verse_text_ending(char *out, size_t cap, const VlPersonaCard *card,
                          const char *life_mbti, const char *summary);

// SCROLL page: the archived lives, newest first.
size_t verse_text_scroll(char *out, size_t cap,
                         const verse_archive_record_t *archive,
                         unsigned cursor);

// The settings rows.
typedef enum {
    VERSE_SETTING_SYNC = 0,
    VERSE_SETTING_VOLUME = 1,
    VERSE_SETTING_SCREEN_OFF = 2,
    VERSE_SETTING_COUNT = 3,
} verse_setting_item_t;

// SETTINGS page: sync, volume and screen-off rows with a movable cursor.
size_t verse_text_settings(char *out, size_t cap, unsigned cursor, bool online,
                           unsigned volume_pct, unsigned screen_off_s,
                           bool sync_confirm);

// The short status line for the four stats, e.g. "健康3 财货4 学问5 情谊2".
size_t verse_text_stats(char *out, size_t cap, const int16_t stats[4]);

// The prologue option names, indexed by the cursor position.
const char *verse_text_dynasty_name(uint8_t dynasty);
const char *verse_text_family_name(uint8_t family);
const char *verse_text_talent_name(uint8_t talent);
uint8_t verse_text_dynasty_count(void);
uint8_t verse_text_family_count(void);
uint8_t verse_text_talent_count(void);

#ifdef __cplusplus
}
#endif
