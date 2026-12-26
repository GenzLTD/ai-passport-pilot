<p align="right">
  <a href="verse-life-implementation.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Verse Life Implementation Notes v0.1.0

> **Status:** Implemented (host-verified) · branch `feat/verse-life`
> **Spec:** [`verse-life-spec.md`](verse-life-spec.md) v0.1.0
> **Review:** issue #10 — the five decisions below were taken there before implementation started

This document records how the five review decisions in issue #10 landed in code, and what remains unverified.

## 1. Decision → code mapping

| # | Decision | Where it lives |
|---|----------|----------------|
| 1 | Measure the resource budget before scaling: ship a 15-verse offline set that proves the engine and the UI, then extend | `components/verse_life/src/verse_content.c` holds 15 public-domain verses; `vl_content_count()` reports the size |
| 2 | Follow the `ancient-life` content-license discipline: the verses are public-domain classical poetry, only the framing labels, option results and axis weights are original | The header comment of `components/verse_life/src/verse_content.c`; the privacy assertions in `tests/test_verse_life.c` |
| 3 | MBTI is an optional starting bias and an ending mapping, never a requirement | `vl_mbti_bias()` maps the sixteen types onto the six axes; `vl_life_mbti()` maps the ending profile back to a four-letter code; an empty type uses the neutral default |
| 4 | Sync is a manual Settings action, failures leave the offline set intact, and the main scene keeps a path for pulling themed verses from 106 through the high-resource board | `verse_text_settings()` renders the manual entry; the offline set is compiled in and never replaced at runtime in v0.1.0 |
| 5 | "My Verse Scroll" uses an A/B snapshot with a CRC in its own NVS namespace, separate from `identity_store` | `components/verse_archive/`, `main/verse_persistence.c` using namespace `passport_verse` |

## 2. Module layout

```
components/verse_life/                # pure C99, no ESP-IDF / LVGL dependency
  include/verse_life.h                # rules: turns, stats, axes, chains, save format
  src/verse_life.c                    # engine: selection, choices, endings, serialization
  src/verse_content.c                 # the compiled offline verse set + persona cards
components/verse_archive/             # pure C99, no ESP-IDF dependency
  include/verse_archive.h             # A/B record + injected IO callbacks
  src/verse_archive.c
main/
  verse_app.c                         # eight screens, key handling, life flow
  verse_app_text.c                    # screen layouts (pure C, host-testable)
  verse_persistence.c / .h            # NVS glue for the `passport_verse` namespace
tests/
  test_verse_life.c                   # engine: replay, persistence, content, MBTI
  test_verse_archive.c                # archive: slot rotation, corruption recovery
  test_verse_app_text.c               # screen layouts
```

`main/main.c` boots the Verse Life play on this branch; the jobfair entry card stays the mandatory first screen.

## 3. Page flow

| Page | Keys | Content |
|------|------|---------|
| ENTRY | OK | short ID, entry URL, the NTAG213 fields the host writes |
| COVER | UP/DOWN, OK | new life / continue / My Verse Scroll / Settings |
| PROLOGUE | UP/DOWN, OK | dynasty, family, talent, then the optional MBTI hint |
| VERSE | UP/DOWN, OK | the verse, the author and three ways to answer it |
| RESULT | OK | the chosen answer and its consequence |
| ENDING | OK | the persona verse, the life MBTI and the summary |
| SCROLL | UP/DOWN | the archived lives, newest first |
| SETTINGS | OK | the manual poem-set sync entry |

Long-press OK always returns to the entry card.

## 4. Engine rules

The engine is the part that had to be specified before it could be tested, so the rules are worth stating plainly.

**Selection.** `pick_next_node()` picks the next verse in this order:

1. a chain whose previous step just completed continues into its next step, so a chain reads as one arc;
2. otherwise a node that has not been played yet and whose prerequisites hold, drawn from the deterministic xorshift32 RNG;
3. when the unplayed pool is exhausted, any available node, so a life never dead-ends.

