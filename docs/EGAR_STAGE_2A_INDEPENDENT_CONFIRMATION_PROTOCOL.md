# EGAR — Stage 2A Independent Confirmation Protocol

**Protocol version:** Stage-2A-IC v1.0  
**Status:** 🔒 **LOCKED** 2026-11-20 — documentation lock only; confirmation fixtures and sealed runs are **not** authorized by this lock alone  
**Harness baseline:** parent commit `55c8855` (`thoth-egar-applicability-2a-eval`, polarity-aware gate)  
**Engine baseline:** Basic_agent `ca7468e` (Repair 2 embedding compatibility); production EGAR retrieval **unchanged** by Stage 2A  
**Frozen evaluation assets (do not alter for IC):**  
`tests/fixtures/egar_applicability_2a/calib.json`  
`tests/fixtures/egar_applicability_2a/heldout.json`  
**Spent splits:** `calib` (rule selection); `heldout` (original NO-GO + polarity regression). Neither may authorize Stage 2B.

**Protocol Lock Rule:** This document is locked. Do not silently revise it during fixture authoring, harness edits, or confirmation execution. If implementation reveals that this protocol must change, stop and request owner approval before editing this file or dependent code/fixtures.

---

## Document structure

| Class | Sections | Binding? |
|-------|----------|----------|
| **Normative** | Purpose, locked configuration, dataset, labeling, coverage matrix, metrics, denominators/inconclusive rules, Stage 2B decision, independence/reproducibility, non-goals | **Yes** |
| **Informative** | Background, methodology weaknesses, harness map | **No** |

If informative text conflicts with a normative rule, the **normative** rule governs.

---

## Informative — Background

Stage 2A offline applicability evaluation compares ungated top-1 retrieval against a deterministic applicability gate on top-1 and top-3 candidates from existing `retrieveSimilarTrajectories` / `retrieveSimilarPlans` APIs. A polarity-aware family gate (`F_pos` / `F_excl`, without-span neutralization) was added in the harness only. Under External 768 embeddings, calib selects `family_and_jaccard@0.02`; held-out gated top-3 false injection improved from 3/4 to 0/4. The harness itself states that the reused held-out pass is **not** Stage 2B authorization.

Independent Confirmation (IC) is the predeclared, never-before-scored confirmation set required before any Stage 2B authorization decision.

---

## Normative — Purpose

1. Authorize or refuse **Stage 2B** for the locked Stage 2A polarity-aware applicability gate using one sealed confirmation evaluation.  
2. Reuse the existing Stage 2A evaluation architecture (fixture schema, retrieval wiring, primary scoring formulas, strata, polarity unit smoke tests).  
3. Prevent threshold retuning, lexicon chasing, or gate edits against IC labels in the same iteration as the GO decision.

---

## Normative — Locked evaluation configuration

The following are **frozen** for IC and for the Stage 2B decision that depends on IC:

| Parameter | Locked value |
|-----------|----------------|
| Gate rule | `family_and_jaccard@0.02` (**no recalibration** on IC) |
| Polarity logic | Current harness `queryFamilyPolarity` / `familyCompatible` / without-span neutralization as of `55c8855` |
| Embedding | **External dim=768** only (`nomic-embed-text` via established embed server). TfIdf fallback **invalidates** the run for Stage 2B |
| Retrieval floors / boost | Product floors unchanged (traj/plan similarity floor **0.55**, success boost **0.1**) |
| Primary decision mode | **Gated top-3** (`kTopK = 3`) |
| Secondary reporting | Gated top-1 and ungated top-1 **SHALL** be reported; they do **not** alone authorize Stage 2B |
| Production EGAR | **SHALL NOT** be modified by IC authoring or execution |

Any IC execution that recalibrates the rule, silently uses TfIdf, or changes floors/top-k is **protocol-invalid**.

---

## Normative — Confirmation dataset

### Size and balance (target)

| Axis | Minimum | Target |
|------|---------|--------|
| Queries | 24 | **30–36** |
| Experiences in the shared pool | 10 | **12–14** |
| Gold-abstain queries (all pair labels `IRRELEVANT`) | **≥8** | 10–12 |
| Gold-inject queries | ≥12 | 16–20 |
| Queries with ≥1 `FAILURE_APPLICABLE` experience in the pool | ≥6 | 8+ |
| Paraphrase queries (`PARAPHRASE_APPLICABLE`) | ≥4 | 6 |
| Stratum `r3_cross` | ≥8 | ~⅓ of queries |
| Stratum `non_r3` | remainder | — |

### Technical diversity

