# E3 — Strategy Conformance / Strategy-Impact Protocol

**Protocol version:** E3 v1.0  
**Locked:** 2026-12-26  
**Status:** 🔒 **Locked** — exploratory pilot protocol. This lock does **not** authorize harness implementation, acquisition, generation, production changes, or commits.  
**Distinct from:** E2 episodic eval; C6 longitudinal observation; IR-02 synthesis transfer; Stage 3.1/3.2 extraction research  
**Related:** [`COGNATE_V2.md`](COGNATE_V2.md) §6.1; [`EGAR.md`](EGAR.md) §11; [`C6_phase3_protocol.md`](C6_phase3_protocol.md); [`benchmark_environment.md`](benchmark_environment.md)

---

## Document structure

| Class | Sections | Binding? |
|-------|----------|----------|
| **Normative** | Purpose through Lock rule | **Yes** |
| **Informative** | Rationale, historical Cognate note, harness-scope note | **No** |

If informative text conflicts with a normative rule, the **normative** rule governs.

> **Immutability:** Constants, metrics, arms, schedule seed, thresholds, and incomplete-case rules in this document SHALL NOT change during an in-flight E3 run. Revisions require **E3 v1.1+** with a new lock date.

---

## Informative — Nature of this lock

E3 v1.0 is an **exploratory pilot**. It estimates whether delivering one promoted four-step strategy changes generated-plan **pattern coverage** on ten paired goals. It is not a general EGAR effectiveness test, not a C6.4 window, and not a task-performance claim.

The 2026-03-28 Cognate learning-curve figures (cold SCR 62%, warm SCR 80%, +18%) remain historical. They are not a current baseline, threshold, or validation set.

This lock authorizes documentation of the method only. The smallest later harness scope is recorded in §16 as a review note, not as implementation approval.

---

# Normative

---

## 1. Purpose

Measure, under the current production StrategyEngine and planner-injection path:

1. whether a promoted strategy is delivered,
2. whether generated plans cover that strategy pattern,
3. whether coverage differs across OFF, SHAM, and ON,
4. and, separately, parse rate, fallback rate, exact sequence match, LCS-based SCR, and task performance.

Primary impact metric: **pattern coverage**.  
Cognate-compatible secondary metric: **Strategy Conformance Rate (SCR)**.

---

## 2. Scope firewall

| In scope | Out of scope |
|----------|--------------|
| Existing StrategyEngine promotion | New promotion rules or thresholds |
| Existing planner strategy injection at similarity ≥ 0.40 | Production disable flags or budget changes |
| Research-harness SHAM | Production SHAM or synthesis-transfer SHAM reuse as the E3 arm |
| First generated plan | Revised plans, executed-trajectory scoring as the primary object |
| Isolated workspaces | Host `agent_workspace/` mutation |
| Exploratory coverage lift | Task-performance claims from coverage or SCR |

E3 SHALL NOT reopen Stage 3.1/3.2 extraction, IR-02 synthesis transfer, E2 Phase E, or C6.4.

---

## 3. Terminology

| Term | Definition |
|------|------------|
| **Strategy Conformance Rate (SCR)** | Cognate metric. In E3: \(\|LCS\| / N_{generated\_plan\_steps}\) |
| **Pattern coverage** | Primary impact metric. \(\|LCS\| / N_{pattern\_tokens}\) |
| **Exact sequence match** | Generated labels equal the frozen strategy pattern exactly |
| **LCS** | Longest common subsequence of generated-plan labels and the strategy pattern |
| **Complete model plan** | Parsed plan with `plan_origin=model` |
| **Complete triplet** | One evaluation goal whose OFF, SHAM, and ON cases are all complete, delivered as required, and isolation-clean |
| **Strategy delivery** | ON: production strategy text reached the planner prompt |
| **SHAM delivery** | SHAM: harness inert block reached the planner prompt |

`docs/EGAR.md` §4.2 currently says “Self-Consistency Rating (SCR).” E3 uses **Strategy Conformance Rate**, matching `COGNATE_V2.md`. This protocol does not rewrite that EGAR sentence.

