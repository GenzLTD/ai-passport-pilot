<p align="right">
  <strong>简体中文</strong> · <a href="event-schema.md">English</a>
</p>

# AI Passport 事件契约 v0.1.0

> **状态：** Active · 5 台样机验证阶段
> **分支：** `feature/passport-pilot`
> **原则：** 5 台样机上的身份同步、碰一碰交换、刷机与体感交互统一用本 schema 记账；关键事件先本地记录，不上链。
> **版本策略：** 新增 `event_type` 向后兼容；字段不可删除，只可追加可选字段。

---

## 1. 信封（Envelope）

所有事件必须按此结构序列化：

```json
{
  "event_id": "uuid-v4",
  "event_type": "passport.nfc.tapped",
  "occurred_at": "2026-12-18T14:30:00Z",
  "actor": {
    "type": "device",
    "id": "Passport-XXXX"
  },
  "subject": {
    "type": "nfc_tag",
    "id": "tag-****"
  },
  "payload": {},
  "trust": {
    "anchored": false,
    "anchor_ref": null
  }
}
```

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `event_id` | string (UUID v4) | ✅ | 事件唯一标识，样机阶段允许用 `badge_id + 序号` 生成的确定性 UUID |
| `event_type` | string | ✅ | 见 §2 注册表 |
| `occurred_at` | string (ISO 8601 UTC) | ✅ | 事件发生时刻 |
| `actor.type` | enum | ✅ | `user` / `device` / `system`；样机阶段设备侧事件一律 `device` |
| `actor.id` | string | ✅ | 设备用 BLE 名 `Passport-XXXX`，用户用短 ID，禁止写姓名/手机号 |
| `subject.type` | enum | ✅ | `identity` / `badge` / `nfc_tag` / `play` / `gesture` |
| `subject.id` | string | ✅ | 短 ID；NFC 标签只写后 4 位或哈希前缀 |
| `payload` | object | ✅ | 事件上下文，见 §3；**不得包含简历、头像原图、人才画像全文** |
| `trust.anchored` | bool | ✅ | 样机阶段恒为 `false` |
| `trust.anchor_ref` | string\|null | ✅ | 样机阶段恒为 `null`，字段保留不删除 |

---

## 2. 事件类型注册表

### 2.1 本期认可（P0 · 5 台样机）

| event_type | 来源 | 触发点 | 对应样机 |
|------------|------|--------|----------|
| `passport.identity.synced` | 配置端（小程序或自有配置页） | BLE 同步头像/昵称/介绍完成 | #2 |
| `passport.badge.flashed` | 刷机工位 | `full.bin` 校验通过并写入完成 | #1 / #5 |
| `passport.play.installed` | 浏览器刷机工具 | 玩法包安装完成，身份卡功能保留 | #2 / #5 |
| `passport.nfc.tapped` | 读端设备 | 被动 NTAG213 被读取一次 | #4 |
| `passport.identity.exchanged` | 两台设备 | 完成一次双向身份交换（短 ID 互留） | #4 与 #2/#5 |
| `passport.gesture.detected` | Motion 版设备 | 摇 / 倾 / 翻 / 挥被识别一次 | #5（P-20） |
| `passport.stance.expressed` | 本机 | 持有人在当前问题上确认立场 | #4，配合 #2/#5 |
| `passport.stance.compared` | 读取方设备 | 碰一碰后算出本地关系（align / diverge / complement）并记录本次相遇 | #4，配合 #2/#5 |
| `passport.verse.chose` | 本机 | 持有人在诗行一生中为当前诗句选中一个应对 | #4，配合 #2/#5 |
| `passport.verse.completed` | 本机 | 诗行一生走到结局，这一生被写入「我的诗卷」 | #4，配合 #2/#5 |

### 2.2 预留（Phase 2，不进本期实现）

| event_type | 触发点 |
|------------|--------|
| `passport.career.profile.linked` | 身份卡与职业档案完成短 ID 绑定 |
| `passport.trust.anchored` | 外部信任层返回锚定引用后 |

> **不是事件：** 标准版（P-10）不产生 `passport.gesture.detected`。`bsp_motion_init()` 返回 `ESP_ERR_NOT_FOUND` 时，应用降级到按键，事件注册表也不注册该类型。

---

## 3. Payload 规范

### 3.1 `passport.identity.synced`

```json
{
  "badge_id": "defc",
  "fields": ["avatar", "nickname", "intro"],
  "source": "miniapp",
  "result": "ok"
}
```

`source` 取值：`miniapp` / `web-config` / `local`。

### 3.2 `passport.badge.flashed`