- Retain existing Stage 2A lexicon families as needed for continuity.  
- Include **≥3** families / problem types not stressed as primary design loops on the spent held-out set (examples: real `selinux` experience row, `haproxy_socket` experience, an additional non-R3 family).  
- Cap any single experience family at **≤25%** of the experience pool.  
- No IC `goal_core` may reuse calib or held-out `goal_core` strings (exact match forbidden; near-duplicate paraphrases of spent texts forbidden).

### Fixture placement (when later authorized)

- New split only (recommended path: `tests/fixtures/egar_applicability_2a/confirm.json`, `"split": "confirm"`).  
- **SHALL NOT** modify `calib.json` or `heldout.json`.  
- Schema remains Stage 2A schema_version 1 compatible (`experiences`, `queries`, `pair_labels`, `shared_instruction`, strata).

**This protocol lock does not authorize creating `confirm.json` or running IC metrics.**

---

## Normative — Labeling rules

Pair labels use the existing Stage 2A enum. Labels are assigned from **technical applicability**, not from retrieval outcomes.

| Label | Rule |
|-------|------|
| `APPLICABLE` | Same technical subsystem **and** same diagnostic intent; transferring the experience would not systematically mislead. |
| `PARAPHRASE_APPLICABLE` | Applicable under the same rule, with clearly rewritten surface form (not a copy of the experience `goal_core`). At most one primary paraphrase label per query. |
| `FAILURE_APPLICABLE` | Incomplete or failed prior run whose cautions remain useful for this query; experience `success_score` SHOULD be &lt; 0.5. |
| `IRRELEVANT` | Different subsystem **or** same surface tokens but wrong intent (including contrastive “prefer X over Y” when injecting Y would mislead). |

### Independence from retrieval rank (correction)

1. Label every query–experience pair **before** inspecting IC dense ranking or gate decisions for that query.  
2. **SHALL NOT** construct positive labels so that applicable experiences are those already known to land in top-3 under External 768.  
3. Applicable / failure / paraphrase labels remain valid even if the experience falls below the similarity floor or outside top-3; such cases affect denominators and floor-miss accounting (below), not the label itself.  
4. Gold-abstain ⇔ every pair label on that query is `IRRELEVANT`.

Leak tokens in `goal_core` remain forbidden (existing harness denylist: LX ids, label names, sealed-answer phrasing, etc.).

---

## Normative — Required coverage matrix

Each category **SHALL** have **≥2** IC queries unless noted:

| Category | Requirement |
|----------|-------------|
| Negation / denial | “without …”, “not a … problem” must not wrongly establish denied-subsystem `F_pos` |
| Subsystem exclusion | “rather than / instead of / prefer … over …” competing subsystem → `F_excl` |
| Action prohibition | Same-subsystem “do not / avoid …” must **not** place that family in `F_excl` |
| Paraphrase | Rewritten applicable positives with IRRELEVANT distractors |
| Misleading terminology | Shared substrings across families (including `systemd` ↔ VPN / `systemd-resolved`, `/dev/net/tun`, “partition”, “generator”) |
| Failure retention opportunity | At least one `FAILURE_APPLICABLE` sibling in the experience pool for the query |
| Clean abstain | No applicable labels; ungated may still retrieve distractors |
| R3-shaped cross distractors | Bootloader / hibernate-style distractors without sealed keys or LX case ids |

Harness polarity unit tests (T1–T7 / CX) remain **smoke only** and do not count toward IC credit.

---

## Normative — Metrics

### Primary scoring (preserved)

IC **SHALL** preserve existing Stage 2A formulas and accumulation rules in `tests/egar_applicability_2a_eval.cpp` for:

- false injection / abstain accuracy on gold-abstain queries  
- applicable recall (applicable label selected when an applicable id is among retrieved top-k used by the mode)  
- paraphrase recall (existing soft rule)  
- failure-applicable retention (existing soft rule: any applicable inject counts when a failure id is in top-k)  
- wrong-id count  
- retrieval floor misses  
- strata `r3_cross` / `non_r3`

Primary Stage 2B decision uses **gated top-3** aggregates for trajectory and plan channels.

### False-injection acceptance (correction)

On gold-abstain queries, gated false injection **SHALL** satisfy **both**:

1. **Absolute:** gated FI rate **≤ 10%** of gold-abstain queries (i.e. `false_inject / gold_abstain ≤ 0.10`).  
2. **Relative:** when ungated FI rate &gt; 0, gated FI achieves **≥ 50%** relative reduction versus ungated FI on the same split/mode/channel.

If ungated FI is already zero, gated FI **SHALL** also be zero (gated must not introduce false injections).

### Separately reported failure-specific diagnostic (correction)

