// main/identity_app.c — AI Passport jobfair middle-access card + offline consensus.
//
// Four screens (no demo menu), boot straight into ENTRY:
//   ENTRY     - middle access card: entry_url + NVS-persisted short_id (no token/resume)
//   IDENTITY  - Layer 0 profile: short ID, value/interest tags
//   MY TAGS   - 16 value tags, UP/DOWN moves cursor, OK toggles
//   CONSENSUS - simulated NFC tap -> local consensus score and visible layer
//
// Hardware fact: NTAG213 is a passive NFC tag with no MCU-facing BSP API, so
// firmware cannot write the tag. The ENTRY screen displays the exact two fields
// (entry_url + short_id) that the provisioning side writes to NTAG213 NDEF; see
// components/passport_card and docs/ntag-writing-spec.md. The MOCK peer registry
// below is only the consensus-play demo and is not part of the check-in path.
#include "identity_app.h"

#include "consensus.h"
#include "identity_persistence.h"
#include "passport_card.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "ui_pixel.h"
#include "lvgl.h"
#include "esp_log.h"
#include "passport_link.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "identity_app";

LV_FONT_DECLARE(lv_font_passport_cjk_16);

typedef enum {
    PAGE_ENTRY = 0,
    PAGE_IDENTITY,
    PAGE_TAGS,
    PAGE_RESULT,
    PAGE_COUNT,
} app_page_t;

typedef struct {
    const char *short_id;
    const char *label;
    consensus_profile_t profile;
} mock_peer_t;

static lv_obj_t *s_screen[PAGE_COUNT];
static lv_obj_t *s_label[PAGE_COUNT];
static app_page_t s_page = PAGE_ENTRY;

static lv_obj_t *s_screen_link;
static lv_obj_t *s_label_link;
static bool s_link_visible;
static app_page_t s_page_before_link = PAGE_ENTRY;

static consensus_profile_t s_self;
static char s_short_id[IDENTITY_STORE_SHORT_ID_MAX + 1u] =
    PASSPORT_LINK_SHORT_ID;
static consensus_result_t s_result;
static mock_peer_t s_peers[3];
static uint8_t s_peer_index;
static uint8_t s_tag_cursor;
static bool s_tap_done;

static void log_event(const char *event_type) {
    ESP_LOGI(TAG, "EVENT {\"event_type\":\"%s\",\"badge_id\":\"%s\"}",
             event_type, s_short_id);
}

// ---------------------------------------------------------------------------
// Mock peer registry — MOCK-NFC: replace with real NTAG213 NDEF decode later.
// ---------------------------------------------------------------------------
static void add_value(consensus_profile_t *p, uint8_t a, uint8_t b, uint8_t c) {
    consensus_profile_set_value(p, a);
    if (b != 0xFFu) consensus_profile_set_value(p, b);
    if (c != 0xFFu) consensus_profile_set_value(p, c);
}

static void add_interest(consensus_profile_t *p, uint8_t a, uint8_t b, uint8_t c) {
    consensus_profile_set_interest(p, a);
    if (b != 0xFFu) consensus_profile_set_interest(p, b);
    if (c != 0xFFu) consensus_profile_set_interest(p, c);
}

static void init_profiles(const identity_store_record_t *saved) {
    consensus_profile_init(&s_self);
    if (saved != NULL) {
        s_self.value_mask = saved->value_mask;
        s_self.interest_mask = saved->interest_mask;
        snprintf(s_short_id, sizeof(s_short_id), "%s", saved->short_id);
    } else {
        snprintf(s_short_id, sizeof(s_short_id), "%s", PASSPORT_LINK_SHORT_ID);
        add_value(&s_self, 0u, 2u, 3u);        // OPEN, BUILD, LEARN
        add_interest(&s_self, 0u, 1u, 0xFFu);  // AI, CODE
    }

    for (size_t i = 0; i < 3; i++) {
        consensus_profile_init(&s_peers[i].profile);
    }

    s_peers[0].short_id = "a1b2";
    s_peers[0].label = "PEER A1B2";
    add_value(&s_peers[0].profile, 0u, 2u, 3u);
    add_interest(&s_peers[0].profile, 0u, 1u, 0xFFu);

    s_peers[1].short_id = "c3d4";
    s_peers[1].label = "PEER C3D4";
    add_value(&s_peers[1].profile, 6u, 9u, 12u);
    add_interest(&s_peers[1].profile, 3u, 10u, 4u);

    s_peers[2].short_id = "e5f6";
    s_peers[2].label = "PEER E5F6";
    add_value(&s_peers[2].profile, 0u, 10u, 15u);
    add_interest(&s_peers[2].profile, 0u, 2u, 5u);

    s_peer_index = 0;
    s_tag_cursor = 0;
    s_tap_done = false;
}

