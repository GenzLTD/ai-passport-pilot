<p align="right">
  <a href="ntag-writing-spec.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# NTAG213 Entry Card Writing Spec v0.1.0

> **Status:** Draft · for jobfair check-in secondary development
> **Contract:** `contracts/jobfair-checkin-v1.json` (branch `feat/jobfair-checkin`)
> **Hardware fact:** `docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md` §3.2 — the NTAG213 is a passive NFC tag with **no MCU-facing BSP API**. Firmware cannot write the tag.

## 1. Scope and boundary

In the jobfair scene the AI Passport acts as a `middle_access_card`: it shows the
arrival entry URL and a short ID, and holds no login token and no resume. The tag
is written on the **provisioning side** (phone NFC app or writing station), not by
the ESP32-C3 firmware.

Firmware responsibilities (implemented in `main/identity_app.c`, `PAGE_ENTRY`):

- Display `entry_url` + NVS-persisted `short_id` on the boot screen.
- Build and validate the exact NDEF payload via `components/passport_card` and log
  the two provisioning fields for the writing tool.

Provisioning-side responsibilities (this spec):

- Write exactly one NDEF URI record containing **only** `entry_url` and `short_id`.
- Never write any forbidden field.

## 2. Allowed / forbidden fields

| Side | Fields |
|------|--------|
| `ntag_allows` | `entry_url`, `short_id` |
| `ntag_forbids` | `token`, `resume`, `school`, `major`, `gender`, `grade`, `portrait` |

`short_id` is a **correlation handle / lookup key**, not an authentication
credential. Format `^[A-Za-z0-9]{4,32}$` (4-hex compatible). A static short ID
cannot resist tag cloning; NTAG 424 DNA would be a later layer.

## 3. NDEF layout (single URI record)

NTAG213 user data area is 144 bytes. Use one short NDEF URI record (Well-Known
Type `U`, `0xD1 0x01 <len> 'U' <scheme> <body>`):

- URI scheme prefix: `0x04` = `https://`, `0x03` = `http://`
- URI body: `<entry_url_without_scheme>?<short_id>` (or `&short_id=` if the URL
  already has a query), where `short_id=<value>` is the **only** appended field.

Example (`entry_url = https://api.szbolent.com`, `short_id = defc`):

```text
URL in tag: https://api.szbolent.com?short_id=defc
```

`components/passport_card` provides `passport_card_build_ndef()` and
`passport_card_parse_ndef()`; the parser rejects any record carrying extra fields
such as `token` or `resume`.

## 4. entry_url parameter

`contracts/jobfair-checkin-v1.json` does not pin the exact check-in page path.
Firmware defaults `PASSPORT_ENTRY_URL` to `https://api.szbolent.com` (the 106
real-device base) and allows build-time override:

```sh
-DPASSPORT_ENTRY_URL="https://<final-entry-path>"
```

**Open item:** product must confirm the final entry URL before real-device
provisioning. The legal review gate for account, consent, entrance notice and
aggregate fields was removed by the owner decision on 2026-12-27; the tracked
issue #8 was closed the same day.

## 5. Writing tool and manifest

`tools/ntag_card.py` is the host-side tool that produces the bytes for a card
and the manifest that records what was written.

```sh
python3 tools/ntag_card.py build --short-id defc --out build/cards/defc
python3 tools/ntag_card.py verify --manifest build/cards/defc/manifest.json
```

`build` writes two files into the output directory:

| File | Content |
|------|---------|
| `ndef.bin` | The exact NDEF payload to write to the tag |
| `manifest.json` | The fields written, the payload size and the payload SHA-256 |

The manifest records only `entry_url` and `short_id`. The tool refuses a
manifest that carries any other field, so a forbidden key can never enter one.

**The payload is not re-implemented in Python.** The tool compiles the same C
module the firmware uses, `components/passport_card`, for the host and calls
`passport_card_build_ndef()`. There is one implementation of the format, so the
written bytes and the bytes the device displays cannot drift apart. The host
test asserts the exact byte sequence.

**Verification after writing.** After the tag is written, read it back and
compare it against the manifest:

1. read the NDEF payload from the tag;
2. run `verify --manifest <manifest.json>`, which rebuilds the payload from the
   manifest fields and compares the digest, the size and the two fields;
3. a mismatch means the card is defective and must not be shipped.

`verify` rebuilds from the manifest rather than trusting the manifest, so a
tampered manifest fails the check as well.

## 6. Verification

```sh
./tools/validate.sh --static    # includes test_passport_card and test_ntag_card
```

Device provisioning fields printed on boot (`NTAG213 provisioning fields ...`)
must match what the writing tool writes to the tag. The manifest gives a third
record of the same two fields, so the three can be compared directly.

## 7. Batch discipline

For a batch of cards, keep one manifest per card, named by its short ID, and
keep them with the shipment record. A manifest is the evidence that a specific
card carries a specific entry URL and short ID.

The serial is never reused: the archive in `components/verse_archive` applies
the same rule to the lives it stores, so a card and a life can be traced
without an identifier that repeats.

---

Provisioning contract for the jobfair middle-access card.