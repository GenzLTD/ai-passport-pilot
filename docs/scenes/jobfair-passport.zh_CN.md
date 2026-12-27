[English](jobfair-passport.md) · **简体中文**

# 招聘会护照场景

二次开发契约现状（2026-12-27 更新）。本分支不改固件行为，也不授权刷机。

场景来源：项目库 `docs/jobfair-passport-scene.md`。线上契约：[`contracts/jobfair-checkin-v1.json`](../../contracts/jobfair-checkin-v1.json)。

账号、授权、入场告知、汇总字段的法务审核门禁已由 owner 于 2026-12-27 撤除，#8 同日关闭。真机使用前剩下的前置条件是产品侧确认最终入口 URL。

## 这场是什么

招聘会是特定人群、特定场景的服务。

| 一侧 | 负责 | 不负责 |
| --- | --- | --- |
| SaaS | 账号、授权、场景服务 | 把登录 token 或简历放到胸牌上 |
| 用户终端：小程序 `planetx-miniprogram`、鸿蒙、iOS | 登录，以及之后的服务 | 护照固件 |
| ai-passport | 中间出入卡：到场入口和短 ID | 登录 token、简历、签到调用 |

当前 `ai-passport-pilot` 固件仍是 Layer-0 身份卡（`PASSPORT-defc`），NFC 仍是 MOCK，短 ID 硬编码为 `defc`。本文不改这份固件。

## 护照与 NTAG

护照只做中间出入卡。

- 出示到场入口和短 ID。
- 不持有登录 token，不持有简历。
- NTAG 只放到场入口 URL 和短 ID。
- 不把学校、专业、性别、年级、简历、头像或 token 写进标签。

短 ID 是**关联句柄（lookup key）**，不是鉴权凭证；静态短 ID 无法防标签克隆，防克隆要另上 NTAG 424 DNA。契约允许的格式为 4–32 位字母数字（兼容现有 4 位 hex）。

已授权的汇总字段 `school`、`major`、`gender`、`grade`，只在用户同意并完成入场告知之后交给 SaaS。它们不写上标签。

## 后端分工与现状

真机签到对齐 106 上的 looma-zervi（`https://api.szbolent.com`）。签到之后，已授权用户再用本地 zervi-rust 接口做三端服务。

**looma-zervi 侧已实现**（分支 `cursor/jobfair-check-in-99d5`，提交 `72a7655`，jobfair 全量 71 项测试通过、schema gate PASS）：

| 接口 | 鉴权 | 说明 |
| --- | --- | --- |
| `POST /v1/jobfair/check-in` | bearer | 登录用户签到，写 `identity_type=jobseeker` |
| `POST /v1/jobfair/check-in/visitor` | 无 | 未预约访客轻量签到，凭 ai-passport 的 `short_id`，`user_id=NULL`；不造临时码、不做家庭组 |
| `POST /v1/jobfair/passport/bind` | bearer | 登录后用同一短 ID 认领访客签到，开启绑定会话 |
| `POST /v1/jobfair/passport/revoke` | bearer | 本人撤销会话，幂等；可按 `short_id` 精确撤销 |

`jobfair_checkins` 表已进 `product_schema.sql`，含 `identity_type`、`short_id`、`visitor_relation` 与绑定会话四列（`bind_session_id`、`bind_status`、`bound_at`、`revoked_at`），并用部分唯一索引保证同一 `(short_id, event_id)` 只有一个 `active` 会话。PG 侧由 `migrate_jobfair_checkins_pg.py` 幂等加列。

**授权桥第一层三条规则**（服务端锚点，因为 looma 的 JWT 是无状态的）：

1. 一次性绑定：同一短 ID 同一场次至多一个 `active` 会话。
2. 旧会话失效：同人重绑幂等；换人重绑把旧会话置 `superseded`，新插签到行承载新会话，保留旧行 `user_id` 轨迹。
3. 撤销：`/passport/revoke` 幂等；活动 `close` 时撤销本场全部 `active`，`reopen` 不复活。

**106 现网已核实**（SSH 实测，不再是不确定状态）：`f13d731`，gunicorn 跑在 `127.0.0.1:5200`，Nginx 对外；数据库是 SQLite `/home/ubuntu/looma/data/looma.db`（81 张表 + 3 视图）。**签到路由实测 404，库里尚无 `jobfair_checkins`**——代码已备、部署未做。

部署目标必须是 `72a7655` 与 main（`64d3967` / `origin/main` `be8a1f8`）的合并版；只推 jobfair 分支会把 106 从 `f13d731` 回滚掉 admin 控制台与只读视图。106 是 SQLite，重启时 `schema_loader` 会幂等建出新表与索引，**不需要跑 PG 迁移脚本**，也**不需要换数据库引擎**。

