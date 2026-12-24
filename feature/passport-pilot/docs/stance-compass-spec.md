<p align="right">
  <a href="stance-compass-spec.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Stance Compass Play Spec v0.1.0

> **Status:** Draft · for A1 identity persistence discussion and member review
> **Branch:** `feature/passport-pilot`
> **Positioning:** AI Passport's first **original** play, moving beyond the Iamgeek-style "static tag consensus scoring" framework
> **Core idea in one sentence:** Don't compare "who I am"; compare "how we think about the same question right now" — tap to meet, give a topic, no judgment.

---

## 0. Design motivation and boundaries

| Dimension | Iamgeek-style consensus (current `identity-consensus` skeleton) | Stance Compass (this spec) |
|-----------|----------------------------------------------------------------|----------------------------|
| Compared object | Static value/interest tag profile | Stance on **the same question right now** |
| Output | `SCORE / TRUST / VISIBLE LAYER` numbers | "Aligned / different / complementary" topic prompt, no match score |
| Source of trust | Long-term server-side interaction, collaboration, time | Physical tap + answering the same question right now |
| Data residency | Central database | On-device, playable offline |
| Hardware reliance | Weak (web logic ported over) | Strong (three keys + small screen + physical tap + carried presence) |

**Why original:** a stance is a **dynamic state that changes with time and context**, not an identity profile. Tomorrow the same question may get a different answer; a different group of people tapping in a different setting yields a different result. This is an experience web social profiles cannot produce, and a natural product of the badge's "present, tap, one-off" characteristics.

**Explicitly out of scope:**

- No Iamgeek vocabulary such as `SCORE / TRUST / LAYER` and no `+30` baseline;
- No accounts, networking, server, new repo, or new microservice;
- No resumes, original avatar images, phone numbers, or talent profiles (inherits the privacy red lines of `event-schema.md`).

---

## 1. Page flow

Four pages; boot directly into `TODAY` (no demo menu). All page copy is ASCII to avoid missing Chinese glyphs in Montserrat.

```text
                    ┌─────────────────────┐
                    │  TODAY  daily Q     │◀── long-press OK (any page returns here)
                    │  prompt + 3 stances │
                    └──────────┬──────────┘
                       short OK│ pick stance
                               ▼
                    ┌─────────────────────┐
                    │  MY STANCE          │
                    │  picked + editable  │
                    └──────────┬──────────┘
                       short OK│ tap a badge
                               ▼
                    ┌─────────────────────┐
                    │  COMPASS result     │
                    │  align/differ+topic │
                    └──────────┬──────────┘
                       short OK│ browse encounters
                               ▼
                    ┌─────────────────────┐
                    │  ENCOUNTERS today   │
                    │  local, redacted    │
                    └─────────────────────┘
        UP/DOWN: cycle TODAY / MY STANCE / COMPASS / ENCOUNTERS
```

### 1.1 ASCII layout drafts per page (240×320)

`TODAY` (daily question):

```text
TODAY Q 07/30
------------------------
Q: WILL AI MAKE US
   CLOSER OR APART?

 [A] CLOSER
 [B] APART
 [C] DEPENDS

UP/DN MOVE  OK PICK
HOLD OK HOME
```

`MY STANCE`:

```text
MY STANCE
------------------------
Q07 PICKED: [A] CLOSER

CHANGE -> UP/DN + OK
NOW TAP A BADGE:
HOLD NEAR / PRESS OK

OK TAP   HOLD OK HOME
```

`COMPASS` (after a tap):

```text
COMPASS  PEER a1b2
------------------------
YOU  [A] CLOSER
THEM [B] APART

-> DIFFERENT VIEW
   GOOD TO TALK

TOPIC: TRUST & TOOLS
OK MORE  HOLD OK HOME
```

