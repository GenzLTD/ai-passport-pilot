**English** · [简体中文](jobfair-passport.zh_CN.md)

# Jobfair passport scene

Skeleton contract for secondary development. This branch does not change firmware behavior and does not authorize flashing.

Source scene writeup: project store `docs/jobfair-passport-scene.md`. Proposed wire contract: [`contracts/jobfair-checkin-v1.json`](../../contracts/jobfair-checkin-v1.json).

**Legal review is still required** before any real-device use of account, consent, entrance notice, or aggregate profile fields.

## What this scene is

A jobfair is a specific-audience, specific-scene service.

| Side | Owns | Does not own |
| --- | --- | --- |
| SaaS | Account, consent, scene services | Login token or resume on the badge |
| User terminals: mini program `planetx-miniprogram`, HarmonyOS, iOS | Login, then later services | Passport firmware |
| ai-passport | Middle access card: arrival entry and short ID | Login token, resume, check-in call |

The current `ai-passport-pilot` firmware is still the Layer-0 identity card (`PASSPORT-defc`). NFC remains MOCK. This document does not change that firmware.

## Passport and NTAG

The passport is only the middle access card.

- Show the arrival entry and the short ID.
- Hold no login token and no resume.
- NTAG holds the entry URL and the short ID only.
- Do not write school, major, gender, grade, resume, portrait, or token onto the tag.

Authorized aggregate fields `school`, `major`, `gender`, and `grade` go to SaaS only after consent and the entrance notice. They do not go onto the tag.

## Decided backend split

Real-device check-in aligns with looma-zervi on 106 (`https://api.szbolent.com`). After check-in, the authorized user uses local zervi-rust APIs for three-client services.

Local looma-zervi currently has **no** jobfair check-in route, page, or `jobfair_checkins` table. Treat 106 check-in as a **required new contract**, not an existing one. Live 106 was not verified from this Mac because `/etc/hosts` maps `api.szbolent.com` to `127.0.0.1`.

Local zervi-rust `origin/main` `0b87bd4` still has `POST /v1/jobfair/check-in`. That is a comparison contract, not the decided real-device path. That check-in still writes `jobfair_checkins` only and does not grant `jobseeker` membership.

## Interaction order

1. Arrive with phone and passport.
2. Passport shows the arrival entry and short ID.
3. Phone opens the entry. The passport does not log in.
4. Terminal logs in on 106. SaaS owns the account.
5. 106 check-in. **Not implemented on looma-zervi.** Required new contract.
6. Short-ID bind to the logged-in user. **Not implemented.** Explicit step.
7. Grant this event's `jobseeker` membership. **Not implemented as a check-in side effect.** Explicit step. Windows list only open events where the user is already `jobseeker`.
8. User grants `jobseeker_core` after the entrance notice. Consent stays on the account.
9. Terminal logs in again on local zervi-rust. The 106 session does not become the local rust session by itself.
10. Three-client later services on local zervi-rust: jobs, companies, resume, appointments where those pages exist; windows and match on all three clients.

## What each side sends

| Step | Passport | Terminal | SaaS |
| --- | --- | --- | --- |
| 2 Show | Entry URL and short ID. No token. No resume. | Nothing | Nothing |
| 3 Open | Nothing | Opens the entry URL | Check-in page. Not present on local looma-zervi. |
| 4 Login on 106 | Nothing | Mini program: SMS send-code and login. HarmonyOS / iOS: email login. | Access token and user |
| 5 Check-in | Nothing | Proposed: authenticated `POST /v1/jobfair/check-in`. Not implemented on looma-zervi. | Proposed check-in record. Not implemented on looma-zervi. |
| 6 Bind short ID | Supplies short ID for the phone to read or the user to enter | Proposed bind request. Not implemented. | Proposed short-ID to `user_id` bind. Not implemented. |
| 7 Membership | Nothing | Jobseeker terminals do not send this today. Existing write is organizer `POST /v1/jobfair/events/<event_id>/members`. | `jobfair_event_members` row with `role=jobseeker`. Check-in does not write this row. |
| 8 Consent | Nothing | Consent status, then grant `jobseeker_core` | Consent record on the user |
| 9 Local rust login | Nothing | Login again to local zervi-rust | Local access token |
| 10 Later services | Nothing | Existing jobfair and seeking calls | Windows, match, and scene data. Without step 7, this event does not appear in the window list. |

After consent and the entrance notice, the terminal may send authorized aggregate fields `school`, `major`, `gender`, and `grade` to SaaS. Those fields stay off the NTAG.

## Out of scope on this skeleton branch

- No firmware behavior change
- No flash
- No edits to PlanetX, miniprogram-1, planetx-miniprogram, looma-zervi, or zervi-rust
