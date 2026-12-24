<p align="right">
  <a href="pilot-gate.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# AI Passport Five-Device Pilot Gate v1

> **Status:** v1 · 2026-12-18
> **Owner:** Peter
> **Branch:** `feature/passport-pilot`
> **Premise:** The firmware is open source and hardware can be purchased; the gap is not "can we flash it" but **whether anyone will pay, wear it in public, and accept compliant delivery**.
> **Related:** [event-schema.md](./event-schema.md) · `01-acceptance-checklist.md` · `02-branch-and-flashing-sop.md`

---

## 1. In one sentence

**Use five devices to validate whether a white-label identity card can make people pay, wear it in public, and keep tap-to-exchange stable enough to repurchase.** Not "how many play modes we can flash".

---

## 2. Pilot SKUs

| SKU | What is sold | Target customer (concrete first, abstract later) | Role in this phase |
|-----|--------------|--------------------------------------------------|--------------------|
| **AI Passport white-label identity card** | Factory identity card + own-brand config page + tap-to-exchange short ID/URL | 1 event organizer, 1 HR team, 1 geek community — one touchpoint each is enough | **Main battlefield · P0** |
| **Own-brand config page** (side experiment) | Browser/PWA to edit avatar, nickname, bio, and NFC content | Embedded trial within the same 3 touchpoints | **Side experiment · P2 · founder ≤4h/week** |
| **Motion interaction play** | Motion-edition shake-to-draw / motion-controller on-site interaction | Respond only when an event organizer asks for a quote | **Only on inbound inquiry; no proactive BD** |

**Never on quotes or first contracts:** any unlaunched product-line narrative, any blockchain/digital-asset wording, any "one ecosystem bundle" promise.

---

## 3. Boundary with technical acceptance

| Document | Question it answers |
|----------|--------------------|
| `01-acceptance-checklist.md` | Can the five devices run, and can flashing be recovered? |
| **This document** | Who gets the five devices, how much they pay, and under what conditions we continue or stop |

**Division of labor:** the technical checklist says "it runs"; this document says "someone buys".

**Shared invariants (pilot phase):**

- The only external main SKU = AI Passport white-label identity card
- Five devices, one `feature/*` branch; no new repos, no new microservices
- NFC stores only short ID / URL — never resumes, original avatar images, or talent profiles
- No commitment to in-house hardware; do not sell under our own trademark before brand and appearance licensing is settled

**Additional constraints in this document:**

- There must be a **deposit / pre-order / pilot fee** signal; a demo and green smoke tests are not enough
- Weekly **customer outreach** KPI takes priority over **new feature** KPI
- New feature proposals are rejected by default unless they block delivery to a deposit-paying customer

---

## 4. Commercial questions to validate (not a feature list)

### 4.1 Main SKU

