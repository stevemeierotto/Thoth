# Thoth Master Roadmap

**Date:** 2027-01-01  
**Role:** Architectural responsibility structure A–L, and architectural development sequence M0–M9
**Open-work register:** [`improvements.md`](improvements.md)  
**Historical record:** [`completed_improvements_log.md`](completed_improvements_log.md)

This document records architectural responsibilities A–L and sequences architectural work as M0–M9. Item-level tickets, open findings, deferred optimizations, and the M0 security register live in `improvements.md`. Completed repairs, measured call counts, and verification evidence live in `completed_improvements_log.md`. Read those files for detail; this roadmap points to them.

Architectural **M0–M9** is the development sequence. Memory consolidation **M1–M4** is a separate completed memory track. The two numbering schemes are not interchangeable.

## Current baseline

| Item | Pin |
|---|---|
| Current parent HEAD | `2d09c3a` on `main` |
| Published engine HEAD | `aacb037` on `fix/g1e-trajectory-default` |
| Last publication checkpoint | 2026-12-31 parent `07ede68` / engine `aacb037` |
| Historical certified product baseline | `e5d5e24` |

Parent `2d09c3a` is the documentation pin of checkpoint `07ede68`. The 2026-12-31 Section F measurement publication is parent `c5b4eca` / engine `aacb037`. The `copied_index` publication regression is closed by parent `07ede68`. F measurement is complete. Incremental scoring remains pending, and the scoring contract remains undecided. DEV now runs candidate image `thoth-engine:m06-candidate` from parent `89f8d48` / engine `fc2115f`. That image includes UTF-8 evidence preservation (`75cc951` / `d5d48d2`) and cpp-httplib 0.72.0. The DEV corpus was empty; no reindex was required. Host workspace reindexing was not performed. See `AGENTS.md` and the log.

## Architectural responsibilities

**A–L remain the architectural responsibility structure.** Each letter keeps its existing ownership, findings, deferred items, and document references. Sections A–L below are that structure.

| ID | Responsibility |
|---|---|
| **A** | Information architecture and efficiency |
| **B** | ExecutiveController and workflow |
| **C** | Planning and reasoning |
| **D** | Retrieval and grounding |
| **E** | Cognate and memory |
| **F** | Lifecycle measurement and incremental scoring |
| **G** | EGAR and experiential learning |
| **H** | Integrated cognitive feedback loop |
| **I** | Production security, reliability and deployment |
| **J** | GUI and user experience |
| **K** | Scientific validation and documentation |
| **L** | Future architectural expansion |

## Development sequence

**Architectural M0 → M1 → M2 → M3 → M4 → M5 → M6 → M7 → M8 → M9.**

| Milestone | Objective | Primary responsibilities |
|---|---|---|
| **M0** | Security baseline: immediate exposure, authentication, authorization, and operational boundaries | I, with J/K evidence |
| **M1** | Incremental cognitive scoring: preserve mechanical scoring independently; establish component-based cognitive evaluation from completed Section F observations. The scoring contract remains undecided. | F |
| **M2** | Grounded Stage 2 assessment: deterministic findings, protected evidence delivery, independently verified anchor episodes | B, C, D, F |
| **M3** | Experience qualification: promotion, retention, graph reinforcement, and legacy experience eligibility | E, G |
| **M4** | Immediate cognitive feedback: connect validated evaluation to executive, planning, retrieval, reasoning, and correction | B, C, D, H |
| **M5** | Safe experiential learning: EGAR representation, strategy selection, and beneficial reuse without prior-verdict leakage | G |
| **M6** | Integrated architectural completion: both cognitive feedback loops, information contracts, and explicit default-feature decisions | H |
| **M7** | Scientific validation: reproducible correctness, recovery, and experiential learning results | K |
| **M8** | Production readiness: outstanding reliability, deployment, and essential GUI integration | I, J |
| **M9** | Return to GRAG research: evaluate goal-relative retrieval against the completed, pinned dense-RAG cognitive baseline | D |

Section A’s initial pass is complete. F lifecycle measurement is complete with the F.1 read-only projection, F.2 evaluation telemetry, F.3 embedding-request telemetry, F.4.1 measurement integrity, F.4.2 remaining generation telemetry, F.4.3 read-only lifecycle assembly, and F.5.1 through F.5.4 cognitive observations. Those observations are inputs to later M1 evaluation. They do not themselves define a scoring contract.

