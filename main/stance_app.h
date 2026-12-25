// main/stance_app.h
// Stance Compass play: TODAY -> MY STANCE -> COMPASS -> ENCOUNTERS.
//
// Four pages, boot straight into TODAY. Long-press OK returns to TODAY from
// any page.
//
// The tap exchange is non-blocking: a short OK press only requests one tap and
// the result arrives through the tick path, so no button callback ever blocks.
#pragma once

#include <stdbool.h>

#include "bsp_button.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Builds the four screens, restores the stored day state and loads TODAY.
// Caller must hold the LVGL lock.
esp_err_t stance_app_start(void);

// Key dispatch from the main input task. Takes the LVGL lock internally.
void stance_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev);

// Periodic tick: advances the day anchor and applies a pending tap result.
// Caller must hold the LVGL lock.
void stance_app_tick(void);

// True when a tap result is waiting to be applied.
bool stance_app_tap_pending(void);

#ifdef __cplusplus
}
#endif
