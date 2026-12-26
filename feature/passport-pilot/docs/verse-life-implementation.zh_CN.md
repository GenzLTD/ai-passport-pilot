<p align="right">
  <a href="verse-life-implementation.md">English</a> · <strong>简体中文</strong>
</p>

# 诗行一生 实现说明 v0.1.0

> **状态：** 已实现（主机侧已验证）· 分支 `feat/verse-life`
> **规格：** [`verse-life-spec.zh_CN.md`](verse-life-spec.zh_CN.md) v0.1.0
> **评审：** issue #10 —— 下面五项决策在动手实现之前已拍板

本文记录 issue #10 的五项评审决策在代码里的落点，以及尚未验证的部分。

## 1. 决策 → 代码对照

| # | 决策 | 落点 |
|---|------|------|
| 1 | 先量资源预算再定全量：先做 15 首离线小样验证引擎与 UI，再扩到全量 | `components/verse_life/src/verse_content.c` 内置 15 首公有领域古诗；`vl_content_count()` 报告规模 |
| 2 | 许可清单照 `ancient-life` 纪律：诗本身是公有领域古诗，只有框定标签、选项结果与六轴权重是原创 | `components/verse_life/src/verse_content.c` 头部注释；`tests/test_verse_life.c` 的隐私断言 |
| 3 | MBTI 仅作可选初始偏置与结局映射，绝不作为必填 | `vl_mbti_bias()` 把 16 型映射到六轴；`vl_life_mbti()` 把结局画像反推回四字母码；未设 MBTI 时走中性默认 |
| 4 | 同步为设置内手动触发、失败不影响离线集；主场景必须预留「经高资源板网关向 106 按主题动态拉诗」的在线增强路径 | `verse_text_settings()` 渲染手动入口；v0.1.0 中离线集编译进固件，运行期不替换 |
| 5 | 「我的诗卷」用 A/B 快照 + CRC，并使用独立 NVS namespace，与 `identity_store` 分离 | `components/verse_archive/`、`main/verse_persistence.c`（namespace `passport_verse`） |

## 2. 模块布局

```
components/verse_life/                # 纯 C99，不依赖 ESP-IDF / LVGL
  include/verse_life.h                # 规则：回合、属性、六轴、链、存档格式
  src/verse_life.c                    # 引擎：选点、选择、结局、序列化
  src/verse_content.c                 # 编译进固件的离线诗集与人格诗卡
components/verse_archive/             # 纯 C99，不依赖 ESP-IDF
  include/verse_archive.h             # A/B 记录 + 注入式 IO 回调
  src/verse_archive.c
main/
  verse_app.c                         # 八个页面、按键处理、一生流程
  verse_app_text.c                    # 页面布局（纯 C，可主机测试）
  verse_persistence.c / .h            # `passport_verse` namespace 的 NVS 胶水
tests/
  test_verse_life.c                   # 引擎：重放、持久化、内容、MBTI
  test_verse_archive.c                # 归档：槽轮换、损坏恢复
  test_verse_app_text.c               # 页面布局
```

本分支上 `main/main.c` 启动诗行一生；jobfair 入场卡仍是必经首屏。

## 3. 页面流

| 页面 | 按键 | 内容 |
|------|------|------|
| ENTRY | OK | 短 ID、入场 URL、主机侧写入 NTAG213 的字段 |
| COVER | 上/下、OK | 新的一生 / 继续上一世 / 我的诗卷 / 设置 |
| PROLOGUE | 上/下、OK | 朝代、家世、天赋，然后是可选的 MBTI 提示 |
| VERSE | 上/下、OK | 诗句、作者与三种应对 |
| RESULT | OK | 所选应对及其后果 |
| ENDING | OK | 人格诗、这一生的 MBTI 与总结 |
| SCROLL | 上/下 | 已存档的一生，最新在前 |
| SETTINGS | OK | 手动同步诗库的入口 |

长按 OK 始终回到入场卡。

## 4. 引擎规则

引擎是必须先定清楚才能测试的部分，所以规则在这里明说。

**选点。** `pick_next_node()` 按以下顺序挑下一首：

1. 刚刚完成某一步的链，续接到它的下一步，让一条链读起来是一段连续弧光；
2. 否则从未玩过且前置条件成立的节点里，按确定性 xorshift32 随机取一个；
3. 未玩节点用尽时退回到任意可用节点，保证一生永不走进死路。

