<p align="right">
  <a href="ble-link-measurement.md">English</a> · <strong>简体中文</strong>
</p>

# 牌机 BLE 链路实测记录

> **状态：** 真机实测 · 2026-12-27
> **设备：** AI Passport（ESP32-C3 rev 1.1，8 MB Flash），序列号 `20:25:65:03:48:84`
> **固件：** 本仓库 `3d84908`，ESP-IDF 5.5.3
> **探针：** [`tools/ble_link_probe.py`](../../../tools/ble_link_probe.py)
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

## 7. 本记录没有回答的问题

- **多连接支持。** 还没有测过「句柄数组化、每连接一套会话」的构建。单句柄结构说明这是**固件改动而非配置改动**，且完全未经验证。
- **C3 上 ESP-NOW 与 NimBLE 的共存。** 卡牌玩法的决定是：多张牌进入 ESP-NOW 房间，同时牌机保留 BLE 伴侣链路。这份预算**尚未在本机实测**，而 C3 没有 PSRAM 来吸收试错的代价。
- **板间流量。** 本记录只覆盖牌机的伴侣链路。板间路径是另一种传输，仍需自己的真机运行。

---

## 8. 复现方式

```bash
# 构建、烧录后：
python tools/ble_link_probe.py --mode keepalive --hold 70
python tools/ble_link_probe.py --mode keepalive --hold 70 --silent
python tools/ble_link_probe.py --mode handover --rounds 6
python tools/ble_link_probe.py --mode contention --hold 60
```

探针需要 `bleak`，读取牌机自身日志还需要 `pyserial`。让结果成立的关键常量在 `components/device_link/include/device_link_session.h` 与 `main/passport_link.c` 里；探针不复制它们，只是观测它们。
