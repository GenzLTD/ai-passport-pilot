<p align="right">
  <a href="three-layer-role-contract.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Three-Layer Role Contract — wearable, gateway, companion v0.2.3

> **Status:** Draft · for member review
> **Branch:** `feat/board-link`
> **Review:** issue #12 — the role semantics below were taken there before this document was written
> **Related:** `device-access-spec.md` defines the access path this contract sits on. `device-link-v1` is the shared wire contract; its normative text lives in the `ImartOS` repository (`docs/device-link-v1.md`). This repository carries the device side in `components/device_link`, the board link in `components/board_link`, and the shared test vectors in `tests/vectors/device-link-v1.vectors.json`. `ble-link-measurement.md` records the hardware measurements behind section 9.

## 1. Why this document exists

`device-link-v1` is symmetric. Every peer can send `hello`, every peer can
send `result_show`, and the protocol does not say what a peer is *for*. Two
boards running the same firmware therefore looked interchangeable, and the
three tiers were a star of two equal peripherals under one central phone
rather than a layered division of labour.

That is fine for a link. It is not fine for a product. This document assigns
the three tiers and, more importantly, states what each tier is **allowed to
send** on each link. Without that, a tier drifts: the badge starts talking to
the cloud, or the gateway starts forwarding identity fields it should drop.

Two rules hold everywhere below:

1. **The authority stays at 106.** No tier owns the circle scene, the poetry
   library or the account. A tier renders a view of that authority; it never
   becomes one.
2. **The badge is a terminal.** It presents a lookup key and renders what it
   is given. It never becomes a network client toward the cloud.

A third rule follows from the two, and section 2.1 states it in full:

3. **The board carries the AI.** A result the badge shows was shaped by the
   board, not decided by the badge. The badge is a renderer; the board is
   where the work that the badge cannot do happens.

## 2. The three tiers

| Tier | Device | Job | Must never hold |
|------|--------|-----|-----------------|
| Wearable terminal | AI Passport (ESP32-C3, no PSRAM) | Presence, identity credential, local content, rendering | A login token, a resume, a phone number, a cloud session |
| High-resource board | M5StickS3, later CoreS3-Lite (ESP32-S3, PSRAM) | Local hub, aggregation, cache, cloud access, the AI carrier tier, richer UI | The badge's identity fields forwarded verbatim |
| Harmony companion | HarmonyOS phone (ImartOS) | Business orchestration and full-scene display | The badge's device credentials |

The gateway is the only tier that opens an outbound connection to 106. The
wearable keeps `PASSPORT_ENTRY_URL` and nothing else. The companion holds the
user's account session.

### 2.1 The AI capability ladder

The badge is an ESP32-C3 with 8 MB of Flash and no PSRAM. It cannot host a
model that talks. Whatever "AI" means on the badge is therefore not a model:
it is a fixed set of templates, an offline set and a rule engine. That is
useful, but it is a **degraded persona**, and the contract has to say so — or
the badge ends up pretending to be generative, the way a static offline build
pretended to be dynamic.

The AI capability is a ladder, and each tier answers a different question.

| Tier | What it is | What it decides | Visible marker |
|-------|-----------|------------------|----------------|
| 106 cloud AI | The real model, behind the authoritative services | Facts: identity, trust, MBTI, match, the scene, the verse for this theme | none; this is the normal path |
| Board local model | A small on-device model on the M5, loaded only when 106 is unreachable | Shape and style: which three lines, how to compress the context, how to phrase the fallback | the board log names the tier that served the request |
| Badge offline persona | Templates plus the offline set plus rules | Nothing factual; only a fixed fallback | `offline` on screen |

Two rules keep the ladder safe.

**The authority does not move down the ladder.** A tier may reformat,
compress, cache or style a result. A tier may not decide a fact. Identity,
trust, MBTI, the match and the scene stay at 106. A local model on the board
may produce text that 106 did not produce only when that text is labelled as
fallback. A board that "decides on its own" is not a degraded cloud; it is a
hallucinating one.

**The badge never calls the model.** The badge has no model and no network
client. Its AI is a lookup into a template set. That is the real difference
between the tiers: not the link, but what each tier is allowed to do with
what arrives.

