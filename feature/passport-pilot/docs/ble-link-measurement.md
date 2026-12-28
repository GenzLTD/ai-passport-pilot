<p align="right">
  <a href="ble-link-measurement.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Badge BLE Link Measurement — real-device record

> **Status:** measured on hardware · 2026-12-27
> **Device:** AI Passport (ESP32-C3 rev 1.1, 8 MB flash), serial `20:25:65:03:48:84`
> **Firmware:** this repository, `3d84908`, ESP-IDF 5.5.3
> **Probes:** [`tools/ble_link_probe.py`](../../../tools/ble_link_probe.py) (sections 2-6),
> [`tools/coex_probe_host.py`](../../../tools/coex_probe_host.py) (section 7)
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

## 7. ESP-NOW and NimBLE on the C3: measured

The card-play decision in issue #23 asks for this number before any
multi-badge room work starts:

> ESP32-C3 has no PSRAM, so measure the ESP-NOW (Wi-Fi) and NimBLE memory and
> coexistence budget before implementing. If it turns out to be necessary,
> close BLE during the card game, or let the M5 carry both the BLE and the
> ESP-NOW ends.

This is that measurement. It was taken on the same badge, with the same
firmware, by a probe that samples the heap in four stages inside one boot.

### 7.1 Method

`components/coex_probe` drives the measurement. It waits for a BLE connection
and then advances through four stages, sampling the free heap at each one:

| Stage | What is up |
| --- | --- |
| `ble_only` | NimBLE is running with a central connected; Wi-Fi not initialised |
| `wifi_up` | the Wi-Fi stack is up; ESP-NOW not yet initialised |
| `now_up` | ESP-NOW is initialised and a broadcast peer is registered |
| `traffic` | ESP-NOW sends every 200 ms for 60 s |

The baseline and the experiment share the same BLE connection, so the delta
reflects Wi-Fi and ESP-NOW alone and not the cost of holding a link. The
host-side half is `tools/coex_probe_host.py`: it plays the central, answers
the badge's keepalive pings, and reads the samples out of the badge's own
serial log.

Two builds were measured, both from this tree with
`-DPASSPORT_COEX_PROBE=ON`:

| Build | Extra flag | What it models |
| --- | --- | --- |
| A | none | the badge as it ships, with a NimBLE link up |
| B | `-DPASSPORT_NO_BLE=ON` | the "close BLE during the card game" option: NimBLE is never started |

Build B is not a different product. It is the same firmware with one
`#ifdef` in `main/passport_link.c` that returns before `nimble_port_init()`,
so the link layer never starts. It exists to measure the second option in
the decision, not to ship.

**The probe does not reach the shipping firmware.** The component is always
in the dependency list, because ESP-IDF extracts each component's `REQUIRES`
in a separate `cmake -P` process that cannot see the `-D` cache variables,
but the platform code sits behind `#ifdef PASSPORT_COEX_PROBE`, so nothing
references ESP-NOW or the Wi-Fi stack when the switch is off. The shipping
image confirms it: `esp_now_init`, `esp_wifi_init`, `tcp_init` and
`esp_netif_init` appear zero times in its linker map, `libcoex_probe.a`
contributes no section at all, the linked symbol set is identical to the
build from before the probe component existed (6,582 symbols, none added and
none removed), and the image is 3,881,344 bytes either way. It is not
bit-identical, though: putting the component on the link line changes the
linker's section ordering, which shifts code addresses. What is guaranteed is
the thing that matters — no Wi-Fi or ESP-NOW code is in the shipped image.

### 7.2 Build A: the Wi-Fi stack does not start

The baseline sample is taken with the link up, before anything Wi-Fi has run:

```text
I (6062) coex_probe: sample stage=ble_only free_heap=37172 min_free_heap=32396 ble=1
W (6073) coex_probe: esp_wifi_init failed: ESP_ERR_NO_MEM
W (6074) coex_probe: minimal Wi-Fi path failed (ESP_ERR_NO_MEM); retrying with netif/event loop
W (6079) coex_probe: esp_wifi_init failed: ESP_ERR_NO_MEM
E (6080) coex_probe: probe failed stage=wifi_up reason=ESP_ERR_NO_MEM free_heap=19924 min_free_heap=3632
```