static void run_tap(void) {
    const mock_peer_t *peer = &s_peers[s_peer_index];
    // Mock social context: first peer already knows the owner; others are strangers.
    const bool mutual = (s_peer_index == 0u);
    const bool explicit = false;
    s_result = consensus_calculate(&s_self, &peer->profile, mutual, explicit);
    s_tap_done = true;
    log_event("passport.nfc.tapped");
    log_event("passport.identity.exchanged");
}

// ---------------------------------------------------------------------------
// Screen builders
// ---------------------------------------------------------------------------
static lv_obj_t *make_screen(app_page_t page, const char *title) {
    s_screen[page] = ui_pixel_screen_create(title);
    lv_obj_t *panel = ui_pixel_panel_create(s_screen[page], 12, 54, 216, 208, UI_PAPER);
    s_label[page] = lv_label_create(panel);
    lv_obj_set_pos(s_label[page], 10, 10);
    if (page == PAGE_ENTRY) {
        lv_obj_set_width(s_label[page], 196);
        lv_label_set_long_mode(s_label[page], LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(s_label[page], &lv_font_passport_cjk_16, 0);
    } else {
        lv_obj_set_style_text_font(s_label[page], &lv_font_montserrat_14, 0);
    }
    lv_obj_set_style_text_color(s_label[page], lv_color_hex(UI_INK), 0);
    return s_screen[page];
}

static void make_link_screen(void) {
    s_screen_link = ui_pixel_screen_create("RESULT");
    lv_obj_t *panel = ui_pixel_panel_create(s_screen_link, 12, 54, 216, 208, UI_PAPER);
    s_label_link = lv_label_create(panel);
    lv_obj_set_pos(s_label_link, 10, 8);
    lv_obj_set_width(s_label_link, 196);
    lv_label_set_long_mode(s_label_link, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_label_link, &lv_font_passport_cjk_16, 0);
    lv_obj_set_style_text_color(s_label_link, lv_color_hex(UI_INK), 0);
}

static void refresh_link_display(const dl_display_t *display) {
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "%s\n\n", display->headline);
    if (n < 0) return;
    for (uint8_t i = 0; i < display->line_count; i++) {
        const int wrote = snprintf(buf + n, sizeof(buf) - (size_t)n, "%s\n",
                                   display->lines[i]);
        if (wrote < 0 || (size_t)n + (size_t)wrote >= sizeof(buf)) return;
        n += wrote;
    }
    snprintf(buf + n, sizeof(buf) - (size_t)n, "\nSTATUS %s\nTTL   %us",
             display->status, (unsigned)display->ttl_s);
    lv_label_set_text(s_label_link, buf);
}

static void refresh_entry(void) {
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
    lv_label_set_text(s_label[PAGE_ENTRY], buf);
}

static void refresh_identity(void) {
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "ID   PASSPORT-%s\n"
                     "LAYER 0 / PUBLIC SELF\n\n"
                     "VALUES\n"
                     "  %s %s %s\n\n"
                     "INTERESTS\n"
                     "  %s %s\n\n"
                     "OK    TAP / SIMULATE\n"
                     "UP/DN CHANGE PAGE",
                     s_short_id, consensus_value_name(0), consensus_value_name(2),
                     consensus_value_name(3), consensus_interest_name(0),
                     consensus_interest_name(1));
    if (n < 0) return;
    lv_label_set_text(s_label[PAGE_IDENTITY], buf);
}