1. Who will pay how much for a "lit electronic business card + tap-to-exchange"? (Whole device / white-label service / custom play — pick one assumption first)
2. Does one failed exchange destroy willingness to recommend? (NFC and BLE stability = prerequisite for repurchase)
3. Can seed users' own words become acquisition material for the next batch? (Needs recordings/VOC, not copy written by us)
4. Are event organizers willing to pay separately for an "on-site interaction node"? (Ask for a price first; don't build first)

### 4.2 Side experiment (config page)

1. Who is willing to sync avatar and nickname to a non-official config page? (Is the privacy boundary acceptable?)
2. Is "edit on phone and take effect immediately" clearly easier than typing with three keys?
3. Is anyone willing to pay a symbolic fee (≥99 CNY per white-label config or a one-off pilot fee)?

---

## 5. Success metrics

### 5.1 Main SKU · Must-hit / Expected / Failure

| Metric | Failure | Expected | Must-hit (continue small batch) |
|--------|---------|----------|---------------------------------|
| **Deposit / pre-order / pilot fee** | 0–1 people | 2–3 people | **≥5 people** |
| **Real wearing in use** | <5 people | 5–7 people | **≥8 people** (rotating 5 devices), with **≥40% weekly active** |
| **Repeatable recommendation quotes (user's own words)** | 0 | 1–2 | **≥3** |
| **Rough unit economics** | Losing money on every unit with no strategic reason | Near break-even | BOM + flashing labor + compliance has a clear path to acceptable gross margin |
| **Repeatable demo** | On-site failure rate >50% | One stable path | **Three consecutive successful demos of the same tap-to-exchange path** |

### 5.2 Side experiment (config page)

| Metric | Continue trial | Escalation discussion | Pause feature |
|--------|----------------|-----------------------|---------------|
| People completing "edit profile → flash → tap" | ≥5 | ≥8 | <3 |
| Payment / LOI | 0 | 1 | 0 with nobody willing to return |
| Samples of "sync failure / missing glyphs" | — | ≥3 (for UI and font fixes) | — |

### 5.3 Team process metrics (prevent "pseudo-validation")

| Weekly | Founder | Notes |
|--------|---------|-------|
| Customer conversations | **≥3** | Phone call / meeting / on-site event follow-along |
| New feature proposals | **0** | Unless they block delivery to a deposit-paying customer |
| New repos / new microservices | **0** | This pilot stays within the `feature/passport-pilot` branch |

---

## 6. Cadence and exit conditions

### 6.1 D1–D7 · Customer definition + stable demo (corresponds to former Phase 0)

| Action | Output | Owner |
|--------|--------|-------|
| List **10 concrete** outreach targets (person/shop/group name) | List + outreach method | Peter |
| Main SKU **one-pager** (who/pain/what we sell/what we don't promise) | External one-pager | Peter |
| **3** paid-intent interviews (may precede a perfect demo) | Notes: price, must-buy / won't-buy | Peter |
| One stable **tap-to-exchange** demo path | Screen recording ≤3 min | Me + Peter |
| Number five devices and assign roles (golden/UI/network/NFC/durability) | `01-acceptance-checklist.md` | Me |

**Exit:** there is a list, a pricing hypothesis, and a recording — **without them, do not collect deposits.**

### 6.2 W2–W3 · Deposit validation

| Action | Output |
|--------|--------|
| Open deposits / pre-orders (form / Youzan / corporate transfer all fine) | Target 10 expressions of interest, **≥5 paid deposits** |
| **2** small demos at event communities / HR touchpoints | Sign-in sheet + feedback |
| Config page: lock a closed list of **5 people** | Written consent to trial scope |

**Exit:** deposits <3 → **change pricing or change customer segment**, do not add R&D.

### 6.3 W4–W6 · Seed delivery

| Action | Output |
|--------|--------|
| Rotate five devices among **8–10 people** (sign-off + issue list) | VOC table |
| **Weekly** follow-up call (15 min) | Verbatim recommendation quotes + failure reproductions |
| Fix only bugs / integration issues that **block use** | Event logs recorded per `event-schema.md` |
| Compliance in parallel: EIRP measurement, SRRC determination, cell and adapter certification quotes | Written determination |

### 6.4 W7–W10 · Decision gate

| Decision | Condition |
|----------|-----------|
| **Continue small batch** | Main SKU must-hit table ≥4/5 achieved, and brand licensing path is clear |
| **Pivot** | Paid signal exists but the scenario is wrong (change customer segment or swap motion interaction in as main selling point) |
| **Shrink config page** | Side experiment has no LOI; keep only one organizer conversation |
| **Stop external sales** | Compliance determination failed; internal pilot only |

**Output:** one-page retrospective memo + conclusion on whether to enter in-house hardware or formal white-label.

---

## 7. RACI (commercial actions)

| Item | Peter | Dudu | Zhijie | Backend |
|------|:-----:|:----:|:------:|:-------:|
| Customer list and interviews | **R/A** | I | — | C |
| Pricing / deposit / contracts | **R/A** | I | — | C |
| Demo stability and five-device delivery | A | **R** | C | I |
| Config page UI and avatar assets | I | C | **R** | I |
| Event schema and acceptance docs | I | **R** | I | C |
| Real API / identity data integration | A | C | I | **R** |
| Compliance determination and licensing emails | **R/A** | C | I | I |
| New features / new repos | **A** (default **reject**) | C | C | C |

---

## 8. Prohibitions (pilot phase)

- Open **public beta / e-commerce listing / ads** without a paid signal
- Substitute **green smoke tests / build passing / flashing success** for **deposits**
- Add any unlaunched product line or "one ecosystem bundle" to quotes
- Run market pilots for **more than 3 SKUs in parallel**
- Hire consumer operations staff or add headcount for the pilot
- **Open new repos / new microservices** (this pilot stays in `feature/passport-pilot`)
- Write resumes, original avatar images, or talent profiles into NTAG213 or event payloads
- Sell white-label devices under the FoloToy trademark/name before brand licensing is settled
- Ship samples as merchandise before compliance determination is issued

---

## 9. Weekly 15-minute standup (suggested)

Ask only four questions:

1. How many **real buyers** did you talk to this week?
2. How many deposits / LOIs **cumulatively**?
3. What is blocking **customers who already paid**? (Discuss only these technical items)
4. What are we **not doing** next week? (Write one item)

---

## 10. Version history

| Version | Date | Change |
|---------|------|--------|
| v1 | 2026-12-18 | Rewritten from the internal 90-day commercial validation plan to the AI Passport five-device pilot context; all brand terms replaced; NFC privacy red lines and compliance gates added |

*Money paid or an LOI is the only hard metric; engineering serves delivery, not the vision.*