### 2.2 Making the board's participation measurable

"The board participates" is not a reviewable statement. It has to be
observable, otherwise the three tiers collapse back into a phone with two
peripherals.

At least one piece of semantic work that the badge cannot do must complete on
the board, and the board must record it. The candidates, in order of value:

1. **Context assembly.** The 106 answer is larger than the display shape.
   Choosing and compressing it into that shape is a semantic decision, and it
   is the one the badge is worst placed to make.
2. **Selection.** Which verse, which three lines, which status word, for
   this theme and this person.
3. **Fallback phrasing.** When 106 is unreachable, the board produces a
   degraded rendering that is clearly marked, instead of the badge replaying
   a static branch.

The board log must record, per request: the tier that served it, the input
length, the output length and whether the cache was hit. A board that merely
forwards a JSON body is not participating, and this contract has nothing to
enforce against it.

### 2.3 The badge's resource floor

Two rules, because the badge has neither RAM nor a second radio.

- The badge's Wi-Fi station mode and its NimBLE stack are to be treated as
  mutually exclusive at run time, not as two concurrent subsystems. This is
  measured, not assumed: with NimBLE running and a link up, the badge has
  37,172 bytes of free heap, and the ESP32-C3 Wi-Fi driver needs about
  39,336 bytes plus 16,000 bytes of receive buffers before it can carry a
  packet. `esp_wifi_init()` fails with `ESP_ERR_NO_MEM`, so the Wi-Fi stack
  never starts and the question of the two radios interfering is never
  reached. With BLE closed, Wi-Fi and ESP-NOW together cost 42,932 bytes and
  the badge keeps 99,156 bytes free. The measurements are in
  `ble-link-measurement.md` section 7.
- The badge parses only the display shape. A board that widens the shape to
  save itself some work has moved cost onto the device that cannot afford it.

## 3. Link inventory

| Link | Transport | Who speaks it | Carries |
|------|-----------|---------------|---------|
| L-A companion to wearable | BLE GATT | companion is the central | `hello`, `result_show`, `ping` |
| L-B board link | Wi-Fi station plus local UDP (preferred), or BLE GATT | board is the local hub | `discover`, `offer`, `hello`, `view`, `view_ack`, `ping` |
| L-C gateway to 106 | outbound HTTPS or MQTT | gateway only | scene requests, theme-indexed content |

L-A is the existing `device-link-v1` link. L-B is the board link this branch
adds; it reuses the same framing and the same JSON helpers, and it extends
the message set with the reliability fields described in section 6.

**What L-B fixes is the logical link, not the wire.** The contract fixes
who initiates, who answers, which messages travel and which fields the
reliability envelope carries. The transport is an implementation choice, and
`components/board_link` is transport-independent by design: the platform
layer only has to feed received bytes into the link and send the bytes the
link hands to its send callback. A candidate transport therefore has to
satisfy the same permission matrix and the same reliability envelope; it
does not have to be Wi-Fi.

Wi-Fi station plus local UDP is the preferred implementation, because it
gives the hub a broadcast address and lets one board serve several badges
without a separate connection per badge. BLE GATT is acceptable when the
badge cannot be given a network association, and the cost of that choice is
stated in section 9: a GATT peer is addressed by a peer key rather than a
network address, and the badge serves one connection at a time.

## 4. Permission matrix for `hello`

`hello` means "I am a peer, here is who I am". It is the one message that
every tier sends, so it is the one where the tiers must differ most.

| Link | Sender | May answer | Fields the sender may carry | Fields forbidden |
|------|--------|------------|-----------------------------|------------------|
| L-A | companion | wearable | client id, supported protocol versions, session nonce | the badge's identity fields, any resume content |
| L-A | wearable | — | — | it never initiates `hello` on L-A; the companion always does |
| L-B | wearable | gateway | peer key, firmware tag | the entry URL, screen geometry, identity fields, any credential |
| L-B | gateway | wearable | hub id, gateway firmware tag | the 106 session, the user's account, scene content |
| L-C | gateway | 106 | its own device credential, the peer key it was asked to look up | the badge's identity fields forwarded verbatim |

