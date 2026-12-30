<p align="right">
  <a href="106-gateway-consensus-proposal.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# 106 Mothership ↔ M5 StickS3 Gateway ↔ AI Passport — Integration Consensus Proposal v0.1.2

> **Status:** Proposal · for member review and consensus
> **Scope:** architecture and delivery order for `ai-passport-pilot`, `m5stack-cores3-lite`, `looma-zervi` / 106, and the HarmonyOS companion (`ImartOS`)
> **Related:** [three-layer-role-contract.md](three-layer-role-contract.md), [device-access-spec.md](device-access-spec.md), [ntag-writing-spec.md](ntag-writing-spec.md), [pilot-gate.md](pilot-gate.md)

## 1. Why this proposal exists

Recent iteration produced several valid components, but also produced a wrong
impression that the badge can be delivered as an offline toy and that 106 has
no place to receive device traffic. Both impressions are incorrect.

This document records the facts verified on 2026-12-26 and proposes one
agreed path so that future reviews do not diverge again.

## 2. Verified facts (read-only probe)

### 2.1 106 is a dual-service mothership

- Nginx on port 443 routes `/v1/*` to `looma-zervi` on port 5200 and `/circle/`
  to `gfcc-kernel` on port 5211.
- `https://api.szbolent.com/circle/` returns `200` (GFCC circle scene is live).
- Jobfair check-in routes exist: `/v1/jobfair/check-in/visitor` returns `400`
  (validation error, not `404`); the other passport endpoints are present.
- `https://api.szbolent.com/v1/poetry/browse` returns `200` with a large live
  poetry set (77,675 items at probe time).
- The device-side result endpoint used by the Harmony page,
  `GET /v1/device-link/result?kind=jobfair.checkin&short_id=defc`, currently
  returns `404`; it is a missing adapter endpoint, not evidence that 106 lacks
  a device channel.
- **Probed again 2026-12-27:** `GET /v1/jobfair/passport/view?short_id=defc`
  now returns `200` with a `result_show`-shaped body:
  `{"headline":"<no check-in record found>","kind":"jobfair.checkin",
  "lines":[],"status":"empty","ttl_s":30}`. The limits hold — `kind` is in
  the whitelist, `headline` is 7 characters, `lines` is empty, `ttl_s` is 30.
  `short_id` validation matches `^[A-Za-z0-9]{4,32}$`: `PASSPORT-defc`
  returns `400`, while `defc` / `DEFC` / `a1b2c3` return `200`. The legacy
  `/v1/device-link/result` still returns `404`, which is why the gateway
  keeps it as a fallback.

### 2.2 Mothership building blocks already exist

- `looma-zervi` schema contains `device_credentials`, `device_challenges`,
  `device_counter`, `pop_replay`, `signal_ingest`, `signal_outbox`, and
  `signal_dlq`.
- `contracts/gfcc/registry.v1.json` defines the `gfcc.terminal` mode with
  `accepted_verifiers = [ethos, zervi-auth]`.
- `thomas_core/invitation/{engine,pop}.py` implements enroll + HMAC proof of
  possession (PoP) + counter rollback protection + jti replay protection.
- `resume /ingest` already records the "DemoPeter terminal -> Looma
  thin-ingest path" precedent.
- Signal endpoints (`/v1/signals/content`, `/v1/game/signal-ingest`) currently
  return `501 signal_layer_not_configured`; secrets are not configured and the
  `signal_type` enum does not include jobfair types yet.

### 2.3 Device and gateway state

- `device_link_session.c` already whitelists `result_show` kinds
  `jobfair.checkin`, `jobfair.nearby`, and `device.status`; the display
  contract is headline <= 24 chars, up to 3 lines of <= 20 chars, status <= 16
  chars, TTL 30-600 s.
- `components/board_link` defines the transport-independent layer, and
  `board_link.h` states "authority stays on 106" and
  `BL_ROLE_GATEWAY` aggregates badges toward 106. This is the same architecture
  described in `device-access-spec.md`.
