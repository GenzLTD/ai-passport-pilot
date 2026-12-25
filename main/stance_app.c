// main/stance_app.c
// Stance Compass — AI Passport's first original play.
//
// Four pages: TODAY (daily question) -> MY STANCE (my pick) -> COMPASS
// (aligned / different / complementary + topic) -> ENCOUNTERS (today's log).
// Long-press OK returns to TODAY.
//
// Rules live in components/stance (pure C99, host-testable); the screen
// layouts live in main/stance_app_text.c (also pure C). This file only wires
// them to LVGL and the buttons.
//
// Privacy: a stance carries a bounded option ID and a 4-byte short ID. No
// free text, names, avatars, phone numbers or talent profiles.
#include "stance_app.h"

#include "bsp_display.h"
#include "bsp_button.h"
#include "ui_pixel.h"
#include "identity_persistence.h"
#include "passport_card.h"
#include "passport_link.h"
#include "stance.h"
#include "stance_app_text.h"
#include "stance_link.h"
#include "stance_persistence.h"
#include "lvgl.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "stance_app";

LV_FONT_DECLARE(lv_font_passport_cjk_16);

typedef enum {
    STANCE_PAGE_ENTRY = 0,
    STANCE_PAGE_TODAY,
    STANCE_PAGE_MY_STANCE,
    STANCE_PAGE_COMPASS,
    STANCE_PAGE_ENCOUNTERS,
    STANCE_PAGE_COUNT,
} stance_page_t;

static lv_obj_t *s_screen[STANCE_PAGE_COUNT];
static lv_obj_t *s_label[STANCE_PAGE_COUNT];
static stance_page_t s_page = STANCE_PAGE_ENTRY;

static stance_state_t s_state;
static stance_choice_t s_cursor = STANCE_A;
static bool s_picking = false;
static char s_short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u] =
    PASSPORT_LINK_SHORT_ID;

// Tap result, applied from the tick path so the button callback never blocks.
static bool s_tap_pending;
static stance_choice_t s_peer_choice = STANCE_NONE;
static stance_relation_t s_relation = STANCE_RELATION_DIVERGE;
static char s_peer_label[8];

static const stance_question_t *current_question(void)
{
    const stance_question_t *q = stance_question_by_id(s_state.today_answer.question_id);
    if (q == NULL) {
        q = stance_question_by_day(s_state.day_index);
    }
    if (q == NULL) {
        q = stance_question_by_day(0u);
    }
    return q;
}

// ---------------------------------------------------------------------------
// Screens
// ---------------------------------------------------------------------------
static lv_obj_t *make_screen(stance_page_t page, const char *title)
{
    s_screen[page] = ui_pixel_screen_create(title);
    lv_obj_t *panel = ui_pixel_panel_create(s_screen[page], 12, 54, 216, 208, UI_PAPER);
    s_label[page] = lv_label_create(panel);
    lv_obj_set_pos(s_label[page], 10, 10);
    lv_obj_set_width(s_label[page], 196);
    lv_label_set_long_mode(s_label[page], LV_LABEL_LONG_WRAP);
    // The entry card carries a long URL, so it uses the wider CJK font like
    // the jobfair entry screen does.
    if (page == STANCE_PAGE_ENTRY) {
        lv_obj_set_style_text_font(s_label[page], &lv_font_passport_cjk_16, 0);
    } else {
        lv_obj_set_style_text_font(s_label[page], &lv_font_montserrat_14, 0);
    }
    lv_obj_set_style_text_color(s_label[page], lv_color_hex(UI_INK), 0);
    return s_screen[page];
}

static void refresh_entry(void)
{
    char buf[384];
    const int n = snprintf(buf, sizeof(buf),
                           "JOBFAIR ENTRY\n"
                           "-------------\n"
                           "SHORT ID\n"
                           "  %s\n\n"
                           "ENTRY URL\n"
                           "  %s\n\n"
                           "SHOW TO PHONE\n"
                           "OR TAP TAG\n\n"
                           "UP/DN PAGES\n"
                           "HOLD OK HOME",
                           s_short_id, PASSPORT_ENTRY_URL);
    if (n < 0) return;
    lv_label_set_text(s_label[STANCE_PAGE_ENTRY], buf);
}

static void refresh_today(void)
{
    const stance_question_t *q = current_question();
    if (q == NULL) return;
    char buf[512];
    const size_t n = stance_text_today(buf, sizeof(buf), q, s_cursor,
                                        stance_state_time_unsynced(&s_state));
    if (n == 0u) return;
    lv_label_set_text(s_label[STANCE_PAGE_TODAY], buf);
}

