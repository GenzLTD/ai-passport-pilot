<p align="right">
  <a href="stance-compass-implementation.md">English</a> · <strong>简体中文</strong>
</p>

# 立场罗盘实现说明 v0.1.0

> **状态：** 已实现（主机侧已验证）· 分支 `feat/stance-compass`
> **规格：** [`stance-compass-spec.md.zh_CN.md`](stance-compass-spec.zh_CN.md) v0.1.0
> **评审：** issue #9 —— 下面四项决策在动手实现之前已在该单拍板

本文记录 issue #9 拍板的四项决策在代码中的落点，以及仍未验证的部分。

## 1. 决策 → 代码对照

| # | 决策 | 落点 |
|---|------|------|
| 1 | 复用 A1 `identity_store` 模式（magic / version / sequence / CRC32 + A/B 交替写）；NVS 用独立命名空间 `passport_stance`，与 `passport_id` 隔离 | `components/stance/include/stance_store.h`、`components/stance/src/stance_store.c`、`main/stance_persistence.c` |
| 2 | 「当日」以首次 BLE 同步为基准；同步前用开机累计分钟，并显式标记 `time_unsynced` | `components/stance/src/stance.c` 的 `stance_state_advance_time()` 与 `stance_state_time_unsynced()`；`main/stance_app_text.c` 中的 `TIME NOT SYNCED` 标记 |
| 3 | `encounters[]` 为 16 条环形缓冲，满时覆盖最旧一条；日切时清空，跨日不留存 | `stance_log_push()`、`stance_log_at()`，以及 `stance_state_advance_time()` 的日切分支 |
| 4 | NVS 为唯一读源；JSONL 只做只追加事件日志，不用于状态恢复 | `main/stance_persistence.c` 只从 NVS 恢复；事件以 `ESP_LOGI` 输出，不回读 |

## 2. 模块布局

```
components/stance/                 # 纯 C99，不依赖 ESP-IDF / LVGL
  include/stance.h                # 规则：题库、比较、日切基准、环形缓冲、wire frame
  include/stance_store.h          # A/B 持久化记录 + 注入式 IO 回调
  src/stance.c
  src/stance_store.c
main/
  stance_app.c                     # 五个页面、按键处理、tap 请求与应用
  stance_app_text.c               # 页面布局（纯 C，主机可测）
  stance_link.c / stance_link.h    # tap 通道：当前 mock，后续 BLE（P2）或 NFC（P3）
  stance_persistence.c / .h        # `passport_stance` 命名空间的 NVS 胶水层
tests/
  test_stance.c                   # 引擎 + 持久化
  test_stance_app_text.c          # 页面布局
```

本分支的 `main/main.c` 启动立场罗盘玩法；入场卡仍是必经开机首屏。

## 3. tap 通道

`stance_link_request()` 是页面与传输层之间唯一的接缝（规格第 4 节）：

- **P1（当前）** —— 本地 mock 邻居，各自对当前问题给出不同立场。
- **P2** —— `device-link-v1` GATT，复用 `components/device_link` 的分帧与状态机。
- **P3** —— NTAG213 NDEF 帧。

页面逻辑只看到 10 字节的 `stance_wire_frame_t`，所以更换后端不需要动 UI 或 `components/stance`。

wire frame 只带一个有界选项 ID 与 4 字节短 ID —— 不含自由文本，不含身份档案。

## 4. 持久化格式

`stance_store_record_t` 保存日切基准、今日立场与今日相遇记录，具备与 A1 身份存储同等的 A/B 保护：

| 字段 | 作用 |
|------|------|
| `magic` / `version` | 格式守卫 |
| `sequence` | 最新槽选择，带回绕比较 |
| `day_index` / `day_base_min` / `time_synced` | 日切基准 |
| `today_choice` / `today_question_id` | 当前问题的我的立场 |
| `log[]` / `head` / `count` | 今日相遇记录，最旧的被覆盖 |
| `crc` | 记录级 CRC32 |

最新槽损坏时回退到另一槽；两槽都损坏时加载返回「未找到」，设备以空白的一天启动，而不是伪造状态。

## 5. 主机验证

```
stance compass: PASS
stance app text: PASS
```

`tools/validate.sh --static` 以 `-Wall -Wextra -Werror` 编译并运行这两个测试套件。

## 6. 未决事项

- **P2/P3 tap 后端尚未实现**；接缝已就位，但目前仍由 mock 应答。
- **已同步的日切基准**依赖 `device-link-v1` 提供时间参考；在手机侧给出之前，设备保持 `time_unsynced` 模式并使用开机累计分钟。
- **真机验证待做。** 五个页面、三键流程与 240×320 溢出均未在硬件上检查过。
- **事件输出目前仅到日志**；按 `event-schema.md` 落 JSONL 的那一环还没接。

## 7. 版本历史

| 版本 | 日期 | 变更 |
|------|------|------|
| v0.1.0 | 2026-12-26 | 实现说明：决策对照、模块布局、持久化格式、主机验证、未决事项 |

*最后更新：2026-12-26 · 分支 `feat/stance-compass`*