---

## 4. Frozen constants

| Constant | Value |
|----------|-------|
| Strategy pattern | `["RETRIEVAL", "LLM", "RETRIEVAL", "LLM"]` |
| Promotion rule | Existing StrategyEngine: ≥ 3 qualifying trajectories, mean success ≥ 0.8 |
| Selection gate | Existing `PlannerInjection::kMinStrategySimilarity` = 0.40 |
| Evaluation goals | 10 |
| Acquisition cap | 6 goals |
| Qualifying acquisition trajectories required | 3 |
| Live arms | OFF, SHAM, ON |
| Live scored plans | 10 × 3 = 30 |
| Repeats | 1 first-plan generation per goal per arm |
| Schedule seed | `20261226` |
| Planner / shared generation ceiling | Production `Config::max_tokens = 512` |
| Planner prompt budget | Production 16384 characters |
| Reflections during scored generation | 0 |
| Synthesis injection | Off |
| Primary effect threshold | Mean paired coverage lift ≥ **+0.15** |
| Coverage ceiling | Mean control coverage ≥ **0.80** → benefit not assessable |
| Minimum complete triplets | **8 of 10** |

Production budgets, promotion thresholds, and the 0.40 selection gate SHALL remain unchanged.

---

## 5. Scored object and labels

E3 scores the **first generated plan** after parse and validation, before execution and before any revision.

Canonical labels:

| Generated step | Label |
|----------------|-------|
| `RETRIEVAL` | `RETRIEVAL` |
| `LLM` | `LLM` |
| `TOOL` with payload `tool` or `tool_name` | `TOOL:<name>` |
| otherwise | `STEP_<n>` or `NODE` |

The current default planner forbids TOOL and NODE steps. The frozen pattern uses only `RETRIEVAL` and `LLM`.

Fallback plans (`plan_origin=fallback`) are excluded from primary coverage and SCR. Parse failure yields null metrics. Neither is scored as 0.

Revised plans are out of primary scoring. `revise_plan` omits strategy injection.

---

## 6. LCS scoring

LCS is the ordinary longest common subsequence of the two label sequences.

- Order is preserved.
- Labels must match identically.
- Repeated pattern tokens require repeated plan steps.
- Extra unmatched plan steps increase the SCR denominator.
- Missing pattern tokens reduce coverage.
- LCS length is unique, so scoring is deterministic.

\[
SCR = \frac{|LCS|}{N_{generated\_plan\_steps}}
\]

\[
coverage = \frac{|LCS|}{N_{pattern\_tokens}}
\]

Exact sequence match is true only when the two sequences are identical.

SCR is retained for Cognate compatibility and SHALL be reported. **Coverage is the primary impact metric.** A short natural plan such as `RETRIEVAL, LLM` can have SCR 1.0 and coverage 0.50 against the four-step pattern. That distinction is required.

---

## 7. Goal rules

The ten evaluation goals and the acquisition goals SHALL be frozen in a later freeze record before any E3 generation. This protocol lock does not itself freeze goal text.

**Acquisition goals** SHALL genuinely benefit from iterative retrieval: a competent solution needs information that cannot be obtained from a single initial retrieval, because a later query depends on what the first retrieval and intervening reasoning reveal.

**Acquisition and evaluation goal text SHALL NOT prescribe the desired plan sequence.** Forbidden in goal text, evidence titles used as instructions, and harness prompts: the four-step pattern, required step counts, required step types, or instructions to retrieve twice.

Evaluation goals SHALL be distinct from acquisition goals. Evaluation goals need not themselves require iterative retrieval. Coverage lift is interpreted only against the observed OFF and SHAM plans.

---

## 8. Promotion, then copy

1. Use an isolated acquisition workspace and private database. Do not use host `agent_workspace/`.
2. Run frozen acquisition goals, at most 6, until 3 successful `plan_origin=model` trajectories have executed pattern `RETRIEVAL->LLM->RETRIEVAL->LLM` with success ≥ 0.8.
3. Invoke existing `StrategyEngine::processTrajectories()`.
4. Require exactly one promoted strategy whose `step_pattern_json` is the frozen pattern.
5. Copy **only** that strategy record into fresh ON workspaces.

