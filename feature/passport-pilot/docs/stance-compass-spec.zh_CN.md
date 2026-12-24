<p align="right">
  <strong>简体中文</strong> · <a href="stance-compass-spec.md">English</a>
</p>

# 立场罗盘（Stance Compass）玩法规格 v0.1.0

> **状态：** Draft · 供 A1 身份持久化研讨与成员评审
> **分支：** `feature/passport-pilot`
> **定位：** AI Passport 第一个**原创**玩法，跳出 Iamgeek 式「静态标签共识打分」框架
> **核心一句话：** 不比「我是谁」，比「此刻我们对同一问题怎么想」——碰一碰，给话题，不给评判。

---

## 0. 设计动因与边界

| 维度 | Iamgeek 式共识（现 `identity-consensus` 骨架） | 立场罗盘（本规格） |
|------|-----------------------------------------------|-------------------|
| 比较对象 | 静态 value/interest 标签档案 | 对**当下同一道题**的立场 |
| 输出 | `SCORE / TRUST / VISIBLE LAYER` 数字 | 「一致 / 分歧 / 互补」话题提示，不弹匹配度 |
| 信任来源 | 服务端长期互动、协作、时长 | 物理碰一碰 + 此刻共同作答 |
| 数据驻留 | 中心数据库 | 设备本地，离线可玩 |
| 硬件依托 | 弱（网页逻辑搬运） | 强（三键 + 小屏 + 物理碰一碰 + 随身在场） |

**为什么原创：** 立场是**随时间/场景变化的动态状态**，不是身份档案。明天同一道题可能改选；不同场合同一组人碰一碰，结论不同。这是网页社交档案做不出的体验，也是工牌「在场、碰一碰、一次性」特性的自然产物。

**明确不做：**
- 不出现 `SCORE / TRUST / LAYER` 等 Iamgeek 词汇与 `+30` 基线；
- 不引入账号、联网、服务端、新仓、新微服务；
- 不写简历、头像原图、手机号、人才画像（继承 `event-schema.md` 隐私红线）。

---

## 1. 页面流（Page Flow）

四个页面，开机直入 `TODAY`（无 demo 菜单）。所有页面文案 ASCII，规避 Montserrat 缺中文字形。

```text
                    ┌─────────────────────┐
                    │  TODAY  今日一问     │◀── OK 长按（任意页回今日）
                    │  题干 + 3 个立场     │
                    └──────────┬──────────┘
                       OK 短按 │ 选定立场
                               ▼
                    ┌─────────────────────┐
                    │  MY STANCE 我的立场  │
                    │  已选 + 可改 + 提示碰 │
                    └──────────┬──────────┘
                       OK 短按 │ 碰一碰（tap）
                               ▼
                    ┌─────────────────────┐
                    │  COMPASS 罗盘结果    │
                    │  一致/分歧 + 话题词   │
                    └──────────┬──────────┘
                       OK 短按 │ 翻看本次相遇列表
                               ▼
                    ┌─────────────────────┐
                    │  ENCOUNTERS 今日相遇 │
                    │  本地相遇记录（脱敏） │
                    └─────────────────────┘
        UP/DOWN：TODAY/MY STANCE/COMPASS/ENCOUNTERS 之间循环切页
```

### 1.1 各页面 ASCII 布局草案（240×320）

`TODAY`（今日一问）：

```text
TODAY Q 07/30
------------------------
Q: WILL AI MAKE US
   CLOSER OR APART?

 [A] CLOSER
 [B] APART
 [C] DEPENDS

UP/DN MOVE  OK PICK
HOLD OK HOME
```

`MY STANCE`（我的立场）：

```text
MY STANCE
------------------------
Q07 PICKED: [A] CLOSER

CHANGE -> UP/DN + OK
NOW TAP A BADGE:
HOLD NEAR / PRESS OK

OK TAP   HOLD OK HOME
```

`COMPASS`（罗盘结果，碰一碰后）：

