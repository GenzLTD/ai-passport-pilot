<p align="right">
  <a href="verse-life-spec.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Verse Life — MBTI x Poetry Main Scene Spec v0.1.0

> **Status:** Draft · for member review
> **Branch:** `feature/passport-pilot`
> **Positioning:** AI Passport's **primary gamification scene** — an offline-first life simulation that fuses MBTI personality profiling with classical Chinese poetry, built on the proven data-driven engine of `ai-passport-ancient-life`.
> **Core idea in one sentence:** Live one life through classical verses; your choices shape a personality profile and unlock the poem that best describes you.

---

## 0. Why this scene

106 (`api.szbolent.com`) already hosts two consumable content assets that fit a badge naturally:

| Asset | 106 implementation | Role in Verse Life |
|-------|--------------------|--------------------|
| Poetry library | `GET /v1/poetry/*` (search, browse, random, stats, authors, `<id>`), SQLite `poems` table + ChromaDB `poetry_full` | Episode content: each turn is framed by a verse (dynasty, author, theme, content) |
| MBTI | `POST /v1/mbti` (needs consent `mbti_analyze`), `consent.py` `profile_share`, `driver_profiles.show_mbti`, GFCC `personality_beacon` | Personality layer: seeds the run, then is reflected back as a closing "persona verse" |

The engine, archive, and quality discipline come from `D:\ai-passport-projects\ai-passport-ancient-life` ("This Life in a Scroll", v0.3.3-audio7). Its design is a strong fit:

| Reusable kernel | `ancient-life` implementation | Adaptation here |
|-----------------|-------------------------------|-----------------|
| Data-driven event engine | `LifeEvent` + `LifeOption` (`delta[4]`, `scores[6]`, `requires`/`excludes` bitflags, 3-step chains), `content/*.json` compiled by `tools/build_content.py` | Verse nodes generated from curated poem data; options carry stat deltas and 6-axis tendency scores |
| Numeric profile to ending and collectible | 4 stats + 6 `scores` -> 16 endings + 12 artifacts (`weights[6]` + `available_year` gate) | 6-axis profile -> a "persona verse / poet card" collectible, unlocked and viewable |
| Multi-life archive and deterministic save | `LifeArchive` 12 past lives, A/B snapshot, xorshift32 seed replay, serial never reused, 13th-life confirm-replace | "My Verse Scroll" — repeatable, reproducible journeys with per-life serial and review |
| Content and font gate | `validate_content.py`, `build_fonts.py`, `tools/validate.sh`, 512-byte save with CRC32 | Same offline host checks plus CJK glyph coverage and layout bounds |

**Decision (owner-approved):** offline curated first; cloud sync is an occasional pull from Settings, not a runtime dependency. This fused MBTI + poetry project is the primary gamification scene for AI Passport.

---

## 1. Scope and boundaries

**In scope (v0.1.0):**

- Offline curated poem set compiled into firmware as C constants (no network needed to play).
- Deterministic life simulation with MBTI-seeded starting tendency and poetry-framed turns.
- Persona verse / poet card unlock, "My Verse Scroll" multi-life archive (NVS, A/B snapshot + CRC).
- Settings menu action to pull and refresh the curated poem set (and optional MBTI/profile) from 106 when connected.

**Explicitly out of scope:**

- No AI poem generation on device or cloud; content is curated classical verses only.
- No login token, resume, avatar, phone number, or talent profile on the badge or in NTAG213.
- No NTAG213 writes: the tag stays `entry_url` + `short_id` per `ntag-writing-spec.md`.
- No real-time dependency on 106; an empty poetry library on 106 does not block play.
- No psychological diagnosis: MBTI is entertainment / self-reference, matching the server `notice`.

---

## 2. Data source strategy

### 2.1 Offline curated set (primary)

A curated subset of classical poems is committed as JSON content and compiled into a C constant table by a host build script (mirroring `ancient-life/tools/build_content.py` and `tools/build_assets.py`). Target: 60-100 well-known verses spanning the four dynasties and the themes used by the engine, so each life has enough variety without exceeding Flash.

