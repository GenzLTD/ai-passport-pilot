// main/verse_app.h
// Verse Life play: ENTRY -> COVER -> PROLOGUE -> VERSE -> RESULT -> ENDING,
// with a SCROLL page for the archived lives.
//
// The rules live in components/verse_life (pure C99, host-testable) and the
// screen layouts in main/verse_app_text.c (also pure C). This file only wires
// them to LVGL and the buttons.
//
// The entry card stays the mandatory boot screen: the jobfair check-in must
// not be displaced by the play.
//
// Every button callback only posts a request; the work happens in the tick
// path, so no callback ever blocks.
#pragma once

#include <stdbool.h>

#include "bsp_button.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Builds the screens, restores the archive and loads the entry card.
// Caller must hold the LVGL lock.
esp_err_t verse_app_start(void);

// Key dispatch from the main input task. Takes the LVGL lock internally.
void verse_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev);

// Periodic tick: applies a pending key action. Caller must hold the LVGL
// lock.
void verse_app_tick(void);

// True when a key action is waiting to be applied.
bool verse_app_action_pending(void);

#ifdef __cplusplus
}
#endif