static void refresh_tags(void) {
    char buf[512];
    const uint8_t base = (uint8_t)((s_tag_cursor / 8u) * 8u);
    int n = snprintf(buf, sizeof(buf), "MY VALUE TAGS  %u/16\n\n",
                     (unsigned)(s_tag_cursor + 1u));
    if (n < 0) return;
    for (uint8_t i = 0; i < 8u && base + i < CONSENSUS_TAG_COUNT; i++) {
        const uint8_t id = (uint8_t)(base + i);
        const bool set = consensus_profile_has_value(&s_self, id);
        int wrote = snprintf(buf + n, sizeof(buf) - (size_t)n, "%c [%c] %s\n",
                             id == s_tag_cursor ? '>' : ' ',
                             set ? 'x' : ' ', consensus_value_name(id));
        if (wrote < 0 || (size_t)n + (size_t)wrote >= sizeof(buf)) return;
        n += wrote;
    }
    int tail = snprintf(buf + n, sizeof(buf) - (size_t)n,
                        "\nUP/DOWN MOVE\nOK       TOGGLE");
    if (tail > 0) n += tail;
    lv_label_set_text(s_label[PAGE_TAGS], buf);
}

static void append_common(char *buf, size_t cap, int *n, uint32_t mask,
                          const char *(*name_fn)(uint8_t)) {
    uint8_t shown = 0;
    for (uint8_t i = 0; i < CONSENSUS_TAG_COUNT && shown < 4u; i++) {
        if ((mask & (UINT32_C(1) << i)) == 0u) continue;
        int wrote = snprintf(buf + *n, cap - (size_t)*n, "%s ", name_fn(i));
        if (wrote <= 0 || (size_t)*n + (size_t)wrote >= cap) return;
        *n += wrote;
        shown++;
    }
    if (shown == 0u) {
        int wrote = snprintf(buf + *n, cap - (size_t)*n, "-");
        if (wrote > 0) *n += wrote;
    }
}

static void refresh_result(void) {
    char buf[384];
    const mock_peer_t *peer = &s_peers[s_peer_index];
    if (!s_tap_done) {
        lv_label_set_text(s_label[PAGE_RESULT],
                          "NO TAP YET\n\nGo to ID CARD\nand press OK.");
        return;
    }
    int n = snprintf(buf, sizeof(buf),
                     "PEER   %s\n"
                     "SCORE  %u (+30 base)\n"
                     "TRUST  %u\n"
                     "VISIBLE %s\n\n"
                     "COMMON VALUES\n  ",
                     peer->label, (unsigned)s_result.score,
                     (unsigned)s_result.trust_depth,
                     consensus_layer_label(s_result.visible_layer));
    if (n < 0) return;
    append_common(buf, sizeof(buf), &n, s_result.common_values, consensus_value_name);
    int mid = snprintf(buf + n, sizeof(buf) - (size_t)n, "\nCOMMON INTERESTS\n  ");
    if (mid > 0) n += mid;
    append_common(buf, sizeof(buf), &n, s_result.common_interests, consensus_interest_name);
    int tail = snprintf(buf + n, sizeof(buf) - (size_t)n,
                        "\n\nOK    NEXT PEER\nUP/DN CHANGE PAGE");
    if (tail > 0) n += tail;
    lv_label_set_text(s_label[PAGE_RESULT], buf);
}

static void refresh_page(void) {
    switch (s_page) {
        case PAGE_ENTRY:  refresh_entry(); break;
        case PAGE_TAGS:   refresh_tags(); break;
        case PAGE_RESULT: refresh_result(); break;
        default:          refresh_identity(); break;
    }
}

static void show_page(app_page_t page) {
    s_page = page;
    refresh_page();
    lv_screen_load(s_screen[s_page]);
}

