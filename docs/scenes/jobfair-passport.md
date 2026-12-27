**English** · [简体中文](jobfair-passport.zh_CN.md)

# Jobfair passport scene

Current state of the secondary-development contract (updated 2026-12-27). This branch does not change firmware behavior and does not authorize flashing.

Source scene writeup: project store `docs/jobfair-passport-scene.md`. Wire contract: [`contracts/jobfair-checkin-v1.json`](../../contracts/jobfair-checkin-v1.json).

The legal review gate for account, consent, entrance notice, and aggregate profile fields was removed by the owner decision on 2026-12-27; issue #8 was closed the same day. The remaining real-device prerequisite is the product confirmation of the final entry URL.

## What this scene is

A jobfair is a specific-audience, specific-scene service.

| Side | Owns | Does not own |
| --- | --- | --- |
| SaaS | Account, consent, scene services | Login token or resume on the badge |
| User terminals: mini program `planetx-miniprogram`, HarmonyOS, iOS | Login, then later services | Passport firmware |
| ai-passport | Middle access card: arrival entry and short ID | Login token, resume, check-in call |

The current `ai-passport-pilot` firmware is still the Layer-0 identity card (`PASSPORT-defc`). NFC remains MOCK and the short ID is hardcoded as `defc`. This document does not change that firmware.

## Passport and NTAG

The passport is only the middle access card.

- Show the arrival entry and the short ID.
- Hold no login token and no resume.
- NTAG holds the entry URL and the short ID only.
- Do not write school, major, gender, grade, resume, portrait, or token onto the tag.

The short ID is a **correlation handle (lookup key)**, not an authentication credential; a static short ID cannot resist tag cloning, which would need NTAG 424 DNA. The contract allows 4-32 alphanumeric characters (compatible with the existing 4-hex form).

Authorized aggregate fields `school`, `major`, `gender`, and `grade` go to SaaS only after consent and the entrance notice. They do not go onto the tag.

## Backend split and current state

Real-device check-in aligns with looma-zervi on 106 (`https://api.szbolent.com`). After check-in, the authorized user uses local zervi-rust APIs for three-client services.

**Implemented on looma-zervi** (branch `cursor/jobfair-check-in-99d5`, commit `72a7655`, jobfair suite 71 passed, schema gate PASS):

| Route | Auth | Purpose |
| --- | --- | --- |
| `POST /v1/jobfair/check-in` | bearer | Authenticated check-in, writes `identity_type=jobseeker` |
| `POST /v1/jobfair/check-in/visitor` | none | Lightweight check-in for walk-in visitors using the ai-passport `short_id`, `user_id=NULL`; no temporary code and no family group |
| `POST /v1/jobfair/passport/bind` | bearer | Claim a visitor check-in with the same short ID after login, opening a binding session |
| `POST /v1/jobfair/passport/revoke` | bearer | Revoke the caller's session, idempotent; can target one `short_id` |

`jobfair_checkins` is in `product_schema.sql`, with `identity_type`, `short_id`, `visitor_relation` and four binding-session columns (`bind_session_id`, `bind_status`, `bound_at`, `revoked_at`). A partial unique index guarantees one `active` session per `(short_id, event_id)`. On PG, `migrate_jobfair_checkins_pg.py` adds the columns idempotently.

**First layer of the authorization bridge, three rules** (server-side anchor, because looma JWTs are stateless):

1. One-time binding: at most one `active` session per short ID per event.
2. Old session invalidated: same-user rebind is idempotent; different-user rebind marks the old session `superseded` and inserts a new check-in row to carry the new session, keeping the old row's `user_id` as history.
3. Revoke: `/passport/revoke` is idempotent; closing an event revokes all its `active` sessions and reopening does not revive them.

**Live 106 verified** over SSH (no longer an unknown): `f13d731`, gunicorn on `127.0.0.1:5200` behind Nginx; database is SQLite `/home/ubuntu/looma/data/looma.db` (81 tables + 3 views). **Check-in routes return 404 and `jobfair_checkins` is absent** — code ready, deployment pending.

The deploy target must be a merge of `72a7655` with main (`64d3967` / `origin/main` `be8a1f8`); shipping the branch alone would roll 106 back from `f13d731` past the admin console and read-only views. 106 uses SQLite, so on restart `schema_loader` creates the new table and index idempotently: **no PG migration script and no database engine change are needed**.