**The asymmetry that matters.** On L-A the companion initiates and the badge
answers. On L-B the roles invert: the badge initiates and the gateway
answers. Neither side may take the other side's role on the same link, and
neither side may answer a `hello` it did not receive. A tier that answers a
`hello` becomes, for that exchange, the responder — and the responder never
opens the next link.

The peer key is the one identifier that crosses L-B. It is a lookup key, not
a credential: it says *which* badge, not *who* the person is.

## 5. Permission matrix for `result_show`

`result_show` means "here is what to put on the screen". It is a display
payload, never a document.

| Link | Sender | Recipient | May carry | Must never carry |
|------|--------|-----------|-----------|------------------|
| L-A | companion | wearable | headline, up to three lines, status word, time to live | raw scene content, identity fields, anything past the display shape |
| L-B | gateway | wearable | headline, up to three lines, status word, time to live, view version | raw scene content, the 106 response body, identity fields |
| L-C | gateway | 106 | a scene request and the theme index it needs | the badge's identity fields forwarded verbatim |

The display shape is the same on both links, with the same limits: a
headline of at most 24 characters, at most three lines of at most 20
characters each, a status word of at most 16 characters, and a time to live
between 30 and 600 seconds. The wearable parses only this shape. It never
sees a 106 response body, which keeps its parsing surface small on a device
with 8 MB of Flash and no PSRAM.

**The badge never sends `result_show`.** It sends `result_ack`, and on L-B it
sends `view_ack`. If the badge ever originates a `result_show`, the layering
has been broken.

## 6. The board link message set

L-B extends `device-link-v1` with a reliability envelope rather than a new
protocol. Every frame keeps the `device-link-v1` envelope — version, type,
message id and a data object — and adds three fields inside the data object.

| Field | Meaning | Rule |
|-------|---------|------|
| `seq` | Per-direction monotonic counter | A logical message owns one counter value. A retransmission reuses it, so a duplicate is recognisable. The receiver drops a counter that is not newer than the one it already applied. |
| `epoch` | The sender's session | It must increase across reboots, so the platform layer persists it. A larger epoch means the peer restarted, and the counter and view-version baselines reset. A smaller epoch means a late frame from an old session, and it is dropped. |
| `ver` | View version | Strictly increasing inside one epoch. A view whose version is not newer than the applied one is ignored. |

| Message | Direction | Purpose |
|---------|-----------|---------|
| `discover` | wearable to gateway | Looking for a gateway. Carries the peer key. |
| `offer` | gateway to wearable | A gateway is here. Carries the hub id. |
| `hello` | wearable to gateway | Bind request. Carries the peer key. |
| `hello_ack` | gateway to wearable | Bind accepted. Carries the hub id. |
| `view` | gateway to wearable | The display payload plus the view version. |
| `view_ack` | wearable to gateway | The view version was applied. |
| `ping` / `pong` | both ways | Keepalive. |

**The view is resent until it is acknowledged.** The gateway keeps the exact
bytes of the pending view and resends them unchanged, so the receiver sees
the same counter and treats the retransmission as a duplicate. The wearable
answers a duplicate view with an acknowledgement anyway, because otherwise a
lost acknowledgement would deadlock the pair. After the retry budget is
spent the gateway marks the peer degraded instead of retrying forever.

**The gateway republishes on bind.** When a badge binds or rebinds, the
gateway sends the current view again with the same version and a fresh
counter. A badge that rebooted, or that reconnected after an outage, must
not come back to an empty screen.

The implementation is `components/board_link`. It is plain C with no
ESP-IDF dependency, so the same file can be compiled for the badge and for
the board. The host simulation in `tests/test_board_link_sim.c` runs the
tier acceptance criterion: 10 percent loss and 1 percent duplication, with
the two ends agreeing on the view at the end.

## 7. What must never cross a boundary

These apply to every link and to every tier.

- No login token, no resume, no school, no major, no gender, no grade, no
  portrait. The display payload is a summary only.
