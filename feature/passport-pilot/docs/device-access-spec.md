<p align="right">
  <a href="device-access-spec.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Device Access Spec — AI Passport ↔ High-Resource Board ↔ 106 circle v0.1.0

> **Status:** Draft · for member review
> **Branch:** `feat/device-access-spec`
> **Review:** issue #11 — the decisions below were taken there before this document was written
> **Related:** `device-link-v1` is the shared wire contract. Its normative text lives in the `ImartOS` repository (`docs/device-link-v1.md`); this repository carries the device side of it in `components/device_link`, the shared test vectors in `tests/vectors/device-link-v1.vectors.json`, and the framing rules in `components/device_link/include/device_link_frame.h`. This document does not replace any of them.

This spec defines how the three roles reach a 106 circle scene, and how the
badge, the board and the 106 service divide the work. It covers two levels:

| Level | What it is | Status |
|-------|------------|--------|
| **L1** | The badge enters the circle scene on its own, through the entry URL it already carries | Implemented on the badge; zero server-side change |
| **L2** | The board proves its identity and fetches dynamic content for the badge | Contract defined here; the wire payload lands with device-link v1.2 |

The two levels share **one** device access path. There is no second protocol
stack for the board.

## 1. Why one path

The badge is a passive terminal: an ESP32-C3 with 8 MB of Flash, no PSRAM and
a 240x320 panel. The board is a high-resource device that can afford a network
stack and a cache. The 106 service holds the circle scene and the dynamic
content.

The obvious mistake is to let each pair invent its own link. That produces
three protocol stacks, three sets of test vectors and three places where the
privacy rules can leak. So:

- the board is a **device** in the same sense the badge is a device: it speaks
  `device-link-v1` and it answers `hello`;
- the badge never talks to 106 directly. It keeps `PASSPORT_ENTRY_URL` and
  nothing more;
- the board is the **only** component that opens an outbound connection to
  106.

## 2. Role responsibilities

| Role | Holds | May send to 106 | May display | Must never hold |
|------|-------|-----------------|-------------|-----------------|
| Wearable terminal (AI Passport) | `short_id`, `entry_url`, the offline verse set, the local archive | Nothing | Its own local content | A login token, a resume, a phone number |
| High-resource board (gateway) | Its own `short_id`, a Wi-Fi credential, a cache of dynamic content | The circle-scene requests | Its own richer UI | The badge's identity fields, forwarded verbatim |
| Harmony companion (ImartOS) | The user's account session | The circle-scene requests on the user's behalf | The full circle scene | The badge's device credentials |
| 106 service | The circle scene, the poetry library, the MBTI endpoint | — | — | Raw self-report text beyond the agreed fields |

**The badge is never a network client.** It has no Wi-Fi association in the
current firmware, and adding one is out of scope for this spec. The badge
reaches 106 the way a person does: by presenting its entry URL.

## 3. L1 — the badge enters on its own

This path is already implemented and needs no server-side change.

1. The badge boots into the entry card: `short_id` and `entry_url`.
2. The user presents the badge, or taps the NTAG213, which carries
   `entry_url` and `short_id` and nothing else (`ntag-writing-spec.md`).
3. The reader resolves the entry URL and looks the badge up by `short_id`.
4. The 106 circle scene renders.

The reader may be a phone, a kiosk or the board. From the 106 side the request
is the same in every case, because the tag payload is the same in every case.
That is the whole point of the `middle_access_card` role: the badge carries a
**lookup key**, not a credential.

**What L1 does not do.** It does not deliver dynamic content into the badge.
The badge can only show what it compiled in or what the board hands it over
the local link (see section 5).

## 4. L2 — the board proves itself and fetches

The board is the gateway. It has two jobs: prove it is a legitimate board, and
carry content between 106 and the badge.

### 4.1 Device proof

`device_cred` already generates an ECDSA P-256 keypair on the device and
persists the private key in NVS (`components/device_cred`). The production
version needs Flash encryption, which is a release concern rather than a
protocol concern.

The board proves itself in the handshake:

| Step | From | To | Content |
|------|------|----|---------|
| 1 | Harmony companion | Board | `hello` with the companion's client id, as today |
| 2 | Board | Harmony companion | `hello_ack` carrying the board's public key fingerprint |
| 3 | Board | 106 | A `challenge` carrying the fingerprint and a nonce |
| 4 | 106 | Board | A signed challenge |
| 5 | Board | 106 | The signature over the nonce |