```json
{
  "badge_id": "defc",
  "tool": "web-flasher",
  "from_version": "factory",
  "to_version": "feature/passport-pilot@a1b2c3d",
  "firmware_sha256": "9f86d0...",
  "result": "ok"
}
```

`tool` 取值：`web-flasher` / `tool.folotoy.cn` / `cli`。固件校验值必填，用于复盘"哪台机器刷过哪个版本"。

### 3.3 `passport.play.installed`

```json
{
  "badge_id": "defc",
  "play_id": "identity-card",
  "play_version": "0.1.0",
  "source": "local",
  "result": "ok"
}
```

### 3.4 `passport.nfc.tapped`

```json
{
  "reader_badge_id": "defc",
  "tag_ref": "a1b2",
  "ndef_type": "uri",
  "result": "ok"
}
```

`ndef_type` 取值：`uri` / `text` / `empty`。NTAG213 可用 NDEF 空间约 144 字节，只放短 ID 或 URL。

### 3.5 `passport.identity.exchanged`

```json
{
  "from_badge": "defc",
  "to_badge": "a1b2",
  "channel": "nfc",
  "fields_shared": ["short_id", "url"],
  "consent": true,
  "result": "ok"
}
```

`consent` 必须为 `true` 才记成功；`false` 时记 `result: "declined"`，不写 `fields_shared` 内容。

### 3.6 `passport.gesture.detected`

```json
{
  "badge_id": "a1b2",
  "gesture": "flip",
  "motion_mode": "accel",
  "freshness_ms": 20,
  "result": "ok"
}
```

`gesture` 取值：`shake` / `tilt` / `flip` / `swing`；`motion_mode` 取 `accel` 或 `accel_gyro`。`freshness_ms` 由应用用单调时钟计算，超过阈值必须丢弃，不能消费过期样本。

### 3.7 `passport.stance.expressed`

```json
{
  "badge_id": "defc",
  "question_id": 7,
  "choice": "A",
  "result": "ok"
}
```

`choice` 是有界选项 ID（`A` / `B` / `C`），不是自由文本。

### 3.8 `passport.stance.compared`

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

`channel` 取值：`mock` / `ble` / `nfc`；`relation` 取值：`align` / `diverge` / `complement`。`to_badge` 是 4 字节短 ID。`consent` 为 `false` 时记 `result: "declined"`，且不写入对方的立场。

### 3.9 `passport.verse.chose`

```json
{
  "badge_id": "defc",
  "verse": "静夜思",
  "option": "举头望月",
  "result": "ok"
}
```

`verse` 是编译进固件的公有领域古诗标题，`option` 是编译进固件的所选应对标签。两者都是离线诗集里的定长字符串，不是自由文本，也不是自述内容。

### 3.10 `passport.verse.completed`

```json
{
  "badge_id": "defc",
  "serial": 7,
  "ending": 2,
  "mbti": "INFP",
  "result": "ok"
}
```

`serial` 是这段人生在归档中的流水号，永不复用。`ending` 是收尾人格诗的序号。`mbti` 是四字母类型；未设类型时为空。原始自述文本、人格细节与职业匹配从不进入设备，因此也不进入这个载荷。

---

## 4. 信任字段的使用

### 4.1 样机阶段（M0）

- 所有事件在设备侧只做结构化日志，`trust.anchored = false`、`trust.anchor_ref = null`。
- 不展示给用户，不写进身份卡屏幕。
- 日志落盘位置：`docs/assets/events-<badge_id>.jsonl`，仅记录短 ID 与事件类型。

### 4.2 后续阶段（M1，本期不实现）

- 需要外部信任层时，在事件生成后追加一次锚定调用，成功后回填 `trust.anchored = true` 与 `trust.anchor_ref`。
- 锚定失败不得回滚业务事件，只记录失败原因。

---

## 5. 实现约定

| 项 | 约定 |
|----|------|
| 事件生产 | 只由一个工作任务串行产生，避免 I2C0 / BLE 并发争抢 |
| 存储 | 本期用 JSONL 追加写；不引入数据库、不新建微服务 |
| 隐私红线 | payload 不写简历、头像原图、手机号、人才画像全文；NFC 只写短 ID / URL |
| 版本 | `event_type` 只增不删；payload 只加可选字段 |
| 验收 | 每个 P0 事件必须能在 `#2/#4/#5` 上复现一次，并能在 `#1` 上确认未污染出厂基线 |

---

## 6. 版本历史

| 版本 | 日期 | 变更 |
|------|------|------|
| v0.1.0 | 2026-12-18 | 从内部事件契约改写为 AI Passport 语境；品牌词已全量替换；新增 6 个 P0 事件与隐私红线 |

*最后更新：2026-12-18 · 分支 `feature/passport-pilot`*
