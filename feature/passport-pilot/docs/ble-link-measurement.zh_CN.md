<p align="right">
  <a href="ble-link-measurement.md">English</a> · <strong>简体中文</strong>
</p>

# 牌机 BLE 链路实测记录

> **状态：** 真机实测 · 2026-12-27
> **设备：** AI Passport（ESP32-C3 rev 1.1，8 MB Flash），序列号 `20:25:65:03:48:84`
> **固件：** 本仓库 `3d84908`，ESP-IDF 5.5.3
> **探针：** [`tools/ble_link_probe.py`](../../../tools/ble_link_probe.py)（第 2-6 节）、
> [`tools/coex_probe_host.py`](../../../tools/coex_probe_host.py)（第 7 节）
> **关联：** [three-layer-role-contract.zh_CN.md](three-layer-role-contract.zh_CN.md) §9

本记录存在的原因是：「牌机能否同时持有两条 BLE 连接」这个问题**读代码得不出答案**。Kconfig 上限、代码结构、实际行为是三件不同的事，只有第三件是权威。下面每一条都是设备上实测的；同时给出代码位置，便于复核「为什么测出这个结果」。

---

## 1. 测了什么

| 问题 | 方法 |
| --- | --- |
| 握手本身通不通？ | 对烧录后的固件跑 `tools/ble_hello_oracle.py` |
| 第一条连接还在时，第二个 central 能不能进来？ | `ble_link_probe.py --mode contention` |
| 「先断开、再连接」行不行？ | `ble_link_probe.py --mode handover` |
| 对端不回 ping 时，牌机会不会断链？ | `ble_link_probe.py --mode keepalive`，带/不带 `--silent` 各跑一次 |
| 连接期间牌机还能被扫到吗？ | 保持连接期间反复扫描 |

---

## 2. 握手本身是通的

烧录后的固件以 `Passport-DEFC` 广播 device-link v1 服务，完整的 `hello` → `hello_ack` 交换成功：

```text
PASS: hello_ack short_id=defc
```

`hello_ack` 里带 `fw=passport-pilot/3d84908`、`screen=240x320`、`keys=3`。链路协议本身没有疑问。

---

## 3. 连接期间牌机**停止广播**

这是最重要的一条结果，其余现象都由它解释。

`main/passport_link.c` 在 `BLE_GAP_EVENT_CONNECT` 分支里把 `s_advertising` 置为 `false`，只有断开时才重新调用 `advertise()`：

```c
case BLE_GAP_EVENT_CONNECT:
    if (event->connect.status == 0) {
        s_conn_handle = event->connect.conn_handle;
        s_advertising = false;              /* 停止广播 */
        ...
case BLE_GAP_EVENT_DISCONNECT:
    ...
    advertise();                            /* 恢复广播 */
```

实测：一个 central 连着时，83 秒内连续 20 次扫描，**一次都没扫到**牌机。只有 central 断开之后，牌机才重新可被发现。

这个结论是决定性的。第二个 central 连不进来**不是因为槽位满了，而是它根本不知道牌机存在**。竞争模式实测里它的失败是 `BleakDeviceNotFoundError` —— 这是「发现失败」，不是「连接失败」。

这也解释了为什么改 `MAX_CONNECTIONS` 看起来毫无差别：从 1 改成 2 没有带来任何可观测变化，因为**限制从来都不是被触发的那个东西**。

---

## 4. 40 秒断链是保活超时，不是抢占

早期一次实测看起来像是「第二个 central 一连上，牌机就把第一个踢掉」。做了对照实验后，那个读法是错的。

牌机每 10 秒发一次 `ping`，连续 3 次收不到 `pong` 就断链（`components/device_link/include/device_link_session.h` 里的 `DL_PING_INTERVAL_MS = 10000`、`DL_PING_MISS_LIMIT = 3`）。所以**不回 ping 的 central 约在 40 秒时失去连接**。

