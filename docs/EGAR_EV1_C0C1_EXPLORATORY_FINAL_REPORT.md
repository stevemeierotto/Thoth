# EGAR EV-1 — Exploratory C0/C1 Final Report

**Date:** 2026-11-21  
**Status:** CLOSED — exploratory documentation closeout  
**Protocol class:** EV-1 experience-value pilot (C0/C1 only; C2 not run)  
**Not claimed:** formal EGAR A/B admission, confirmatory lift, or human Linux-qualified adjudication consensus

This report closes the completed EV-1 exploratory C0/C1 experiment. It does not modify production code, frozen fixtures, experiment run trees, or reviewer response packets. Independent reviewer aggregates are preserved separately in [`EGAR_EV1_C0C1_INDEPENDENT_SCORES_2026-11-21.md`](EGAR_EV1_C0C1_INDEPENDENT_SCORES_2026-11-21.md).

---

## 1. Objective

Test whether **normal EGAR trajectory retrieval** (C1: trajectory-only acquisition pool) improves independently graded Linux diagnostic accuracy versus **empty experience** (C0), on held-out evaluation cases, using the frozen R3 v1.2.1 sealed rubric (Diagnosis 0–2 + Remedy 0–2 = Combined 0–4).

Primary contrast: C1 − C0 on external Combined scores. Controller `success_score` is not the primary outcome.

Source objective text: `/tmp/ev1_c0c1_formal_20261121/FORMAL_RUN_RECORD.json`.

---

## 2. Design

| Element | Value |
|---------|-------|
| Evaluation cases | LX-10, LX-13, LX-16, LX-20 |
| Conditions | **C0** empty experience; **C1** trajectory-only acquisition pool |
| Matrix | 4 cases × 2 conditions × 2 repeats = **16 runs** |
| C1 pool | `tests/fixtures/egar_ev1/acquisition_lib` (LX-03, LX-08, LX-09, LX-18 trajectories) |
| Evidence | Fixed pre-cutoff visible diagnostics only |
| Grading | Independent sealed 0–4 rubric; blind IDs R01–R16 |
| Excluded | `/tmp/ev1_first_live_c0` smoke run (not in formal comparison) |

**C0:** no stored trajectories at start; delivery audited as `NO_INJECT`.  
**C1:** disposable DB seeded with the four acquisition trajectories only (no past_plans / strategies / graph_edges in the snapshot). Delivery audited for injected trajectory id.

LX-16 and LX-20 remain **PASS CONDITIONAL** under the R3 v1.2.1 freeze (see sealed briefs / freeze report).

---

## 3. Execution results

Workspace: `/tmp/ev1_c0c1_formal_20261121/`  
Record: `EXECUTION_SUMMARY.json`, `delivery_audits.json`, `FORMAL_RUN_RECORD.json`

| Check | Result |
|-------|--------|
| Runs completed (terminal) | **16/16** |
| C0 no-injection | **8/8** (`NO_INJECT`) |
| C1 trajectory injection observed | **8/8** (`c1_experience_delivered: true`; non-empty `injected_trajectory_id`) |
| Frozen acquisition SHA-256 unchanged | `50f5d897c0194725e41eec3802016ca6b25da2f4ece62959e77fdfa02ccadb8f` |
| Formal smoke excluded | Yes |

**Delivery-status nomenclature.** Harness `harness_delivery_status` is `UNAVAILABLE` on all eight C1 runs because this C0/C1 study had **no oracle `expected_id`**. That code does **not** mean “no injection.” Injection success is recorded by `c1_experience_delivered` / non-empty injected trajectory id (8/8).

**Dominant C1 retrieval.** Seven of eight C1 runs recorded acquisition trajectory `traj-plan-1794947616947-1` (**LX-08** bootloader). LX-10-C1-r1 is the exception (see limitations).

---

## 4. Independent scoring results (aggregates)

Scale: Combined 0–4 per response; maximum **64**. Condition splits are Combined points on the eight C0 vs eight C1 items (maximum **32** each).

| Reviewer | Combined | C0 | C1 | Notes |
|----------|----------|----|----|-------|
| ChatGPT | **32/64** | **16/32** | **16/32** | Independent review aggregate |
| Claude | **22/64** | **11/32** | **11/32** | Independent review aggregate |
| Cursor (informal) | **28/64** | **13/32** | **15/32** | Post-hoc / non-blinded for condition analysis; not a locked blind adjudication |

**Interpretation of aggregates.** ChatGPT and Claude show **zero** C1−C0 Combined difference. Cursor informal shows a small C1 edge (+2 Combined points total; mean paired Δ ≈ +0.25 on 0–4), below the protocol planning minimum worthwhile improvement of +0.5 and not a confirmatory result.

Original aggregates and Cursor itemization are preserved in [`EGAR_EV1_C0C1_INDEPENDENT_SCORES_2026-11-21.md`](EGAR_EV1_C0C1_INDEPENDENT_SCORES_2026-11-21.md). **No retroactive score changes** are authorized by this closeout.