The Wi-Fi driver itself says why, and it is not a coexistence problem:

```text
I (48471) wifi:Init static rx buffer num: 10
I (48471) wifi:Init static rx buffer size: 1600
W (48471) wifi:malloc buffer fail
E (48472) wifi:Expected to init 10 rx buffer, actual is 5
W (48479) wifi:wifi_nvs_load: no mem
```

The driver asks for ten 1,600-byte static RX buffers, cannot get them, and
gives up. `ESP_ERR_NO_MEM` here means **the Wi-Fi stack never started**, so
ESP-NOW never came up and the question of the two radio protocols interfering
was never reached.

Nothing crashed. The badge kept its BLE link for the full 150 s of the run,
and the only sign of trouble was the heap: the failed attempt consumed
17 KB and drove the minimum free heap down to **3,632 bytes**.

### 7.3 Build B: with BLE closed, everything fits

The same probe, with NimBLE never started:

| Stage | Free heap | Min free heap |
| --- | --- | --- |
| `ble_only` (BLE-free baseline) | 142,088 | 137,648 |
| `wifi_up` | 102,752 | 102,140 |
| `now_up` | 102,572 | 102,140 |
| `traffic` (after 60 s) | 99,156 | 98,856 |

```text
I (66446) coex_probe: sample stage=traffic free_heap=99156 min_free_heap=98856 ble=0 tx_ok=301 tx_fail=0 rx=0
I (66447) coex_probe: verdict=fits wifi_delta=39336 now_delta=180 total_delta=42932
```

- The Wi-Fi stack costs **39,336 bytes** of heap.
- ESP-NOW itself costs **180 bytes**. The room protocol is essentially free.
- The whole Wi-Fi plus ESP-NOW combination costs **42,932 bytes**.
- Over 60 s of traffic at one packet every 200 ms, **301 packets went out and
  none failed**, and the free heap moved by less than 4 KB.

The driver got all ten of its RX buffers this time:

```text
I (3384) wifi:Init static rx buffer num: 10
I (3386) wifi_init: WiFi IRAM OP enabled
```

Re-running the same build through the tool's `--no-central` mode
(`tools/coex_probe_host.py --port COM3 --no-central --hold 110`) reproduced
all four heap figures, the verdict, and the 301/0 packet count exactly. The
numbers above were first read by hand out of the badge's serial log; the
tool-driven run is a second, independent path to the same figures.

### 7.4 The budget, in one table

| | C: shipping firmware | A: + Wi-Fi, BLE up | B: + Wi-Fi, BLE off |
| --- | --- | --- | --- |
| DRAM heap arena | 145,488 | 106,544 | 132,448 |
| NimBLE static footprint | included | 25,904 | not linked |
| Wi-Fi driver static footprint | not linked | 38,944 | 38,944 |
| Free heap at the baseline | ~76,000 | 37,172 | 142,088 |
| `esp_wifi_init()` | n/a | **ESP_ERR_NO_MEM** | **OK** |
| Wi-Fi dynamic cost | n/a | n/a | 39,336 |
| ESP-NOW cost | n/a | n/a | 180 |
| Free heap after 60 s of traffic | n/a | 19,924 (failed init) | 99,156 |
| ESP-NOW delivery | n/a | never started | **301 sent, 0 failed** |
| Image size | 3,881,344 | 4,321,312 | 4,100,928 |

The two costs that decide the question are the static ones, and they are
larger than they look. The ESP32-C3 Wi-Fi driver takes **38,944 bytes of
DRAM before it runs a single packet**, and NimBLE takes another **25,904**.
That is 64,848 bytes of the badge's 145,488-byte arena gone before either
stack does any work.

NimBLE's remaining cost is at run time: the controller buffers, the host task
stacks, and the connection itself. Measured against the same build without
it, **NimBLE costs the badge about 105 KB of heap in total** — roughly 25 KB
static and about 79 KB at run time.

