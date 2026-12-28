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

# coex_probe 是共存测量组件。它必须出现在 REQUIRES 里，且不能按开关切换：
# IDF 用一个独立的 `cmake -P` 脚本进程静态提取各组件的 REQUIRES
# （tools/cmake/scripts/component_get_requirements.cmake），那个进程看不到
# 主配置传入的 -D 缓存变量，条件化 REQUIRES 会被当成「不需要该组件」。
#
# 关闭实验开关时，coex_probe 的平台代码被 #ifdef 整体裁掉，链接期没有任何
# 符号引用 ESP-NOW / Wi-Fi，产品镜像因此不受影响。
set(PASSPORT_MAIN_REQUIRES
    bsp consensus identity_store passport_card stance verse_life verse_archive
    esp_timer nvs_flash device_link bt device_cred coex_probe
    esp_driver_usb_serial_jtag)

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
    REQUIRES ${PASSPORT_MAIN_REQUIRES}
)

if(PASSPORT_COEX_PROBE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_COEX_PROBE=1)
endif()

# 「牌局期间关闭 BLE」实验变体：完全不启动 NimBLE，把射频与堆都留给
# Wi-Fi / ESP-NOW。用 -DPASSPORT_NO_BLE=ON 打开，只在实验构建里生效。
if(PASSPORT_NO_BLE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_NO_BLE=1)
endif()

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
