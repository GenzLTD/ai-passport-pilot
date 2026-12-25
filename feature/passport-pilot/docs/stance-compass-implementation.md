<p align="right">
  <a href="stance-compass-implementation.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Stance Compass Implementation Notes v0.1.0

> **Status:** Implemented (host-verified) · branch `feat/stance-compass`
> **Spec:** [`stance-compass-spec.md`](stance-compass-spec.md) v0.1.0
> **Review:** issue #9 — the four decisions below were taken there before implementation started

This document records how the four review decisions in issue #9 landed in code, and what remains unverified.

## 1. Decision → code mapping

| # | Decision | Where it lives |
|---|----------|----------------|
| 1 | Reuse the A1 `identity_store` pattern (magic / version / sequence / CRC32 + alternating A/B slots); keep it in its own NVS namespace `passport_stance`, isolated from `passport_id` | `components/stance/include/stance_store.h`, `components/stance/src/stance_store.c`, `main/stance_persistence.c` |
| 2 | Anchor "today" on the first BLE sync; before that fall back to uptime minutes and report `time_unsynced` | `stance_state_advance_time()`, `stance_state_time_unsynced()` in `components/stance/src/stance.c`; the `TIME NOT SYNCED` marker in `main/stance_app_text.c` |
| 3 | `encounters[]` is a 16-entry ring buffer that overwrites the oldest entry; a day rollover clears it, so nothing survives across days | `stance_log_push()`, `stance_log_at()`, and the rollover branch of `stance_state_advance_time()` |
| 4 | NVS is the single read source for state; the JSONL event log is append-only and never used to restore state | `main/stance_persistence.c` restores from NVS only; events are emitted as `ESP_LOGI` records and are not read back |

## 2. Module layout

```
components/stance/                 # pure C99, no ESP-IDF / LVGL dependency
  include/stance.h                # rules: questions, comparison, day anchor, ring buffer, wire frame
  include/stance_store.h          # A/B persistence record + injected IO callbacks
  src/stance.c
  src/stance_store.c
main/
  stance_app.c                     # five screens, key handling, tap request/apply
  stance_app_text.c               # screen layouts (pure C, host-testable)
  stance_link.c / stance_link.h    # tap channel: mock now, BLE (P2) or NFC (P3) later
  stance_persistence.c / .h        # NVS glue for the `passport_stance` namespace
tests/
  test_stance.c                   # engine + persistence
  test_stance_app_text.c          # screen layouts
```

`main/main.c` now boots the Stance Compass play on this branch; the entry card stays the mandatory first screen.

## 3. Tap channel

`stance_link_request()` is the single seam between the pages and the transport (spec section 4):

- **P1 (current)** — local mock peers, each answering the current question with a different stance.
- **P2** — `device-link-v1` GATT, reusing `components/device_link` framing and session code.
- **P3** — NTAG213 NDEF frames.

The page logic only sees a 10-byte `stance_wire_frame_t`, so swapping a backend never touches the UI or `components/stance`.

The wire frame carries a bounded option ID and a 4-byte short ID only — no free text, no identity profile.

## 4. Persistence format

`stance_store_record_t` holds the day anchor, today's answer and today's encounters, with the same A/B protection as the A1 identity store:

| Field | Purpose |
|-------|---------|
| `magic` / `version` | format guard |
| `sequence` | newest-slot selection with wraparound comparison |
| `day_index` / `day_base_min` / `time_synced` | the day anchor |
| `today_choice` / `today_question_id` | my stance for the current question |
| `log[]` / `head` / `count` | today's encounters, oldest overwritten |
| `crc` | CRC32 over the record |

A corrupted newest slot falls back to the other slot; if both are corrupted the load reports "not found" and the device starts a fresh day rather than inventing state.

## 5. Host verification

```
stance compass: PASS
stance app text: PASS
```

`tools/validate.sh --static` builds and runs both suites with `-Wall -Wextra -Werror`.

## 6. Open items

- **P2/P3 tap backends** are not implemented; the seam is in place but the mock still answers.
- **The synced day anchor** depends on a time reference in `device-link-v1`; until the phone side exposes one, the device stays in `time_unsynced` mode and uses uptime minutes.
- **Device tests are pending.** The five screens, the three-key flow and the 240x320 overflow have not been checked on hardware.
- **Event emission** is currently log-only; the JSONL sink still has to be wired per `event-schema.md`.

## 7. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-26 | Implementation notes: decision mapping, module layout, persistence format, host verification, open items |

*Last updated: 2026-12-26 · branch `feat/stance-compass`*
