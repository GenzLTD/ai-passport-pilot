<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# 试点脚本（feature/passport-pilot）

本目录只放 **5 台样机试点专用**的脚本。固件本体的权威校验脚本仍在仓库根目录 `tools/`：

- `tools/validate.sh` —— 仓库结构与静态检查
- `tools/verify_firmware.py` —— 固件产物校验
- `tools/archive_firmware.py` —— 固件归档

## 脚本

| 脚本 | 用途 | 注意 |
|------|------|------|
| `build.sh` | 在仓库根目录跑 `idf.py build` + `merge-bin`，产出 `build/FoloToy-AI-Passport-full.bin` 和 sha256 | 需先激活 ESP-IDF 环境（见下） |
| `flash.sh` | 带显式确认的刷机封装 | **#1 金机禁止刷**；必须输入设备尾号才执行 |
| `verify_events.py` | 校验 `docs/assets/events-*.jsonl` 是否符合 `event-schema.md` | 纯标准库，检查事件类型、必填字段、隐私红线与 `consent` |
| `activate-esp-idf.ps1` | Windows PowerShell 环境激活脚本 | 替代官方 `export.ps1`（后者在 PS 5.1 有 shell 误判 bug） |
| `idf.py.cmd` | `idf.py` 启动器模板 | 复制到 `<IDF_ROOT>\bin\` 并置于 PATH 最前，避开 `idf-exe` 的同名桩 |

## 激活 ESP-IDF 环境（Windows）

官方 `export.ps1` 在部分 PowerShell 5.1 环境会误判 shell、legacy 版又受代理变量重复键影响，故提供直接设置环境变量的替代脚本：

```powershell
# 1. 安装依赖：跑 ESP-IDF install.ps1 esp32c3（本机装在 D:\esp）
# 2. 把 idf.py.cmd 复制到 D:\esp\bin\，PowerShell 里激活：
. .\feature\passport-pilot\scripts\activate-esp-idf.ps1
# 3. 自定义安装根目录时先设 IDF_ROOT：
#    $env:IDF_ROOT = 'E:\esp'; . .\feature\passport-pilot\scripts\activate-esp-idf.ps1
# 4. 之后在任意项目目录用 idf.py
idf.py build
```
本机已验证：`idf.py build` 返回 0，`Project build complete`（ESP-IDF 5.5.3 / ESP32-C3）。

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