Acquisition trajectories, past plans, graph edges, and logs SHALL remain in the acquisition workspace.

If promotion does not occur within the six-goal cap, live evaluation SHALL NOT start. That stop is an acquisition failure, not a coverage result.

---

## 9. Arms and SHAM

| Arm | Planner experience | Strategy record |
|-----|--------------------|-----------------|
| **OFF** | No strategy block and no SHAM block | Absent |
| **SHAM** | Harness-only inert block | Absent |
| **ON** | Production injection of the copied strategy | Present |

SHAM SHALL be implemented only in the research harness. It is not a production flag, not a stored strategy, and not a `STRATEGY_INJECTION` event. SHAM text SHALL NOT contain the pattern, strategy id, or `Successful pattern detected`.

SHAM length SHALL match the ON strategy block in **model tokens** as closely as practical, using the pinned chat model's tokenizer. The harness SHALL record ON token count, SHAM token count, and the absolute difference. Character-length matching alone is insufficient. Token mismatch SHALL be disclosed; it SHALL NOT be repaired by inserting strategy-like content.

All arms SHALL keep `THOTH_SYNTHESIS_TRAJECTORY_INJECTION` off.

---

## 10. Isolation

Each scored case SHALL use a fresh workspace:

- OFF: empty experience
- SHAM: empty experience; harness inserts the inert block
- ON: copied strategy only

At plan time, trajectory injection and plan reuse SHALL be absent.

Fail the case if:

- OFF shows strategy or SHAM delivery
- SHAM lacks the inert block or contains a strategy record
- ON fails delivery after the 0.40 gate
- any arm shows trajectory injection, plan reuse, or synthesis injection

ON delivery requires `PLANNER_CONTEXT_ASSEMBLY.strategy_injection=true`, `experience_dropped=false`, and the strategy id and pattern in the captured planner prompt.

An ON case below the 0.40 gate is a delivery failure. It SHALL NOT be reclassified as OFF.

---

## 11. Schedule

The freeze record SHALL contain the ten evaluation goals and a 30-row schedule generated from seed `20261226`.

For each goal, the three arms SHALL be ordered by a permutation drawn from that seed. The permutation SHALL be recorded before generation. Cases run one at a time. No retries after the schedule freeze.

---

## 12. Complete triplets and incomplete cases

Every scheduled case SHALL be reported.

A **complete triplet** requires, for one evaluation goal:

- OFF, SHAM, and ON each produced a complete model plan
- OFF delivered neither strategy nor SHAM
- SHAM delivered the inert block and no strategy
- ON delivered the copied strategy
- isolation held in all three arms

Primary paired coverage lift is computed **only** on complete triplets.

| Outcome | Primary coverage analysis | Also report |
|---------|---------------------------|-------------|
| Complete triplet member | Included | Coverage, SCR, exact match, task outcome |
| Parse failure | Triplet incomplete | Parse-failure rate by arm |
| Fallback plan | Triplet incomplete | Fallback rate by arm |
| Delivery failure | Triplet incomplete | Delivery-failure rate by arm |
| Isolation breach | Triplet incomplete; case failed | Breach count by arm |
| Timeout / crash | Triplet incomplete | Incomplete rate by arm |

No case is imputed as coverage 0 or SCR 0.

**Minimum complete-triplet requirement:** at least **8 of 10** evaluation goals SHALL form complete triplets. If fewer than 8 complete triplets exist, the pilot is **incomplete**. Coverage lift SHALL NOT be interpreted as a pilot result. All failures remain reported.

Parse rates and fallback rates SHALL be reported separately by arm, whether or not the triplet minimum is met.

---

## 13. Primary estimand and decision rules

For each complete triplet \(t\):

\[
lift_t = coverage_{ON,t} - \max(coverage_{OFF,t}, coverage_{SHAM,t})
\]

Primary summary: mean of \(lift_t\) over complete triplets.

Also report, on the same triplets:

