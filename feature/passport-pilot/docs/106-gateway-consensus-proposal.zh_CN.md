<p align="right">
  <strong>简体中文</strong> · <a href="106-gateway-consensus-proposal.md">English</a>
</p>

# 106 母舰 ↔ M5 StickS3 网关 ↔ AI Passport —— 接入共识提案 v0.1.2

> **状态：** 提案 · 供成员评审并形成共识
> **范围：** `ai-passport-pilot`、`m5stack-cores3-lite`、`looma-zervi` / 106 与鸿蒙伴侣（`ImartOS`）的架构和交付顺序
> **关联：** [three-layer-role-contract.zh_CN.md](three-layer-role-contract.zh_CN.md)、[device-access-spec.zh_CN.md](device-access-spec.zh_CN.md)、[ntag-writing-spec.zh_CN.md](ntag-writing-spec.zh_CN.md)、[pilot-gate.zh_CN.md](pilot-gate.zh_CN.md)

## 1. 为什么要有这份提案

最近一轮迭代做出了不少可用部件，但也造成了两种错误印象：一是牌机可以当作离线玩具交付，二是 106 没有设备流量的接入位置。两者都不符合事实。

本文记录 2026-12-26 只读核查到的事实，并提出一条共同认可的路径，避免后续评审再次误解和分叉。

## 2. 已核实事实（只读探测）

### 2.1 106 是双服务母舰

- Nginx 443 将 `/v1/*` 反向代理到 5200 端口的 `looma-zervi`，将 `/circle/` 反向代理到 5211 端口的 `gfcc-kernel`。
- `https://api.szbolent.com/circle/` 返回 `200`（GFCC 围坐会场在线）。
- 招聘会签到路由存在：`/v1/jobfair/check-in/visitor` 返回 `400`（校验错误，非 `404`）；其余护照端点均在。
- `https://api.szbolent.com/v1/poetry/browse` 返回 `200`，探测时包含 77,675 首在线诗词数据。
- 鸿蒙页面正在使用的 `GET /v1/device-link/result?kind=jobfair.checkin&short_id=defc` 当前返回 `404`；这是缺少适配端点，不是 106 没有设备通道。
- **2026-12-27 复探：** `GET /v1/jobfair/passport/view?short_id=defc` 已返回 `200`，且响应体已是 `result_show` 形态：`{"headline":"未找到入场记录","kind":"jobfair.checkin","lines":[],"status":"empty","ttl_s":30}`。显示上限全部成立 —— kind 在白名单内、headline 7 字符、lines 为空、ttl_s 为 30。`short_id` 校验与 `^[A-Za-z0-9]{4,32}$` 一致：`PASSPORT-defc` 返回 `400`，`defc` / `DEFC` / `a1b2c3` 返回 `200`。legacy `/v1/device-link/result` 仍返回 `404`，这正是网关保留它作为回退的理由。

### 2.2 母舰已有承接部件

- `looma-zervi` schema 已包含 `device_credentials`、`device_challenges`、`device_counter`、`pop_replay`、`signal_ingest`、`signal_outbox`、`signal_dlq`。
- `contracts/gfcc/registry.v1.json` 定义了 `gfcc.terminal` 模式，`accepted_verifiers = [ethos, zervi-auth]`。
- `thomas_core/invitation/{engine,pop}.py` 已实现 enroll + HMAC 持有证明（PoP）+ counter 防回滚 + jti 防重放。
- `resume /ingest` 已记录 "DemoPeter terminal -> Looma thin-ingest path" 先例。
- 信号端点 `/v1/signals/content`、`/v1/game/signal-ingest` 当前返回 `501 signal_layer_not_configured`；相关密钥未配置，`signal_type` 枚举也还没有 jobfair 类型。

### 2.3 设备与网关现状

