<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# feature/identity-consensus

第一个真正玩法应用：**Layer 0 身份卡 + 离线共识度**。参考了内部身份项目的分层模型与评分公式，未复制其源码（那份仓库也没有许可证）。

## 文件

| 文件 | 作用 |
|------|------|
| `components/consensus/` | 纯 C 共识算法组件，无 ESP-IDF/LVGL 依赖，可在主机单测 |
| `main/identity_app.c/.h` | 三个应用页面：IDENTITY / MY TAGS / CONSENSUS |
| `main/main.c` | 应用入口，启动即进身份卡，不再有 demo 菜单 |
| `main/CMakeLists.txt` | 移除 demo 源码，接入 `consensus` 组件 |

## 按键

| 页面 | UP/DOWN | OK 短按 | OK 长按 |
|------|---------|---------|---------|
| ID CARD | 切页面 | 模拟碰一碰并算共识 | 回身份卡 |
| MY TAGS | 移动标签光标 | 勾选/取消当前 value tag | 回身份卡 |
| CONSENSUS | 切页面 | 换下一个 mock peer | 回身份卡 |

## 算法

```
score  = min(value_overlap/3,1)*40 + min(interest_overlap/2,1)*30 + 30
trust  = score/2 + (mutual?30:0) + (explicit?20:0), capped 100
layer  = trust>=60 ? 2 : trust>=30 ? 1 : 0
```

`+30` 是参考模型的内部基线，**不要对用户的表述成"匹配度 30%"**。对外只展示共同标签和可见层。

## 已知边界（骨架阶段）

- **MOCK-NFC**：OK 键走的是 3 个本地 mock peer，没有真实 NTAG213 读写。替换点在 `main/identity_app.c` 的 `run_tap()`。
- 标签只编辑 value tags；interest tags 目前固定为 AI/CODE。
- 屏幕文案用 ASCII，规避 Montserrat 字体缺中文字形；中文 UI 需先接中文字库。
- 事件只打到串口日志（`ESP_LOGI`），未写入 `events-*.jsonl`。
- ✅ **ESP-IDF 5.5 / ESP32-C3 编译已通过**（1635/1635），生成 `build/FoloToy-AI-Passport.bin`（620,592 B）。合并镜像 `build/FoloToy-AI-Passport-full.bin` 已生成，SHA256 `A1C7464D7F7FD4ABAA5248AFC5EC5727660DA19F7F4196A40FF46C49D643F9D4`。尚未烧录真机。
- `components/consensus` 的 gcc 主机单测全绿。

## 下一步

1. 接 NTAG213 读写，把 `run_tap()` 的 mock 换成真实 NDEF 解析。
2. 事件日志落盘到 `docs/assets/events-<badge_id>.jsonl`，格式按 `event-schema.md`。
3. 真机验收 NFC 读写、三键交互与 240×320 显示溢出。