```text
COMPASS  PEER a1b2
------------------------
YOU  [A] CLOSER
THEM [B] APART

-> DIFFERENT VIEW
   GOOD TO TALK

TOPIC: TRUST & TOOLS
OK MORE  HOLD OK HOME
```

`ENCOUNTERS`（今日相遇）：

```text
TODAY  3 TAPS
------------------------
1 a1b2  Q07 A vs B
2 c3d4  Q07 A vs A
3 e5f6  Q07 A vs C

LOCAL ONLY / NO UPLOAD
HOLD OK HOME
```

> 结果页只给「一致 / 分歧 / 互补」与一个话题词，**不给分数**。分歧被视为价值（破冰），不是低匹配。

---

## 2. 按键映射

沿用 `main/main.c` 的队列分发与 `key_guard` 防抖机制；按键回调只入队、不碰 LVGL；处理函数在 `bsp_lvgl_lock()` 内执行。

| 页面 | UP / DOWN | OK 短按 | OK 长按 |
|------|-----------|---------|---------|
| `TODAY` | 移动立场光标（A/B/C） | 确认立场 → `MY STANCE`，记 `passport.stance.expressed` | 回 `TODAY`（复位光标） |
| `MY STANCE` | 移动立场光标（改选） | 改选并触发碰一碰 → `COMPASS` | 回 `TODAY` |
| `COMPASS` | 切页 | 翻看 `ENCOUNTERS` | 回 `TODAY` |
| `ENCOUNTERS` | 切页 / 滚动记录 | 无（或翻页） | 回 `TODAY` |

**非阻塞约定：** 碰一碰（真实 NFC/BLE 读写或 mock）不得在 `identity_app_on_key()` 里同步阻塞等待。OK 短按只置「发起一次 tap」状态并投递到 worker；结果通过队列/标志回到 LVGL 任务刷新页面。与 `device_link` 的 tick 驱动模式一致。

---

## 3. 数据结构（纯 C99，可主机单测）

新建 `components/stance/`（不依赖 ESP-IDF / LVGL），与 `components/consensus` 同级，遵循「可测试逻辑与 UI 分离」基线规则。

### 3.1 题库与立场

```c
// components/stance/include/stance.h
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define STANCE_QUESTION_MAX    64u   // 单题 ASCII 题干上限
#define STANCE_OPTION_COUNT    3u    // A / B / C
#define STANCE_DAY_COUNT       30u   // 内置 30 天题库轮转
#define STANCE_ENCOUNTER_MAX   16u   // 本地今日相遇环形缓冲容量

typedef enum {
    STANCE_A = 0,
    STANCE_B = 1,
    STANCE_C = 2,
    STANCE_NONE = 0xFFu,
} stance_choice_t;

typedef enum {
    STANCE_RELATION_ALIGN    = 0,  // 一致：同立场
    STANCE_RELATION_DIVERGE  = 1,  // 分歧：不同立场，可聊
    STANCE_RELATION_COMPLEMENT = 2,// 互补：一方 C（视情况）等预留语义
} stance_relation_t;

typedef struct {
    uint16_t        question_id;                 // 0..29，或按日期取模
    char            text[STANCE_QUESTION_MAX];   // ASCII 题干
    char            opt[STANCE_OPTION_COUNT][24];// A/B/C 短标签
    const char     *topic;                       // 分歧时的引导话题词
} stance_question_t;

typedef struct {
    uint16_t        question_id;
    stance_choice_t choice;
} stance_answer_t;
```

### 3.2 相遇记录（本地持久化候选）

```c
typedef struct {
    uint32_t        seq;              // 当日递增序号
    uint16_t        question_id;
    stance_choice_t self_choice;
    stance_choice_t peer_choice;
    uint32_t        peer_short_id;    // 4 字节短 ID，禁止姓名/手机号
    stance_relation_t relation;
    uint32_t        ts_min;           // 开机以来的分钟数（无 RTC 时的相对时间）
} stance_encounter_t;

typedef struct {
    stance_answer_t    today_answer;               // 我今天对当前题的立场
    stance_encounter_t log[STANCE_ENCOUNTER_MAX];  // 环形缓冲
    uint8_t            head;
    uint8_t            count;
} stance_state_t;
```