| 运行 | 是否回 pong | 结果 |
| --- | --- | --- |
| `--mode keepalive --hold 70` | 是 | 完整保持 70 秒，全程无断连 |
| `--mode keepalive --hold 70 --silent` | 否 | 连接后 40.1 秒出现 `session requested disconnect` |
| `--mode contention --hold 60` | 是 | 第一个 central 存活；第二个找不到牌机 |
| `--mode contention --hold 60 --silent` | 否 | 同样在 40 秒处断链，随后牌机重新广播 |

**对照运行**是区分两种解释的关键：回了 pong 就不发生断链，所以 40 秒那一刻发生的是**保活到期**，不是第二条连接顶掉了第一条。

失败那次的牌机日志：

```text
W (42781) passport_link: session requested disconnect
I (42781) NimBLE: GAP procedure initiated: terminate connection; conn_handle=1 hci_reason=19
I (42836) passport_link: disconnected reason=534
```

`disconnected reason=534` 拆开是 `BLE_HS_ERR_HCI_BASE (0x200) + 0x16`。HCI 原因码 `0x16` 是「connection terminated by local host」，也就是**牌机自己**结束了这条链路。`531` 则是 `0x200 + 0x13`「remote user terminated connection」，对应正常的 central 主动关闭。

因此，**不回 ping 的探针不是真实伴侣**。`ImartOS` 参考实现每 10 秒回一次 pong（`DeviceLinkSession.ets`），这个失败模式属于探针而非产品。`tools/ble_link_probe.py` 默认回 pong，`--silent` 只用于刻意复现该情形。

---

## 5. 「先断开、再连接」是通的

每次断开后牌机恢复广播，于是顺序式交接可以稳定完成。连续六轮「连接 → 断开 → 连接」：

```text
handover handshakes: 12/12 succeeded
```

每次握手耗时 3.8–5.9 秒，主要花在重连和 `hello`/`hello_ack` 往返上。同一模式在更长周期下再跑一次也完成了，唯一一次失败是主机侧扫描报 `BleakError`，与牌机无关。

---

## 6. 对设计的含义

**牌机天然是「同一时刻一条连接」的端点，且不是靠 Kconfig 定的**，而是两道固件机制共同保证：

1. **连接期间停止广播。** 第二个 central 无法发现牌机。仅这一条就足以阻止并发连接，与 `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` 取值无关。
2. **链路层只有一个句柄、一套会话。** `main/passport_link.c` 只有一个全局 `s_conn_handle`，`main/passport_link.c` 与 `components/device_link/` 共用一套 `dl_session_t` 和一个分帧器。第二条连接会覆盖句柄，并把第一个会话的状态从底下抽走。

因此，把 `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` 从 1 改成 2 **买不到任何东西**。C3 本来带得动更多：NimBLE host 在该目标上的取值范围是 1 到 9、默认 3，控制器允许 6 个 BLE 活动。但**限制从来不是那个卡住的环节**。

**平台层必须保证交接顺序。** 板子断开 → 牌机恢复广播 → 伴侣连上。实测 12/12 成功说明当前固件支持这个顺序。真正走不通的是「两方各自假定可以同时占住牌机」。

**保活是契约的一部分。** 对端静默 30 秒（3 次 10 秒 ping 无应答）牌机就会断链。任何伴侣实现都必须回 ping，参考伴侣就是这么做的。

---

## 7. C3 上的 ESP-NOW 与 NimBLE：实测

issue #23 的卡牌玩法决定要求在做多牌房间之前先拿到这个数字：

> ESP32-C3 无 PSRAM，实施前先实测 ESP-NOW（WiFi）与 NimBLE 内存/共存预算；
> 必要时牌局期间关闭 BLE，或由 M5 承担 BLE + ESP-NOW 两端。

这就是那份实测。同一台牌机、同一份固件，由一个探针在**一次启动内**分四个阶段采样堆。

### 7.1 方法

测量由 `components/coex_probe` 驱动。它等 BLE 连接建立，然后推进四个阶段，每阶段采一次空闲堆：