**Prerequisites.** `vl_event_available()` checks the age window, the required flags, the excluded flags and the chain step. A chain node unlocks only after its predecessor, and a finished chain step never replays.

**Option gates.** `vl_option_available()` applies the `min_stat` / `min_value` gate. Every verse keeps at least two unconditional options, so a node never dead-ends on a closed gate. A gated option is skipped by the cursor rather than blocking the turn.

**Stats.** Four stats clamp to 0..9; six axes clamp to -9..9. The dominant axis picks the persona card; a flat profile falls back to the balanced card.

**Determinism.** The same seed, the same MBTI type and the same option sequence always produce the same life and the same persona card.

## 5. Persistence format

### 5.1 The current life — `vl_save()` / `vl_load()`

The 512-byte save is written field by field rather than by copying the struct, because the host compiler and the Xtensa compiler may disagree on struct padding. A byte-explicit format keeps a save portable between the host test and the device.

| Offset | Field |
|--------|-------|
| 0 / 4 | magic / version |
| 8 / 12 | seed / rng |
| 16 | flags (64-bit) |
| 24 / 32 | seen[0] / seen[1] — the played-node bitmap |
| 40 | seen[2] — the chain progress, four bits per chain |
| 48 | current node |
| 50..55 | turn, ended, age, dynasty, family, talent |
| 56 / 64 | stats[4] / scores[6] |
| 76 | the MBTI type |
| 81 | history[16], 13 bytes per record |
| 289 | CRC32 over the body |

A single flipped bit is rejected by the CRC.

### 5.2 The archive — `verse_archive`

`verse_archive_record_t` holds up to twelve finished lives, each with its seed, serial, ending index, MBTI type and summary line. It uses the same A/B protection as the A1 identity store:

- `magic` / `version` — format guard;
- `sequence` — newest-slot selection with wraparound comparison;
- `count` / `next_serial` — how many entries exist, and the serial for the next life (serials are never reused, even after a clear);
- `crc` — CRC32 over the record.

The two slots alternate: a write goes to the slot the loaded record did **not** come from, so a power loss during the write leaves the previous copy intact. A corrupted newest slot falls back to the other one; when both are corrupted the load reports "not found" and hands back an empty archive rather than a fabricated one.

## 6. Host verification

```
verse life: PASS
verse archive: PASS
verse app text: PASS
```

`tools/validate.sh --static` builds and runs all three suites with `-Wall -Wextra -Werror`. The glyph gate was extended to cover `components/verse_life` and `components/verse_archive`, because the verse text lives in a component rather than under `main/` and would otherwise escape the coverage check.

The suites cover what the review decision required: deterministic replay, save/load round-trip and CRC rejection, content validation (2-3 options per verse, at least two unconditional, chain prerequisites that resolve, no dead-end), the sixteen MBTI types without overflow, an empty MBTI using the neutral default, and the privacy assertions.

## 7. Open items

- **The verse set is 15 poems, not 60-100.** The budget decision in issue #10 asked for a proven engine and UI first. Extending the set is a content-only change: add rows to `VL_EVENTS` and keep the same shape.
- **The cloud sync path is not implemented.** The Settings page renders the manual entry, but no request is sent yet. The offline set is authoritative for v0.1.0, and a sync failure must leave it intact.
- **The dynamic-verse path through the high-resource board is a design commitment, not code.** The board is the gateway to 106; the badge keeps only `PASSPORT_ENTRY_URL`. This lands with the board link work in issue #12.
- **Device tests are pending.** The eight screens, the three-key flow and the 240x320 overflow have not been checked on hardware.
- **Event emission** is currently log-only; the JSONL sink still has to be wired per `event-schema.md`.

## 8. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-26 | Implementation notes: decision mapping, module layout, page flow, engine rules, persistence format, host verification, open items |

*Last updated: 2026-12-26 · branch `feat/verse-life`*