void identity_app_tick(void) {
    dl_display_t display;
    const bool valid = passport_link_display_copy(&display);
    static uint32_t calls;
    calls++;
    if ((calls % 25u) == 0u) {
        ESP_LOGI(TAG, "tick valid=%d visible=%d", (int)valid, (int)s_link_visible);
    }
    if (valid) {
        if (!s_link_visible) {
            s_page_before_link = s_page;
            refresh_link_display(&display);
            lv_screen_load(s_screen_link);
            s_link_visible = true;
            ESP_LOGI(TAG, "link display show: %s (active=%p link=%p)",
                     display.headline, (void *)lv_screen_active(),
                     (void *)s_screen_link);
        }
        return;
    }
    if (s_link_visible) {
        s_link_visible = false;
        show_page(s_page_before_link);
        ESP_LOGI(TAG, "link display hide");
    }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
esp_err_t identity_app_start(void) {
    identity_store_record_t saved;
    const esp_err_t load_err = identity_persistence_load(&saved);
    if (load_err == ESP_OK) {
        init_profiles(&saved);
    } else if (load_err == ESP_ERR_NOT_FOUND) {
        init_profiles(NULL);
        const esp_err_t save_err =
            identity_persistence_request_save(s_short_id,
                                              s_self.value_mask,
                                              s_self.interest_mask);
        if (save_err != ESP_OK) {
            ESP_LOGE(TAG, "default identity save request failed: %s",
                     esp_err_to_name(save_err));
            return save_err;
        }
    } else {
        ESP_LOGE(TAG, "identity load failed: %s", esp_err_to_name(load_err));
        return load_err;
    }

    if (!passport_card_entry_url_valid(PASSPORT_ENTRY_URL) ||
        !passport_card_short_id_valid(s_short_id)) {
        ESP_LOGE(TAG, "entry card fields invalid: url=%s short_id=%s",
                 PASSPORT_ENTRY_URL, s_short_id);
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t ndef[PASSPORT_CARD_NDEF_CAPACITY];
    const size_t ndef_len = passport_card_build_ndef(PASSPORT_ENTRY_URL, s_short_id,
                                                     ndef, sizeof(ndef));
    if (ndef_len == 0u) {
        ESP_LOGE(TAG, "entry card NDEF build failed");
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "NTAG213 provisioning fields (host writes, MCU cannot): "
                  "entry_url=%s short_id=%s ndef_bytes=%u",
             PASSPORT_ENTRY_URL, s_short_id, (unsigned)ndef_len);

    make_screen(PAGE_ENTRY, "ENTRY");
    make_screen(PAGE_IDENTITY, "ID CARD");
    make_screen(PAGE_TAGS, "MY TAGS");
    make_screen(PAGE_RESULT, "CONSENSUS");
    make_link_screen();
    show_page(PAGE_ENTRY);
    const esp_err_t link_err = passport_link_start(s_short_id);
    if (link_err != ESP_OK) {
        ESP_LOGW(TAG, "device-link start failed: %s", esp_err_to_name(link_err));
    }
    ESP_LOGI(TAG, "identity app ready (entry card + consensus demo peers=%d)",
             (int)(sizeof(s_peers) / sizeof(s_peers[0])));
    return ESP_OK;
}

void identity_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev) {
    if (ev != BSP_BTN_CLICK && ev != BSP_BTN_LONG) return;
    if (!bsp_lvgl_lock(250)) return;

    if (s_link_visible) {
        bsp_lvgl_unlock();
        return;
    }

    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        show_page(PAGE_ENTRY);
        bsp_lvgl_unlock();
        return;
    }

    if (ev != BSP_BTN_CLICK) {
        bsp_lvgl_unlock();
        return;
    }

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        const int step = (btn == BSP_BTN_UP) ? -1 : 1;
        if (s_page == PAGE_TAGS) {
            s_tag_cursor = (uint8_t)((s_tag_cursor + CONSENSUS_TAG_COUNT + step)
                                     % CONSENSUS_TAG_COUNT);
            refresh_tags();
        } else {
            const int next = ((int)s_page + step + PAGE_COUNT) % PAGE_COUNT;
            show_page((app_page_t)next);
        }
    } else if (btn == BSP_BTN_OK) {
        if (s_page == PAGE_ENTRY) {
            show_page(PAGE_IDENTITY);
        } else if (s_page == PAGE_TAGS) {
            if (consensus_profile_has_value(&s_self, s_tag_cursor)) {
                consensus_profile_clear_value(&s_self, s_tag_cursor);
            } else {
                consensus_profile_set_value(&s_self, s_tag_cursor);
            }
            const esp_err_t save_err =
                identity_persistence_request_save(s_short_id,
                                                  s_self.value_mask,
                                                  s_self.interest_mask);
            if (save_err != ESP_OK) {
                ESP_LOGW(TAG, "identity save request failed: %s",
                         esp_err_to_name(save_err));
            }
            log_event("passport.identity.synced");
            refresh_tags();
        } else {
            s_peer_index = (uint8_t)((s_peer_index + 1u)
                                     % (sizeof(s_peers) / sizeof(s_peers[0])));
            run_tap();
            show_page(PAGE_RESULT);
        }
    }
    bsp_lvgl_unlock();
}