### 3.3 纯函数接口

```c
const stance_question_t *stance_question_by_day(uint16_t day_index);
stance_relation_t        stance_compare(stance_choice_t self, stance_choice_t peer);
const char              *stance_relation_label(stance_relation_t rel);
void                     stance_log_push(stance_state_t *st, const stance_encounter_t *e);
uint8_t                  stance_log_count(const stance_state_t *st);
```

> `stance_compare()`、环形缓冲、题库索引全部可在主机 gcc 单测，仿 `tests/test_device_link_*.c` 风格纳入 `tools/validate.sh --static`。

### 3.4 序列化与 144 字节预算

碰一碰交换的是**紧凑二进制**（非 JSON），以适配 NTAG213 NDEF 约 144 字节与 BLE GATT 帧：

| 字段 | 字节 | 说明 |
|------|------|------|
| `magic/ver` | 1 | 协议版本 |
| `question_id` | 2 | 题目 ID |
| `my_choice` | 1 | A/B/C |
| `short_id` | 4 | 设备短 ID |
| `crc16` | 2 | 完整性校验 |
| **合计** | **10** | 远小于 144 B，留足扩展 |

> 只交换「题号 + 立场 + 短 ID」，**不含自由文本、不含身份档案**。对方设备据此本地算出关系与话题词，双方各存各的记录。

---

## 4. Mock → 真 NFC 的替换点

与现 `identity_app.c` 的 `MOCK-NFC` 策略一致，分三阶段，替换点集中在一处。

| 阶段 | 碰一碰数据来源 | 替换点 | 验证目标 |
|------|---------------|--------|----------|
| **P1 Mock** | 3 个本地 mock peer，各自带 `question_id + choice + short_id` | `stance_link_request()` 返回 mock 帧 | 出题→选立场→碰一碰→对比→记录全闭环、UI 溢出 |
| **P2 BLE（已具备）** | `device-link-v1` / `main/passport_link.c` 的 NimBLE GATT | 把 `stance_link_request()` 接到 `passport_link` 收发回调，复用 `components/device_link` 的 framer/session | 两台真机碰一碰、MTU/notify 实测 |
| **P3 NFC（可选）** | NTAG213 NDEF 读/写短帧 | 替换 `stance_link_request()` 为 NTAG213 NDEF 读写实现 | 被动标签「贴一下」体验 |

统一抽象（放 `main/stance_link.h`）：

```c
// 发起一次碰一碰：成功后 out_peer 填入对端广播的立场帧
esp_err_t stance_link_request(stance_wire_frame_t *out_peer);
```

**关键设计：** 页面逻辑只认 `stance_wire_frame_t`，不关心它来自 mock、BLE 还是 NFC。因此 P1→P2→P3 只改 `stance_link.c` 一个文件，UI 与 `components/stance` 零改动。

---

## 5. 事件契约（对齐 `event-schema.md` v0.1.0）

遵循「`event_type` 只增不删、payload 只加可选字段」向后兼容策略。复用既有 2 个 P0 事件，新增 2 个 P0 事件。信封不变，`trust.anchored=false`、`trust.anchor_ref=null`。

### 5.1 复用的既有事件

| event_type | 在立场罗盘中的触发 |
|------------|-------------------|
| `passport.nfc.tapped` | 一次碰一碰发生（channel 可为 nfc 或 ble，payload 增可选 `channel`） |
| `passport.identity.exchanged` | 双方互留短 ID 完成；`consent=true` 才记成功 |

### 5.2 新增事件（追加到 §2.1 注册表）

| event_type | 来源 | 触发点 |
|------------|------|--------|
| `passport.stance.expressed` | 本机设备 | 用户在 `TODAY`/`MY STANCE` 确认对当前题的立场 |
| `passport.stance.compared` | 读端设备 | 碰一碰后本地算出关系（一致/分歧/互补）并落一条相遇 |