### 2.2 Occasional cloud sync (Settings)

From Settings, the user can trigger a manual "Sync poem set / profile" action. When online and connected to 106:

- `GET /v1/poetry/browse` or `/random` / `/stats` refreshes the curated pool; only allow-listed fields (`title`, `author`, `dynasty`, `theme`, `content`) are accepted and char-validated against the device font before storing.
- Optional: `POST /v1/mbti` and `profile_share` state stay on the server; the badge stores only the resulting 4-letter type and, if the user opted in, displays it. Raw self-description text, `personality_detail`, and `career_match` are never stored on device.
- Sync is user-initiated and best-effort; failure leaves the offline set intact. No background polling, no push, no always-on Wi-Fi.

### 2.3 Fields and privacy boundary

| Field | On device | NTAG213 | 106 |
|-------|-----------|---------|-----|
| `short_id` | Yes (A1 store) | Yes (lookup key) | Yes |
| Curated poem text | Yes (compiled) | No | Yes (source) |
| MBTI 4-letter type | Yes (only if opted in) | No | Yes (consent-gated) |
| MBTI dimensions / persona verse | Derived locally | No | Optional |
| Raw MBTI text / detail / career_match | **No** | No | Server only |
| Resume / avatar / phone / talent profile | **No** | No | Not used by this scene |

---

## 3. Gameplay design

### 3.1 Loop

1. **Prologue**: choose a dynasty / family background (adapted from `catalog.json` four dynasties and four families) and one talent; optionally attach the user's consented MBTI type as an initial tendency bias.
2. **Turn (about 12-16 per life)**: a verse is presented as the situation for this stage of life. Two or three options (e.g. "compose / serve / wander") adjust 4 stats (`health`, `money`, `learning`, `relations`) and 6 tendency axes (`scholar`, `artisan`, `trader`, `kind`, `humor`, `explorer`), and may set flags that unlock a 3-step verse chain.
3. **Ending**: when the life ends, the 6-axis profile selects a "persona verse / poet card" (a curated poem + poet that best matches the life), plus a closing summary.
4. **Verse Scroll**: the finished life is archived as one entry in "My Verse Scroll"; the user can review any past life's summary and persona verse. Deterministic seed replay guarantees the same life can be reproduced.

### 3.2 MBTI integration (both directions)

- **Input**: the 4-letter type maps to a small initial bias on the 6 axes (e.g. `N` toward `scholar`/`explorer`, `F` toward `kind`, `E` toward `humor`/`relations`), making each personality start with a distinct flavor. When no MBTI is set, a neutral default is used — MBTI is optional, never required.
- **Output**: at the ending, the 6-axis profile is mapped back to a 4-letter "life MBTI" and a persona verse. This gives the user a playful mirror ("the life you lived reads like an INFP verse") without claiming clinical accuracy.
- **Consent**: MBTI display follows `mbti_analyze` / `profile_share`; the badge never broadcasts it by default.

---

## 4. Page flow and keys

| Page | UP / DOWN | OK (short) | OK (long) |
|------|-----------|------------|-----------|
| Cover | Move Continue / New Life / Scroll / Settings | Select | - |
| Prologue (dynasty, family, talent, optional MBTI) | Move selection | Confirm step | Back |
| Verse turn | Move option | Choose option | Pause menu |
| Result / verse reveal | - | Continue | - |
| Ending / persona verse | - | Unlock card | Back to cover |
| My Verse Scroll | Browse past lives | Review selected | Back |
| Settings | Sync now / sound / backlight | Execute (sync needs confirm) | Back |

- Three keys only (UP / DOWN / OK), matching the hardware constraint.
- 60 s idle dims the backlight; first key wakes without selecting (same discipline as `zhedie-beijing`).
- Every page uses the CJK 16 font; the check gate rejects missing glyphs and out-of-bounds text.

---

## 5. Data structures (pure C, host-testable)

