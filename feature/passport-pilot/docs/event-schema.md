<p align="right">
  <a href="event-schema.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# AI Passport Event Contract v0.1.0

> **Status:** Active · five-device validation phase
> **Branch:** `feature/passport-pilot`
> **Principle:** Identity sync, tap-to-exchange, flashing, and motion interactions on the five devices all record through this schema; key events are stored locally first and never go on-chain.
> **Version policy:** New `event_type` values are backward compatible; fields are never removed, only optional fields may be appended.

---

## 1. Envelope

All events must be serialized in this structure:

```json
{
  "event_id": "uuid-v4",
  "event_type": "passport.nfc.tapped",
  "occurred_at": "2026-12-18T14:30:00Z",
  "actor": {
    "type": "device",
    "id": "Passport-XXXX"
  },
  "subject": {
    "type": "nfc_tag",
    "id": "tag-****"
  },
  "payload": {},
  "trust": {
    "anchored": false,
    "anchor_ref": null
  }
}
```

| Field | Type | Required | Description |
|-------|------|----------|-------------|
| `event_id` | string (UUID v4) | ✅ | Unique event identifier; during the sample phase a deterministic UUID derived from `badge_id + sequence` is allowed |
| `event_type` | string | ✅ | See §2 registry |
| `occurred_at` | string (ISO 8601 UTC) | ✅ | Event occurrence time |
| `actor.type` | enum | ✅ | `user` / `device` / `system`; device-side events during the sample phase are always `device` |
| `actor.id` | string | ✅ | Devices use the BLE name `Passport-XXXX`; users use a short ID; never write names or phone numbers |
| `subject.type` | enum | ✅ | `identity` / `badge` / `nfc_tag` / `play` / `gesture` |
| `subject.id` | string | ✅ | Short ID; for NFC tags write only the last 4 characters or a hash prefix |
| `payload` | object | ✅ | Event context, see §3; **must not contain resumes, original avatar images, or full talent profiles** |
| `trust.anchored` | bool | ✅ | Always `false` during the sample phase |
| `trust.anchor_ref` | string\|null | ✅ | Always `null` during the sample phase; keep the field, never remove it |

---

## 2. Event type registry

### 2.1 Accepted in this phase (P0 · five devices)

| event_type | Source | Trigger | Device |
|------------|--------|---------|--------|
| `passport.identity.synced` | Config side (mini program or own-brand config page) | BLE sync of avatar/nickname/bio completes | #2 |
| `passport.badge.flashed` | Flashing station | `full.bin` verified and written | #1 / #5 |
| `passport.play.installed` | Browser flashing tool | Play package installed and identity card features retained | #2 / #5 |
| `passport.nfc.tapped` | Reader device | Passive NTAG213 read once | #4 |
| `passport.identity.exchanged` | Two devices | One bidirectional identity exchange completes (short IDs exchanged) | #4 with #2/#5 |
| `passport.gesture.detected` | Motion-edition device | Shake / tilt / flip / swing detected once | #5 (P-20) |
| `passport.stance.expressed` | Local device | The owner confirms a stance on the current question | #4 with #2/#5 |
| `passport.stance.compared` | Reader device | A local relation (align / diverge / complement) is computed after a tap and the encounter is logged | #4 with #2/#5 |
| `passport.verse.chose` | Local device | The owner picks one of the answers to the current verse in the Verse Life play | #4 with #2/#5 |
| `passport.verse.completed` | Local device | A Verse Life run ends and the finished life is written to My Verse Scroll | #4 with #2/#5 |

### 2.2 Reserved (Phase 2, not implemented in this phase)

| event_type | Trigger |
|------------|---------|
| `passport.career.profile.linked` | Identity card and career profile complete short-ID binding |
| `passport.trust.anchored` | After the external trust layer returns an anchor reference |

> **Not an event:** the standard edition (P-10) does not produce `passport.gesture.detected`. When `bsp_motion_init()` returns `ESP_ERR_NOT_FOUND`, the app falls back to keys and the event registry does not register that type.

---

## 3. Payload specification

### 3.1 `passport.identity.synced`

```json
{
  "badge_id": "defc",
  "fields": ["avatar", "nickname", "intro"],
  "source": "miniapp",
  "result": "ok"
}
```

`source` values: `miniapp` / `web-config` / `local`.

### 3.2 `passport.badge.flashed`

```json
{
  "badge_id": "defc",
  "tool": "web-flasher",
  "from_version": "factory",
  "to_version": "feature/passport-pilot@a1b2c3d",
  "firmware_sha256": "9f86d0...",
  "result": "ok"
}
```