static void refresh_my_stance(void)
{
    const stance_question_t *q = current_question();
    if (q == NULL) return;
    char buf[512];
    const size_t n = stance_text_my_stance(buf, sizeof(buf), q,
                                           s_state.today_answer.choice,
                                           s_picking);
    if (n == 0u) return;
    lv_label_set_text(s_label[STANCE_PAGE_MY_STANCE], buf);
}

static void refresh_compass(void)
{
    const stance_question_t *q = current_question();
    if (q == NULL) return;
    char buf[512];
    const size_t n = stance_text_compass(buf, sizeof(buf), q,
                                         s_state.today_answer.choice,
                                         s_peer_choice, s_relation,
                                         s_peer_label);
    if (n == 0u) return;
    lv_label_set_text(s_label[STANCE_PAGE_COMPASS], buf);
}

static void refresh_encounters(void)
{
    const stance_question_t *q = current_question();
    char buf[512];
    const size_t n = stance_text_encounters(buf, sizeof(buf), &s_state, q);
    if (n == 0u) return;
    lv_label_set_text(s_label[STANCE_PAGE_ENCOUNTERS], buf);
}

static void refresh_page(void)
{
    switch (s_page) {
        case STANCE_PAGE_ENTRY:      refresh_entry(); break;
        case STANCE_PAGE_MY_STANCE:  refresh_my_stance(); break;
        case STANCE_PAGE_COMPASS:    refresh_compass(); break;
        case STANCE_PAGE_ENCOUNTERS: refresh_encounters(); break;
        default:                     refresh_today(); break;
    }
}

static void show_page(stance_page_t page)
{
    s_page = page;
    refresh_page();
    lv_screen_load(s_screen[s_page]);
}

// ---------------------------------------------------------------------------
// Tap handling
// ---------------------------------------------------------------------------
static void request_tap(void)
{
    uint8_t frame[STANCE_WIRE_SIZE];
    char label[8];
    if (stance_link_request(frame, label, sizeof(label)) != ESP_OK) {
        ESP_LOGW(TAG, "tap request failed");
        return;
    }

    uint16_t peer_question = 0u;
    stance_choice_t peer_choice = STANCE_NONE;
    uint32_t peer_id = 0u;
    if (!stance_wire_decode(frame, &peer_question, &peer_choice, &peer_id)) {
        ESP_LOGW(TAG, "tap frame decode failed");
        return;
    }

    s_peer_choice = peer_choice;
    s_relation = stance_compare(s_state.today_answer.choice, peer_choice);
    snprintf(s_peer_label, sizeof(s_peer_label), "%s", label);
    s_tap_pending = true;
}

static void apply_tap(void)
{
    if (!s_tap_pending) {
        return;
    }
    s_tap_pending = false;

    stance_encounter_t encounter;
    memset(&encounter, 0, sizeof(encounter));
    encounter.question_id = s_state.today_answer.question_id;
    encounter.self_choice = s_state.today_answer.choice;
    encounter.peer_choice = s_peer_choice;
    encounter.relation = s_relation;
    encounter.ts_min = (uint32_t)(esp_timer_get_time() / (60LL * 1000000LL));

    stance_log_push(&s_state, &encounter);
    (void)stance_persistence_request_save(&s_state);

    ESP_LOGI(TAG, "EVENT {\"event_type\":\"passport.stance.compared\","
                  "\"question_id\":%u,\"relation\":\"%s\"}",
             (unsigned)encounter.question_id, stance_relation_label(s_relation));

    s_picking = false;
    show_page(STANCE_PAGE_COMPASS);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
esp_err_t stance_app_start(void)
{
    stance_state_init(&s_state);

    // Reuse the A1 identity store for the device short ID so the badge keeps
    // one identity across plays (review decision #9.1).
    identity_store_record_t identity;
    if (identity_persistence_load(&identity) == ESP_OK) {
        snprintf(s_short_id, sizeof(s_short_id), "%s", identity.short_id);
    }

    const esp_err_t load_err = stance_persistence_load(&s_state);
    if (load_err == ESP_OK) {
        ESP_LOGI(TAG, "stance state restored: day=%u answers=%u synced=%d",
                 (unsigned)s_state.day_index, (unsigned)stance_log_count(&s_state),
                 (int)s_state.time_synced);
    } else if (load_err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "stance state load failed: %s", esp_err_to_name(load_err));
    }

    make_screen(STANCE_PAGE_ENTRY, "ENTRY");
    make_screen(STANCE_PAGE_TODAY, "TODAY");
    make_screen(STANCE_PAGE_MY_STANCE, "MY STANCE");
    make_screen(STANCE_PAGE_COMPASS, "COMPASS");
    make_screen(STANCE_PAGE_ENCOUNTERS, "ENCOUNTERS");
    // The jobfair entry card stays the mandatory first screen (decision in
    // issue #10): show the short ID and the entry URL before the play starts.
    show_page(STANCE_PAGE_ENTRY);

    // Print the exact fields the provisioning side writes to NTAG213; the MCU
    // cannot write the tag itself.
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const size_t ndef_len = passport_card_build_ndef(PASSPORT_ENTRY_URL, s_short_id,
                                                     ndef, sizeof(ndef));
    ESP_LOGI(TAG, "NTAG213 provisioning fields (host writes, MCU cannot): "
                  "entry_url=%s short_id=%s ndef_bytes=%u",
             PASSPORT_ENTRY_URL, s_short_id, (unsigned)ndef_len);

    ESP_LOGI(TAG, "stance compass ready (peers=%u)",
             (unsigned)stance_link_peer_count());
    return ESP_OK;
}