### 5.3 Payload 示例

`passport.stance.expressed`：

```json
{
  "badge_id": "defc",
  "question_id": 7,
  "choice": "A",
  "result": "ok"
}
```

`passport.stance.compared`：

```json
{
  "from_badge": "defc",
  "to_badge": "a1b2",
  "channel": "mock",
  "question_id": 7,
  "self_choice": "A",
  "peer_choice": "B",
  "relation": "diverge",
  "consent": true,
  "result": "ok"
}
```

- `channel` 取值：`mock` / `ble` / `nfc`；`relation` 取值：`align` / `diverge` / `complement`。
- **隐私红线：** `choice` 是限定选项 ID（A/B/C），不写自由文本；`to_badge` 为 4 字节短 ID；不写姓名/头像/手机号/画像。`consent=false` 记 `result:"declined"` 且不写对端立场。

---

## 6. 与 A1 身份持久化方案的衔接（研讨重点）

立场罗盘是**第一个真正需要本地持久化**的玩法，因此与 A1 强相关。下表列出 A1 必须覆盖的数据，供成员评审时一并拍板。

| 数据 | 是否需掉电保留 | 建议存储 | 与 A1 的关系 |
|------|---------------|----------|-------------|
| `today_answer`（当日立场） | 是（当天内重启不丢） | NVS blob | A1 身份状态的一部分 |
| `encounters[]`（今日相遇） | 是（当天累计） | NVS blob + 环形缓冲 | A1 需提供「按日滚动/过期清理」策略 |
| `short_id` / 身份短标识 | 是 | NVS（A1 双份 + CRC） | 直接复用 A1 的 A/B 防丢槽位 |
| 题库与话题词 | 否（编译进固件常量） | `.rodata` | 不占 NVS |
| 事件 JSONL | 是（样机复盘） | `docs/assets/events-*.jsonl` | 与 A1 分开，沿用 event-schema §4.1 |

**需要成员拍板的 A1 相关决策：**

1. NVS 单槽容量与 A/B 双份校验策略（参考 AI-Passport-2077 的 96 KB×2 + checksum，但我们只需几 KB，如何裁剪？）。
2. 「当日」的时间基准：无 RTC 时如何定义日切？（开机累计分钟？还是首次 BLE 同步时间？）
3. `encounters[]` 满了或跨天后是覆盖、滚动还是清空？隐私上是否允许跨日留存？
4. 事件 JSONL 与 A1 NVS 状态的边界：哪些进 NVS、哪些只做日志，避免双写不一致。

---

## 7. 验收与门控映射

| pilot-gate 指标 | 立场罗盘如何支撑 |
|-----------------|-----------------|
| ≥5 定金 / 预购 | 玩法定价与传播材料（待商业侧） |
| ≥8 人轮转使用 | 「每日一问」可每天换新题，重复可玩 |
| ≥3 条可复述推荐语 | 「碰一下看今天立场一致吗」「分歧反而聊得起来」「攒今日相遇」 |
| 连续 3 次碰一碰成功 | `COMPASS`→`ENCOUNTERS` 直接累计 tap 次数 |

交付判定（沿用 `AGENTS.md`）：

```text
Build:        PASS / FAIL / NOT RUN
Host tests:   PASS / FAIL / NOT RUN   # components/stance 纯函数单测
Device tests: PASS / FAIL / NOT RUN   # 三键交互、240×320 溢出、真机碰一碰
Unverified:   真机 NFC/BLE 射频表现、跨日持久化、中文字库
```

---

## 8. 版本历史

| 版本 | 日期 | 变更 |
|------|------|------|
| v0.1.0 | 2026-12-23 | 初稿：页面流、按键、纯 C 数据结构、mock→BLE→NFC 替换点、事件契约、A1 衔接与评审要点 |

*最后更新：2026-12-23 · 分支 `feature/passport-pilot` · 状态 Draft（待评审）*