**M0 is closed as the initial security baseline** (2027-01-01), with documented deferred limitations. Security enforcement in the repaired gates is deterministic and independent of model judgment, cognitive scoring, or experiential learning. M0 detail, classifications, and outstanding security items live in `improvements.md`. Next active development milestone: architectural M1 cognitive lifecycle scoring.

**I** (production security, reliability, and deployment) and **K** (scientific validation and documentation) continue throughout. Security, reliability, regression testing, and scientific documentation remain ongoing responsibilities.

Closed research findings stay closed: GRAG pause and sealed Panel F FAIL, extraction closeout, E2 lift 0.0, G1e `w_t=-0.05` with magnitude tuning paused, and C6.4 with no official window. Deferred L-expansion stays deferred.

No item in this sequence is approved for implementation by this document.

---

## A — Information architecture and efficiency

**Status:** Initial pass complete (2026-12-30).

The initial pass removed unused embedding and default extraction calls while preserving retrieval ranking, plan persistence, recovery, reuse, Stage 1 capture, and Stage 2 evaluation.

**Verified representative reductions (mock inference, not production latency):**

| Representative path | Before | After |
|---|---|---|
| Three-step goal embedding calls | 10 | 4 |
| Default 2-step goal generation calls (`plan` + `synthesis` + `experience_eval` + `experience_skeleton`) | 4 | 3 |

The three-step embedding sequence after the pass is `G R GC Q` in `thoth-planner-goal-embed-reuse-tests`. Incremental logged reductions are in `completed_improvements_log.md` 2026-12-29 and 2026-12-30: dense query-embedding reuse, planner raw-goal reuse, cognitive-state reuse, strategy score reuse, saved-plan embedding removal, and default-off skeleton extraction.

Remaining deferred optimizations and correctness items stay in `improvements.md` under the open-item register, controller/memory correctness, and embedding information architecture. They are not restated here.

---

## B — ExecutiveController and workflow

**Status:** Operational spine; open correctness items remain in the register.

ExecutiveController owns planning, dispatch, observation, revision, reflection, recovery, and persistence. WorkflowEngine dispatches steps and tools. Prefetch ownership, cross-plan result isolation, and successor prefetch isolation were repaired on 2026-12-29.

Further B work follows F measurement and evidence. M0 is closed as the initial security baseline. Open findings such as parallel step results after revision, repeated completed steps, timeout cancellation, lock-order, and abort-during-successor planning stay in `improvements.md`.

Architecture: [`PLAN.md`](PLAN.md), [`cognate.md`](cognate.md).

---

## C — Planning and reasoning

**Status:** Dynamic planning and revision are implemented. Experience injection exists. Reasoning-field integration is unfinished research.

`LLMPlanner` produces variable-length plans. Strategy, trajectory, and plan-reuse hints can enter the planner prompt. Synthesis delivers retrieved evidence and prior conclusions under a character budget. Later C work uses F measurement to decide which planner and reasoning changes are justified. Grounded Stage 2 assessment belongs to architectural M2.

Architecture: [`PLAN.md`](PLAN.md). Reasoning-field and computational-reasoning records stay in their existing docs and in `improvements.md`.

---

## D — Retrieval and grounding

**Status:** Dense query-only ranking is the deployed default. GRAG and `requirement_directed` are explicit opt-ins. GRAG research is paused. Architectural M9 returns to GRAG research only after the dense-RAG cognitive baseline is pinned.

Grounding depends on retrieval delivery into synthesis, included-evidence hashes, and later assessment. Dense query-embedding reuse completed in Section A. Scope-filter oversampling, UTF-8 Docker deployment, and remaining text-handling items stay in `improvements.md`, `GRAG.md` §8.10, and the log.

Architecture: [`GRAG.md`](GRAG.md).

---

## E — Cognate and memory

**Status:** Hybrid episodic, semantic, graph, and vector memory are operational. M1–M4 consolidation is complete. M5 vector benchmarks remain open.

Cognate stores plans, trajectories, strategies, and graph memory. FactStore holds structured facts. Memory files under `agent_workspace/` are system-managed.

E work in the development sequence follows architectural M1 scoring. Memory consolidation M1–M4 remains complete and is distinct from architectural M1. Open memory items, including memory-track M5 vector benchmarks, stay in `improvements.md`.

Architecture: [`cognate.md`](cognate.md), [`memory_architecture.md`](memory_architecture.md).

