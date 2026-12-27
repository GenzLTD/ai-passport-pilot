<p align="right">
  <a href="ntag-card-tool-implementation.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# NTAG213 Card Tool Implementation Notes v0.1.0

> **Status:** Implemented (host-verified) · branch `feat/ntag-card-tool`
> **Spec:** [`ntag-writing-spec.md`](ntag-writing-spec.md) v0.1.0
> **Review:** issue #8 — the tool was scoped there before implementation started

This document records how the issue #8 decision landed in code, and what remains unverified.

## 1. Decision → code mapping

| # | Decision | Where it lives |
|---|----------|----------------|
| 1 | Naming a technical owner is what the jobfair scene needs before it can close; the final entry URL and the consent wording remain product items | `tools/ntag_card.py`; the open entry-URL item is in `ntag-writing-spec.md` §4 |
| 2 | Follow the `ancient-life` release discipline: a manifest records what was written, with a size and a digest | `tools/ntag_card.py` writes `manifest.json` with `fields`, `ndef.size` and `ndef.sha256` |
| 3 | No code, image or font is copied from the reference project, because that project carries no LICENSE | The tool is written from scratch; only the manifest *shape* is referenced |

## 2. Why the payload is not re-implemented in Python

The obvious way to write this tool is to build the NDEF bytes in Python. That
would create a second implementation of the format, and the two would drift:
the tag would carry one URL while the badge displays another.

Instead the tool compiles the firmware's own module, `components/passport_card`,
for the host and calls `passport_card_build_ndef()`. There is exactly one
implementation of the format, so the written bytes and the displayed bytes
agree by construction.

The host test asserts the exact byte sequence:

```text
d1012055046170692e737a62616f6c656e742e636f6d3f73686f72745f69643d64656663
```

The helper is cached in the system temporary directory, keyed by the source
stamps of the helper and of the card module, so a batch of cards does not
recompile it for every card.

## 3. The manifest

```json
{
  "version": 1,
  "fields": {
    "entry_url": "https://api.szbaolent.com",
    "short_id": "defc"
  },
  "ndef": {
    "file": "ndef.bin",
    "size": 36,
    "sha256": "2bdef3d940cc3a5d80daedfa30a8b1fc4520d0150fee6a2212cb61fef1c0d110"
  }
}
```

`fields` may only hold `entry_url` and `short_id`. `verify` refuses a manifest
that carries anything else, so a forbidden field can never enter one.

`verify` rebuilds the payload from the manifest fields and compares the
digest, the size and both fields. It rebuilds rather than trusts, so a
tampered manifest fails the check too.

The payload is parsed back after it is built, and the parsed fields must equal
the requested fields. A manifest can therefore never claim more than the tag
actually carries.

## 4. Commands

```sh
python3 tools/ntag_card.py build --short-id defc --out build/cards/defc
python3 tools/ntag_card.py verify --manifest build/cards/defc/manifest.json
```

`build` writes `ndef.bin` and `manifest.json` into the output directory.
`verify` exits non-zero and explains the mismatch when a card does not match
its manifest.

## 5. Host verification

```
Ran 12 tests
OK
```

`tests/test_ntag_card.py` covers the payload format and its byte-for-byte
match with the firmware, the parse round-trip, the rejection of malformed
payloads, the field guard, and the four manifest rejection cases: a forbidden
field, a wrong digest, a wrong size and an unknown version.

The suite runs inside `tools/validate.sh --static`.

## 6. Open items

- **The write-back read step is a procedure, not code.** The tool verifies a manifest against a payload file; the operator still has to read the tag back into that file. A reader helper for the common NFC writers would remove that manual step.
- **The legal review gate was removed on 2026-12-27**, by owner decision; the tracked issue #8 was closed the same day. The final entry URL and the consent wording remain product items and are not affected by this tool.
- **The batch layout is a convention.** One manifest per card, named by short ID, kept with the shipment record. A directory layout convention would be more explicit.
- **Device tests are pending.** No card has been written and read back on hardware through this tool.

## 7. Version history

| Version | Date | Change |
|---------|------|--------|
| v0.1.0 | 2026-12-26 | Implementation notes: decision mapping, the single-implementation rule, the manifest shape, commands, host verification, open items |
| v0.2.0 | 2026-12-27 | The legal review gate was removed by owner decision; the final entry URL and the consent wording are recorded as product items |

*Last updated: 2026-12-27 · `master`*
