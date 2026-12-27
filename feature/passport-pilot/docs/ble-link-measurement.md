<p align="right">
  <a href="ble-link-measurement.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Badge BLE Link Measurement — real-device record

> **Status:** measured on hardware · 2026-12-27
> **Device:** AI Passport (ESP32-C3 rev 1.1, 8 MB flash), serial `20:25:65:03:48:84`
> **Firmware:** this repository, `3d84908`, ESP-IDF 5.5.3
> **Probe:** [`tools/ble_link_probe.py`](../../../tools/ble_link_probe.py)
> **Related:** [three-layer-role-contract.md](three-layer-role-contract.md) section 9

This record exists because the question "can the badge hold two BLE
connections at once" cannot be answered by reading the code. The Kconfig
limit, the code structure, and the observed behaviour are three different
things, and only the third one is authoritative. Everything below was
observed on the device; the code references are given so a reader can
check why each measurement behaved the way it did.

---

## 1. What was measured

| Question | How |
| --- | --- |
| Does the handshake work at all? | `tools/ble_hello_oracle.py` against the flashed build |
| Does a second central get in while the first is connected? | `ble_link_probe.py --mode contention` |
| Does release-then-acquire work? | `ble_link_probe.py --mode handover` |
| Does the badge drop a link whose peer stops answering pings? | `ble_link_probe.py --mode keepalive`, with and without `--silent` |
| Is the badge still discoverable while a central is connected? | Repeated scans during a held connection |

---

## 2. The handshake works

The flashed build advertises as `Passport-DEFC` with the device-link v1
service, and a full `hello` → `hello_ack` exchange completes:

```text
PASS: hello_ack short_id=defc
```

The `hello_ack` carries `fw=passport-pilot/3d84908`, `screen=240x320`, and
`keys=3`. The link protocol itself is not in question.

---

## 3. The badge stops advertising while a central is connected

This is the single most important result, and it explains the rest.

`main/passport_link.c` sets `s_advertising = false` in the
`BLE_GAP_EVENT_CONNECT` branch and only calls `advertise()` again on
disconnect:

```c
case BLE_GAP_EVENT_CONNECT:
    if (event->connect.status == 0) {
        s_conn_handle = event->connect.conn_handle;
        s_advertising = false;              /* stop advertising */
        ...
case BLE_GAP_EVENT_DISCONNECT:
    ...
    advertise();                            /* resume advertising */
```

Measured: with one central connected, twenty consecutive scans over 83
seconds found the badge **zero** times. The badge became discoverable again
only after the central disconnected.

The consequence is decisive. A second central does not fail to connect
because a slot is full — **it never learns the badge exists.** In the
contention run it failed with `BleakDeviceNotFoundError`, which is a
discovery failure, not a connection failure.

This also explains why `MAX_CONNECTIONS` appears to make no difference.
Raising it from 1 to 2 changed nothing observable, because the limit was
never the thing being hit.

---

## 4. The disconnect at 40 seconds is a keepalive timeout

An early run appeared to show the badge kicking the first central when the
second one arrived. A controlled comparison shows that reading was wrong.

The badge sends `ping` every 10 s and drops the link after three
consecutive unanswered pings (`DL_PING_INTERVAL_MS = 10000`,
`DL_PING_MISS_LIMIT = 3` in `components/device_link/include/device_link_session.h`).
A central that does not answer therefore loses the link at roughly 40 s.

| Run | Keepalive answered | Result |
| --- | --- | --- |
| `--mode keepalive --hold 70` | yes | Link held the full 70 s, no disconnect |
| `--mode keepalive --hold 70 --silent` | no | `session requested disconnect` at 40.1 s after connect |
| `--mode contention --hold 60` | yes | First central survived; second could not find the badge |
| `--mode contention --hold 60 --silent` | no | Disconnect at the same 40 s mark, then the badge advertised again |

