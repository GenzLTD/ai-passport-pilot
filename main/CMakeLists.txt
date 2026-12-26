execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE PASSPORT_GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT PASSPORT_GIT_SHA)
    set(PASSPORT_GIT_SHA "unknown")
endif()

idf_component_register(
    SRCS "main.c"
         "identity_app.c"
         "identity_card_text.c"
         "identity_persistence.c"
         "passport_link.c"
         "stance_app.c"
         "stance_app_text.c"
         "stance_link.c"
         "stance_persistence.c"
         "verse_app.c"
         "verse_app_text.c"
         "verse_persistence.c"
         "ui_pixel.c"
         "ui_pixel_math.c"
         "lv_font_passport_cjk_16.c"
    INCLUDE_DIRS "."
    REQUIRES bsp consensus identity_store passport_card stance verse_life verse_archive esp_timer nvs_flash device_link bt device_cred
)

set(PASSPORT_ENTRY_URL "" CACHE STRING
    "Entry URL shown and written to NTAG (overrides the built-in default)")

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    PASSPORT_LINK_FW_TAG="passport-pilot/${PASSPORT_GIT_SHA}"
)

if(PASSPORT_ENTRY_URL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        PASSPORT_ENTRY_URL="${PASSPORT_ENTRY_URL}"
    )
endif()
