<p align="right">
  <strong>简体中文</strong> · <a href="verse-life-spec.md">English</a>
</p>

# 诗行一生 —— MBTI × 诗词主场景规格 v0.1.0

> **状态：** 草稿 · 供成员评审
> **分支：** `feature/passport-pilot`
> **定位：** AI Passport 的**游戏化主场景**——以 `ai-passport-ancient-life` 成熟的数据驱动引擎为底座，融合 MBTI 人格画像与古典诗词的离线优先人生模拟
> **一句话核心：** 以诗句走完一生，你的选择塑造人格画像，并解锁最像你这一生的那句诗。

---

## 0. 为什么做这个场景

106（`api.szbolent.com`）上已有两份天然贴合工牌的内容资产：

| 资产 | 106 现状 | 在诗行一生中的角色 |
|---|---|---|
| 诗词库 | `GET /v1/poetry/*`（search、browse、random、stats、authors、`<id>`），SQLite `poems` 表 + ChromaDB `poetry_full` | 剧集内容：每回合以一首诗（朝代/作者/主题/正文）引出人生境遇 |
| MBTI | `POST /v1/mbti`（需同意 `mbti_analyze`）、`consent.py` 的 `profile_share`、`driver_profiles.show_mbti`、GFCC `personality_beacon` | 人格层：为开局提供倾向基调，结局再回映为一句「人格诗」 |

引擎、档案与质量门禁来自 `D:\ai-passport-projects\ai-passport-ancient-life`（「此生入卷」，v0.3.3-audio7），其设计与本场景高度契合：

| 可复用内核 | `ancient-life` 实现 | 本场景改造 |
|---|---|---|
| 数据驱动事件引擎 | `LifeEvent` + `LifeOption`（`delta[4]`、`scores[6]`、`requires`/`excludes` 位标志、三段式 chain），`content/*.json` 由 `tools/build_content.py` 生成 | 由精选诗词数据生成「诗境节点」，选项携带四维数值增量与六维倾向分 |
| 数值画像 → 结局与收集物 | 4 维状态 + 6 维 `scores` → 16 结局 + 12 文物（`weights[6]` + `available_year` 门槛） | 六维画像 → 一张「人格诗 / 诗人牌」收集物，可解锁、可回看 |
| 多世档案与确定性存档 | `LifeArchive` 12 世、A/B 快照、xorshift32 种子重放、世次不重用、第 13 世确认替换 | 「我的诗卷」——可复现、可回看的多世游历档案，每条独立世次 |
| 内容与字库门禁 | `validate_content.py`、`build_fonts.py`、`tools/validate.sh`、带 CRC32 的 512 字节存档 | 沿用同一套主机检查，补 CJK 字库覆盖与排版越界校验 |

**决策（已获拍板）：** 离线精选先做；云端同步是设置里的不定期拉取，非运行时依赖。这个融合 MBTI + 诗词的项目是 AI Passport 的游戏化主场景。

---

## 1. 范围与边界

**范围内（v0.1.0）：**

- 离线精选诗词集编译为固件 C 常量表（无需联网即可游玩）。
- 确定性人生模拟：MBTI 提供开局倾向，诗词引出每回合境遇。
- 人格诗 / 诗人牌解锁，「我的诗卷」多世档案（NVS、A/B 快照 + CRC）。
- 设置菜单中的手动「同步诗词集 / 画像」动作：连接 106 时按需拉取刷新。

**明确不做：**

- 不做设备端或云端 AI 写诗；内容仅限精选古典诗句。
- 工牌与 NTAG213 不放 login token、简历、头像、手机号、人才画像。
- 不写 NTAG213：标签保持 `entry_url` + `short_id`，见 `ntag-writing-spec.md`。
- 不实时依赖 106；106 诗词库为空也不阻塞游玩。
- 不做心理诊断：MBTI 仅为娱乐与自我参考，与服务端 `notice` 一致。

---

## 2. 数据源策略

### 2.1 离线精选（主）

精选诗词子集以 JSON 内容提交，由主机脚本编译为 C 常量表（对标 `ancient-life/tools/build_content.py` 与 `tools/build_assets.py`）。目标 60–100 首广为人知的诗，覆盖四朝与引擎所用主题，保证每局变化充足且不超 Flash 预算。

