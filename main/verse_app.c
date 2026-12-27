// main/verse_app.c
// Verse Life — AI Passport's primary gamification scene.
//
// A life runs through classical verses: each turn presents one verse and
// three ways to answer it, and the choices shape a four-stat profile and six
// tendency axes. The closing six-axis profile picks a persona verse.
//
// Page flow: ENTRY (the mandatory jobfair check-in card) -> COVER ->
// PROLOGUE -> VERSE -> RESULT -> VERSE ... -> ENDING, plus SCROLL for the
// archived lives and SETTINGS for the manual poem-set sync.
//
// The rules live in components/verse_life (pure C99, host-testable) and the
// screen layouts in main/verse_app_text.c (also pure C). This file only wires
// them to LVGL and the buttons.
//
// Privacy: the badge shows the MBTI type code and the verse text only. No
// free text, names, avatars, phone numbers or talent profiles, and the
// NTAG213 payload stays entry_url + short_id.
#include "verse_app.h"

#include "bsp_audio.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "ui_pixel.h"
#include "identity_persistence.h"
#include "passport_card.h"
#include "passport_link.h"
#include "verse_app_text.h"
#include "verse_life.h"
#include "verse_persistence.h"
#include "lvgl.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "verse_app";

LV_FONT_DECLARE(lv_font_passport_cjk_16);

typedef enum {
    VERSE_PAGE_ENTRY = 0,
    VERSE_PAGE_COVER,
    VERSE_PAGE_PROLOGUE,
    VERSE_PAGE_VERSE,
    VERSE_PAGE_RESULT,
    VERSE_PAGE_ENDING,
    VERSE_PAGE_SCROLL,
    VERSE_PAGE_SETTINGS,
    VERSE_PAGE_COUNT,
} verse_page_t;

static lv_obj_t *s_screen[VERSE_PAGE_COUNT];
static lv_obj_t *s_label[VERSE_PAGE_COUNT];
static verse_page_t s_page = VERSE_PAGE_ENTRY;
static lv_obj_t *s_screen_link;
static lv_obj_t *s_label_link;
static bool s_link_visible;
static verse_page_t s_page_before_link = VERSE_PAGE_ENTRY;

static VlState s_state;
static verse_archive_record_t s_archive;
static char s_short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u] =
    PASSPORT_LINK_SHORT_ID;
static char s_mbti[VL_MBTI_LEN];
static uint8_t s_dynasty;
static uint8_t s_family;
static uint8_t s_talent;
static unsigned s_cursor;
static unsigned s_result_option;
static unsigned s_mbti_index;
static unsigned s_settings_cursor;
static unsigned s_volume = 80u;
static unsigned s_screen_off_s = 60u;
static bool s_sync_confirm;
static bool s_backlight_on = true;
static bool s_has_active_life;
static int64_t s_last_input_us;

static const char *const MBTI_TYPES[] = {
    "", "ISTJ", "ISFJ", "INFJ", "INTJ", "ISTP", "ISFP", "INFP", "INTP",
    "ESTP", "ESFP", "ENFP", "ENTP", "ESTJ", "ESFJ", "ENFJ", "ENTJ",
};
#define MBTI_TYPE_COUNT (sizeof(MBTI_TYPES) / sizeof(MBTI_TYPES[0]))

// A pending key action, applied from the tick path so no callback blocks.
static bool s_action_pending;

// ---------------------------------------------------------------------------
// Screens
// ---------------------------------------------------------------------------
static lv_obj_t *make_screen(verse_page_t page, const char *title)
{
    s_screen[page] = ui_pixel_screen_create(title);
    lv_obj_t *panel = ui_pixel_panel_create(s_screen[page], 12, 54, 216, 208, UI_PAPER);
    s_label[page] = lv_label_create(panel);
    lv_obj_set_pos(s_label[page], 10, 10);
    lv_obj_set_width(s_label[page], 196);
    lv_label_set_long_mode(s_label[page], LV_LABEL_LONG_WRAP);
    // Every page of this play carries Chinese copy, so every page uses the
    // CJK font.
    lv_obj_set_style_text_font(s_label[page], &lv_font_passport_cjk_16, 0);
    lv_obj_set_style_text_color(s_label[page], lv_color_hex(UI_INK), 0);
    return s_screen[page];
}

