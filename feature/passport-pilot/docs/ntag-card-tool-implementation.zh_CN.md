<p align="right">
  <a href="ntag-card-tool-implementation.md">English</a> · <strong>简体中文</strong>
</p>

# NTAG213 发卡工具 实现说明 v0.1.0

> **状态：** 已实现（主机侧已验证）· 分支 `feat/ntag-card-tool`
> **规格：** [`ntag-writing-spec.zh_CN.md`](ntag-writing-spec.zh_CN.md) v0.1.0
> **评审：** issue #8 —— 工具的范围在动手实现之前已定

本文记录 issue #8 的决策在代码里的落点，以及尚未验证的部分。

## 1. 决策 → 代码对照

| # | 决策 | 落点 |
|---|------|------|
| 1 | jobfair 场景需要先定技术负责人才能收口；最终入口 URL 与同意话术是产品侧事项 | `tools/ntag_card.py`；入口 URL 待定项在 `ntag-writing-spec.zh_CN.md` §4 |
| 2 | 照 `ancient-life` 的发行纪律：manifest 记录「写了什么」，带字节数与摘要 | `tools/ntag_card.py` 写出的 `manifest.json` 含 `fields`、`ndef.size` 与 `ndef.sha256` |
| 3 | 不从参考项目搬任何代码、图片或字库，因为该仓没有 LICENSE | 工具从零编写；只参考 manifest 的**结构** |

## 2. 为什么载荷没有在 Python 里重写

写这个工具最直接的做法是在 Python 里拼 NDEF 字节。那会造出格式的第二份实现，两份会各自漂移：标签里是 A，牌子上显示的是 B。

因此工具把固件自己的模块 `components/passport_card` 编到主机侧，调用 `passport_card_build_ndef()`。格式只有一份实现，所以写入字节与显示字节天然一致。

主机测试对上了确切的字节序列：

```text
d1012055046170692e737a62616f6c656e742e636f6d3f73686f72745f69643d64656663
```

helper 缓存在系统临时目录，键是 helper 与卡片模块的源码时间戳，因此批量发卡时不必每张卡都重新编译一次。

## 3. manifest 长什么样

```json
{
  "version": 1,
  "fields": {
    "entry_url": "https://api.szbaolent.com",
    "short_id": "defc"
  },
  "ndef": {
    "file": "ndef.bin",
    "size": 36,
    "sha256": "2bdef3d940cc3a5d80daedfa30a8b1fc4520d0150fee6a2212cb61fef1c0d110"
  }
}
```

`fields` 只允许放 `entry_url` 与 `short_id`。`verify` 会拒绝带其它字段的 manifest，因此违禁字段永远进不了 manifest。

`verify` 按 manifest 里的字段重建载荷，再比对摘要、字节数与两个字段。它是重建后比对而不是直接信任 manifest，因此被篡改的 manifest 同样过不了。

载荷建好之后会被解析回字段，解析结果必须与请求的字段一致。所以 manifest 永远不会声称标签里含有它实际没有的东西。

## 4. 命令

```sh
python3 tools/ntag_card.py build --short-id defc --out build/cards/defc
python3 tools/ntag_card.py verify --manifest build/cards/defc/manifest.json
```

`build` 把 `ndef.bin` 与 `manifest.json` 写进输出目录。`verify` 在卡与 manifest 不匹配时以非零码退出，并说明差在哪里。

## 5. 主机侧验证

```
Ran 12 tests
OK
```

`tests/test_ntag_card.py` 覆盖：载荷格式及其与固件的逐字节一致、解析往返、畸形载荷的拒绝、字段守卫，以及 manifest 的四种拒绝场景——违禁字段、错误摘要、错误字节数、未知版本。

该测试套件在 `tools/validate.sh --static` 中运行。

## 6. 未决事项

- **写后读回是流程，不是代码。** 工具能用 manifest 校验载荷文件，但操作员仍需把标签读回到该文件。为常见 NFC 写卡器补一个读回 helper，可以去掉这个手工步骤。
- **法务审核门禁已于 2026-12-27 撤除**（owner 决定，跟踪单 #8 同日关闭）。最终入口 URL 与同意话术是产品侧事项，本工具不改变这一点。
- **批量目录是约定。** 每卡一份 manifest、以 short ID 命名、与出货记录同存。定一个明确的目录规范会更清晰。
- **设备测试待做。** 还没有通过本工具在硬件上写入并读回过一张卡。

## 7. 版本历史

| 版本 | 日期 | 变更 |
|------|------|------|
| v0.1.0 | 2026-12-26 | 实现说明：决策对照、单一实现原则、manifest 结构、命令、主机侧验证、未决事项 |
| v0.2.0 | 2026-12-27 | 撤除法务审核门禁（owner 决定）；最终入口 URL 与同意话术改为产品侧事项 |

*最后更新：2026-12-27 · `master`*