With BLE up, the badge is left with **37,172 bytes**, and the Wi-Fi stack
needs about **39,336 bytes** for itself plus its 16,000 bytes of RX buffers
before it can carry a packet. It does not fit, and the margin is not a
rounding error.

### 7.5 What this means for the card-play decision

**The badge cannot host ESP-NOW and NimBLE at the same time.** Not "they
interfere" and not "it is unstable": the Wi-Fi driver cannot allocate its
receive buffers, so it never starts. The mutual exclusion in
`three-layer-role-contract.md` section 2.3 is now measured rather than
assumed.

That leaves the two options the decision already named, and the measurement
now says something about each:

- **Close BLE during the card game.** This works, with room to spare. Wi-Fi
  plus ESP-NOW costs 42,932 bytes, the badge keeps 99,156 bytes free, and
  ESP-NOW delivered every packet over a minute of traffic. The image also
  gets smaller, not bigger: 4,100,928 bytes against the shipping 3,881,344,
  because NimBLE's host code is no longer referenced and the linker drops
  220,384 bytes of it. The price is that the badge is not discoverable and
  the companion link is unavailable for the length of the game, which means
  `result_show` and the entry-card push cannot reach the badge then.
- **Let the M5 carry both the BLE and the ESP-NOW ends.** This is the option
  that keeps the companion link alive during the game, and nothing measured
  here argues against it. It is also the only option that works if the badge
  has to keep showing things to a companion while it is in a room.

**A third option exists and is worth naming.** The badge does not have to
choose once for the whole product. The measurement shows the badge can carry
either radio, and that neither fits alongside the other. If the badge only
needs ESP-NOW during the room phase, running NimBLE in the other phases
costs one firmware mode switch, not two.

**What this does not settle:** whether the Wi-Fi stack and NimBLE would
interfere *if* the memory were available. That question was never reached
here, because the Wi-Fi driver could not start. On this badge the answer is
moot for the shipping firmware, but it stays open for any future build that
finds the memory.

### 7.6 Reproducing

```bash
# Build A: the badge as it ships, with the probe compiled in.
idf.py -B build-coex-exp -D "SDKCONFIG=$PWD/build-coex-exp/sdkconfig" \
      -D PASSPORT_COEX_PROBE=ON build
python -m esptool --chip esp32c3 --port COM3 write_flash 0x10000 \
      build-coex-exp/FoloToy-AI-Passport.bin
python tools/coex_probe_host.py --port COM3 --hold 150

# Build B: BLE closed.
idf.py -B build-coex-exp -D "SDKCONFIG=$PWD/build-coex-exp/sdkconfig" \
      -D PASSPORT_COEX_PROBE=ON -D PASSPORT_NO_BLE=ON build
python -m esptool --chip esp32c3 --port COM3 write_flash 0x10000 \
      build-coex-exp/FoloToy-AI-Passport.bin
python tools/coex_probe_host.py --port COM3 --no-central --hold 110
```

Build B never advertises, so there is no central for
`coex_probe_host.py` to connect to. `--no-central` is the mode for it: the
tool resets the badge, waits on the serial log for the probe's own start
line, and watches until the probe reports a result. Without that flag the
tool would sit on a badge that can never be found and the measurement would
look like a missing badge.

The probe's thresholds and the verdict logic live in
`components/coex_probe/src/coex_probe_logic.c`, and the host-side parsing
lives in `tools/coex_probe_host.py`. Neither duplicates the other's
constants.

---

## 8. What this does not settle

- **Multi-connection support.** Nobody has measured a build with a
  handle-per-connection session array. The single-handle structure makes it
  a firmware change, not a configuration change, and it is untested.
- **Wi-Fi and NimBLE interfering with each other.** Section 7 measured the
  memory budget, and the answer was decided before the question was reached:
  the Wi-Fi driver could not allocate its receive buffers, so it never
  started. Whether the two radios would interfere *if* the memory existed is
  still unmeasured, and would stay that way for any build that has to find
  the memory somewhere else.
- **Board-to-board traffic.** These measurements cover the badge's
  companion link only. The two-board path is a different transport and
  still needs its own hardware run.

---

## 9. Reproducing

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