static void make_link_screen(void)
{
    s_screen_link = ui_pixel_screen_create("RESULT");
    lv_obj_t *panel = ui_pixel_panel_create(s_screen_link, 12, 54, 216, 208, UI_PAPER);
    s_label_link = lv_label_create(panel);
    lv_obj_set_pos(s_label_link, 10, 8);
    lv_obj_set_width(s_label_link, 196);
    lv_label_set_long_mode(s_label_link, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_label_link, &lv_font_passport_cjk_16, 0);
    lv_obj_set_style_text_color(s_label_link, lv_color_hex(UI_INK), 0);
}

static void refresh_link_display(const dl_display_t *display)
{
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "%s\n\n", display->headline);
    if (n < 0) return;
    for (uint8_t i = 0; i < display->line_count; i++) {
        const int wrote = snprintf(buf + n, sizeof(buf) - (size_t)n,
                                   "%s\n", display->lines[i]);
        if (wrote < 0 || (size_t)n + (size_t)wrote >= sizeof(buf)) return;
        n += wrote;
    }
    snprintf(buf + n, sizeof(buf) - (size_t)n,
             "\nSTATUS %s\nTTL   %us",
             display->status, (unsigned)display->ttl_s);
    lv_label_set_text(s_label_link, buf);
}

static void refresh_entry(void)
{
    char buf[256];
    const size_t n = verse_text_entry(buf, sizeof(buf), s_short_id,
                                       PASSPORT_ENTRY_URL);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_ENTRY], buf);
}

static void refresh_cover(void)
{
    char buf[256];
    const size_t n = verse_text_cover(buf, sizeof(buf),
                                       (verse_menu_item_t)s_cursor,
                                       s_archive.count > 0u);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_COVER], buf);
}

static void refresh_prologue(void)
{
    char buf[256];
    const size_t n = verse_text_prologue(buf, sizeof(buf), s_dynasty,
                                          s_family, s_talent, s_mbti,
                                          s_cursor);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_PROLOGUE], buf);
}

static void refresh_verse(void)
{
    const VlVerseEvent *event = vl_event(&s_state);
    if (event == NULL) {
        return;
    }
    char stats[96];
    (void)verse_text_stats(stats, sizeof(stats), s_state.stats);
    char buf[512];
    const size_t n = verse_text_verse(buf, sizeof(buf), event, s_cursor, stats);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_VERSE], buf);
}

static void refresh_result(void)
{
    const VlVerseEvent *event = vl_event(&s_state);
    char buf[320];
    const size_t n = verse_text_result(buf, sizeof(buf), event, s_result_option);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_RESULT], buf);
}

static void refresh_ending(void)
{
    char mbti[5];
    vl_life_mbti(&s_state, mbti);
    char summary[64];
    vl_summary(&s_state, summary, sizeof(summary));
    char buf[384];
    const size_t n = verse_text_ending(buf, sizeof(buf),
                                        vl_persona_card(&s_state), mbti, summary);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_ENDING], buf);
}

static void refresh_scroll(void)
{
    char buf[640];
    const size_t n = verse_text_scroll(buf, sizeof(buf), &s_archive, s_cursor);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_SCROLL], buf);
}

static void refresh_settings(void)
{
    char buf[256];
    const size_t n = verse_text_settings(buf, sizeof(buf), s_settings_cursor,
                                          false, s_volume, s_screen_off_s,
                                          s_sync_confirm);
    if (n == 0u) return;
    lv_label_set_text(s_label[VERSE_PAGE_SETTINGS], buf);
}

static void refresh_page(void)
{
    switch (s_page) {
        case VERSE_PAGE_ENTRY:     refresh_entry(); break;
        case VERSE_PAGE_COVER:     refresh_cover(); break;
        case VERSE_PAGE_PROLOGUE:  refresh_prologue(); break;
        case VERSE_PAGE_VERSE:     refresh_verse(); break;
        case VERSE_PAGE_RESULT:    refresh_result(); break;
        case VERSE_PAGE_ENDING:    refresh_ending(); break;
        case VERSE_PAGE_SCROLL:    refresh_scroll(); break;
        case VERSE_PAGE_SETTINGS:  refresh_settings(); break;
        default: break;
    }
}

static void show_page(verse_page_t page)
{
    s_page = page;
    refresh_page();
    lv_screen_load(s_screen[s_page]);
}

// ---------------------------------------------------------------------------
// Life flow
// ---------------------------------------------------------------------------
static uint32_t next_seed(void)
{
    // A seed that varies per boot but stays reproducible within a life.
    return (uint32_t)(esp_timer_get_time() / 1000LL) | 1u;
}

