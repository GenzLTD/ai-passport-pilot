# 试点脚本（feature/passport-pilot）

本目录只放 **5 台样机试点专用**的脚本。固件本体的权威校验脚本仍在仓库根目录 `tools/`：

- `tools/validate.sh` —— 仓库结构与静态检查
- `tools/verify_firmware.py` —— 固件产物校验
- `tools/archive_firmware.py` —— 固件归档

## 脚本

| 脚本 | 用途 | 注意 |
|------|------|------|
| `build.sh` | 在仓库根目录跑 `idf.py build` + `merge-bin`，产出 `build/FoloToy-AI-Passport-full.bin` 和 sha256 | 需先 source ESP-IDF `export.sh` |
| `flash.sh` | 带显式确认的刷机封装 | **#1 金机禁止刷**；必须输入设备尾号才执行 |
| `verify_events.py` | 校验 `docs/assets/events-*.jsonl` 是否符合 `event-schema.md` | 纯标准库，检查事件类型、必填字段、隐私红线与 `consent` |

## 用法

```bash
# 构建
bash feature/passport-pilot/scripts/build.sh

# 刷机（端口按实际改）
PORT=/dev/ttyUSB0 bash feature/passport-pilot/scripts/flash.sh

# 校验事件日志
python3 feature/passport-pilot/scripts/verify_events.py
python3 feature/passport-pilot/scripts/verify_events.py feature/passport-pilot/docs/assets/events-defc.jsonl
```

## 源码边界

- **仓库根目录**：FoloToy 官方 `main` 基线（MIT），是固件事实源。
- **`vendor/passport-os/`**：社区下游 fork 的完整源码（MIT），以 subtree 引入，仅作参考与组件复用来源，**不作为本试点固件的构建根**。
- **本目录**：试点自有脚本，不修改上游 `components/bsp` 与 `main` 的契约。需要改固件时，从 `upstream/main` 另开 `feature/*` 分支。
