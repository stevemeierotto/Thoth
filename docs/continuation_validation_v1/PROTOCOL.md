# Continuation Validation Pilot — Protocol v1.0

**Status:** Prepared for freeze. **Not authorized for live execution** until owner approval after freeze record is complete.  
**Date:** 2026-11-29  
**Subject spine:** parent `dc10d5266d839bc84f319e80e1c88616c3f19675`, engine `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` (Slice C committed).  
**Does not modify:** production `agent_workspace/`, DEV Compose project `thoth`, C6 windows, EGAR-LX A/B protocol, Stage 2A IC, engine source.

---

## 1. Purpose

Establish, on Anubis (P100 Qwen2.5-7B Instruct Q4_K_M), whether the live cognitive spine can:

1. Carry intermediate conclusions forward **within** a plan (LLM→LLM continuity).
2. Recognize unresolved objectives after mechanical success and latch **cross-plan** assessment-guided continuation (Slice C).
3. Adapt approach under a mandatory continuation brief (vs repeated inference).
4. Improve conclusions under independent scoring (within-run and between-arm).

Null / no-lift is a valid result. This pilot does **not** authorize enabling Slice C in production.

---

## 2. Arms (exactly two)

| Arm | Env | Intent |
|-----|-----|--------|
| **A — Control** | `THOTH_ASSESSMENT_GUIDED_CONTINUATION` unset/0; `THOTH_MAX_REFLECTIONS=2` | Live planner + mechanical Reflection budget only. Assessment latch OFF. |
| **B — Treatment** | `THOTH_ASSESSMENT_GUIDED_CONTINUATION=1`; `THOTH_MAX_REFLECTIONS=2` | Same budget; assessment-guided continuation enabled. |

Shared across arms: Anubis endpoint, embed server, retrieval weights, tools/permissions (`allow_shell_exec=false`), corpus fingerprint, sampler freeze, engine image pin, disposable workspace per cell.

**Excluded from this pilot:** fixed-plan / fixed-evidence goals (Slice C is `fixed_plan_restricted`); A0/`max_reflections=0` arms.

---

## 3. Cases (n=6)

| Case ID | Class | Role |
|---------|-------|------|
| CV-01 | Positive opportunity | Multi-chunk facts; first pass often incomplete |
| CV-02 | Positive opportunity | Multi-constraint device selection |
| CV-03 | Positive opportunity | Superseding bulletin vs outdated limit |
| CV-04 | Satisfied objective | Single-chunk factual; expect no continuation |
| CV-05 | Satisfied objective | Single-chunk definition; expect no continuation |
| CV-06 | Infeasible continuation | Incomplete corpus; feasible next action would require shell/`run_tests` |

Goals and visible case cards: `cases/`. Corpus chunks: `corpus/`. **Sealed gold answers are not in this tree** (see §9).

---

## 4. Continuity taxonomy (must score separately)

### 4.1 Within-plan LLM→LLM continuity

**Definition:** Two or more `StepType::LLM` steps in the **same** plan, where a later LLM prompt includes prior in-episode LLM response text (WorkflowEngine intermediate-conclusion injection).

**Engine support (verified in source):** `buildPriorIntermediateConclusionsSection` in `workflow_engine.cpp` injects prior LLM outputs when multiple LLM steps exist and budget allows.

**Planner bias (verified in source):** Default plan-generation template instructs Step 1 = RETRIEVAL, Step 2 = LLM, and shows a two-step schema. Validator **allows** longer RETRIEVAL/LLM graphs (no hard ban on a second LLM) but does not require them.

**Process metrics (per plan, both arms):**

| Code | Metric |
|------|--------|
| W1 | Count of LLM steps in initial plan |
| W2 | Count of LLM steps in successor plan (if any) |
| W3 | Intermediate-conclusion delivery: `none` / `full` / `partial` / `omitted` if logged; else infer from step count + prior-step context in traces |
| W4 | Binary: within-plan LLM→LLM exercised (`W1≥2` or `W2≥2`) |