**前置条件。** `vl_event_available()` 检查年龄窗、必需 flags、排除 flags 与链的步序。链节点只在前一步完成后解锁，已完成的链步不会重演。

**选项门槛。** `vl_option_available()` 施加 `min_stat` / `min_value` 门槛。每一首至少保留两条无条件选项，因此节点不会因门槛全关而走进死路。被门槛关住的选项由光标跳过，而不是卡住这一回合。

**属性。** 四项属性钳位在 0..9，六轴钳位在 -9..9。主导轴决定人格诗卡；画像平坦时落到平衡卡。

**确定性。** 同一 seed、同一 MBTI、同一选择序列，永远产出同一生与同一张人格诗卡。

## 5. 持久化格式

### 5.1 当前这一生 —— `vl_save()` / `vl_load()`

512 字节存档按字段逐个写入，而不是整块拷贝结构体：主机编译器与 Xtensa 编译器对结构体填充的判断可能不同。逐字节显式格式保证存档在主机测试与设备之间可移植。

| 偏移 | 字段 |
|------|------|
| 0 / 4 | magic / version |
| 8 / 12 | seed / rng |
| 16 | flags（64 位） |
| 24 / 32 | seen[0] / seen[1] —— 已玩节点位图 |
| 40 | seen[2] —— 链进度，每条链 4 位 |
| 48 | 当前节点 |
| 50..55 | turn、ended、age、dynasty、family、talent |
| 56 / 64 | stats[4] / scores[6] |
| 76 | MBTI 类型 |
| 81 | history[16]，每条记录 13 字节 |
| 289 | 对正文的 CRC32 |

翻一个 bit 就会被 CRC 拒绝。

### 5.2 诗卷归档 —— `verse_archive`

`verse_archive_record_t` 最多存十二段完成的一生，每段带 seed、流水号、结局序号、MBTI 类型与一行总结。它沿用 A1 身份存储的 A/B 保护：

- `magic` / `version` —— 格式守卫；
- `sequence` —— 选最新槽，带回绕比较；
- `count` / `next_serial` —— 现有条目数，以及下一生的流水号（即便清空过，流水号也从不复用）；
- `crc` —— 记录的 CRC32。

两个槽交替写：写入落到「载入时不是来自的那个槽」，因此写过程中的掉电不会毁掉上一份副本。最新槽损坏时回退到另一个槽；两个槽都损坏时，载入报告「未找到」并交回一个空归档，而不是伪造状态。

## 6. 主机侧验证

```
verse life: PASS
verse archive: PASS
verse app text: PASS
```

`tools/validate.sh --static` 用 `-Wall -Wextra -Werror` 编译并运行这三套测试。字形门禁的扫描范围已扩到 `components/verse_life` 与 `components/verse_archive`：诗集位于组件而非 `main/` 之下，否则会绕过覆盖检查。

测试覆盖了评审决策要求的内容：确定性重放、存档往返与 CRC 拒收、内容校验（每首 2–3 个选项、至少两条无条件、链前置可解、无死路）、16 种 MBTI 不溢出、空 MBTI 走中性默认，以及隐私断言。

## 7. 未决事项

- **诗集是 15 首，不是 60–100 首。** issue #10 的预算决策要求先验证引擎与 UI。扩表是纯内容改动：往 `VL_EVENTS` 里加行，保持同样的结构即可。
- **云端同步路径尚未实现。** 设置页渲染了手动入口，但还没发出请求。v0.1.0 中离线集是权威来源，同步失败必须不影响它。
- **经高资源板动态拉诗是设计承诺，不是代码。** 高资源板是对接 106 的网关，穿戴终端只保留 `PASSPORT_ENTRY_URL`。这块随 issue #12 的板间链路工作一起落地。
- **设备测试待做。** 八个页面、三键流程与 240x320 的溢出都还没在硬件上核过。
- **事件上报**目前只有日志；JSONL 落盘仍需按 `event-schema.md` 接线。

## 8. 版本历史

| 版本 | 日期 | 变更 |
|------|------|------|
| v0.1.0 | 2026-12-26 | 实现说明：决策对照、模块布局、页面流、引擎规则、持久化格式、主机侧验证、未决事项 |

*最后更新：2026-12-26 · 分支 `feat/verse-life`*