- The device private key never leaves the device that generated it.
- The badge never opens an outbound connection to 106.
- The gateway never forwards the badge's identity fields verbatim. It may
  look a badge up by its peer key; it may not relay a person's details.
- The badge stores a received view only until its time to live expires.
- A local model may shape a result; it may not decide a fact. Identity,
  trust, MBTI, the match and the scene stay at 106.
- The badge's offline persona is labelled offline everywhere it appears, and
  is never presented as a live echo.

The board link enforces the display shape in code: the gateway builds the
frame from a bounded structure, and the wearable's parser copies only the
five permitted fields. A field that is not on the list cannot be displayed
because it is never copied.

## 8. Degradation markers

Every tier that shows content it did not generate must say so.

| Situation | Marker |
|-----------|--------|
| The board link is not bound, or the view expired | the view is not live; the badge shows the offline marker |
| 106 is unreachable from the gateway | the gateway shows the degraded marker |
| 106 is unreachable and the board serves from its local model | the result is labelled local; the badge shows the degraded marker |
| The badge has no network at all | the badge plays its offline content and marks it offline |

A view counts as live only when the link is bound and the time to live has
not expired. When either fails, the content may still be shown, but it must
carry the degraded marker; it may never be presented as the current dynamic
result. This is the rule from the six-domain scene: a static fallback may
never impersonate a live echo from 106.

## 9. Open items

- **The transport is not in this branch.** The board link here is the
  transport-independent link layer plus the host simulation. The Wi-Fi
  station mode and the UDP socket belong to the platform layer, and the
  two-board hardware run comes next.
- **The board transport is still to be chosen.** Wi-Fi station plus local
  UDP is the preferred implementation, but it is not the only acceptable one.
  Three networking questions have to be answered before the transport is
  fixed: who is the AP when the venue has no reliable router, how the PSK
  reaches the badge, and how many badges the hub really serves.
- **If the board transport ends up being BLE GATT, one consequence follows.**
  The link layer always unicasts to a peer address, so a GATT peer is
  addressed by a peer key rather than a network address. That is a
  protocol-layer detail and should be settled before the transport is
  written, not after. It is not a RAM problem: the measured firmware keeps
  20.9 KB of static data in 313.8 KB of DRAM and still has a 142.6 KB heap
  arena, so the badge is not short of memory for this. The real cost of
  BLE GATT here is the one-connection constraint measured above.
- **The badge holds one BLE connection, and the code holds one handle.**
  Measured on hardware, the badge is a one-connection-at-a-time endpoint by
  construction, not by configuration. It stops advertising while a central is
  connected, so a second central never discovers it; the link layer also
  keeps a single global connection handle and a single session, so a second
  connection would overwrite the first. Raising
  `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` from 1 to 2 changed nothing observable
  — the limit was never the binding constraint. This is not a contention
  problem between two long-lived roles: the badge only handles identity and
  short exchanges, so it releases the connection as soon as the exchange
  finishes. What the platform layer has to guarantee is the handover — the
  board disconnects before the companion connects — not a second slot. That
  order is measured to work: six rounds of release-then-acquire completed
  12 out of 12. The measurements are in `ble-link-measurement.md`.
- **The badge cannot carry ESP-NOW and NimBLE at the same time.** Measured on
  hardware, the two radio stacks do not fit together on the C3, and the
  binding constraint is memory rather than interference. NimBLE takes about
  105 KB of the badge's heap (roughly 25 KB static, the rest at run time);
  the ESP32-C3 Wi-Fi driver takes 38,944 bytes of DRAM before it sends
  anything and about 39,336 bytes at run time. With a BLE link up there is
  not enough left, and `esp_wifi_init()` returns `ESP_ERR_NO_MEM`. The
  contract line in section 2.3 is therefore a measurement. The two options
  the card-play decision named are both open: closing BLE during the game
  works with room to spare (Wi-Fi plus ESP-NOW costs 42,932 bytes, 99,156
  bytes stay free, and 301 of 301 packets were delivered over a minute of
  traffic), and letting the M5 carry both ends keeps the companion link
  alive during the game. A third option is worth naming: the badge does not
  have to choose for the whole product, because the measurement shows it can
  carry either radio, just not both at once. The measurements are in
  `ble-link-measurement.md` section 7.