---

## F — Lifecycle measurement and incremental scoring

**Status:** F.1 through F.5.4 are published. F measurement is complete. Incremental scoring remains pending. The scoring contract remains undecided.

These are two distinct stages.

### F measurement

Establish reliable observations of the live lifecycle before changing rewards, penalties, or existing scores.

Measurement records what already happens: generation and embedding calls, step outcomes, retrieval delivery, truncation, evaluation capture, and persistence. It does not introduce a new reward, a new penalty, or a new ranking formula.

Existing mechanical scores, Stage 2 evaluation, and retrieval scoring stay as they are during measurement.

F.1 consolidates existing trajectory, cognitive-metrics, generation-call, and retrieval-diagnostic records into plan-attempt and goal-lifecycle observations. Complete lineage does not override `metrics_partial` or imply complete computational measurements. Missing extraction records stay unmeasured unless the records show that extraction was disabled. F.2 records Stage 2 and CM-1 `experience_eval` calls on the existing generation-call log and keeps the latest call outcome distinct from durable evaluation. F.3 records provider embedding requests on a sibling append-only log and projects observed request counts separately from complete totals. The pre-plan goal embedding remains unowned. F.4.1 surfaces JSONL source availability and malformed skip counts, keeps unowned generation rows unattached, and prevents a malformed or unavailable source from implying complete measurements that depend on that source. A clean source still does not establish telemetry completeness. F.4.2 records `mid_episode_assess`, `information_gap_assess`, `experience_skeleton`, `experience_methodology`, and `cm1_discovery` on the existing generation-call log. Discarded checkpoint results log provider telemetry without forcing parse or apply. Discovery rows stay unowned. Chat `query()` traffic remains excluded. F.4.3 adds `thoth-engine --inspect-lifecycle <id>`, which assembles one lifecycle read-only from a private memory snapshot and the telemetry logs without starting inference. It withholds lifecycle totals when the trajectory source is incomplete or a known successor has no trajectory, and it keeps retrieval diagnostics out of delivered counts. F.4 is complete. F.5.1 joins durable Stage 2 satisfaction, verification status, verified satisfaction, goal progress, post-attempt information requirements, and a diagnostic continuation classification. An unverified axis leaves verified satisfaction unmeasured. Unavailable satisfaction is not a blocked objective. F.5.2 joins stored retrieval chunks, included-evidence references, omission relationships, and tool/computation records. Chunk delivery uses `source_step_id`, `chunk_index`, and `content_sha256`. Incomplete acquisition or unresolved delivery keeps omission totals unmeasured. Delivery is not reliance or contribution. F.5.3 joins revision, `self_correct`, reflection/Slice C continuation, and information-gap recovery records. Assessment, initiation, action completion, substantive change, and verified resolution stay distinct. Accepted revision does not establish substantive plan change. Recovery-step presence does not establish successful retrieval. Outcome changes require comparable before-and-after observations. Predecessor and successor correction relationships are preserved without aggregate counts. F.5.4 joins recorded model-generated conclusions, intermediate-conclusion delivery, checkpoint assessments, and extraction status. Generated reasoning is not proof of meaningful or correct reasoning. Incomplete-output qualifications stay on the recorded conclusion. Missing or null incomplete-output flags leave conclusion completeness unmeasured. Conflicting delivery records are preserved without authoritative delivery measurements. Checkpoint assessment stays distinct from Stage 2 satisfaction. Verified reasoning correctness stays unmeasured. F measurement is complete. Details: [`lifecycle_observation.md`](lifecycle_observation.md).

### F scoring

Incremental scoring comes after reliable observations exist. Only then may evidence justify rewards, penalties, or changes to existing scoring. Architectural M1 is that later scoring stage. The scoring contract remains under discussion and is not finalized by this roadmap.

Scoring work that skips measurement is out of sequence. Architectural M1 cognitive lifecycle scoring is the next active development milestone. The scoring contract remains undecided.

Lifecycle records already stored for trajectories, cognitive metrics, and evaluation capture are candidate observation sources. Whether they support later aggregate scoring is a measurement question, not a current scoring change. Mechanical scoring stays independently preserved.

---

## G — EGAR and experiential learning

**Status:** Capture, evaluation, and strategy reuse exist. Extraction research is closed pending an explicit decision to resume.

The architectural objective is to transfer reusable reasoning into later work. Previous answers are episode records; they are not the learning target.