The 106 side checks the fingerprint against the board it provisioned. The
companion side only learns the fingerprint, which it can display to the user for
comparison. The private key never leaves the board.

**This step is not yet on the wire.** `device-link-v1` v1.2 is still a draft, so
the exact message names and the payload layout are not pinned. The spec fixes
the *shape* of the exchange, and the wire format lands with v1.2.

### 4.2 The board fetches for the badge

The board holds the badge's `short_id` and the entry URL context. When the
circle scene needs content the badge cannot hold — a dynamically composed
verse, a scene selection, an event list — the board fetches it from 106 and
replays it to the badge over the local link.

The badge does not parse the 106 response. It receives a display payload that
already conforms to the shape it renders. This keeps the badge's parsing
surface small, which matters on a device with 8 MB of Flash.

## 5. The local link between the board and the badge

This is the same work as the board link in issue #12, and it is described here
because the two are one path. The role semantics of the three tiers — who may
send `hello` and `result_show` on this link, and what each side may carry —
are in `three-layer-role-contract.md`.

**Transport.** The badge joins the board's Wi-Fi network as a station, and the
two exchange UDP datagrams on the local network. No router, no cloud, no
account.

**Framing.** The local link reuses the `device-link-v1` frame layer: one UTF-8
JSON object per frame, a newline terminator, a 1024-byte frame cap and a
2000 ms partial-frame timeout. The board can therefore be both a GATT client
and a local-link peer without a second codec.

**Reliability.** The local link borrows the reliability mechanism from
`limited-rps`: a monotonic sequence number per direction, and the receiver
drops a frame whose sequence it has already applied. A duplicated datagram is
therefore harmless.

**Degradation.** When the board is unreachable, the badge keeps playing the
offline content. Any screen that would show dynamic content must say so
explicitly rather than show a stale value as if it were current. The
`degraded` / `offline` markers in the badge's copy follow that rule.

## 6. What the badge may display over the local link

The badge renders a display payload, not a document. The shape is the one
`device-link-v1` already uses for `result_show`:

| Field | Meaning | Limit |
|-------|---------|-------|
| `headline` | One line of context | 24 characters |
| `lines[]` | Up to three short lines | 20 characters each |
| `status` | A short state word | 16 characters |
| `ttl_s` | How long the payload stays current | 30 to 600 seconds |

The privacy rules of `device-link-v1` apply unchanged: the display payload
carries a **summary** only — no resume, no school, no major, no gender, no
grade and no portrait. The badge stores none of it beyond the TTL. The
`ntag-writing-spec.md` field table is the local reference for what may cross
a device boundary.

## 7. The circle scene, end to end

The acceptance scenario is the "six-domain dynamic interaction" agreed in
issues #11 and #12:

| Step | What happens | Which link |
|------|--------------|-----------|
| 1 | Two badges meet and are tapped | The badge's own tap channel |
| 2 | The badge reaches the board | The local link (section 5) |
| 3 | The board fetches themed content for the theme | The board to 106 |
| 4 | The companion shows three options | The Harmony link |
| 5 | The choice comes back and is written to 106 | The Harmony link and 106 |
| 6 | The badge shows the echo of the result | The local link |

Every step that can fail must degrade visibly. The badge shows `offline` when
the board is unreachable, and the board shows `degraded` when 106 is.

## 8. Open items

- **The v1.2 payload is not pinned.** The shape in section 4.1 is fixed; the message names and the byte layout land with device-link v1.2. Nothing in this document should be read as freezing the wire format.
- **The board link is defined but not built.** Section 5 is the contract. The implementation and its simulation live in issue #12.
- **The 106 circle endpoints are not pinned.** The badge never calls them, so this does not block the badge work, but the board needs the exact routes before it can fetch.
- **Flash encryption is a release concern.** `device_cred` persists the private key in plain NVS today. The production requirement is Flash encryption on the board.
- **The reader side is out of scope.** How a kiosk resolves the entry URL is the 106 side's problem, not the badge's.

## 9. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-26 | First draft: the shared access path, the role table, L1 and L2, the local link, the display limits, the end-to-end scenario, open items |

*Last updated: 2026-12-26 · branch `feat/device-access-spec`*
