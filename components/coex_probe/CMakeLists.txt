idf_component_register(
    SRCS "src/coex_probe_logic.c"
         "src/coex_probe_platform.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_wifi esp_event esp_netif esp_timer nvs_flash
)

# 共存测量的平台代码只在实验构建里编译。
#
# 依赖声明必须是静态的：IDF 在一个独立的 `cmake -P` 脚本进程里静态提取每个
# 组件的 REQUIRES（tools/cmake/scripts/component_get_requirements.cmake），那个
# 进程看不到主配置传入的 -D 缓存变量，所以 REQUIRES 没法按开关切换。
# 但该脚本里的 idf_component_register 是提前 return() 的宏，所以下面这行
# 只在真实构建里执行，-D 缓存变量在这里是可见的。
#
# 关闭时平台代码整体被 #ifdef 裁掉，链接期没有任何符号引用 ESP-NOW，
# Wi-Fi / lwIP 因此不会进入产品镜像。
if(PASSPORT_COEX_PROBE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_COEX_PROBE=1)
endif()

# 「牌局期间关闭 BLE」变体：探针不再等 BLE 连接，直接采 BLE-free 基线。
if(PASSPORT_NO_BLE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_NO_BLE=1)
endif()
