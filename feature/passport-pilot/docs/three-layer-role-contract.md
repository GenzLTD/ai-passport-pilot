<p align="right">
  <a href="three-layer-role-contract.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Three-Layer Role Contract — wearable, gateway, companion v0.1.0

> **Status:** Draft · for member review
> **Branch:** `feat/board-link`
> **Review:** issue #12 — the role semantics below were taken there before this document was written
> **Related:** `device-access-spec.md` defines the access path this contract sits on. `device-link-v1` is the shared wire contract; its normative text lives in the `ImartOS` repository (`docs/device-link-v1.md`). This repository carries the device side in `components/device_link`, the board link in `components/board_link`, and the shared test vectors in `tests/vectors/device-link-v1.vectors.json`.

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

## 2. The three tiers

| Tier | Device | Job | Must never hold |
|------|--------|-----|-----------------|
| Wearable terminal | AI Passport (ESP32-C3, no PSRAM) | Presence, identity credential, local content, rendering | A login token, a resume, a phone number, a cloud session |
| High-resource board | M5StickS3, later CoreS3-Lite (ESP32-S3, PSRAM) | Local hub, aggregation, cache, cloud access, richer UI | The badge's identity fields forwarded verbatim |
| Harmony companion | HarmonyOS phone (ImartOS) | Business orchestration and full-scene display | The badge's device credentials |

The gateway is the only tier that opens an outbound connection to 106. The
wearable keeps `PASSPORT_ENTRY_URL` and nothing else. The companion holds the
user's account session.

## 3. Link inventory

| Link | Transport | Who speaks it | Carries |
|------|-----------|---------------|---------|
| L-A companion to wearable | BLE GATT | companion is the central | `hello`, `result_show`, `ping` |
| L-B board link | Wi-Fi station plus local UDP | board is the local hub | `discover`, `offer`, `hello`, `view`, `view_ack`, `ping` |
| L-C gateway to 106 | outbound HTTPS or MQTT | gateway only | scene requests, theme-indexed content |

L-A is the existing `device-link-v1` link. L-B is the board link this branch
adds; it reuses the same framing and the same JSON helpers, and it extends
the message set with the reliability fields described in section 6.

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
- **The v1.2 device proof is still a draft.** The shape of the exchange is
  fixed in `device-access-spec.md`; the message names and byte layout land
  with device-link v1.2. The board link can carry the identity payload once
  that lands, and does not wait for it.
- **The 106 circle routes are not pinned.** The gateway needs the exact
  routes before it can fetch.
- **Flash encryption on the board is a release concern.** The device
  credential persists its private key in plain NVS today.

## 10. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-26 | First draft: the three tiers, the link inventory, the `hello` and `result_show` permission matrices, the board link message set and reliability rules, the boundary prohibitions, the degradation markers, open items |

*Last updated: 2026-12-26 · branch `feat/board-link`*