Mirroring `ancient-life/components/game/include/life.h` and `life_archive.h`, all logic is independent of ESP-IDF / LVGL:

```c
#define VL_MAX_TURNS      16
#define VL_SAVE_BYTES     512
#define VL_SCROLL_MAX     12
#define VL_SCROLL_BYTES   2432

typedef struct {
    const char *label, *result, *memory;
    int8_t delta[4];       /* health, money, learning, relations */
    int8_t scores[6];      /* scholar, artisan, trader, kind, humor, explorer */
    uint64_t set;
    int8_t min_stat;
    uint8_t min_value, risk;
} VlOption;

typedef struct {
    const char *id, *title, *poem, *author, *dynasty, *theme;
    uint8_t min_age, max_age, scene;
    int8_t chain;          /* -1 ordinary, 0..11 chain */
    uint8_t step;
    uint64_t requires, excludes;
    VlOption options[3];
} VlVerseEvent;

typedef struct {
    const char *poem, *author, *dynasty;
    int8_t weights[6];
    const char *reason;
} VlPersonaCard;

typedef struct {
    uint32_t rng, seed;
    uint64_t flags, seen[3];
    uint16_t current;
    int16_t stats[4], scores[6];
    uint8_t dynasty, family, age, turn, ended, talent;
    char mbti[5];          /* optional 4-letter type + NUL, empty if unset */
    VlRecord history[VL_MAX_TURNS];
} VlState;
```

Core API (pure C11, host unit tests):

```c
void vl_new(VlState *s, uint32_t seed, const char *mbti);
const VlVerseEvent *vl_event(const VlState *s);
bool vl_choose(VlState *s, unsigned option);
bool vl_advance(VlState *s);
unsigned vl_ending(const VlState *s);
const VlPersonaCard *vl_persona_card(const VlState *s);
void vl_summary(const VlState *s, char *out, size_t size);
bool vl_save(const VlState *s, uint8_t out[VL_SAVE_BYTES]);
bool vl_load(VlState *s, const uint8_t *data, size_t size);
```

---

## 6. Host test and gate

Add to `tools/validate.sh --static` and content checks:

- Deterministic replay: same `seed` + `mbti` + option sequence -> identical `VlState` and persona card.
- Save/load round-trip and CRC32 corruption rejection (mirroring `ancient-life/tools/test_host.py`).
- Content validation: every verse has 2-3 options, at least two unconditional, chain prerequisites resolve, no dead-end, glyph coverage against the CJK 16 font.
- MBTI bias bounds: 16 types map without overflow; empty MBTI uses neutral default.
- Privacy assertions: no forbidden field in compiled content or sync payload; NTAG NDEF stays `entry_url` + `short_id`.

---

## 7. Integration with 106 and existing modules

| Module | Reuse / relation |
|--------|------------------|
| `components/passport_card` | Unchanged; NTAG213 stays `entry_url` + `short_id` |
| `components/identity_store` (A1) | Store `short_id` and optional MBTI type |
| `main/identity_app.c` | Existing `PAGE_ENTRY` remains the boot screen; Verse Life added as a selectable play, not replacing check-in |
| 106 `/v1/poetry/*` | Optional content source for Settings sync; curated set is authoritative offline |
| 106 `/v1/mbti` + `consent.py` | Optional MBTI source, consent-gated, raw text never on device |

---

## 8. Review points for members

1. Approve Verse Life as the **primary gamification scene** fusing MBTI + poetry, with `PAGE_ENTRY` check-in preserved as the mandatory boot path.
2. Approve **offline curated first + occasional Settings sync** as the data strategy.
3. Confirm the persona-verse / "My Verse Scroll" collectible model (adapted from `ancient-life` artifact + archive) and the MBTI bi-directional mapping.
4. Confirm the content license boundary: curated verses are public-domain classical poetry; any modern annotations or translations follow the same license discipline as `ancient-life/docs/content-schema.md`.

---

Draft for GenzLTD organization review. See `stance-compass-spec.md`, `ntag-writing-spec.md`, and `event-schema.md` for related privacy and event contracts.