| 阶段 | 此时启用了什么 |
| --- | --- |
| `ble_only` | NimBLE 在跑、有 central 连着；Wi-Fi 还没初始化 |
| `wifi_up` | Wi-Fi 协议栈已起；ESP-NOW 还没初始化 |
| `now_up` | ESP-NOW 已初始化，广播 peer 已注册 |
| `traffic` | ESP-NOW 每 200 ms 发一包，持续 60 秒 |

基线与实验态**共用同一条 BLE 连接**，所以差值只反映 Wi-Fi + ESP-NOW，不含「持有一条链路」的代价。
主机侧是 `tools/coex_probe_host.py`：它扮演 central、回应牌机的保活 ping，并从牌机自己的串口日志里取回采样。

测了两个构建，都来自本仓库、都带 `-DPASSPORT_COEX_PROBE=ON`：

| 构建 | 额外开关 | 它模拟的是什么 |
| --- | --- | --- |
| A | 无 | 牌机出货状态，有一条 NimBLE 链路 |
| B | `-DPASSPORT_NO_BLE=ON` | 「牌局期间关闭 BLE」方案：NimBLE 根本不启动 |

构建 B 不是另一个产品。它就是同一份固件，在 `main/passport_link.c` 里加了一个 `#ifdef`，
在 `nimble_port_init()` 之前就返回，链路层不启动。它的存在是为了量决定里的第二个选项，不是为了出货。

**探针进不了出货固件。** 这个组件永远出现在依赖列表里——IDF 用一个独立的 `cmake -P` 进程提取各组件的
`REQUIRES`，那个进程看不到 `-D` 缓存变量——但平台代码全部包在 `#ifdef PASSPORT_COEX_PROBE` 后面，
开关关掉时没有任何符号引用 ESP-NOW 或 Wi-Fi 协议栈。出货镜像可以作证：它的链接 map 里
`esp_now_init`、`esp_wifi_init`、`tcp_init`、`esp_netif_init` 出现 **0 次**，`libcoex_probe.a`
一个 section 都没贡献，链接后的符号集与「探针组件还不存在时」的那次构建**完全一致**
（6,582 个符号，没多一个也没少一个），镜像体积都是 3,881,344 字节。但它**不是逐字节相同**的：
把组件放上链接行会改变链接器的段排布，进而移动代码地址。有保证的是真正要紧的那一条——
出货镜像里没有 Wi-Fi 或 ESP-NOW 的任何代码。

### 7.2 构建 A：Wi-Fi 协议栈起不来

基线采样取在链路已建立、任何 Wi-Fi 代码都还没跑的时刻：

```text
I (6062) coex_probe: sample stage=ble_only free_heap=37172 min_free_heap=32396 ble=1
W (6073) coex_probe: esp_wifi_init failed: ESP_ERR_NO_MEM
W (6074) coex_probe: minimal Wi-Fi path failed (ESP_ERR_NO_MEM); retrying with netif/event loop
W (6079) coex_probe: esp_wifi_init failed: ESP_ERR_NO_MEM
E (6080) coex_probe: probe failed stage=wifi_up reason=ESP_ERR_NO_MEM free_heap=19924 min_free_heap=3632
```

Wi-Fi 驱动自己说清了原因，而且**不是共存冲突**：

```text
I (48471) wifi:Init static rx buffer num: 10
I (48471) wifi:Init static rx buffer size: 1600
W (48471) wifi:malloc buffer fail
E (48472) wifi:Expected to init 10 rx buffer, actual is 5
W (48479) wifi:wifi_nvs_load: no mem
```

驱动要 10 个 1,600 字节的静态 RX 缓冲，拿不到，放弃。这里的 `ESP_ERR_NO_MEM` 意味着
**Wi-Fi 协议栈根本没启动**，ESP-NOW 自然没起来，「两个射频协议互相干扰」这一步压根没走到。

牌机没有崩。整轮 150 秒里 BLE 链路一直是好的，唯一异常是堆：这次失败的初始化吃掉了 17 KB，
把堆的最低水位压到 **3,632 字节**。

### 7.3 构建 B：关掉 BLE 之后，一切装得下

同一个探针，NimBLE 从未启动：