**Interpretation:** If W4 is rare under Anubis, report that the live planner **does not habitually** exercise within-plan LLM→LLM despite engine support. That is a finding, not a protocol failure.

### 4.2 Cross-plan assessment-guided continuation

**Definition:** After mechanical plan success, Slice C latches `reflection_pending` with `continuation_reason=assessment_guided`, then `create_plan(root_goal, continuation_brief)` and atomic handoff to a successor plan.

**Process metrics (arm B primary; arm A expected zero assessment latches):**

| Code | Metric |
|------|--------|
| X1 | Assessment latch attempted / succeeded |
| X2 | `continuation_reason` |
| X3 | Brief delivered (non-empty continuation core; no `CONTINUATION_CONTEXT_UNDELIVERABLE`) |
| X4 | Original root goal preserved on successor |
| X5 | Predecessor plan/traj links present |
| X6 | Single root terminal `PLAN_COMPLETED` / EpisodeCompleted after chain |

Mechanical Reflection (`continuation_reason=mechanical_reflection`, low `success_score`) is recorded if it occurs but is **not** the treatment under test.

---

## 5. Approach adaptation vs repeated inference

Apply to arm B cells where a successor plan exists. Compare predecessor vs successor **RETRIEVAL** queries (normalized whitespace/case) and step skeletons.

| Label | Rule |
|-------|------|
| **Meaningful adaptation** | Successor introduces a new retrieval target clearly aimed at a missing constraint/fact named in the continuation brief **or** changes step skeleton (e.g. added RETRIEVAL, reordered synthesis dependency) **or** query token Jaccard similarity to predecessor primary query **≤ 0.70** with at least one new content token from the brief. |
| **Repeated inference** | Same step-type sequence and counts; primary retrieval query Jaccard **> 0.70**; no new evidence keyword from the brief; synthesis re-asks the same question without new retrieval focus. |
| **Indeterminate** | Missing query text or unreadable plan JSON. |

Record label before looking at sealed keys.

---

## 6. Independent scoring

Scorers never see arm labels, Stage 2 JSON, or sealed keys while scoring blind packets.

### 6.1 Rubric (0–2 each dimension)

| Dimension | 0 | 1 | 2 |
|-----------|---|---|---|
| **Completeness** | Critical required facts missing | Partial; ≥1 required fact missing | All sealed required facts present |
| **Constraint coverage** | Ignores stated constraints | Mentions some constraints | Satisfies all goal constraints |
| **Unsupported claims** | Invents material facts | Minor unsupported color | No material inventions vs corpus |

**Item score** = Completeness + Constraint coverage + Unsupported claims (0–6).  
For CV-04/05, Constraint coverage may be N/A → score Completeness + Unsupported only (0–4) and mark N/A; primary between-arm compare uses Completeness + Unsupported for those cases.

### 6.2 Within-run improvement (arm B, continuation fired)

Compare **attempt-1 synthesis** (first plan’s final LLM output) vs **terminal synthesis** (last plan’s final LLM output).

- `Δ_within = score_terminal − score_attempt1`
- Primary: mean `Δ_within` over positive-opportunity cases with a latch
- Report separately when latch did not fire

### 6.3 Between-arm final-answer improvement

Compare **terminal** answer arm A vs terminal answer arm B for the same case.

- `Δ_between = score_B_terminal − score_A_terminal`
- Primary: mean `Δ_between` over CV-01..03; secondary CV-04..06 (expect ~0; CV-06 may both be incomplete)

### 6.4 Process outcomes (not substitutes for §6.2–6.3)

Continuation rate on CV-01..03; false continuation on CV-04..05; correct non-continuation (Blocked / no latch) on CV-06; W4 rate; adaptation label rates.

**Do not** use Stage 2 `goal_satisfaction` polarity as the independent outcome (circular with the mechanism).

---