Local zervi-rust `origin/main` is now `7cf5ce8` (PR #62 merged; the gateway forwards `/v1/mbti` to Tatha `/v1/mbti/analyze`). It still has `POST /v1/jobfair/check-in`, which is a comparison contract, not the decided real-device path. That check-in writes `jobfair_checkins` only and does not grant `jobseeker` membership.

**Session boundary**: the 106 session does not become the local rust session by itself. Both sides use HS256 with `iss=looma` and `sub=user_id`, so aligning the terminal's `JWT_SECRET` with the 106 production value makes tokens mutually recognizable; otherwise a second login is required.

## Interaction order

1. Arrive with phone and passport.
2. Passport shows the arrival entry and short ID.
3. Phone opens the entry. The passport does not log in.
4. Terminal logs in on 106. SaaS owns the account.
5. Registered jobseeker: `POST /v1/jobfair/check-in` (bearer). **Implemented, not deployed to 106.**
6. Walk-in visitor: `POST /v1/jobfair/check-in/visitor` (no auth, anonymous bookkeeping by short ID). **Implemented, not deployed to 106.**
7. After registering or logging in, the visitor calls `POST /v1/jobfair/passport/bind` with the same short ID to open the unique `active` session; rebinding by another user supersedes the old session.
8. `POST /v1/jobfair/passport/revoke` on leaving or handing over the card; event `close` revokes sessions server-side.
9. Grant this event's `jobseeker` membership. **Still not implemented.** Check-in does not do it; this is an explicit step. Windows list only open events where the user is already `jobseeker`.
10. User grants `jobseeker_core` after the entrance notice. Consent stays on the account.
11. Terminal logs in again on local zervi-rust. The 106 session does not become the local rust session by itself; align `JWT_SECRET`.
12. Three-client later services on local zervi-rust: jobs, companies, resume, appointments where those pages exist; windows and match on all three clients.

## What each side sends

| Step | Passport | Terminal | SaaS |
| --- | --- | --- | --- |
| 2 Show | Entry URL and short ID. No token. No resume. | Nothing | Nothing |
| 3 Open | Nothing | Opens the entry URL | Check-in page (this repo does not provide one) |
| 4 Login on 106 | Nothing | Mini program: SMS send-code and login. HarmonyOS / iOS: email login. | Access token and user |
| 5 Check-in | Nothing | Authenticated `POST /v1/jobfair/check-in` | `jobfair_checkins` row with `identity_type=jobseeker` |
| 6 Visitor check-in | Supplies short ID for the phone to read or the user to enter | `POST /v1/jobfair/check-in/visitor`, no auth | `jobfair_checkins` row with `identity_type=visitor`, `user_id=NULL` |
| 7 Bind | Supplies the same short ID | `POST /v1/jobfair/passport/bind` (bearer) | Backfills `user_id`, returns `session_id` / `bind_status`; old session becomes `superseded` |
| 8 Revoke | Nothing | `POST /v1/jobfair/passport/revoke` (bearer) | Session becomes `revoked`; event `close` does this in bulk |
| 9 Membership | Nothing | Jobseeker terminals do not send this today. Existing write is organizer `POST /v1/jobfair/events/<event_id>/members`. | `jobfair_event_members` row with `role=jobseeker`. Check-in does not write this row. |
| 10 Consent | Nothing | Consent status, then grant `jobseeker_core` | Consent record on the user |
| 11 Local rust login | Nothing | Login again to local zervi-rust | Local access token (mutually recognized once `JWT_SECRET` is aligned) |
| 12 Later services | Nothing | Existing jobfair and seeking calls | Windows, match, and scene data. Without step 9, this event does not appear in the window list. |

After consent and the entrance notice, the terminal may send authorized aggregate fields `school`, `major`, `gender`, and `grade` to SaaS. Those fields stay off the NTAG.

## Remaining prerequisites for secondary development

- Deploy the merged looma build to 106 (the key blocker right now).
- Remove MOCK in firmware: replace the hardcoded `PASSPORT-defc` with a real readable short ID, show short ID + entry URL on screen, and write only `entry_url` and `short_id` to NTAG213.
- Align the terminal's `JWT_SECRET` with the 106 production value (if a second login is to be avoided).

## Out of scope for this documentation update

- No firmware behavior change
- No flash
- No edits to PlanetX, miniprogram-1, planetx-miniprogram, looma-zervi, or zervi-rust
- No 106 deployment and no production database change