| 阶段 | 空闲堆 | 堆最低水位 |
| --- | --- | --- |
| `ble_only`（无 BLE 基线） | 142,088 | 137,648 |
| `wifi_up` | 102,752 | 102,140 |
| `now_up` | 102,572 | 102,140 |
| `traffic`（60 秒后） | 99,156 | 98,856 |

```text
I (66446) coex_probe: sample stage=traffic free_heap=99156 min_free_heap=98856 ble=0 tx_ok=301 tx_fail=0 rx=0
I (66447) coex_probe: verdict=fits wifi_delta=39336 now_delta=180 total_delta=42932
```

- Wi-Fi 协议栈占 **39,336 字节**堆。
- ESP-NOW 本身只占 **180 字节**。房间协议基本是免费的。
- Wi-Fi + ESP-NOW 合计 **42,932 字节**。
- 60 秒、每 200 ms 一包的持续发包中，**301 包全部发出、零失败**，空闲堆波动不到 4 KB。

这次驱动拿到了全部 10 个 RX 缓冲：

```text
I (3384) wifi:Init static rx buffer num: 10
I (3386) wifi_init: WiFi IRAM OP enabled
```

用工具的 `--no-central` 模式重跑同一个构建
（`tools/coex_probe_host.py --port COM3 --no-central --hold 110`），
四个堆数字、判定结论、301/0 发包计数全部逐字复现。
上面的数字最初是手工从牌机串口日志里读出来的，工具驱动的那一次是通往同一组数字的第二条独立路径。

### 7.4 预算，一表看完

| | C：出货固件 | A：+Wi-Fi，BLE 在跑 | B：+Wi-Fi，BLE 关掉 |
| --- | --- | --- | --- |
| DRAM 堆区 | 145,488 | 106,544 | 132,448 |
| NimBLE 静态占用 | 含在内 | 25,904 | 未链接 |
| Wi-Fi 驱动静态占用 | 未链接 | 38,944 | 38,944 |
| 基线时的空闲堆 | 约 76,000 | 37,172 | 142,088 |
| `esp_wifi_init()` | 不适用 | **ESP_ERR_NO_MEM** | **OK** |
| Wi-Fi 运行期开销 | 不适用 | 不适用 | 39,336 |
| ESP-NOW 开销 | 不适用 | 不适用 | 180 |
| 60 秒发包后的空闲堆 | 不适用 | 19,924（初始化失败后） | 99,156 |
| ESP-NOW 投递 | 不适用 | 根本没起来 | **301 发 0 败** |
| 镜像体积 | 3,881,344 | 4,321,312 | 4,100,928 |

决定结论的是两项**静态**开销，而且都比看上去大。ESP32-C3 的 Wi-Fi 驱动在**一个包都还没发**之前
就先吃掉 **38,944 字节 DRAM**，NimBLE 再吃掉 **25,904 字节**。牌机 145,488 字节的堆区里，
两个协议栈还没开始干活就已经少了 64,848 字节。

NimBLE 剩下的开销在运行期：控制器缓冲、host 任务栈、连接本身。与同一个构建里「不启动 NimBLE」相比，
**NimBLE 在牌机上的总堆代价约 105 KB**——静态约 25 KB，运行期约 79 KB。

BLE 在跑时，牌机只剩 **37,172 字节**；而 Wi-Fi 协议栈自己要 **39,336 字节**，
再加上承载第一个包之前就要的 16,000 字节 RX 缓冲。装不下，而且差距不是四舍五入级别。

### 7.5 对卡牌玩法决定的含义

**牌机没法同时承载 ESP-NOW 和 NimBLE。** 不是「互相干扰」，也不是「不稳」：
Wi-Fi 驱动分不到接收缓冲，所以它根本没启动。
`three-layer-role-contract.md` §2.3 里那条「互斥」现在有了实测支撑，不再是假设。

于是只剩决定里已经点名的两个选项，而实测对两者都有话可说：