### 2.2 不定期云端同步（设置）

用户在设置中手动触发「同步诗词集 / 画像」。在线且连上 106 时：

- `GET /v1/poetry/browse` 或 `/random` / `/stats` 刷新精选池；仅接受白名单字段（`title`、`author`、`dynasty`、`theme`、`content`），并在入库前逐字校验设备字库覆盖。
- 可选：`POST /v1/mbti` 与 `profile_share` 状态留在服务端；工牌只存 4 字母类型，且仅在用户同意后显示。原始自述文本、`personality_detail`、`career_match` 绝不上设备。
- 同步由用户发起、尽力而为；失败时离线集保持不变。不后台轮询、不推送、不常开 Wi-Fi。

### 2.3 字段与隐私边界

| 字段 | 设备上 | NTAG213 | 106 |
|---|---|---|---|
| `short_id` | 是（A1 存储） | 是（查找键） | 是 |
| 精选诗词正文 | 是（编译进去） | 否 | 是（来源） |
| MBTI 4 字母类型 | 是（仅同意后） | 否 | 是（同意门控） |
| MBTI 维度 / 人格诗 | 本地派生 | 否 | 可选 |
| MBTI 原始文本 / detail / career_match | **否** | 否 | 仅服务端 |
| 简历 / 头像 / 手机号 / 人才画像 | **否** | 否 | 本场景不使用 |

---

## 3. 玩法设计

### 3.1 主循环

1. **开局**：选朝代 / 家境（改造自 `catalog.json` 四朝四家境）与一项天赋；可选地把用户已同意的 MBTI 类型作为初始倾向偏置。
2. **回合（每局约 12–16 次）**：以一首诗作为该人生阶段的情境，2–3 个选项（如「和诗 / 仕进 / 远游」）改变 4 维状态（`health`、`money`、`learning`、`relations`）与 6 维倾向（`scholar`、`artisan`、`trader`、`kind`、`humor`、`explorer`），并可置位标志触发三段式诗链。
3. **结局**：一生结束时，六维画像匹配一张「人格诗 / 诗人牌」（最贴合这一生的精选诗 + 诗人），并给出收尾总结。
4. **诗卷**：本局归入「我的诗卷」一条档案，可回看任意一世的人生总结与人格诗。确定性种子重放保证同一人生可复现。

### 3.2 MBTI 双向参与

- **输入**：4 字母类型映射到六轴的少量初始偏置（如 `N` 偏向 `scholar`/`explorer`，`F` 偏向 `kind`，`E` 偏向 `humor`/`relations`），使每种人格起手风味不同。未设置 MBTI 时用中性默认——MBTI 可选，非必需。
- **输出**：结局时把六维画像映回一个 4 字母「人生 MBTI」与一句人格诗，给用户一个趣味镜像（「你这一生读起来像一句 INFP 的诗」），不宣称临床准确性。
- **同意**：MBTI 显示遵循 `mbti_analyze` / `profile_share`，工牌默认不广播。

---

## 4. 页面流与按键

| 页面 | 上 / 下 | OK 短按 | OK 长按 |
|---|---|---|---|
| 封面 | 移动 继续 / 新一生 / 诗卷 / 设置 | 确定 | - |
| 开局（朝代、家境、天赋、可选 MBTI） | 移动选项 | 确认当前步 | 返回 |
| 诗境回合 | 移动选项 | 选择 | 暂停菜单 |
| 结果 / 诗句揭晓 | - | 继续 | - |
| 结局 / 人格诗 | - | 解锁诗牌 | 返回封面 |
| 我的诗卷 | 翻看往世 | 回看所选 | 返回 |
| 设置 | 立即同步 / 音量 / 息屏 | 执行（同步需再确认） | 返回 |

- 仅用三键（上 / 下 / OK），符合硬件约束。
- 60 秒无按键关闭背光，第一下按键仅唤醒不选择（沿用 `zhedie-beijing` 纪律）。
- 全页使用 CJK 16 字库；检查门禁拒绝缺字与越界文本。

---

## 5. 数据结构（纯 C，可主机测试）

