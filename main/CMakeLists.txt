idf_component_register(
    SRCS "main.c"
         "identity_app.c"
         "identity_persistence.c"
         "passport_link.c"
         "ui_pixel.c"
         "ui_pixel_math.c"
         "lv_font_passport_cjk_16.c"
    INCLUDE_DIRS "."
    REQUIRES bsp consensus identity_store esp_timer nvs_flash device_link bt
)