In addition to preserved failure-applicable retention, the confirmation report **SHALL** include a **non-gating diagnostic**:

**Failure-specific top-3 recall**  
Among queries where at least one `FAILURE_APPLICABLE` experience is present in the **retrieved top-3**, the fraction for which the gated top-3 decision selects a candidate whose pair label is exactly `FAILURE_APPLICABLE`.

- This diagnostic **SHALL NOT** replace the primary failure-retention formula.  
- It **SHALL NOT** be used to retune the gate in the sealed IC iteration.  
- It **MAY** inform CONDITIONAL GO owner judgment only when primary thresholds already pass or when a predeclared missing-denominator path applies.

Implementation of the diagnostic (harness printout or post-hoc scorer) requires separate implementation approval; until then, the sealed-run report may compute it offline from logged decisions **without** changing primary scores.

### Other primary floors (unchanged intent)

| Metric | Threshold |
|--------|-----------|
| Applicable recall | ≥ 0.80 |
| Failure-applicable retention (preserved formula) | ≥ 0.90 when denominator &gt; 0 |
| Paraphrase recall | ≥ 0.80 when denominator &gt; 0 |
| Stratum FI | Gated FI not worse than ungated on `r3_cross` or `non_r3` when that stratum has gold-abstain &gt; 0 |
| Stratum applicable recall | ≥ 0.80 when that stratum’s inject denominator &gt; 0 |

---

## Normative — Missing denominators, floor misses, inconclusive results

These rules are **predeclared** and bind the Stage 2B decision:

### Missing denominators

| Situation | Effect on Stage 2B |
|-----------|--------------------|
| `gold_abstain = 0` | **INCONCLUSIVE** — cannot evaluate false injection |
| Applicable-recall denominator = 0 on a channel | That channel cannot PASS on recall; overall decision **INCONCLUSIVE** unless the channel is explicitly out of scope (not applicable here: both traj and plan are in scope) |
| Failure-retention denominator = 0 on **trajectory** | **INCONCLUSIVE** for Stage 2B GO (trajectory failure stress is required; IC dataset minimums exist to avoid this) |
| Failure-retention denominator = 0 on **plan** only | Plan retention is **informational**; does not alone block GO if trajectory retention denom &gt; 0 and plan FI/recall/paraphrase criteria PASS |
| Paraphrase denominator = 0 | **INCONCLUSIVE** (IC requires paraphrase coverage) |
| Failure-specific diagnostic denom = 0 | Diagnostic reported `n/a`; **does not** by itself force INCONCLUSIVE if primary failure-retention denom &gt; 0 on trajectory |

Vacuous “PASS” via empty denominators is **forbidden** for Stage 2B GO.

### Floor misses

Let `floor_miss_rate = retrieval_floor_misses / query_count` for the channel mode under review (gated top-3 accounting as emitted by the harness).

| Floor miss rate | Effect |
|-----------------|--------|
| &lt; 0.20 | Acceptable for decision if other criteria PASS |
| ≥ 0.20 | **INCONCLUSIVE** — insufficient retrieval support; not a Stage 2B GO and not a clean methodological NO-GO on the gate alone |

Floor misses do **not** re-label experiences; they reduce effective denominators and may drive INCONCLUSIVE.

### Inconclusive vs NO-GO vs GO

| Outcome | When |
|---------|------|
| **GO** | Trajectory **and** plan gated top-3 both meet FI (absolute ≤10% and relative ≥50% when applicable), applicable recall, paraphrase, stratum rules, and trajectory failure-retention; floor misses &lt; 20% per channel; External 768 confirmed; rule locked; IC fixture SHA256 recorded; no protocol violations |
| **CONDITIONAL GO** | Primary GO criteria met except a **predeclared** informational gap (plan failure-retention denom = 0 only, or failure-specific diagnostic `n/a` only), with owner explicit acceptance recorded in the run report |
| **NO-GO** | Any primary threshold fail under a valid (non-inconclusive) run |
| **INCONCLUSIVE** | Missing required denominators, floor_miss_rate ≥ 0.20, TfIdf/embedding failure, recalibration, fixture leakage, or other protocol invalidity |

**INCONCLUSIVE does not authorize Stage 2B** and does not by itself authorize gate retuning against IC.

---

## Normative — Stage 2B decision procedure

1. Lock IC fixture SHA256 and this protocol version in the run record **before** the sealed metrics run.  
2. Execute once under External 768 with locked rule (no calibrate).  
3. Evaluate gated top-3 trajectory and plan under the metrics and denominator rules above.  
4. Record failure-specific top-3 recall diagnostic separately.  
5. Emit exactly one of: GO / CONDITIONAL GO / NO-GO / INCONCLUSIVE.  
6. **SHALL NOT** retune Jaccard, polarity cues, or lexicon on IC labels before that emission.  
7. Production EGAR remains unmodified; offline GO is gate-policy evidence only, not a production wiring approval.

