[English](jobfair-passport.md) · **简体中文**

# 招聘会护照场景

二次开发骨骼契约。本分支不改固件行为，也不授权刷机。

场景来源：项目库 `docs/jobfair-passport-scene.md`。拟定线上契约：[`contracts/jobfair-checkin-v1.json`](../../contracts/jobfair-checkin-v1.json)。

账号、授权、入场告知、汇总字段在真机使用前，**仍需法务审核**。

## 这场是什么

招聘会是特定人群、特定场景的服务。

| 一侧 | 负责 | 不负责 |
| --- | --- | --- |
| SaaS | 账号、授权、场景服务 | 把登录 token 或简历放到胸牌上 |
| 用户终端：小程序 `planetx-miniprogram`、鸿蒙、iOS | 登录，以及之后的服务 | 护照固件 |
| ai-passport | 中间出入卡：到场入口和短 ID | 登录 token、简历、签到调用 |

当前 `ai-passport-pilot` 固件仍是 Layer-0 身份卡（`PASSPORT-defc`）。NFC 仍是 MOCK。本文不改这份固件。

## 护照与 NTAG

护照只做中间出入卡。

- 出示到场入口和短 ID。
- 不持有登录 token，不持有简历。
- NTAG 只放到场入口 URL 和短 ID。
- 不把学校、专业、性别、年级、简历、头像或 token 写进标签。

已授权的汇总字段 `school`、`major`、`gender`、`grade`，只在用户同意并完成入场告知之后交给 SaaS。它们不写上标签。

## 已决定的后端分工

真机签到对齐 106 上的 looma-zervi（`https://api.szbolent.com`）。签到之后，已授权用户再用本地 zervi-rust 接口做三端服务。

本地 looma-zervi **现在没有**招聘会签到路由、签到页或 `jobfair_checkins` 表。106 签到是**必须新立的契约**，不是已有接口。本机 `/etc/hosts` 把 `api.szbolent.com` 指到 `127.0.0.1`，106 现网未核实。

本地 zervi-rust `origin/main` `0b87bd4` 仍有 `POST /v1/jobfair/check-in`。那是对照契约，不是真机要对齐的路径。该签到仍只写 `jobfair_checkins`，不授予 `jobseeker` 成员。

## 交互顺序

1. 求职者带着手机和护照到场。
2. 护照出示到场入口和短 ID。
3. 手机打开入口。护照不代替登录。
4. 终端在 106 登录。账号由 SaaS 认。
5. 106 签到。**looma-zervi 尚未实现。** 必须新立契约。
6. 把短 ID 绑到当前登录用户。**尚未实现。** 单独一步。
7. 授予本场 `jobseeker` 成员。**签到不会自动完成。** 单独一步。窗口只列出本人已是 `jobseeker` 的开放场次。
8. 用户在入场告知之后授予 `jobseeker_core`。授权留在账号上。
9. 终端再登录本地 zervi-rust。106 会话不会自动变成本机 rust 会话。
10. 三端在本地 zervi-rust 上继续服务：有页面的一端走岗位、企业、简历、预约；三端都可走窗口和匹配。

## 每一步各方发出什么

| 步 | 护照 | 终端 | SaaS |
| --- | --- | --- | --- |
| 2 出示 | 入口 URL 和短 ID。不发 token，不发简历 | 无 | 无 |
| 3 打开 | 无 | 打开入口 URL | 签到页。本地 looma-zervi 现在没有 |
| 4 106 登录 | 无 | 小程序：短信发码和登录。鸿蒙 / iOS：邮箱登录 | access token 和用户 |
| 5 签到 | 无 | 拟定：已登录 `POST /v1/jobfair/check-in`。looma-zervi 尚未实现 | 拟定签到记录。looma-zervi 尚未实现 |
| 6 短 ID 绑定 | 提供短 ID，供手机读取或用户录入 | 拟定绑定请求。尚未实现 | 拟定短 ID 与 `user_id` 绑定。尚未实现 |
| 7 成员 | 无 | 求职者终端现在不发这一步。现有写入是主办方 `POST /v1/jobfair/events/<event_id>/members` | `jobfair_event_members` 一行，`role=jobseeker`。签到不写这一行 |
| 8 授权 | 无 | 先查授权状态，再授予 `jobseeker_core` | 记在用户上的授权 |
| 9 本机 rust 登录 | 无 | 再登录本地 zervi-rust | 本机 access token |
| 10 后续服务 | 无 | 已有招聘会和求职窗口请求 | 窗口、匹配和场景数据。未做第 7 步时，这一场不会出现在窗口列表里 |

用户同意并完成入场告知之后，终端可以把已授权汇总字段 `school`、`major`、`gender`、`grade` 交给 SaaS。这些字段不上 NTAG。

## 本骨骼分支不做的事

- 不改固件行为
- 不刷机
- 不改 PlanetX、miniprogram-1、planetx-miniprogram、looma-zervi、zervi-rust