本地 zervi-rust `origin/main` 现为 `7cf5ce8`（PR #62 已合入，网关把 `/v1/mbti` 转发到 Tatha `/v1/mbti/analyze`）。它仍有 `POST /v1/jobfair/check-in`，那是对照契约，不是真机要对齐的路径；该签到只写 `jobfair_checkins`，不授予 `jobseeker` 成员。

**会话边界**：106 会话不会自动变成本机 rust 会话。两边都是 HS256、`iss=looma`、`sub=user_id`，把终端机的 `JWT_SECRET` 对齐 106 生产那把即可互认，否则要二次登录。

## 交互顺序

1. 求职者带着手机和护照到场。
2. 护照出示到场入口和短 ID。
3. 手机打开入口。护照不代替登录。
4. 终端在 106 登录。账号由 SaaS 认。
5. 预约过的求职者：`POST /v1/jobfair/check-in`（bearer）。**代码已实现，106 未部署。**
6. 未预约访客：`POST /v1/jobfair/check-in/visitor`（无鉴权，凭短 ID 匿名记账）。**代码已实现，106 未部署。**
7. 访客注册／登录后用同一短 ID 调 `POST /v1/jobfair/passport/bind`，开启唯一 `active` 绑定会话；换人重绑顶掉旧会话。
8. 离场或换卡时 `POST /v1/jobfair/passport/revoke`；活动 `close` 时由服务端统一撤销。
9. 授予本场 `jobseeker` 成员。**仍未实现。** 签到不会自动完成，需单独一步。窗口只列出本人已是 `jobseeker` 的开放场次。
10. 用户在入场告知之后授予 `jobseeker_core`。授权留在账号上。
11. 终端再登录本地 zervi-rust。106 会话不会自动变成本机 rust 会话，需对齐 `JWT_SECRET`。
12. 三端在本地 zervi-rust 上继续服务：有页面的一端走岗位、企业、简历、预约；三端都可走窗口和匹配。

## 每一步各方发出什么

| 步 | 护照 | 终端 | SaaS |
| --- | --- | --- | --- |
| 2 出示 | 入口 URL 和短 ID。不发 token，不发简历 | 无 | 无 |
| 3 打开 | 无 | 打开入口 URL | 签到页（本仓不提供签到页） |
| 4 106 登录 | 无 | 小程序：短信发码和登录。鸿蒙 / iOS：邮箱登录 | access token 和用户 |
| 5 预约签到 | 无 | 已登录 `POST /v1/jobfair/check-in` | `jobfair_checkins` 一行，`identity_type=jobseeker` |
| 6 访客签到 | 提供短 ID，供手机读取或用户录入 | `POST /v1/jobfair/check-in/visitor`，无鉴权 | `jobfair_checkins` 一行，`identity_type=visitor`、`user_id=NULL` |
| 7 绑定 | 提供同一短 ID | `POST /v1/jobfair/passport/bind`（bearer） | 回填 `user_id`，返回 `session_id` / `bind_status`；旧会话置 `superseded` |
| 8 撤销 | 无 | `POST /v1/jobfair/passport/revoke`（bearer） | 会话置 `revoked`；活动 `close` 时批量执行 |
| 9 成员 | 无 | 求职者终端现在不发这一步。现有写入是主办方 `POST /v1/jobfair/events/<event_id>/members` | `jobfair_event_members` 一行，`role=jobseeker`。签到不写这一行 |
| 10 授权 | 无 | 先查授权状态，再授予 `jobseeker_core` | 记在用户上的授权 |
| 11 本机 rust 登录 | 无 | 再登录本地 zervi-rust | 本机 access token（`JWT_SECRET` 对齐后可互认） |
| 12 后续服务 | 无 | 已有招聘会和求职窗口请求 | 窗口、匹配和场景数据。未做第 9 步时，这一场不会出现在窗口列表里 |

用户同意并完成入场告知之后，终端可以把已授权汇总字段 `school`、`major`、`gender`、`grade` 交给 SaaS。这些字段不上 NTAG。

## 二次开发前仍缺的条件

- 把合并版 looma 部署到 106（当前最关键的阻塞项）。
- 固件去掉 MOCK：把硬编码 `PASSPORT-defc` 换成真实可读的短 ID，屏幕显示出短 ID + 入口 URL，NTAG213 只写 `entry_url` 与 `short_id`。
- 终端机 `JWT_SECRET` 对齐 106 生产值（若要免二次登录）。

## 本次文档更新不做的事

- 不改固件行为
- 不刷机
- 不改 PlanetX、miniprogram-1、planetx-miniprogram、looma-zervi、zervi-rust
- 不部署 106，不改生产数据库