- `device_link_session.c` 的 `result_show` kind 白名单已包含 `jobfair.checkin`、`jobfair.nearby`、`device.status`；显示契约为 headline ≤ 24 字符、最多 3 行每行 ≤ 20 字符、status ≤ 16 字符、TTL 30–600 秒。
- `components/board_link` 已定义传输无关层，`board_link.h` 写明“权威留在 106”以及 `BL_ROLE_GATEWAY` 聚合多张牌并对接 106，与 `device-access-spec.zh_CN.md` 的架构一致。
- ~~当前固件只启动 `verse_app`，没有调用 `passport_link_start()`；旧的 `identity_app.c` 里是有调用的。因此最新版本 BLE 广播没有开启，鸿蒙伴侣扫不到牌机。~~ **（已由 PR #20 修复）** `passport_link_start(s_short_id)` 已恢复到 `verse_app_start()`，并新增静态契约测试 `tests/test_link_start_contract.py` 防止再丢；待 COM5 真机复核。
- 当前 M5 固件仍是 BLE 外设，广播为 `Passport-*` 身份；它还不是 WiFi/BLE 网关。ESP32-S3 硬件支持 WiFi + BLE，所以这是实现缺口，不是硬件限制。
- `PASSPORT_ENTRY_URL` 默认是裸 `https://api.szbolent.com`；从 106 本机探测 `/` 返回 `403`，`/j/<uuid>?short_id=defc` 返回 `404`，`/health` 返回 `200`。当前写入 NTAG 的 URL 打不开签到页。

## 3. 提请评审的共识决策

| # | 决策 | 含义 |
|---|------|------|
| D1 | 联网 AI 是主产品闭环 | 离线内容只是兜底，不是产品本身。 |
| D2 | 四个角色保持边界 | 106 持有权威与云端 AI；M5 是网关 / **AI 承载层** / 富交互中枢；AI Passport 是低功耗身份/在场终端 + 离线人格兜底；鸿蒙负责账号与长内容编排。**权威不下沉**：一层可以整形、压缩、缓存、润色，但不能判定事实；M5 的参与度须可测（见 `three-layer-role-contract` §2.2）。 |
| D3 | 牌机不直连 106 | 牌机消费来自网关（M5）或鸿蒙链路的 `result_show`；这是功耗/安全的设计选择，不是禁止整个系统联网。 |
| D4 | L-C（网关 → 106）是一等交付物 | 106 接入端点与网关列入本提案的必交付顺序。 |
| D5 | 一条线上协议路径 | 复用 `device-link-v1` 帧层与 `result_show` 显示契约，不为每个玩法发明平行协议。 |
| D6 | 降级必须可见 | 牌机无链路标 `offline`；网关到 106 不通标 `degraded`；不得把陈旧值当成实时内容。 |
| D7 | 隐私边界不变 | 牌机与 NTAG 不放登录 token、简历、手机、学校、专业、性别、年级、头像；只放 `short_id`/`entry_url` 与摘要显示行。 |
| D8 | 黄金路径变绿前冻结新玩法分支 | 新玩法分支不得继续替换 `main.c` 启动入口，直到下文端到端闭环在真机通过。 |

## 4. 四条未钉死的接缝与责任人

| 接缝 | 当前状态 | 目标 | 验收 |
|---|---|---|---|
| 1. 入口 URL | `PASSPORT_ENTRY_URL` 指向裸域名；`/j/` 404 | 在 106 增加 `/j/<event_id>?short_id=` 落地页，并在牌机做编译期覆盖 | `curl` 返回 200/302；非法 short_id/关闭的场次有明确页面；真实场次可用 |
| 2. 结果显示适配 | **已交付。** 106 的 `GET /v1/jobfair/passport/view?short_id=` 返回 `200`，响应体已是 `result_show` 形态（`kind=jobfair.checkin`、`headline` ≤ 24 字符、`lines` ≤ 3 行 × 20 字符、`status` ≤ 16 字符、`ttl_s` 30–600）；2026-12-27 实测。牌机侧显示已于 2026-12-31 真机确认：一个网关下三张牌，180 秒连续运行，每张 18/18 取数成功，零降级。legacy `/v1/device-link/result` 仍为 `404` —— 这正是保留回退链的理由 | 不需要转换层：网关按白名单字段原样转发，端点保持只读 | 响应满足显示上限；牌机显示签到/匹配摘要 |
| 3. 信号层 | 501 `signal_layer_not_configured`；枚举缺 jobfair | 只有需要设备主动上报信号时才配置密钥并扩展 `signal_type` | 鉴权信号往返，带重放/幂等测试 |
| 4. 设备凭据 | looma 用 HMAC PoP（`THOMAS_DEVICE_HMAC_KEY`）；device-auth 草案用 P-256 | 为首个网关接入选定一种校验器 | 网关无需用户登录即可调用受保护端点；重放/回滚被拒 |