The control run is what separates the two explanations: with pongs answered
the disconnect never happens, so the 40 s event is the keepalive expiring,
not a second connection displacing the first.

The badge log for the failing run reads:

```text
W (42781) passport_link: session requested disconnect
I (42781) NimBLE: GAP procedure initiated: terminate connection; conn_handle=1 hci_reason=19
I (42836) passport_link: disconnected reason=534
```

`disconnected reason=534` decodes as `BLE_HS_ERR_HCI_BASE (0x200) + 0x16`.
HCI reason `0x16` is "connection terminated by local host", so the badge
ended the link itself. Reason `531` is `0x200 + 0x13`, "remote user
terminated connection", which is what a normal central-initiated close
looks like.

A probe that does not answer pings is therefore not a realistic companion.
The `ImartOS` reference implementation answers them every 10 s
(`DeviceLinkSession.ets`), so this failure mode belongs to the probe, not
to the product. `tools/ble_link_probe.py` answers pings by default and
keeps `--silent` only for reproducing this case on purpose.

---

## 5. Release-then-acquire works

With the badge advertising again after each disconnect, a sequential
handover completes reliably. Over six rounds of connect, release, connect:

```text
handover handshakes: 12/12 succeeded
```

Each handshake took 3.8–5.9 s, dominated by the reconnect and the
`hello`/`hello_ack` round trip. A later run of the same mode on a longer
schedule also completed, with the one failure being a `BleakError` on the
host's scan rather than anything the badge did.

---

## 6. What this means for the design

**The badge is a one-connection-at-a-time endpoint by construction, not by
Kconfig.** Two separate mechanisms enforce it, and both are in the
firmware:

1. **Advertising stops while connected.** A second central cannot discover
   the badge. This alone prevents concurrent connections regardless of
   `CONFIG_BT_NIMBLE_MAX_CONNECTIONS`.
2. **The link layer keeps one handle and one session.** `main/passport_link.c`
   holds a single global `s_conn_handle`, and `main/passport_link.c` and
   `components/device_link/` share one `dl_session_t` and one framer. A
   second connection would overwrite the handle and reset the session state
   out from under the first.

Raising `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` from 1 to 2 therefore buys
nothing. The C3 could carry more: the NimBLE host limit for this target is
a range of 1 to 9 with a default of 3, and the controller allows 6 BLE
activities. But the limit was never the binding constraint.

**The platform layer must guarantee the handover.** The board disconnects,
the badge resumes advertising, and the companion connects. The measured
12/12 success says this ordering works with the current firmware. What
would not work is two parties assuming they can each hold the badge at the
same time.

**The keepalive is part of the contract.** The badge drops a link whose
peer goes silent for 30 s, three unanswered 10 s pings. Any companion
implementation has to answer pings, and the reference companion does.

---

## 7. What this does not settle

- **Multi-connection support.** Nobody has measured a build with a
  handle-per-connection session array. The single-handle structure makes it
  a firmware change, not a configuration change, and it is untested.
- **ESP-NOW and NimBLE coexistence on the C3.** The card-play decision puts
  multiple badges on an ESP-NOW room while the badge keeps its BLE
  companion link. That budget has not been measured on this device, and the
  C3 has no PSRAM to absorb the mistake.
- **Board-to-board traffic.** These measurements cover the badge's
  companion link only. The two-board path is a different transport and
  still needs its own hardware run.

---

## 8. Reproducing

```bash
# build, flash, then:
python tools/ble_link_probe.py --mode keepalive --hold 70
python tools/ble_link_probe.py --mode keepalive --hold 70 --silent
python tools/ble_link_probe.py --mode handover --rounds 6
python tools/ble_link_probe.py --mode contention --hold 60
```

The probe needs `bleak`, and `pyserial` for the badge's own log. The
firmware-side constants that make the result meaningful live in
`components/device_link/include/device_link_session.h` and
`main/passport_link.c`; the probe does not duplicate them, it observes them.