`tool` values: `web-flasher` / `tool.folotoy.cn` / `cli`. The firmware checksum is required for retrospective tracking of which device was flashed with which version.

### 3.3 `passport.play.installed`

```json
{
  "badge_id": "defc",
  "play_id": "identity-card",
  "play_version": "0.1.0",
  "source": "local",
  "result": "ok"
}
```

### 3.4 `passport.nfc.tapped`

```json
{
  "reader_badge_id": "defc",
  "tag_ref": "a1b2",
  "ndef_type": "uri",
  "result": "ok"
}
```

`ndef_type` values: `uri` / `text` / `empty`. NTAG213 provides about 144 bytes of usable NDEF space; store only a short ID or URL.

### 3.5 `passport.identity.exchanged`

```json
{
  "from_badge": "defc",
  "to_badge": "a1b2",
  "channel": "nfc",
  "fields_shared": ["short_id", "url"],
  "consent": true,
  "result": "ok"
}
```

Record success only when `consent` is `true`; when `false`, record `result: "declined"` and do not write the `fields_shared` content.

### 3.6 `passport.gesture.detected`

```json
{
  "badge_id": "a1b2",
  "gesture": "flip",
  "motion_mode": "accel",
  "freshness_ms": 20,
  "result": "ok"
}
```

`gesture` values: `shake` / `tilt` / `flip` / `swing`; `motion_mode` is `accel` or `accel_gyro`. The app computes `freshness_ms` with a monotonic clock; samples beyond the threshold must be dropped, never consumed.

### 3.7 `passport.stance.expressed`

```json
{
  "badge_id": "defc",
  "question_id": 7,
  "choice": "A",
  "result": "ok"
}
```

`choice` is a bounded option ID (`A` / `B` / `C`), never free text.

### 3.8 `passport.stance.compared`

```json
{
  "from_badge": "defc",
  "to_badge": "a1b2",
  "channel": "mock",
  "question_id": 7,
  "self_choice": "A",
  "peer_choice": "B",
  "relation": "diverge",
  "consent": true,
  "result": "ok"
}
```

`channel` values: `mock` / `ble` / `nfc`; `relation` values: `align` / `diverge` / `complement`. `to_badge` is a 4-byte short ID. When `consent` is `false`, record `result: "declined"` and do not write the peer's stance.

### 3.9 `passport.verse.chose`

```json
{
  "badge_id": "defc",
  "verse": "Quiet Night Thoughts",
  "option": "Gaze up at the moon",
  "result": "ok"
}
```

`verse` is the compiled-in title of a public-domain classical poem. `option` is the compiled-in label of the chosen answer. Both are bounded strings from the offline verse set, never free text and never self-reported prose. The payloads carry the English rendering of the poem title and the answer label; the device keeps the Chinese text on screen and records these bounded identifiers in the event.

### 3.10 `passport.verse.completed`

```json
{
  "badge_id": "defc",
  "serial": 7,
  "ending": 2,
  "mbti": "INFP",
  "result": "ok"
}
```

`serial` is the archive serial of the finished life and is never reused. `ending` is the persona index of the closing persona verse. `mbti` is the four-letter type, and it is empty when no type was set; the raw self-report, the personality detail and the career match never reach the device and therefore never reach this payload.

---

## 4. Using trust fields

### 4.1 Sample phase (M0)

- All events are only structured logs on the device side: `trust.anchored = false`, `trust.anchor_ref = null`.
- Not shown to users and not written to the identity card screen.
- Log location: `docs/assets/events-<badge_id>.jsonl`, recording only short IDs and event types.

### 4.2 Later phase (M1, not implemented in this phase)

- When an external trust layer is needed, append an anchoring call after event generation and backfill `trust.anchored = true` and `trust.anchor_ref` on success.
- An anchoring failure must not roll back the business event; record only the failure reason.

---

## 5. Implementation conventions

| Item | Convention |
|------|------------|
| Event production | Produced serially by one worker task to avoid I2C0 / BLE contention |
| Storage | JSONL append-only in this phase; no database, no new microservice |
| Privacy red lines | Payload must not include resumes, original avatar images, phone numbers, or full talent profiles; NFC stores only short ID / URL |
| Versioning | `event_type` only added, never removed; payload only appends optional fields |
| Acceptance | Each P0 event must be reproducible once on `#2/#4/#5`, and confirmed not to pollute the factory baseline on `#1` |

---

## 6. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-18 | Rewritten from the internal event contract to the AI Passport context; all brand terms replaced; six P0 events and privacy red lines added |

*Last updated: 2026-12-18 · branch `feature/passport-pilot`*