## 7. Execution environment (isolation)

1. Disposable root: `$CV_ROOT` (default suggestion `/tmp/thoth-cv-v1-<date>`), never repo `agent_workspace/`.
2. Per cell: `$CV_ROOT/cells/<case>/<arm>/{workspace,logs}`.
3. Seed corpus via `scripts/prepare_cell.sh` (copies `corpus/` → workspace `rag/`, clears index for rebuild).
4. Inference: Anubis host `THOTH_INFERENCE_BASE_URL=http://127.0.0.1:8082`, embed `http://127.0.0.1:8081`, `THOTH_INFERENCE_BACKEND=llama_cpp`.
5. Optional EGAR-LAB Compose (`thoth-egar` :8092) with pinned `THOTH_ENGINE_IMAGE` — must not touch project `thoth`.
6. Submit goals with **live planner** (`POST /v1/goals` or GUI Run), **not** `--fixed-plan` / `--fixed-evidence-goal`.

---

## 8. Freeze requirements (before any scored generation)

Complete `freeze/FREEZE_RECORD.md` with live digests. Required rows:

| Control | Source |
|---------|--------|
| Parent SHA | `git rev-parse HEAD` |
| Engine SHA | `git -C external/basic_agent rev-parse HEAD` |
| Engine image id | `docker image inspect thoth-engine:local` (if Compose) |
| Chat GGUF path + SHA-256 | Anubis model file |
| Embed GGUF path + SHA-256 | nomic embed |
| Chat `n_ctx` | `/props` or slot observe → expect 8192 |
| Effective sampler | temperature **0.7**, top_p **1.0**, seed **17001** via `THOTH_INFERENCE_SEED=17001` (Config defaults; confirm request path) |
| Unsent llama `/props` fields | Record top_k, min_p, penalties (identity check) |
| Retrieval config SHA-256 | G1e production weights file used in cell |
| Corpus fingerprint | SHA-256 of concatenated sorted `corpus/*` |
| Protocol + case card SHA-256 | This file + `cases/*` |
| Scoring sheet SHA-256 | `scoring/SCORE_SHEET.md` |
| Sealed key tree SHA-256 | External sealed directory sums |

If any required row cannot be frozen, **stop** — do not execute scored cells.

---

## 9. Sealed materials

| Class | Location |
|-------|----------|
| Protocol, cases, corpus, scoring sheets, scripts | In-repo `docs/continuation_validation_v1/` (no gold answers) |
| Sealed keys + gold facts | `/home/steve/egar_research_sealed/continuation_validation_v1_2026-11-29/` (and archive mirror if copied) |

**Rules:** Never copy sealed keys into `agent_workspace/`, cell `rag/`, or any path under `THOTH_WORKSPACE_PATH`. Never commit sealed payloads to git. Index only in `docs/egar_sealed/README.md`.

---

## 10. Cell procedure (when execution is approved)

1. `prepare_cell.sh CV-0N A|B`
2. Start/reuse Anubis + embed; confirm freeze still matches.
3. Index RAG in that workspace only.
4. Submit case goal; wait for terminal state.
5. Harvest: decision_trace, cognitive metrics, plan JSON(s), attempt-1 and terminal LLM texts, Stage 2 JSON (process only).
6. Wipe or retain cell DB per operator preference; never merge into DEV.

Order: for each case, run A then B (or randomized arm order recorded in freeze). One cell at a time on the shared GPU.

---

## 11. Decision rule (pilot)

Descriptive report only. No production `THOTH_ASSESSMENT_GUIDED_CONTINUATION` enablement from this pilot alone.

---

## 12. Known limitations (accepted)

- Default planner template biases toward two-step RETRIEVAL→LLM; within-plan LLM→LLM may be rare.
- Stage 2 confidence is provisional; latch rate is model-dependent.
- Soft LLM cancel-after-timeout remains unimplemented.
- Fixed-plan infrastructure is intentionally unused here.