## 5. 拟定的接口形态（阶段 1 与阶段 2）

### 5.1 `/j/<event_id>?short_id=<id>`

- 面向人用手机或 NTAG 打开 URL 的 `GET` 页面，由 looma 提供（或 nginx 转发到 looma）。
- 校验 `event_id` 与 `short_id`（`^[A-Za-z0-9]{4,32}$`）；查询串不接受 token、简历或画像字段。
- 页面展示场次信息，并由用户显式点击触发 `POST /v1/jobfair/check-in/visitor`（或登录/绑定流程）；仅打开页面不得静默写库。
- 牌机固件用编译期 `PASSPORT_ENTRY_URL` 覆盖，使 NTAG 载荷是真实落地 URL 加 `short_id`。

### 5.2 `GET /v1/jobfair/passport/view?short_id=<id>`

**状态：已交付，2026-12-27 实测；牌机侧显示已于 2026-12-31 真机确认。** 端点返回 `200`，响应体已满足下列上限。真机端到端确认同样已完成：一个 M5 网关下三张牌（`BP01A7K2` / `BP02C9M4` / `BP03DEFC`），连续运行 180 秒，每张牌取数 18/18，零降级应答，牌侧主动断链 0 次。

- 返回已压成 `result_show` 形态的小 JSON：
  `kind = "jobfair.checkin"`，`headline` ≤ 24 字符，`lines` ≤ 3 行 × 20 字符，`status` ≤ 16 字符，`ttl_s` 在 30–600 之间。
- 内容由现有签到/绑定/匹配状态汇总；未签到或无效输入返回明确的空/降级状态，不得伪造数据。探测已确认这一点：未知 `short_id` 返回 `status = "empty"` 且 `lines` 为空，不编造内容。
- 除约定摘要外不带 PII。第一版可限流且只读；接缝 4 定案后加网关凭据保护。
- M5 网关（或鸿蒙调试页）调用该端点，再把载荷作为 `result_show` 转发给牌机。
- `short_id` 形态非法返回 `400`，与 §5.1 的 `^[A-Za-z0-9]{4,32}$` 规则一致。

## 6. 交付顺序

1. **阶段 1（P0，成本最低）：** 交付 `/j/` 落地页并对齐 `PASSPORT_ENTRY_URL`；从 106 本机、真实手机/NTAG 验证。
2. **阶段 2（P0）：** ~~交付 `/v1/jobfair/passport/view`~~ **已交付** —— 2026-12-27 实测返回 `200`，响应体已是 `result_show` 形态且显示上限全部成立。~~让牌机屏幕出现可见的 `result_show` 摘要~~ **2026-12-31 真机已验证** —— 一个 M5 网关下三张牌，连续运行 180 秒，每张牌取数 18/18，零降级应答，牌侧主动断链 0 次，牌机屏幕已显示摘要。M5 网关（m5stack-cores3-lite PR #1）与鸿蒙页面（ImartOS PR #3）现已都调用该端点，并回退到仍返回 `404` 的 legacy `/v1/device-link/result` —— 保留这条链的理由就在于此。
3. **阶段 3（P0）：** ~~在牌机启动链路恢复 BLE 广播~~（已由 PR #20 落地，待真机复核）；把 M5 改成网关：**板侧传输层待选**（两种方案与各自成本见 §8 问题 2），网关侧需同时承载多牌聚合、106 出站连接与 AI 承载；连续三次真机黄金路径演示。**首个端到端业务验收场景定为六域动态互动**：碰一碰 → 板间链路 → 106 按主题取诗 / AI 半诗 → 鸿蒙三选 → 写回 106 形成跨门回声。断网时闭环仍要闭，但闭的是降级态（标 `degraded` / `offline`），静态答案不得冒充实时回声。
4. **阶段 4（P1）：** 选定 HMAC PoP 或 P-256 设备凭据；只在需要信号时配置信号密钥；补齐鸿蒙长内容/账号视图。

