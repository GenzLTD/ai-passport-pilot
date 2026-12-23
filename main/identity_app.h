// main/identity_app.h — first real play: Layer-0 identity card + offline consensus.
#pragma once

#include "bsp_button.h"
#include "esp_err.h"

// Builds the three application screens and loads the identity card.
// Caller must hold the LVGL lock.
esp_err_t identity_app_start(void);

// Key dispatch from the main input task. Takes the LVGL lock internally.
void identity_app_on_key(bsp_btn_t btn, bsp_btn_ev_t ev);

// Polls device-link display state and shows/restores the result screen.
// Caller must hold the LVGL lock. Safe to call from a periodic task.
void identity_app_tick(void);