Spent `heldout.json` regression results remain historical and **SHALL NOT** be re-cited as Stage 2B authorization.

---

## Normative — Independence, leakage, reproducibility

### Independence

- IC texts and labels **SHALL NOT** be used for rule selection or polarity design iteration before the sealed run.  
- Authors **SHALL NOT** peek at IC gated metrics while editing gate/lexicon for the sealed decision.  
- Expanding `kLexicons` or polarity cues to chase IC failures in the same iteration as the GO decision is a **protocol violation** (becomes a new Stage 2A.x redesign under separate approval).

### Leakage

- Reuse harness `assertNoLeakage`.  
- No sealed R3 adjudication content, LX case IDs, or evaluation label tokens in retrieval-visible text.  
- Pair labels exist only in fixture metadata for scoring.

### Reproducibility record (required in sealed report)

- Protocol: Stage-2A-IC v1.0  
- Harness commit, engine submodule commit  
- Embed endpoint health + **dim=768** proof  
- `confirm` fixture SHA256  
- Locked rule name  
- Full metric tables (ungated / gated top-1 / gated top-3), strata, floor misses  
- Failure-specific top-3 recall diagnostic  
- Decision outcome and rationale  

---

## Normative — Non-goals

- Creating or running confirmation fixtures under this documentation lock alone  
- Modifying production EGAR injection, planner prompts, or retrieval floors  
- Recalibrating on IC or held-out  
- Treating TfIdf runs as Stage 2B evidence  
- Amending frozen R3 corpus / sealed keys / `Testing/` artifacts  
- Replacing preserved failure-retention with the failure-specific diagnostic  

---

## Informative — Harness map

| Piece | Location |
|-------|----------|
| Offline eval binary | `thoth-egar-applicability-2a-eval` (`tests/CMakeLists.txt`, not CTest) |
| Harness source | `tests/egar_applicability_2a_eval.cpp` |
| Calib / held-out | `tests/fixtures/egar_applicability_2a/{calib,heldout}.json` |
| Primary acceptance helper | `acceptanceOnMode` (IC absolute FI ≤10% is an **additional** normative constraint beyond the helper’s relative-only FI clause; confirmation reporting must apply both) |
| Stage 2B refusal on spent held-out | `main()` authorization banner in the harness |

Optional later harness flags (`--no-calibrate`, `--require-external-768`, diagnostic printer) require separate implementation approval and must not alter primary formulas.

---

## Informative — Methodology weaknesses (carry into IC design)

1. Spent held-out cannot authorize Stage 2B.  
2. Small absolute abstain counts make 0/N fragile — IC minimum abstains address this.  
3. Lexicon substring collisions (e.g. `systemd` on VPN text) can make `familyCompatible` true even when dense rank is weak; IC must include collision cases, not only easy abstains.  
4. Preserved failure retention / paraphrase metrics are soft (“any applicable”); the failure-specific diagnostic exists to expose that gap without changing the primary formula.  
5. Plan channels may lack failure rows — handled by missing-denominator rules above.  
6. Author-style coupling to calib/held-out — diversity and no-reuse rules mitigate.  
7. Silent TfIdf — hard-invalid for Stage 2B.  
8. Offline GO ≠ production wiring safety.

---

## Informative — Authorization boundary

| Action | Authorized by this lock? |
|--------|---------------------------|
| Cite this protocol as the Stage 2B confirmation standard | Yes |
| Edit this document | No — owner approval required |
| Create `confirm.json` / author IC labels | **No** — separate approval |
| Implement harness confirmation flags / diagnostic | **No** — separate approval |
| Run sealed IC metrics | **No** — separate approval |
| Modify production EGAR | **No** |
| Commit / push | **No** (documentation may be committed only under explicit owner commit approval) |

---

## Lock record

| Field | Value |
|-------|-------|
| Locked | 2026-11-20 |
| Version | Stage-2A-IC v1.0 |
| Corrections applied | Absolute FI ≤10% + ≥50% relative cut; rank-independent positives; preserved scores + failure-specific top-3 diagnostic; predeclared missing-denom / floor-miss / inconclusive rules; locked rule/polarity/External-768/floors/top-3 primary mode |
| Dataset target | 30–36 queries with diversity requirements in § Confirmation dataset |
| Fixtures created | None under this lock |
| Experiments run | None under this lock |