## 7. 黄金路径验收标准

只有以下条件全部在真机成立才算通过：

1. 牌机开机进入入场卡并广播 device-link 服务。
2. 牌机可被 M5 或鸿蒙发现并完成 `hello`/`hello_ack`。
3. M5 从 106 取数（或鸿蒙取数并下发），牌机收到合法 `result_show`。
4. 牌机屏幕显示约定的三行摘要；106 日志有对应请求；M5/鸿蒙显示完整内容。
5. 断网测试：停网关后牌机显示离线标记；停 106 后网关显示 degraded；不得把陈旧数据当实时内容显示。
6. 隐私检查：牌机、NTAG、显示载荷中不出现禁止字段。

连续三次通过后才可称为可交付系统。

## 8. 需评审拍板的问题

1. 设备凭据：网关先 enroll 到 looma 现有 HMAC PoP 体系，还是扩展 looma 校验 `device-access-spec` 的 P-256 设备凭据？
2. **MVP 板间传输层与组网。** 这不是「BLE 还是 Wi-Fi」的选路题——选路本身不构成避重就轻，把组网三问移出文档才是。要拍的是三件事：**（a）谁当 AP**：现场没有可靠路由器，是 M5 开 SoftAP 当局域 hub，还是牌机去连公网 Wi-Fi？**（b）PSK 怎么到牌机**：出厂预置（多台 M5 冲突）还是每次现场写入 NVS（谁写？发卡流程？手机？）？**（c）并发上限**：hub 的 8 槽是纸面数字，M5 要同跑 SoftAP + DHCP + UDP hub + BLE central + STA 对 106，先按 4 验证。

   传输层候选与各自成本：**Wi-Fi STA + UDP**——`components/board_link` 的既定实现方向，但两端都要新写传输层，牌机还要引入配网与 PSK 管理，且无 PSRAM 与 NimBLE 抢内存；**BLE GATT**——`board_link` 是传输无关层，换传输即可，协议层不必重做，但 M5 需从 BLE 外设改为 central，牌机要同时承担 L-A 的 GATT server 与 L-B 对端，且 BLE 无广播寻址、`peer_addr` 语义需改为按 peer key 定向连接。

   **评审要拍的是组网三问与传输层的验收方式，不是预先写死某一条。**
3. `/j/` URL 形态：按场次用 `/j/<event_id>` 并在烧录/写卡时按场次编译，还是通用 `/j/` 页面解析场次？NTAG 批次的 event id 由谁提供？
4. 信号层：确认 `signal_type` 扩展与密钥归属，或明确阶段 1–3 不涉及信号。
5. 治理口径：确认 `pilot-gate` 商业门控是否继续适用或被本接入轨取代，并在治理文档中记录结论。

## 9. 本提案明确不做的事

- 本提案不执行生产数据库迁移或密钥轮换。
- 本提案不新增黄金路径之外的玩法或 UI 重构。
- 决策 1 未定之前不改 P-256 或 HMAC 实现。
- 阶段 3 验收通过前不宣称当前版本可交付。

## 10. 版本历史

| 版本 | 日期 | 变更 |
|---|---|---|
| v0.1.2 | 2026-12-31 | §4 接缝 2（结果显示适配）标注已交付并附实测证据；§5.2 与 §6 阶段 2 补入 2026-12-31 真机确认（一个网关下三张牌，每张 18/18 取数，零降级），不再把牌机侧确认留作未决项 |
| v0.1.1 | 2026-12-26 | 按评审意见修订：§2.3 的 BLE 广播缺陷标注已由 PR #20 修复；D2 补 M5 的 AI 承载层、权威不下沉与参与度可测；§6 阶段 3 划掉已完成的 BLE 恢复项、传输层改为待选并引入六域动态互动作为首个端到端验收场景；§8 问题 2 由「选路题」改写为「组网三问 + 传输层候选及各自成本」 |
| v0.1.0 | 2026-12-26 | 首版共识提案：106 双服务事实、四条接缝、接口形态、交付顺序、验收与待决问题 |
