<p align="right">
  <strong>简体中文</strong> · <a href="ntag-writing-spec.md">English</a>
</p>

# NTAG213 入场接入卡写卡规范 v0.1.0

> **状态：** Draft · 供 jobfair 入仓签到二开使用
> **契约：** `contracts/jobfair-checkin-v1.json`（`feat/jobfair-checkin` 分支）
> **硬件事实：** `docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md` §3.2 —— NTAG213 是被动 NFC 标签，**不提供 MCU 侧 BSP API**，固件无法写标签。

## 1. 范围与边界

在 jobfair 场景里，AI Passport 充当 `middle_access_card`：出示入场入口 URL 与短 ID，不持登录 token、不持简历。标签由**发行/写卡侧**（手机 NFC App 或写卡工位）写入，而非 ESP32-C3 固件。

固件职责（已实现于 `main/identity_app.c` 的 `PAGE_ENTRY`）：

- 开机首屏显示 `entry_url` + NVS 持久化的 `short_id`。
- 通过 `components/passport_card` 构造并校验 NDEF 载荷，把两个待写字段打印出来供写卡工具使用。

发行侧职责（本规范）：

- 只写一条 NDEF URI 记录，且**仅含** `entry_url` 与 `short_id`。
- 绝不写任何违禁字段。

## 2. 允许 / 禁止字段

| 侧 | 字段 |
|----|------|
| `ntag_allows` | `entry_url`、`short_id` |
| `ntag_forbids` | `token`、`resume`、`school`、`major`、`gender`、`grade`、`portrait` |

`short_id` 是**关联句柄 / 查询键**，不是认证凭证。格式 `^[A-Za-z0-9]{4,32}$`（兼容 4 位十六进制）。静态短 ID 无法抵御标签克隆；防克隆需后续升级 NTAG 424 DNA。

## 3. NDEF 布局（单条 URI 记录）

NTAG213 用户数据区 144 字节。使用一条短 NDEF URI 记录（Well-Known Type `U`，`0xD1 0x01 <len> 'U' <scheme> <body>`）：

- URI scheme 前缀：`0x04` = `https://`，`0x03` = `http://`
- URI body：`<去 scheme 的 entry_url>?<short_id>`（若 URL 已带 query 则用 `&short_id=`），其中 `short_id=<值>` 是**唯一**追加字段。

示例（`entry_url = https://api.szbolent.com`，`short_id = defc`）：

```text
标签内 URL: https://api.szbolent.com?short_id=defc
```

`components/passport_card` 提供 `passport_card_build_ndef()` 与 `passport_card_parse_ndef()`；解析器会拒绝携带 `token`、`resume` 等额外字段的记录。

## 4. entry_url 参数

`contracts/jobfair-checkin-v1.json` 未钉死具体签到页路径。固件默认 `PASSPORT_ENTRY_URL = https://api.szbolent.com`（106 真机基址），允许编译期覆盖：

```sh
-DPASSPORT_ENTRY_URL="https://<最终入口路径>"
```

**待定项：** 真机发行前，产品 / 法务需确认最终入口 URL。账号、同意、入场告示与聚合字段的法务审查仍为 `required`。

## 5. 验证

```sh
./tools/validate.sh --static    # 含 test_passport_card 主机单测
```

设备开机打印的待写字段（`NTAG213 provisioning fields ...`）必须与写卡工具写入标签的内容一致。

---

jobfair 中间出入卡的发行写卡契约。