- **The keepalive is part of the contract, not an implementation detail.**
  The badge sends `ping` every 10 s and drops the link after three
  consecutive unanswered pings. A companion that does not answer loses the
  link at around 40 s. Any companion implementation has to answer pings.
- **The v1.2 device proof is still a draft.** The shape of the exchange is
  fixed in `device-access-spec.md`; the message names and byte layout land
  with device-link v1.2. The board link can carry the identity payload once
  that lands, and does not wait for it.
- **The 106 circle routes are not pinned.** The gateway needs the exact
  routes before it can fetch.
- **Flash encryption on the board is a release concern.** The device
  credential persists its private key in plain NVS today.
- **The AI carrier tier is not implemented.** The board is named as the
  carrier in section 2.1 and the participation metrics in section 2.2 are
  not yet produced by any code. Until they are, the three layers are a
  routing chain and not yet a division of labour.
- **The local model is not selected.** Which model runs on the board, how it
  is packaged, and how it is loaded only when 106 is unreachable, are open.
  The contract fixes the tier and the rules; the choice is a later decision.

## 10. Delivery order: unify the protocol, then close the loop

Two rules decide how this project is built, and they come in this order.

**First, unify the protocol before adding behaviour.** `device-link-v1` v1.2
and the board link are one wire contract with two topologies. Every new play
reuses them. A play that needs a new message adds it to the contract first,
with a test vector, and only then writes the firmware. Two protocol stacks
is the failure mode this document exists to prevent.

**Then close the smallest loop that is real.** The loop is not a screen flow.
It is a round trip: a badge meets a board, the board asks 106, 106 answers
with something that depends on the state of the world, the companion presents
it, the answer goes back to 106, and the next visit sees it. A loop that ends
at the badge's own screen is a demo, not a product.

The smallest loop that counts is the six-domain scene: two people meet at a
gate, the badge and the board exchange an identity, 106 draws a verse for
the theme, the companion offers three answers, the choice is written back to
106, and the next gate remembers it.

| Step | What happens | Acceptance |
|------|--------------|------------|
| 1. Touch | The badge binds to the board over L-B | The bind survives a reboot and a re-offer |
| 2. Fetch | The board pulls a theme-indexed scene from 106 over L-C | The scene differs between two themes |
| 3. Choose | The companion shows three lines and one status word | The payload fits the display shape |
| 4. Write back | The choice reaches 106 and is stored | 106 reads back the same choice |
| 5. Return | The next gate sees the earlier choice | The echo is visible to the next visitor |

When 106 is unreachable the loop still closes, but it closes **degraded**:
the board serves what it can and labels it, the badge shows the offline
marker. A static answer is never presented as a live echo.

## 11. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.2.3 | 2026-12-27 | The BLE open items are replaced by hardware measurements: the badge stops advertising while a central is connected, so it is a one-connection endpoint by construction and raising the Kconfig limit buys nothing; the release-then-acquire handover is measured to work 12 out of 12; the keepalive is added as a contract obligation; the stale claim that the badge has no RAM to spare is corrected against measured figures |
| v0.2.2 | 2026-12-27 | One BLE open item is added after a code-level review: the badge holds one BLE connection, and the code holds one handle, so raising the Kconfig limit alone buys nothing. It is framed as a handover the platform layer has to guarantee, not as slot contention between two long-lived roles |
| v0.2.1 | 2026-12-26 | L-B is fixed as a logical link, not a wire: the board transport may be Wi-Fi station plus local UDP (preferred) or BLE GATT, and the three networking questions plus the BLE consequences are recorded as open items |
| v0.2.0 | 2026-12-26 | The AI capability ladder and the board as the AI carrier, measurable participation metrics, the badge's resource floor, the delivery order: unify the protocol first, then close the smallest real loop |
| v0.1.0 | 2026-12-26 | First draft: the three tiers, the link inventory, the `hello` and `result_show` permission matrices, the board link message set and reliability rules, the boundary prohibitions, the degradation markers, open items |

*Last updated: 2026-12-27 · branch `docs/ble-link-measurement`*