void stance_app_tick(void)
{
    // Day anchor: the boot uptime in minutes, unsynced until a BLE time
    // reference arrives.
    const uint32_t uptime_min =
        (uint32_t)(esp_timer_get_time() / (60LL * 1000000LL));
    if (stance_state_advance_time(&s_state, uptime_min, false)) {
        (void)stance_persistence_request_save(&s_state);
        ESP_LOGI(TAG, "day rollover -> day %u", (unsigned)s_state.day_index);
        s_cursor = STANCE_A;
    }

    apply_tap();
}

bool stance_app_tap_pending(void)
{
    return s_tap_pending;
}

void stance_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (ev != BSP_BTN_CLICK && ev != BSP_BTN_LONG) return;
    if (!bsp_lvgl_lock(250)) return;

    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        s_picking = false;
        show_page(STANCE_PAGE_ENTRY);
        bsp_lvgl_unlock();
        return;
    }

    if (ev != BSP_BTN_CLICK) {
        bsp_lvgl_unlock();
        return;
    }

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        const int step = (btn == BSP_BTN_UP) ? -1 : 1;
        if (s_page == STANCE_PAGE_TODAY ||
            (s_page == STANCE_PAGE_MY_STANCE && s_picking)) {
            s_cursor = (stance_choice_t)((s_cursor + STANCE_OPTION_COUNT + step)
                                          % STANCE_OPTION_COUNT);
            refresh_page();
        } else {
            const int next = ((int)s_page + step + STANCE_PAGE_COUNT)
                             % STANCE_PAGE_COUNT;
            show_page((stance_page_t)next);
        }
    } else if (btn == BSP_BTN_OK) {
        if (s_page == STANCE_PAGE_ENTRY) {
            // The entry card is the mandatory first screen; OK enters the play.
            show_page(STANCE_PAGE_TODAY);
        } else if (s_page == STANCE_PAGE_TODAY) {
            // Confirm the stance and move on.
            const stance_question_t *q = current_question();
            if (q != NULL) {
                (void)stance_state_record_answer(&s_state, q->question_id, s_cursor);
                (void)stance_persistence_request_save(&s_state);
                ESP_LOGI(TAG, "EVENT {\"event_type\":\"passport.stance.expressed\","
                              "\"question_id\":%u,\"choice\":\"%c\"}",
                         (unsigned)s_state.today_answer.question_id,
                         stance_choice_label(s_state.today_answer.choice)[0]);
            }
            s_picking = false;
            show_page(STANCE_PAGE_MY_STANCE);
        } else if (s_page == STANCE_PAGE_MY_STANCE) {
            if (!s_picking) {
                // Change the pick, then ask for a tap.
                s_picking = true;
                s_cursor = s_state.today_answer.choice < STANCE_OPTION_COUNT
                               ? s_state.today_answer.choice
                               : STANCE_A;
                refresh_my_stance();
            } else {
                const stance_question_t *q = current_question();
                if (q == NULL) {
                    bsp_lvgl_unlock();
                    return;
                }
                (void)stance_state_record_answer(&s_state, q->question_id, s_cursor);
                (void)stance_persistence_request_save(&s_state);
                request_tap();
            }
        } else if (s_page == STANCE_PAGE_COMPASS) {
            show_page(STANCE_PAGE_ENCOUNTERS);
        } else {
            show_page(STANCE_PAGE_TODAY);
        }
    }
    bsp_lvgl_unlock();
}