`ENCOUNTERS` (today's encounters):

```text
TODAY  3 TAPS
------------------------
1 a1b2  Q07 A vs B
2 c3d4  Q07 A vs A
3 e5f6  Q07 A vs C

LOCAL ONLY / NO UPLOAD
HOLD OK HOME
```

> The result page shows only "aligned / different / complementary" plus one topic word, **no score**. Different views are treated as value (icebreaker), not low match.

---

## 2. Key mapping

Reuse the queue dispatch and `key_guard` debounce mechanism in `main/main.c`; key callbacks only enqueue and never touch LVGL; handlers run inside `bsp_lvgl_lock()`.

| Page | UP / DOWN | OK short press | OK long press |
|------|-----------|----------------|---------------|
| `TODAY` | Move stance cursor (A/B/C) | Confirm stance → `MY STANCE`, record `passport.stance.expressed` | Back to `TODAY` (reset cursor) |
| `MY STANCE` | Move stance cursor (change pick) | Change pick and trigger tap → `COMPASS` | Back to `TODAY` |
| `COMPASS` | Switch page | Browse `ENCOUNTERS` | Back to `TODAY` |
| `ENCOUNTERS` | Switch page / scroll log | None (or page) | Back to `TODAY` |

**Non-blocking rule:** tap-to-exchange (real NFC/BLE read/write or mock) must not block synchronously inside `identity_app_on_key()`. A short OK press only sets a "start one tap" state and posts it to a worker; results come back to the LVGL task via queue/flag to refresh the page. This matches the tick-driven mode of `device_link`.

---

## 3. Data structures (pure C99, host-testable)

Add `components/stance/` (no ESP-IDF / LVGL dependency), sibling to `components/consensus`, following the "testable logic separated from UI" baseline.

### 3.1 Question bank and stances

```c
// components/stance/include/stance.h
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define STANCE_QUESTION_MAX    64u   // max ASCII prompt length
#define STANCE_OPTION_COUNT    3u    // A / B / C
#define STANCE_DAY_COUNT       30u   // built-in 30-day question rotation
#define STANCE_ENCOUNTER_MAX   16u   // local ring buffer capacity for today's encounters

typedef enum {
    STANCE_A = 0,
    STANCE_B = 1,
    STANCE_C = 2,
    STANCE_NONE = 0xFFu,
} stance_choice_t;

typedef enum {
    STANCE_RELATION_ALIGN    = 0,  // aligned: same stance
    STANCE_RELATION_DIVERGE  = 1,  // different: different stance, good to talk
    STANCE_RELATION_COMPLEMENT = 2,// complementary: reserved, e.g. one side picked C (depends)
} stance_relation_t;

typedef struct {
    uint16_t        question_id;                 // 0..29, or date modulo
    char            text[STANCE_QUESTION_MAX];   // ASCII prompt
    char            opt[STANCE_OPTION_COUNT][24];// A/B/C short labels
    const char     *topic;                       // guiding topic word on divergence
} stance_question_t;

typedef struct {
    uint16_t        question_id;
    stance_choice_t choice;
} stance_answer_t;
```

### 3.2 Encounter log (local persistence candidate)

```c
typedef struct {
    uint32_t        seq;              // daily incrementing sequence
    uint16_t        question_id;
    stance_choice_t self_choice;
    stance_choice_t peer_choice;
    uint32_t        peer_short_id;    // 4-byte short ID; never names/phone numbers
    stance_relation_t relation;
    uint32_t        ts_min;           // minutes since boot (relative time without RTC)
} stance_encounter_t;

typedef struct {
    stance_answer_t    today_answer;               // my stance on the current question today
    stance_encounter_t log[STANCE_ENCOUNTER_MAX];  // ring buffer
    uint8_t            head;
    uint8_t            count;
} stance_state_t;
```

### 3.3 Pure function interface

```c
const stance_question_t *stance_question_by_day(uint16_t day_index);
stance_relation_t        stance_compare(stance_choice_t self, stance_choice_t peer);
const char              *stance_relation_label(stance_relation_t rel);
void                     stance_log_push(stance_state_t *st, const stance_encounter_t *e);
uint8_t                  stance_log_count(const stance_state_t *st);
```

> `stance_compare()`, the ring buffer, and question indexing can all be unit-tested with host gcc, following the `tests/test_device_link_*.c` style under `tools/validate.sh --static`.

### 3.4 Serialization and 144-byte budget

A tap exchanges **compact binary** (not JSON) to fit the roughly 144-byte NTAG213 ND<|place_holder_mm_span_0442|> and BLE GATT frames:

| Field | Bytes | Notes |
|-------|-------|-------|-------|
| `magic/version` | 1 | Protocol version |
| `question_id` | 2 | Question ID |
| `my_choice` | 1 | A/B/C |
| `short_id` | 4 | Device short ID |
| `crc16` | 2 | Integrity check |
| **Total** | **10** | Well under 144 B, leaving room to extend |

> Only "question ID + stance + short ID" is exchanged — **no free text, no identity profile**. The peer device computes the relation and topic word locally; each side keeps its own record.

---

## 4. Mock → real NFC replacement points

Consistent with the `MOCK-NFC` strategy of the current `identity_app.c`, split into three phases with replacement points concentrated in one place.

| Phase | Tap data source | Replacement point | Verification target |
|-------|-----------------|-------------------|---------------------|
| **P1 Mock** | 3 local mock peers each with `question_id + choice + short_id` | `stance_link_request()` returns mock frames | Full loop: question → stance → tap → compare → record; UI overflow |
| **P2 BLE (available)** | NimBLE GATT from `device-link-v1` / `main/passport_link.c` | Wire `stance_link_request()` to `passport_link` send/receive callbacks, reusing `components/device_link` framer/session | Two real devices tapping; MTU/notify measured |
| **P3 NFC (optional)** | NTAG213 NDEF read/write short frames | Replace `stance_link_request()` with NTAG213 NDEF read/write | Passive tag "sticker tap" experience |

Unified abstraction (`main/stance_link.h`):

```c
// Start one tap: on success out_peer is filled with the peer's broadcast stance frame
esp_err_t stance_link_request(stance_wire_frame_t *out_peer);
```

**Key design:** page logic only sees `stance_wire_frame_t` and does not care whether it comes from mock, BLE, or NFC. Therefore P1→P2→P3 only changes `stance_link.c`; UI and `components/stance` stay unchanged.

---

## 5. Event contract (aligned with `event-schema.md` v0.1.0)

Follow the backward-compatible policy: `event_type` only added, never removed; payload only appends optional fields. Reuse two existing P0 events and add two new P0 events. Envelope unchanged with `trust.anchored=false` and `trust.anchor_ref=null`.

### 5.1 Reused existing events

| event_type | Trigger in Stance Compass |
|------------|---------------------------|
| `passport.nfc.tapped` | One tap occurs (channel may be nfc or ble; payload adds optional `channel`) |
| `passport.identity.exchanged` | Both sides exchange short IDs; record success only when `consent=true` |

### 5.2 New events (append to §2.1 registry)

| event_type | Source | Trigger |
|------------|--------|---------|
| `passport.stance.expressed` | Local device | User confirms stance on the current question in `TODAY`/`MY STANCE` |
| `passport.stance.compared` | Reader device | Local relation (aligned/different/complementary) computed after a tap and an encounter logged |

### 5.3 Payload examples

`passport.stance.expressed`:

```json
{
  "badge_id": "defc",
  "question_id": 7,
  "choice": "A",
  "result": "ok"
}
```

`passport.stance.compared`:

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

- `channel` values: `mock` / `ble` / `nfc`; `relation` values: `align` / `diverge` / `complement`.
- **Privacy red lines:** `choice` is a bounded option ID (A/B/C), never free text; `to_badge` is a 4-byte short ID; no names/avatars/phone numbers/profiles. On `consent=false`, record `result:"declined"` and do not write the peer's stance.

---

## 6. Relation to the A1 identity persistence plan (review focus)

Stance Compass is the **first play that truly needs local persistence**, so it is closely tied to A1. The table below lists data A1 must cover, for members to decide together during review.

| Data | Must survive power loss | Suggested storage | Relation to A1 |
|------|-------------------------|-------------------|----------------|
| `today_answer` (today's stance) | Yes (survive same-day reboot) | NVS blob | Part of A1 identity state |
| `encounters[]` (today's encounters) | Yes (same-day accumulation) | NVS blob + ring buffer | A1 must provide daily rollover/expiry cleanup policy |
| `short_id` / short identity tag | Yes | NVS (A1 dual copy + CRC) | Directly reuse A1's A/B anti-loss slots |
| Question bank and topic words | No (compiled constants) | `.rodata` | No NVS usage |
| Event JSONL | Yes (pilot retrospective) | `docs/assets/events-*.jsonl` | Separate from A1, following event-schema §4.1 |

**A1-related decisions for members:**

1. NVS single-slot capacity and A/B dual-copy verification strategy (reference AI-Passport-2077's 96 KB×2 + checksum, but we only need a few KB — how to trim?).
2. Time basis for "today": how to define day rollover without an RTC? (Minutes since boot? Or first BLE sync time?)
3. When `encounters[]` is full or across days, overwrite, roll, or clear? Does privacy allow multi-day retention?
4. Boundary between event JSONL and A1 NVS state: what goes into NVS vs logs only, to avoid dual-write inconsistency.

---

## 7. Acceptance and gate mapping

| pilot-gate metric | How Stance Compass supports it |
|-------------------|-------------------------------|
| ≥5 deposits / pre-orders | Play pricing and promo material (commercial side) |
| ≥8 people rotating use | "Daily question" can rotate to a new question every day; replayable |
| ≥3 repeatable recommendation quotes | "Tap to see if today's stances align", "different views start better conversations", "collect today's encounters" |
| Three consecutive successful taps | `COMPASS`→`ENCOUNTERS` directly accumulates tap count |

Delivery verdict (following `AGENTS.md`):

```text
Build:        PASS / FAIL / NOT RUN
Host tests:   PASS / FAIL / NOT RUN   # components/stance pure function unit tests
Device tests: PASS / FAIL / NOT RUN   # three-key interaction, 240×320 overflow, real-device tap
Unverified:   real NFC/BLE RF behavior, cross-day persistence, CJK font
```

---

## 8. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-23 | Initial draft: page flow, keys, pure C data structures, mock→BLE→NFC replacement points, event contract, A1 relation and review points |

*Last updated: 2026-12-23 · branch `feature/passport-pilot` · status Draft (pending review)*