- **牌局期间关闭 BLE。** 行，而且余量充足。Wi-Fi + ESP-NOW 花 42,932 字节，
  牌机还剩 99,156 字节空闲，一分钟持续发包 ESP-NOW 零丢包。镜像**反而更小**：
  4,100,928 字节 vs 出货的 3,881,344——因为 NimBLE 的 host 代码不再被引用，
  链接器直接丢掉 220,384 字节。代价是牌机在这段时间里不广播、伴侣链路不可用，
  也就是说 `result_show` 和入场卡下发在这段时间到不了牌机。
- **由 M5 承担 BLE + ESP-NOW 两端。** 这是能让伴侣链路在牌局期间保持在线的选项，
  实测没有任何数据反对它。而且如果牌机需要在房间里同时给伴侣显示东西，这是唯一可行的一条。

**还有第三个选项，值得点出来。** 牌机不必为整个产品一次性二选一。
实测说明牌机任选一种射频都扛得住，只是两种不能并存。
如果牌机只在房间阶段需要 ESP-NOW，那就在不同阶段切一次固件模式，而不是在产品层面二选一。

**这份实测没有回答的：** 如果内存够，Wi-Fi 与 NimBLE 会不会互相干扰。
这里没走到那一步，因为 Wi-Fi 驱动压根没起来。对出货固件来说这个问题没有意义；
但对任何将来要在别处挤出这块内存的构建，它仍然是开放的。

### 7.6 复现方式

```bash
# 构建 A：出货状态，只多编入探针。
idf.py -B build-coex-exp -D "SDKCONFIG=$PWD/build-coex-exp/sdkconfig" \
      -D PASSPORT_COEX_PROBE=ON build
python -m esptool --chip esp32c3 --port COM3 write_flash 0x10000 \
      build-coex-exp/FoloToy-AI-Passport.bin
python tools/coex_probe_host.py --port COM3 --hold 150

# 构建 B：关闭 BLE。
idf.py -B build-coex-exp -D "SDKCONFIG=$PWD/build-coex-exp/sdkconfig" \
      -D PASSPORT_COEX_PROBE=ON -D PASSPORT_NO_BLE=ON build
python -m esptool --chip esp32c3 --port COM3 write_flash 0x10000 \
      build-coex-exp/FoloToy-AI-Passport.bin
python tools/coex_probe_host.py --port COM3 --no-central --hold 110
```

构建 B 不广播，没有 central 可连。`--no-central` 就是为它准备的：工具复位牌机，
在串口日志上等探针自己的起始行，然后一直守到探针报出结果为止。
不加这个开关，工具会守在一块永远扫不到的牌机上，测量看起来就像「牌机丢失」。
探针的阈值与判定逻辑在 `components/coex_probe/src/coex_probe_logic.c`，
主机侧解析在 `tools/coex_probe_host.py`，两边都不复制对方的常量。

---

## 8. 本记录没有回答的问题

- **多连接支持。** 还没有测过「句柄数组化、每连接一套会话」的构建。单句柄结构说明这是**固件改动而非配置改动**，且完全未经验证。
- **Wi-Fi 与 NimBLE 互相干扰。** 第 7 节量的是内存预算，而结论在问题被问到之前就定了：Wi-Fi 驱动分不到接收缓冲，压根没启动。**如果**内存够，两者会不会互相干扰仍未实测；对任何将来要在别处挤出这块内存的构建，这个问题会继续开放。
- **板间流量。** 本记录只覆盖牌机的伴侣链路。板间路径是另一种传输，仍需自己的真机运行。

---

## 9. 复现方式

```bash
# 构建、烧录后：
python tools/ble_link_probe.py --mode keepalive --hold 70
python tools/ble_link_probe.py --mode keepalive --hold 70 --silent
python tools/ble_link_probe.py --mode handover --rounds 6
python tools/ble_link_probe.py --mode contention --hold 60
```

探针需要 `bleak`，读取牌机自身日志还需要 `pyserial`。让结果成立的关键常量在 `components/device_link/include/device_link_session.h` 与 `main/passport_link.c` 里；探针不复制它们，只是观测它们。