对标 `ancient-life/components/game/include/life.h` 与 `life_archive.h`，全部逻辑独立于 ESP-IDF / LVGL：

```c
#define VL_MAX_TURNS      16
#define VL_SAVE_BYTES     512
#define VL_SCROLL_MAX     12
#define VL_SCROLL_BYTES   2432

typedef struct {
    const char *label, *result, *memory;
    int8_t delta[4];       /* health, money, learning, relations */
    int8_t scores[6];      /* scholar, artisan, trader, kind, humor, explorer */
    uint64_t set;
    int8_t min_stat;
    uint8_t min_value, risk;
} VlOption;

typedef struct {
    const char *id, *title, *poem, *author, *dynasty, *theme;
    uint8_t min_age, max_age, scene;
    int8_t chain;          /* -1 普通, 0..11 链 */
    uint8_t step;
    uint64_t requires, excludes;
    VlOption options[3];
} VlVerseEvent;

typedef struct {
    const char *poem, *author, *dynasty;
    int8_t weights[6];
    const char *reason;
} VlPersonaCard;

typedef struct {
    uint32_t rng, seed;
    uint64_t flags, seen[3];
    uint16_t current;
    int16_t stats[4], scores[6];
    uint8_t dynasty, family, age, turn, ended, talent;
    char mbti[5];          /* 可选 4 字母类型 + NUL，未设为 empty */
    VlRecord history[VL_MAX_TURNS];
} VlState;
```

核心 API（纯 C11，主机单测）：

```c
void vl_new(VlState *s, uint32_t seed, const char *mbti);
const VlVerseEvent *vl_event(const VlState *s);
bool vl_choose(VlState *s, unsigned option);
bool vl_advance(VlState *s);
unsigned vl_ending(const VlState *s);
const VlPersonaCard *vl_persona_card(const VlState *s);
void vl_summary(const VlState *s, char *out, size_t size);
bool vl_save(const VlState *s, uint8_t out[VL_SAVE_BYTES]);
bool vl_load(VlState *s, const uint8_t *data, size_t size);
```

---

## 6. 主机测试与门禁

加入 `tools/validate.sh --static` 与内容检查：

- 确定性重放：相同 `seed` + `mbti` + 选项序列 → 完全一致的 `VlState` 与人格诗。
- 存档往返与 CRC32 损坏拒绝（对标 `ancient-life/tools/test_host.py`）。
- 内容校验：每首诗有 2–3 个选项、至少两个无条件、链前置可解析、无死路、字库覆盖 CJK 16。
- MBTI 偏置边界：16 型映射不溢出；空 MBTI 走中性默认。
- 隐私断言：编译内容与同步载荷不含禁字段；NTAG NDEF 保持 `entry_url` + `short_id`。

---

## 7. 与 106 及现有模块的集成

| 模块 | 复用 / 关系 |
|---|---|
| `components/passport_card` | 不变；NTAG213 保持 `entry_url` + `short_id` |
| `components/identity_store`（A1） | 存 `short_id` 与可选 MBTI 类型 |
| `main/identity_app.c` | 现有 `PAGE_ENTRY` 仍为开机首屏；诗行一生作为可选玩法加入，不替换签到 |
| 106 `/v1/poetry/*` | 设置同步的可选内容源；精选集为离线权威 |
| 106 `/v1/mbti` + `consent.py` | 可选 MBTI 来源，同意门控，原始文本不上设备 |

---

## 8. 评审要点

1. 是否批准「诗行一生」作为融合 MBTI + 诗词的**游戏化主场景**，同时保留 `PAGE_ENTRY` 签到为必经开机路径？
2. 是否批准「离线精选先做 + 设置不定期同步」的数据策略？
3. 是否认可「人格诗 / 我的诗卷」收集模型（改造自 `ancient-life` 的文物 + 档案）与 MBTI 双向映射？
4. 确认内容许可边界：精选诗词为公有领域古典作品；任何现代注释或译文遵循与 `ancient-life/docs/content-schema.md` 相同的许可纪律。

---

供 GenzLTD 组织成员评审。相关隐私与事件契约见 `stance-compass-spec.md`、`ntag-writing-spec.md` 与 `event-schema.md`。
