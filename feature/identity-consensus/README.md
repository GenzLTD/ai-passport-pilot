<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# feature/identity-consensus

The first real playable app: **Layer 0 identity card + offline consensus score**. It references the layered model and scoring formula of an internal identity project without copying its source code (that repository has no license).

## Files

| File | Purpose |
|------|---------|
| `components/consensus/` | Pure C consensus algorithm component with no ESP-IDF/LVGL dependency; unit-testable on the host |
| `main/identity_app.c/.h` | Three app pages: IDENTITY / MY TAGS / CONSENSUS |
| `main/main.c` | App entry point; boots straight into the identity card with no demo menu |
| `main/CMakeLists.txt` | Removes demo sources and wires in the `consensus` component |

## Keys

| Page | UP/DOWN | OK short press | OK long press |
|------|---------|----------------|---------------|
| ID CARD | Switch page | Simulate a tap and compute consensus | Back to identity card |
| MY TAGS | Move tag cursor | Toggle the current value tag | Back to identity card |
| CONSENSUS | Switch page | Cycle to the next mock peer | Back to identity card |

## Algorithm

```
score  = min(value_overlap/3,1)*40 + min(interest_overlap/2,1)*30 + 30
trust  = score/2 + (mutual?30:0) + (explicit?20:0), capped 100
layer  = trust>=60 ? 2 : trust>=30 ? 1 : 0
```

The `+30` is the reference model's internal baseline; **do not describe it to users as "30% match"**. Only shared tags and the visible layer are shown externally.

## Known boundaries (skeleton stage)

- **MOCK-NFC**: the OK key drives three local mock peers; there is no real NTAG213 read/write. The replacement point is `run_tap()` in `main/identity_app.c`.
- Tags can only edit value tags; interest tags are currently fixed to AI/CODE.
- Screen copy uses ASCII to avoid missing Chinese glyphs in the Montserrat font; a Chinese UI requires a CJK font first.
- Events are only written to the serial log (`ESP_LOGI`), not to `events-*.jsonl`.
- ✅ **ESP-IDF 5.5 / ESP32-C3 build passed** (1635/1635), producing `build/FoloToy-AI-Passport.bin` (620,592 B). The merged image `build/FoloToy-AI-Passport-full.bin` was generated with SHA256 `A1C7464D7F7FD4ABAA5248AFC5EC5727660DA19F7F4196A40FF46C49D643F9D4`. Not yet flashed to real hardware.
- `components/consensus` gcc host unit tests all pass.

## Next steps

1. Wire NTAG213 read/write and replace the `run_tap()` mock with real NDEF parsing.
2. Persist event logs to `docs/assets/events-<badge_id>.jsonl` using the format in `event-schema.md`.
3. Verify on device: NFC read/write, three-key interaction, and 240×320 display overflow.