- ~~Current firmware boots `verse_app` only and does not call
  `passport_link_start()`; the old `identity_app.c` did. BLE advertising is
  therefore not active in the latest build and the Harmony companion cannot
  discover the badge.~~ **(fixed by PR #20)** `passport_link_start(s_short_id)`
  is back in `verse_app_start()`, and the new static contract
  `tests/test_link_start_contract.py` guards against losing it again; COM5
  hardware verification is still outstanding.
- Current M5 firmware is still a BLE peripheral advertising a `Passport-*`
  identity; it is not yet a WiFi/BLE gateway. The ESP32-S3 hardware supports
  WiFi + BLE, so this is an implementation gap, not a hardware limit.
- `PASSPORT_ENTRY_URL` defaults to bare `https://api.szbolent.com`; from 106,
  `/` returns `403`, `/j/<uuid>?short_id=defc` returns `404`, `/health` returns
  `200`. The URL written to NTAG today does not resolve to a check-in page.

## 3. Consensus decisions proposed for review

| # | Decision | Meaning |
|---|----------|---------|
| D1 | Networked AI is the primary product loop | Offline content is a fallback, not the product. |
| D2 | Keep four roles separate | 106 holds authority and the cloud AI; M5 is the gateway, the **AI carrier tier** and the rich-interaction hub; AI Passport is the low-power identity/proximity terminal plus the offline persona fallback; Harmony handles account and long-form orchestration. **The authority does not move down**: a tier may shape, compress, cache or style a result, but it may not decide a fact; M5 participation must be measurable (see `three-layer-role-contract` section 2.2). |
| D3 | The badge does not connect to 106 directly | It consumes `result_show` from the gateway (M5) or Harmony link; this is a design choice for power/security, not a prohibition on networking the system. |
| D4 | L-C (gateway -> 106) is a first-class deliverable | The proposal treats 106 integration endpoints and the gateway as required deliverables in this order. |
| D5 | One wire path | Reuse `device-link-v1` framing and `result_show` display contract; do not invent a parallel protocol for each play. |
| D6 | Degradation is visible | `offline` on the badge when no link; `degraded` on the gateway when 106 is unreachable; never present stale data as live. |
| D7 | Privacy boundary stays | No login token, resume, phone, school, major, gender, grade, or portrait on the badge or NTAG; only `short_id` / `entry_url` and summary display lines. |
| D8 | Freeze new parallel plays until the golden path is green | New play branches do not replace `main.c` boot until the end-to-end loop below is verified on hardware. |

## 4. Four open seams and owners

| Seam | Current state | Target | Acceptance |
|---|---|---|---|
| 1. Entry URL | `PASSPORT_ENTRY_URL` points to bare host; `/j/` 404 | Add `/j/<event_id>?short_id=` landing page on 106 and compile-time override on badge | `curl` returns 200/302; invalid short_id/closed event has explicit page; real event works |
| 2. Result adapter | **Delivered.** 106's `GET /v1/jobfair/passport/view?short_id=` returns `200` with a body already shaped for `result_show` (`kind=jobfair.checkin`, `headline` <= 24 chars, `lines` <= 3 x 20 chars, `status` <= 16 chars, `ttl_s` 30-600); probed 2026-12-27. The badge-side display was confirmed on real hardware 2026-12-31: three badges under one gateway, 18/18 fetches each over 180 s, zero degraded. Legacy `/v1/device-link/result` is still `404` — that is the reason the fallback chain is kept | No converter is needed: the gateway forwards the whitelist fields as-is and the endpoint stays read-only | Response validates against display limits; badge shows check-in/matching summary |
| 3. Signal layer | 501 `signal_layer_not_configured`; enum lacks jobfair | Configure secrets and extend `signal_type` only when device-originated signals are needed | Authenticated signal round-trip with replay/idempotency test |
| 4. Device credential | Looma uses HMAC PoP (`THOMAS_DEVICE_HMAC_KEY`); device-auth draft uses P-256 | Choose one verifier for the first gateway integration | Gateway can call protected endpoint without a user login; replay/rollback rejected |

## 5. Proposed interfaces (Phase 1 and Phase 2)

### 5.1 `/j/<event_id>?short_id=<id>`

- `GET` page served by looma (or nginx -> looma) for humans opening the URL
  from a phone or NTAG.
- Validate `event_id` and `short_id` (`^[A-Za-z0-9]{4,32}$`); never accept
  token, resume, or profile fields in the query.
- Page shows event context and an explicit user action that calls
  `POST /v1/jobfair/check-in/visitor` (or login/bind flow); opening the page
  alone must not silently create a database row.
- Badge firmware uses a compile-time `PASSPORT_ENTRY_URL` override so the NTAG
  payload is the real landing URL plus `short_id`.

### 5.2 `GET /v1/jobfair/passport/view?short_id=<id>`

**Status: shipped and probed on 2026-12-27; badge-side display confirmed on
real hardware 2026-12-31.** The endpoint returns `200` with a body that
already satisfies the limits below. The end-to-end check on a real badge is
done as well: three badges (`BP01A7K2` / `BP02C9M4` / `BP03DEFC`) under one
M5 gateway, 180 s of continuous operation, 18/18 fetches per badge, zero
degraded responses, zero badge-initiated disconnects.

- Returns a small JSON object already shaped for `result_show`:
  `kind = "jobfair.checkin"`, `headline` <= 24 chars, `lines` <= 3 x 20 chars,
  `status` <= 16 chars, `ttl_s` in 30-600.
- Content is derived from existing check-in/bind/match state; a missing or
  invalid check-in returns an explicit empty/degraded state, not fabricated
  data. The probe confirmed this: an unknown `short_id` returns
  `status = "empty"` with an empty `lines`, not invented content.
- No PII beyond the agreed display summary. First version can be rate-limited
  and read-only; protect it with gateway credential when seam 4 is resolved.
- The M5 gateway (or Harmony debug page) calls this endpoint and forwards the
  payload to the badge as `result_show`.
- An invalid `short_id` shape is rejected with `400`, matching the
  `^[A-Za-z0-9]{4,32}$` rule in section 5.1.

## 6. Delivery order

1. **Phase 1 (P0, lowest cost):** ship `/j/` landing page and align
   `PASSPORT_ENTRY_URL`; verify from 106 and from a real phone/NTAG.
2. **Phase 2 (P0):** ~~ship `/v1/jobfair/passport/view`~~ **shipped** —
   probed 2026-12-27, returns `200` with a `result_show`-shaped body whose
   limits hold. ~~verify a visible `result_show` summary on the badge~~
   **verified 2026-12-31** — three badges under one M5 gateway, 180 s of
   continuous operation, 18/18 fetches per badge, zero degraded responses
   and zero badge-initiated disconnects; the badge screen shows the
   summary. The M5 gateway (m5stack-cores3-lite PR #1) and the Harmony
   page (ImartOS PR #3) both call this endpoint now and fall back to the
   legacy `/v1/device-link/result`, which still returns `404` — that
   fallback is the reason the chain is kept.
3. **Phase 3 (P0):** ~~restore BLE link advertising in the badge boot path~~
   (landed by PR #20, hardware check pending); turn M5 into a gateway: the
   **board-side transport is still to be chosen** (both candidates and their
   costs are in section 8, question 2), and the gateway side has to carry
   multi-badge aggregation, the 106 outbound connection and the AI carrier
   tier at once; run three consecutive golden-path demos. **The first
   end-to-end business acceptance scenario is the six-domain scene**: touch,
   board link, 106 draws a verse for the theme or an AI half-verse, Harmony
   offers three answers, the choice is written back to 106 as a cross-gate
   echo. When 106 is unreachable the loop still closes, but it closes
   degraded (`degraded` / `offline`); a static answer is never passed off as
   a live echo.
4. **Phase 4 (P1):** choose HMAC PoP vs P-256 device credential, configure
   signal secrets only when signals are needed, and add the Harmony
   long-content/account view.

## 7. Golden-path acceptance

A run counts only when all of these hold on real hardware:

1. Badge boots to the entry card and advertises the device-link service.
2. Badge is discoverable by M5 or Harmony and completes `hello`/`hello_ack`.
3. M5 fetches content from 106 (or Harmony fetches and sends it) and the badge
   receives a valid `result_show`.
4. The visible badge screen shows the agreed 3-line summary; 106 logs show the
   corresponding request; M5/Harmony shows the rich view.
5. Offline tests: stopping the gateway makes the badge show an offline marker;
   stopping 106 makes the gateway show degraded; stale data is not shown as
   live.
6. Privacy check: no forbidden fields appear in the badge, NTAG, or display
   payload.

The run must succeed three times consecutively before calling the system
deliverable.

## 8. Questions for reviewers (blocking decisions)

1. Credential verifier: enroll the gateway into looma's existing HMAC PoP
   system, or expand looma to verify P-256 device credentials from
   `device-access-spec`?
2. **Board transport and networking for the MVP.** This is not a "BLE or
   WiFi" routing question — the routing choice alone is not the shortcut;
   moving the networking questions out of the document is. Three things have
   to be settled: **(a) who is the AP** — there is no reliable router on site,
   so does M5 run a SoftAP as the local hub, or does the badge join a public
   WiFi network? **(b) how does the PSK reach the badge** — baked in at
   factory (conflicts across several M5s), or written to NVS on site (by
   whom: the card-provisioning flow, a phone)? **(c) the concurrency
   limit** — the 8-slot hub is a paper number, and M5 has to run SoftAP,
   DHCP, the UDP hub, a BLE central and an STA client to 106 at once, so
   start by validating four.

   Transport candidates and their costs: **Wi-Fi station plus UDP** — the
   established direction for `components/board_link`, but both ends need a
   new transport, and the badge additionally needs provisioning and PSK
   management, with Wi-Fi and NimBLE competing for a device that has no
   PSRAM; **BLE GATT** — `board_link` is transport-independent, so the
   transport can change without redoing the protocol layer, but M5 has to
   become a central instead of a peripheral, the badge has to serve L-A as a
   GATT server while acting as the L-B peer, and BLE has no broadcast
   addressing, so `peer_addr` has to become a peer-key lookup.

   **Reviewers are asked to settle the three networking questions and how
   the transport is accepted, not to pre-select one.**
3. `/j/` URL shape: per-event path `/j/<event_id>` compiled per event, or a
   generic `/j/` page with event resolution? Who owns event id provisioning
   for NTAG batches?
4. Signal layer: confirm `signal_type` additions and secret ownership, or keep
   signals out of Phase 1-3.
5. Governance: confirm whether `pilot-gate.md` remains the commercial gate or
   is superseded for this integration track, and record the answer in the
   governance docs.

## 9. Out of scope for this proposal

- No production database migration or secret rotation in this proposal.
- No new play behaviour or UI redesign beyond the interfaces needed for the
  golden path.
- No P-256 vs HMAC implementation change until decision 1 is taken.
- No claim that the current build is deliverable before Phase 3 acceptance.

## 10. Version history

| Version | Date | Change |
|---|---|---|
| v0.1.2 | 2026-12-31 | Section 4 seam 2 (Result adapter) is marked delivered with its measured evidence; section 5.2 and section 6 Phase 2 carry the 2026-12-31 real-hardware confirmation (three badges under one gateway, 18/18 fetches each, zero degraded) instead of leaving the badge-side check open |
| v0.1.1 | 2026-12-26 | Revised per review: the section 2.3 BLE advertising defect is marked as fixed by PR #20; D2 gains M5 as the AI carrier tier, the authority does not move down, and participation must be measurable; section 6 Phase 3 drops the completed BLE restore, leaves the transport open and takes the six-domain scene as the first end-to-end acceptance scenario; section 8 question 2 becomes the three networking questions plus the transport candidates and their costs |
| v0.1.0 | 2026-12-26 | Initial consensus proposal: 106 dual-service facts, four seams, interface shapes, delivery order, acceptance and open decisions |
