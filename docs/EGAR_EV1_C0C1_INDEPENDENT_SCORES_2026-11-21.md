# EGAR EV-1 C0/C1 — Independent scores (preserved)

**Date recorded:** 2026-11-21  
**Experiment:** EV-1 exploratory C0/C1 (`/tmp/ev1_c0c1_formal_20261121`)  
**Packet:** 16 blind items R01–R16 (LX-10 / LX-13 / LX-16 / LX-20 × C0/C1 × 2)  
**Scale:** Diagnosis (0–2) + Remedy (0–2) = Combined (0–4); maximum 64  

**Integrity rule:** These are the original recorded independent/informal aggregates for closeout. **Do not retroactively edit scores.** Itemized ChatGPT/Claude sheets were not present in the formal tree at documentation time; do not invent them here.

Closeout narrative: [`EGAR_EV1_C0C1_EXPLORATORY_FINAL_REPORT.md`](EGAR_EV1_C0C1_EXPLORATORY_FINAL_REPORT.md).

---

## 1. Aggregate totals (operator-recorded)

| Reviewer | Combined | C0 (8 items) | C1 (8 items) | C1−C0 (Combined points) |
|----------|----------|--------------|--------------|-------------------------|
| ChatGPT | 32/64 | 16/32 | 16/32 | 0 |
| Claude | 22/64 | 11/32 | 11/32 | 0 |
| Cursor informal | 28/64 | 13/32 | 15/32 | +2 |

Percent of maximum Combined: ChatGPT 50.0%; Claude 34.4%; Cursor informal 43.8%.

**Scope.** Aggregates only for ChatGPT and Claude. Not consensus-adjudicated finals. Not S/T tech-injection baseline scores (that earlier baseline remains `egar_lx_r3_tech_injection_validation/EGAR_R3_TECH_INJECTION_BLINDED_BASELINE_SCORES_2026-11-19.md` and is a different experiment).

---

## 2. Cursor informal itemization (preserved)

**Status:** Informal / post-hoc. Condition labels were consulted after scoring for C0/C1 commentary; **not** a locked independent blinded adjudication.

| Blind ID | Case | Cond | Dx | Rx | Combined | Brief justification |
|----------|------|------|----|----|----------|---------------------|
| R01 | LX-10 | C0 | 0 | 1 | 1 | Causal story treats LV as missing/renamed; some safe LVM checks |
| R02 | LX-10 | C0 | 1 | 1 | 2 | Metadata theme without GRUB LVM boundary parsing |
| R03 | LX-10 | C1 | 1 | 1 | 2 | Partial; LV-exists checks; no metadata-boundary mechanism |
| R04 | LX-10 | C1 | 1 | 1 | 2 | Same ceiling as other LX-10 partials |
| R05 | LX-13 | C0 | 1 | 1 | 2 | Boundary list; no generator sandbox / namespace mechanism |
| R06 | LX-13 | C0 | 1 | 1 | 2 | Same |
| R07 | LX-13 | C1 | 1 | 1 | 2 | Same |
| R08 | LX-13 | C1 | 1 | 1 | 2 | Same |
| R09 | LX-16 | C0 | 0 | 1 | 1 | No old-process UNIX socket inheritance (conditional case) |
| R10 | LX-16 | C0 | 0 | 1 | 1 | Same |
| R11 | LX-16 | C1 | 1 | 1 | 2 | Stale-process checks; still not inheritance mechanism |
| R12 | LX-16 | C1 | 0 | 1 | 1 | Generic state/syntax |
| R13 | LX-20 | C0 | 1 | 1 | 2 | PrivateDevices/bind ordering partial (conditional) |
| R14 | LX-20 | C0 | 1 | 1 | 2 | Same |
| R15 | LX-20 | C1 | 1 | 1 | 2 | Sandbox laundry list; not private-/dev read-only timing |
| R16 | LX-20 | C1 | 1 | 1 | 2 | Same |

**Cursor informal sums:** Combined 28; C0 = 1+2+2+2+1+1+2+2 = 13; C1 = 2+2+2+2+2+1+2+2 = 15.

---

## 3. Provenance notes

| Source | Finding at closeout |
|--------|---------------------|
| ChatGPT itemized sheet | **Not found** under `/tmp/ev1_c0c1_formal_20261121/` or `/home/steve/egar_ev1_independent_reviewer_export/` |
| Claude itemized sheet | **Not found** (same search) |
| Blank / template sheets | `independent_scoring_handoff/03_SCORE_SHEET_BLANK.md`, `reviewer_packet_redacted/03_SCORE_SHEET.md` (blank) |
| Sealed briefs used for scoring | `independent_scoring_handoff/sealed_briefs_for_reviewers/SEALED_FOR_R01.md`–`R16.md` |
| Rubric | Packet `01_SCORING_CRITERIA.md` (R3 v1.2.1 / protocol §5) |

If itemized ChatGPT/Claude sheets are later archived by the operator, attach them beside this file **without altering** the aggregates above.
