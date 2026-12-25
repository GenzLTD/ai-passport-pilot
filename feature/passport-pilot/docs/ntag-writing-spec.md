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

**Open item:** product / legal must confirm the final entry URL before real-device
provisioning. Legal review for account, consent, entrance notice and aggregate
fields remains `required`.

## 5. Verification

```sh
./tools/validate.sh --static    # includes test_passport_card host test
```

Printed provisioning fields on device boot (`NTAG213 provisioning fields ...`)
must match what the writing tool writes to the tag.

---

Provisioning contract for the jobfair middle-access card.