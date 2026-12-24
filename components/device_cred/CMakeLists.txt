idf_component_register(
    SRCS "device_cred.c"
    INCLUDE_DIRS "include"
    REQUIRES mbedtls nvs_flash esp_timer esp_hw_support log
)