Stage 1 capture and Stage 2 evaluation remain the durable episode record. StrategyEngine promotion and planner reuse are the existing mechanical learning path. E3, B1, and C6.4 remain independent EGAR objectives that do not require successful extraction. See [`EGAR.md`](EGAR.md) and [`EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md`](EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md).

Skeleton extraction (Stage 3.1) and methodology extraction (Stage 3.2) remain research mechanisms. They are retained future experiential-learning research. They are not predetermined final solutions. Both are default-off (`THOTH_SKELETON_EXTRACTION`, `THOTH_METHODOLOGY_EXTRACTION`). Historical skeletons stay readable. Semantic fidelity is unproven.

G development in this sequence follows architectural M1 scoring, then M3 qualification and M5 safe reuse. Resuming extraction research requires an explicit owner decision.

---

## H — Integrated cognitive feedback loop

**Status:** Not started as an integration stage.

H is the later integration of measured lifecycle signals, grounded retrieval, planning, memory, and experiential learning into one feedback loop. It waits on architectural M1 scoring and on E/G work, and it is closed by architectural M6.

Existing reflection, revision, and strategy injection are current loop pieces. They are not H closeout.

---

## I — Production security, reliability and deployment

**Status:** Continues throughout. Architectural M0 is closed as the initial security baseline, with documented deferred limitations.

Security gates, confirmation, sandboxing, crash recovery, and Docker deployment stay in force during every later section. Open reliability items include timeout cancellation and unreproduced lock-order and abort findings. Those tickets stay in `improvements.md` and `AGENTS.md`.

M0 established actual deterministic enforcement for the repaired gates. Documentation of a placeholder checker is not a security repair unless effective enforcement already exists elsewhere. Exposure investigation must first establish legitimate remote-access requirements and existing protections. Starting an unauthenticated Engine with unrestricted port publishing merely to demonstrate exposure is out of sequence.

M0.1 is recorded. M0.2 loopback publish, M0.3 tool authorization, M0.4 `web_scrape` destination policy, and M0.5 registry/tool policy gates are deployed on DEV image `thoth-engine:m06-candidate`. Engine `fc2115f`. M0.6 live containment and connectivity verification completed 2027-01-01. M0.7 closed from existing evidence. `ConstraintChecker` remains a documented placeholder, not an effective security control. Deferred limitations remain outstanding security items in `improvements.md`.

Section A repairs are published. DEV currently runs the repaired M0.6 candidate image. Recreating from the old `thoth-engine:local` tag would revert the M0.2–M0.5 repairs.

---

## J — GUI and user experience

**Status:** GUI restoration R6 is closed. Optional R3 and R4 sign-off remain open.

The GUI talks to the engine through `AgentInterface`. Goal-banner **Run** starts or restarts a plan. **Send** stays chat-only. File → Export Session is unimplemented.

GUI work follows `docs/architectural_facts.md` §8 and [`GUI_RESTORATION_PROTOCOL.md`](GUI_RESTORATION_PROTOCOL.md). Open GUI items stay in `improvements.md` and `AGENTS.md`. Essential GUI integration belongs to architectural M8. Chat confirmation UX is an M0 authorization concern and is registered in `improvements.md`.

---

## K — Scientific validation and documentation

**Status:** Continues throughout.

Claims require measured evidence, sealed records where a protocol exists, and documentation that distinguishes implemented machinery from proven learning. B1 freeze, E3, C6.4, and benchmark environment pinning stay in `improvements.md`. Protocol text is not revised by this roadmap.

Architectural M7 is the later scientific-validation milestone. Documentation roles:

- this file — architectural responsibilities A–L and development sequence M0–M9
- `improvements.md` — open-work register, including the M0 security register
- `completed_improvements_log.md` — historical record
- `AGENTS.md` — development instructions and authoritative documentation references

---

## L — Future architectural expansion

**Status:** Deferred until an owner promotion or schedule exists.

L holds later expansion that is specified or stubbed and not in the current M0–M9 sequence: hierarchical subgoals, F-series promotion, NODE execution, `apply_diff`, self-building Phase 5, GUI Phase 12B+, Plan L3, F+1, the DWP editor, and Zenodo V3. Details stay in `improvements.md` and `AGENTS.md`. M9 returns to GRAG research only after the dense-RAG cognitive baseline is pinned; it does not reopen L.