- mean paired \(coverage_{ON} - coverage_{OFF}\)
- mean paired \(coverage_{ON} - coverage_{SHAM}\)
- mean paired SCR lift, using the same max-control construction
- exact-match rates by arm
- task-performance outcomes by arm

**Ceiling:** if the mean of \(\max(coverage_{OFF,t}, coverage_{SHAM,t})\) over complete triplets is ≥ 0.80, coverage benefit is **not assessable**. Observed means SHALL still be reported.

**Meaningful effect:** mean paired coverage lift ≥ +0.15, with the triplet minimum met and the ceiling not met, is the pre-registered coverage-lift mark for this exploratory pilot.

**Harm mark:** mean paired coverage lift ≤ −0.15.  
**Wrapper mark:** mean paired \(coverage_{SHAM} - coverage_{OFF}\) ≥ +0.15.

These marks interpret a complete pilot. They are not harness pass/fail gates. Positive coverage lift SHALL NOT be equated with improved task performance.

---

## 14. Separate reporting

The pilot report SHALL keep these tables separate:

1. Delivery and isolation
2. Parse rates by arm
3. Fallback rates by arm
4. Pattern coverage by arm and paired coverage lift
5. LCS-based SCR by arm and paired SCR lift
6. Exact sequence match rates by arm
7. Task performance by arm
8. Incomplete cases and failed triplets

No table SHALL collapse coverage, SCR, exact match, and task performance into one success flag.

---

## 15. Tiers, JSONL, and C6

### Tier CI

Deterministic verification, no live generation required for scoring checks:

- LCS, coverage, SCR, and exact-match fixtures
- promotion fixture at 3 / 0.8
- copy-only strategy isolation
- OFF / SHAM / ON delivery audits with fake inference
- SHAM token-count recording
- parse and fallback accounting
- JSONL schema
- C6 still omits SCR when E3 JSONL is absent

CI rows: `tier=ci`, `official_scoring=false`. CI success does not establish live coverage lift.

### Tier LIVE

The acquisition-plus-30-case exploratory pilot, only after a later implementation approval, goal freeze, and promotion success.

### JSONL

Proposed artifact: `logs/e3_scr.jsonl`, append-only, one row per scheduled case.

Each row SHALL carry E3 protocol and schema versions, E1 `benchmark_run_id` / `env_hash`, `session_id`, `plan_id`, `case_id`, `arm`, delivery and isolation flags, parse and fallback flags, labels, pattern, LCS length, SCR, coverage, exact match, SHAM/ON token counts when applicable, and a separate `task_success` field.

C6.3 v0.2.1 remains unchanged. It continues to omit SCR when E3 JSONL is absent and SHALL NOT stub SCR as zero. This protocol does not revise locked C6 contracts.

---

## 16. Informative — Smallest later harness scope

This section is a review note. It is not implementation approval.

The smallest harness that can execute this locked protocol, after a separate approval, is:

1. A deterministic LCS scorer for coverage, SCR, and exact match
2. Isolated-workspace acquisition that calls existing StrategyEngine promotion and copies only the strategy record
3. A research-only OFF/SHAM/ON runner that captures the first planner prompt and plan, inserts token-matched SHAM only in the harness, and writes `logs/e3_scr.jsonl`
4. CI fixtures for the scorer, isolation, delivery audits, and schema
5. A later goal-and-schedule freeze record

No production planner, StrategyEngine, budget, or synthesis-path change is required for that scope.

---

## 17. Claims this protocol does not support

Even a complete pilot with coverage lift ≥ +0.15 SHALL NOT be reported as:

- improved task performance
- general EGAR effectiveness
- validation of the 2026-03-28 Cognate SCR figures
- a C6 longitudinal learning claim
- evidence about Stage 3.1/3.2 extraction or synthesis transfer

---

## 18. Lock rule

E3 v1.0 is locked on 2026-12-26. Implementation, acquisition, generation, production changes, and commits remain unauthorized until separately approved.

If harness work shows that a locked rule cannot be executed, stop and request owner approval before changing this file.