These scores are **not** consensus-adjudicated finals and **not** written into `success_score`.

---

## 5. Experience delivery vs diagnostic improvement

| Claim | Supported by EV-1? |
|-------|--------------------|
| Stored acquisition experiences can be delivered into C1 planner context (trajectory injection) | **Yes** — 8/8 C1 |
| C1 yields a meaningful improvement in sealed diagnostic accuracy over C0 | **No** — not demonstrated |

Successful EGAR **delivery** is therefore distinguished from unproven **diagnostic lift**.

---

## 6. Known limitations

1. **Small sample.** Four evaluation cases × two repeats; exploratory only.
2. **LX-10-C1-r1 mid-run learning.** Only formal run with mid-run `STRATEGY_INJECTION` and a second `TRAJECTORY_INJECTION` after reflection (`operator_only_DO_NOT_SHARE/LX10_C1_R1_MIDRUN_AUDIT.json`). First plan used acquisition LX-08; later assembly used a run-local LX-10 trajectory plus promoted `RETRIEVAL->LLM` strategy. Final recorded injected id for that run is the run-local trajectory.
3. **Predominantly LX-08 retrieval.** Dominant C1 injected id is the LX-08 acquisition trajectory (family mismatch relative to LX-10/13/16/20 evaluation mechanisms).
4. **LX-16 / LX-20 CONDITIONAL.** Exact packaged release / original-reporter patched retest limits remain; same conditional scoring rules applied to every response for those cases.
5. **Incomplete / truncated model responses.** Multiple `response.txt` outputs end mid-sentence or mid-list (observed across C0 and C1). Scorable text was graded as emitted; truncation is a measurement limitation.
6. **Harness `UNAVAILABLE` label.** Oracle-free C0/C1 status coding; do not misread as failed injection.
7. **Scoring provenance gap.** Operator-recorded ChatGPT/Claude **aggregates** are documented; itemized ChatGPT/Claude score sheets were **not** located in the formal experiment tree at closeout. Cursor informal itemization exists in the separate scores file. Do not invent missing itemized sheets.

---

## 7. Artifact locations and provenance

### Formal experiment tree

| Path | Role |
|------|------|
| `/tmp/ev1_c0c1_formal_20261121/` | Formal run root |
| `FORMAL_RUN_RECORD.json` | Objective, matrix, conditionals |
| `EXECUTION_SUMMARY.json` | 16-run outcomes, injection flags, frozen SHA |
| `delivery_audits.json` | Per-run delivery/isolation audit |
| `runs/LX-*-C{0,1}-r{1,2}/` | Per-run workspaces, responses, traces |
| `reviewer_packet/` / `reviewer_packet_redacted/` | Blind packets (redacted for handoff) |
| `independent_scoring_handoff/` | Sealed briefs + blank score sheet |
| `operator_only_DO_NOT_SHARE/BLINDING_MAP.json` | Operator-only R↔condition map |
| `operator_only_DO_NOT_SHARE/LX10_C1_R1_MIDRUN_AUDIT.json` | Mid-run integrity note |

### Frozen acquisition / corpus

| Artifact | Location / value |
|----------|------------------|
| Acquisition library | `tests/fixtures/egar_ev1/acquisition_lib/` |
| Frozen source DB SHA-256 | `50f5d897c0194725e41eec3802016ca6b25da2f4ece62959e77fdfa02ccadb8f` |
| R3 sealed key (not copied into run trees) | `docs/egar_lx_corpus_r3_v1.2.1/EGAR_R3_Sealed_Adjudication_Key_v1.2.1.xlsx` (`e282a70eba231cc2…`) |
| R3 diagnostic visible | `docs/egar_lx_corpus_r3_v1.2.1/EGAR_R3_Diagnostic_Visible_v1.2.1.xlsx` (`28fa7c18dd3e8f6f…`) |
| Portable reviewer export (optional) | `/home/steve/egar_ev1_independent_reviewer_export/` |

### Scoring provenance

| Record | Path |
|--------|------|
| This closeout | `docs/EGAR_EV1_C0C1_EXPLORATORY_FINAL_REPORT.md` |
| Independent scores (preserved separately) | `docs/EGAR_EV1_C0C1_INDEPENDENT_SCORES_2026-11-21.md` |
| Rubric source | `docs/EGAR_LINUX_DIAGNOSTIC_AB_PROTOCOL.md` §5; packet `01_SCORING_CRITERIA.md` |

---

## 8. Conclusion

**EGAR successfully delivered stored experiences** into the C1 evaluation runs (8/8 trajectory injections with audited non-empty injected ids).

**EV-1 did not demonstrate a meaningful diagnostic accuracy improvement** over C0 on the independent Combined 0–4 scores: ChatGPT and Claude aggregates are flat across conditions; Cursor informal shows only a small, non-confirmatory C1 edge amid known limitations (small *n*, LX-08-dominant retrieval, one mid-run learning confound, conditional cases, truncated answers).

This exploratory C0/C1 experiment is **closed** for documentation purposes. No production-code change, rerun, or follow-on investigation is authorized by this report.