static void start_new_life(void)
{
    vl_start(&s_state, next_seed(), s_mbti[0] != '\0' ? s_mbti : NULL,
             s_dynasty, s_family, s_talent);
    s_cursor = 0u;
    s_result_option = 0u;
    s_has_active_life = true;
    ESP_LOGI(TAG, "new life seed=%u dynasty=%u family=%u talent=%u",
             (unsigned)s_state.seed, (unsigned)s_dynasty,
             (unsigned)s_family, (unsigned)s_talent);
    show_page(VERSE_PAGE_VERSE);
}

static void archive_finished_life(void)
{
    char summary[VERSE_ARCHIVE_SUMMARY_MAX];
    vl_summary(&s_state, summary, sizeof(summary));

    verse_archive_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    entry.seed = s_state.seed;
    entry.ending = (uint16_t)vl_ending(&s_state);
    entry.turn = s_state.turn;
    memcpy(entry.mbti, s_state.mbti, sizeof(entry.mbti));
    // The summary buffer matches the archive field exactly, so the copy is
    // length-safe.
    memcpy(entry.summary, summary, sizeof(entry.summary));
    entry.summary[sizeof(entry.summary) - 1u] = '\0';

    if (verse_persistence_append(&entry) == ESP_OK) {
        ESP_LOGI(TAG, "EVENT {\"event_type\":\"passport.verse.completed\","
                      "\"serial\":%u,\"ending\":%u,\"mbti\":\"%s\"}",
                 (unsigned)entry.serial, (unsigned)entry.ending,
                 s_state.mbti[0] != '\0' ? s_state.mbti : "");
    }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
esp_err_t verse_app_start(void)
{
    memset(&s_state, 0, sizeof(s_state));
    memset(&s_archive, 0, sizeof(s_archive));
    s_has_active_life = false;
    s_mbti_index = 0u;
    s_settings_cursor = 0u;
    s_sync_confirm = false;
    s_backlight_on = true;
    s_last_input_us = esp_timer_get_time();

    // Reuse the A1 identity store for the device short ID so the badge keeps
    // one identity across plays.
    identity_store_record_t identity;
    if (identity_persistence_load(&identity) == ESP_OK) {
        snprintf(s_short_id, sizeof(s_short_id), "%s", identity.short_id);
    }

    if (verse_persistence_load(&s_archive) != ESP_OK) {
        ESP_LOGW(TAG, "verse archive load failed");
    }
    ESP_LOGI(TAG, "verse archive ready: count=%u", (unsigned)s_archive.count);

    make_screen(VERSE_PAGE_ENTRY, "ENTRY");
    make_screen(VERSE_PAGE_COVER, "COVER");
    make_screen(VERSE_PAGE_PROLOGUE, "PROLOGUE");
    make_screen(VERSE_PAGE_VERSE, "VERSE");
    make_screen(VERSE_PAGE_RESULT, "RESULT");
    make_screen(VERSE_PAGE_ENDING, "ENDING");
    make_screen(VERSE_PAGE_SCROLL, "SCROLL");
    make_screen(VERSE_PAGE_SETTINGS, "SETTINGS");
    make_link_screen();

    // The jobfair entry card stays the mandatory first screen.
    show_page(VERSE_PAGE_ENTRY);

    // Print the exact fields the provisioning side writes to NTAG213; the MCU
    // cannot write the tag itself.
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const size_t ndef_len = passport_card_build_ndef(PASSPORT_ENTRY_URL, s_short_id,
                                                     ndef, sizeof(ndef));
    ESP_LOGI(TAG, "NTAG213 provisioning fields (host writes, MCU cannot): "
                  "entry_url=%s short_id=%s ndef_bytes=%u",
             PASSPORT_ENTRY_URL, s_short_id, (unsigned)ndef_len);

    // The companion link (L-A) is a platform service, not a play feature.
    // It used to be started by identity_app_start(); when the boot path moved
    // to verse_app_start() the call was dropped with it, so the companion can
    // no longer discover the badge and the golden path has no BLE leg.
    // The badge still never opens a cloud connection: this only advertises
    // the L-A service and answers the companion's hello.
    const esp_err_t link_err = passport_link_start(s_short_id);
    if (link_err != ESP_OK) {
        ESP_LOGW(TAG, "device-link start failed: %s", esp_err_to_name(link_err));
    }

    ESP_LOGI(TAG, "verse life ready: verses=%u scroll=%u link=%s",
             (unsigned)vl_content_count(), (unsigned)VERSE_ARCHIVE_MAX,
             link_err == ESP_OK ? "started" : "degraded");
    return ESP_OK;
}

void verse_app_tick(void)
{
    dl_display_t display;
    const bool valid = passport_link_display_copy(&display);
    if (valid) {
        refresh_link_display(&display);
        if (!s_link_visible) {
            s_page_before_link = s_page;
            lv_screen_load(s_screen_link);
            s_link_visible = true;
            ESP_LOGI(TAG, "link display show: %s", display.headline);
        }
    } else if (s_link_visible) {
        s_link_visible = false;
        show_page(s_page_before_link);
        ESP_LOGI(TAG, "link display hide");
    }

    if (s_backlight_on && s_screen_off_s > 0u) {
        const int64_t now = esp_timer_get_time();
        if (now - s_last_input_us >= (int64_t)s_screen_off_s * 1000000LL) {
            bsp_display_backlight(0);
            s_backlight_on = false;
        }
    }
    if (!s_action_pending) {
        return;
    }
    s_action_pending = false;
    refresh_page();
}

bool verse_app_action_pending(void)
{
    return s_action_pending;
}

static void handle_cover_ok(void)
{
    switch ((verse_menu_item_t)s_cursor) {
        case VERSE_MENU_NEW_LIFE:
            s_dynasty = 0u;
            s_family = 0u;
            s_talent = 0u;
            s_cursor = 0u;
            show_page(VERSE_PAGE_PROLOGUE);
            break;
        case VERSE_MENU_CONTINUE:
            // Resume is only offered when a life is already running.
            if (!s_has_active_life) break;
            show_page(VERSE_PAGE_VERSE);
            break;
        case VERSE_MENU_SCROLL:
            s_cursor = 0u;
            show_page(VERSE_PAGE_SCROLL);
            break;
        case VERSE_MENU_SETTINGS:
            s_settings_cursor = 0u;
            s_sync_confirm = false;
            show_page(VERSE_PAGE_SETTINGS);
            break;
        default:
            break;
    }
}

static void handle_prologue_ok(void)
{
    // The cursor walks dynasty -> family -> talent -> the MBTI hint.
    if (s_cursor < 3u) {
        s_cursor++;
        refresh_page();
        return;
    }
    start_new_life();
}

static void handle_verse_ok(void)
{
    const VlVerseEvent *event = vl_event(&s_state);
    if (event == NULL) {
        return;
    }
    // A gated option is skipped, so the cursor always lands on a playable
    // answer.
    unsigned chosen = s_cursor;
    if (chosen >= VL_OPTION_COUNT
        || !vl_option_available(&s_state, event, chosen)) {
        chosen = VL_OPTION_COUNT;
        for (unsigned option = 0; option < VL_OPTION_COUNT; option++) {
            if (vl_option_available(&s_state, event, option)) {
                chosen = option;
                break;
            }
        }
    }
    if (chosen >= VL_OPTION_COUNT) {
        return;
    }
    if (!vl_choose(&s_state, chosen)) {
        return;
    }
    s_result_option = chosen;
    // The event payload carries the English identifiers, so the contract
    // stays free of non-ASCII prose.
    ESP_LOGI(TAG, "EVENT {\"event_type\":\"passport.verse.chose\","
                  "\"verse\":\"%s\",\"option\":\"%s\"}",
             vl_content_event_id(s_state.current),
             vl_content_option_id(s_state.current, chosen));
    show_page(VERSE_PAGE_RESULT);
}

static void handle_result_ok(void)
{
    // Advancing decides whether the life ends here.
    const bool ended = vl_advance(&s_state);
    if (ended) {
        archive_finished_life();
        s_has_active_life = false;
        show_page(VERSE_PAGE_ENDING);
        return;
    }
    s_cursor = 0u;
    show_page(VERSE_PAGE_VERSE);
}

void verse_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (ev != BSP_BTN_CLICK && ev != BSP_BTN_LONG) return;
    const int64_t now = esp_timer_get_time();
    if (!s_backlight_on) {
        // The first key only wakes the screen; it must not change the page.
        bsp_display_backlight(100);
        s_backlight_on = true;
        s_last_input_us = now;
        return;
    }
    s_last_input_us = now;
    if (!bsp_lvgl_lock(250)) return;

    if (s_link_visible) {
        bsp_lvgl_unlock();
        return;
    }

    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        // Long OK always returns to the entry card.
        show_page(VERSE_PAGE_ENTRY);
        bsp_lvgl_unlock();
        return;
    }
    if (ev != BSP_BTN_CLICK) {
        bsp_lvgl_unlock();
        return;
    }

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        const int step = (btn == BSP_BTN_UP) ? -1 : 1;
        switch (s_page) {
            case VERSE_PAGE_COVER: {
                int next = (int)s_cursor;
                for (unsigned guard = 0u; guard < VERSE_MENU_COUNT; guard++) {
                    next = (next + step + VERSE_MENU_COUNT) % VERSE_MENU_COUNT;
                    if (s_has_active_life || next != (int)VERSE_MENU_CONTINUE) {
                        break;
                    }
                }
                s_cursor = (unsigned)next;
                break;
            }
            case VERSE_PAGE_PROLOGUE: {
                if (s_cursor == 0u) {
                    s_dynasty = (uint8_t)((s_dynasty + verse_text_dynasty_count()
                                           + step) % verse_text_dynasty_count());
                } else if (s_cursor == 1u) {
                    s_family = (uint8_t)((s_family + verse_text_family_count()
                                          + step) % verse_text_family_count());
                } else if (s_cursor == 2u) {
                    s_talent = (uint8_t)((s_talent + verse_text_talent_count()
                                          + step) % verse_text_talent_count());
                } else {
                    s_mbti_index = (unsigned)(((int)s_mbti_index + step
                                                  + (int)MBTI_TYPE_COUNT)
                                                 % (int)MBTI_TYPE_COUNT);
                    snprintf(s_mbti, sizeof(s_mbti), "%s",
                             MBTI_TYPES[s_mbti_index]);
                }
                break;
            }
            case VERSE_PAGE_SETTINGS: {
                s_sync_confirm = false;
                s_settings_cursor =
                    (unsigned)(((int)s_settings_cursor + step
                                + (int)VERSE_SETTING_COUNT)
                               % (int)VERSE_SETTING_COUNT);
                break;
            }
            case VERSE_PAGE_VERSE: {
                const VlVerseEvent *event = vl_event(&s_state);
                if (event != NULL) {
                    const int next = ((int)s_cursor + step + VL_OPTION_COUNT)
                                     % VL_OPTION_COUNT;
                    s_cursor = (unsigned)next;
                }
                break;
            }
            case VERSE_PAGE_SCROLL: {
                const unsigned count = s_archive.count;
                if (count > 0u) {
                    const int next = ((int)s_cursor + step + (int)count)
                                     % (int)count;
                    s_cursor = (unsigned)next;
                }
                break;
            }
            default:
                break;
        }
        refresh_page();
    } else if (btn == BSP_BTN_OK) {
        switch (s_page) {
            case VERSE_PAGE_ENTRY:
                // The entry card is the mandatory first screen; OK enters the
                // play.
                s_cursor = 0u;
                show_page(VERSE_PAGE_COVER);
                break;
            case VERSE_PAGE_COVER:
                handle_cover_ok();
                break;
            case VERSE_PAGE_PROLOGUE:
                handle_prologue_ok();
                break;
            case VERSE_PAGE_VERSE:
                handle_verse_ok();
                break;
            case VERSE_PAGE_RESULT:
                handle_result_ok();
                break;
            case VERSE_PAGE_ENDING:
                show_page(VERSE_PAGE_COVER);
                break;
            case VERSE_PAGE_SCROLL:
                show_page(VERSE_PAGE_COVER);
                break;
            case VERSE_PAGE_SETTINGS:
                if (s_settings_cursor == (unsigned)VERSE_SETTING_SYNC) {
                    if (!s_sync_confirm) {
                        s_sync_confirm = true;
                    } else {
                        s_sync_confirm = false;
                        ESP_LOGI(TAG, "sync requested while offline: "
                                      "keeping the offline verse set");
                    }
                } else if (s_settings_cursor ==
                           (unsigned)VERSE_SETTING_VOLUME) {
                    if (s_volume == 100u) {
                        s_volume = 80u;
                    } else if (s_volume == 80u) {
                        s_volume = 50u;
                    } else if (s_volume == 50u) {
                        s_volume = 20u;
                    } else {
                        s_volume = 100u;
                    }
                    bsp_audio_set_volume((uint8_t)s_volume);
                } else {
                    if (s_screen_off_s == 60u) {
                        s_screen_off_s = 30u;
                    } else if (s_screen_off_s == 30u) {
                        s_screen_off_s = 0u;
                    } else {
                        s_screen_off_s = 60u;
                    }
                }
                refresh_page();
                break;
            default:
                break;
        }
    }
    bsp_lvgl_unlock();
}
