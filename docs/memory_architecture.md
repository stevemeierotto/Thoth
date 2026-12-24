# Thoth Memory Architecture

**Status:** Active architecture reference. **M1–M4 are implemented** (warm tier, age policy, `/prune`, range restore) — [`M4_PROTOCOL.md`](M4_PROTOCOL.md), [`completed_improvements_log.md`](completed_improvements_log.md). “M1 in progress” was the status when this note was first written and is superseded.  
**See also:** `improvements.md` Step 3.2, `memory_summary.md` (thesis synthesis)

---

## Cognitive layers

Thoth separates memory by cognitive role. Implementation follows this stack:

```
Working (hot)     →  recent raw turns in active use
        ↓ consolidation
Episodic (warm)   →  extracted experience (structured EpisodicMemory)
        ↓ (future: merge / promotion)
Semantic          →  stable knowledge (FactStore, RAG documents)
Procedural        →  reusable know-how (plans, trajectories, strategies)
Archival (cold)   →  raw transcript audit trail (archived_turns)
```

**Memory consolidation** (not “pruning”) transforms working memory into episodic + archival form. Humans consolidate; they do not garbage-collect conversation.

```
Hot (working)
  → Extract knowledge (SummaryGenerator → EpisodicMemory)
  → Store episodic (warm_memory + embeddings)
  → Archive raw transcript (archived_turns)
  → Remove redundant hot messages
```

All database steps run in a **single transaction** after the LLM call. Hot messages are deleted only when warm + archive + embedding writes succeed.

---

## MemoryScope

Retrieval and storage scope is policy-driven:

| Scope | Meaning | M1 default |
|-------|---------|------------|
| `SESSION` | Active chat session | ✅ |
| `PROJECT` | Thoth workspace / project | Reserved |
| `USER` | Cross-session user profile | Reserved |
| `GLOBAL` | System-wide | Reserved |

M1 enforces `SESSION` only; schema carries `scope` for later policy.

---

## EpisodicMemory (source of truth)

The in-memory `EpisodicMemory` object is authoritative. JSON in SQLite is **serialization for persistence**, not the source of truth.

Fields include goals, plans attempted, decisions, failures, tool results, open tasks, facts learned, user preferences, outstanding questions, plus importance / novelty / confidence scores.

- **Rendered summary** — prose for humans and prompt injection (`EpisodicMemoryRenderer`).
- **Canonical embed text** — deterministic structured text for embeddings (immune to renderer style changes).
- **Embeddings** — stored in `warm_memory_embeddings`, separate from content (re-embed on model upgrade).

### Scoring (M1)

| Field | M1 rule |
|-------|---------|
| `importance` | Deterministic heuristic (+decision, +tool, +preference, +task complete) |
| `novelty` | Fixed `0.5` until enough warm history exists |
| `confidence` | `1.0` unless malformed JSON, inferred fields, or truncation |

---

## SQLite tables (M1)

**`warm_memory`** — content and metadata (no embedding blob).

**`warm_memory_embeddings`** — `(memory_id, embedding_version)` → BLOB; mirrors `plan_embeddings` separation.

**`archived_turns`** — cold audit; `metadata_json` links to warm id, `derived_from_hash`, source range.

**`derived_from_hash`** — hash of canonical batch content; verifies summary ↔ archive integrity.

---

## GRAG integration

Retrieval merges sources **before** scoring:

```
documents (IndexManager)
     +
warm_memory (session-scoped cosine search)
     ↓
merge candidates
     ↓
GragScorer::rescore
     ↓
top-K → prompt injection
```

Prompt assembly also injects recent warm `rendered_summary` text under `[Memory Context]` (budget-limited).

---

## Failure policy

| Failure | Behavior |
|---------|----------|
| LLM summarize fails | Archive raw; warm row with `summary_missing=1`; transaction still commits |
| Embedding fails | **No transaction** — hot messages unchanged |
| SQLite commit fails | **ROLLBACK** — hot messages unchanged |

Background repair of `summary_missing` rows is deferred (post-M1).

---

## Future direction

**Knowledge Artifact model:** Unify documents, episodic memories, plans, strategies, reflections, and tool outputs as artifact types consumed by one GRAG retrieval interface. M1 introduces episodic memory as the **first non-document artifact type** without building the full abstraction yet.

**Warm lifecycle (post-M4):** Merge similar warm summaries → promote to semantic memory → archive; prevents unbounded tiny summary accumulation. **Not part of M4** — see [`M4_PROTOCOL.md`](M4_PROTOCOL.md) out-of-scope.

**Rename:** `MemoryPruner` → `MemoryConsolidator` when churn allows; design docs use “consolidation” terminology now.

---

**M1 verified** (2026-06-26). **M2 complete** (2026-06-29). **M3 complete** (2026-06-30). **M4 complete** (2026-07-18) — [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0.

---

## M4 — range restore ✅

**Normative protocol:** [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0 (locked 2026-07-18; implemented 2026-07-18).

| Mode | Behavior |
|------|----------|
| **Replay** | Read-only cold inspect by `original_timestamp_ms` range; no memory-store side effects |
| **Rehydrate** | All-or-nothing transactional copy cold → hot; cold preserved; duplicate invariant `(ts, role, content)` |

| Component | Detail |
|-----------|--------|
| API | `Memory::runRestore()`, `MemoryPruner::restore(session, RestoreRequest)`; legacy `restore(sessionId)` silent full-session replay |
| CLI | `/prune restore [--rehydrate] [--unsafe] [--start <ms>] [--end <ms>] [session]` |
| Trace | `memory_restore_replay` / `memory_restore_rehydrate` |
| Tests | M4-01 – M4-10 (`THOTH_MOCK_EPISODIC=1`) |

---

## Architectural invariant (M3)

Consolidation is deterministic with respect to the current hot memory state. Manual consolidation changes only **when** consolidation occurs, not **how** it behaves. Whether triggered by hot count, age, startup, session switch, or `/prune`, the same pipeline executes: `SummaryGenerator` → warm row + embedding → cold archive → hot delete (single transaction after LLM/embed).

`--ignore-thresholds` bypasses **automatic trigger conditions** only. Safety policies still apply: goal-active guard (unless `--unsafe`), embed failure abort, SQLite rollback.

---

## Goal activity predicates (2026-12-24)

`ControllerState::IDLE` is overloaded. The controller reports `IDLE` after planning, between steps, after revision and during finalization while the plan loop is still running. State alone cannot answer whether a goal is active. Three different questions have three different answers:

| Question | Source | True when |
|----------|--------|-----------|
| **Conversational goal context** (chat routing, chat goal detection) | `ExecutiveController::has_active_goal()` | Loop running, synchronous goal work in progress, or any non-`IDLE` state **including** `COMPLETED` / `FAILED` / `ABORTED` |
| **Active goal processing** (manual consolidation and rehydrate guard) | `ExecutiveController::is_goal_processing()` | Loop running, synchronous goal work in progress, or `PLANNING` / `EXECUTING_STEP` / `OBSERVING_RESULT` / `REVISING_PLAN` / `SCIENTIFIC_MODE`. False in `IDLE` and terminal states once processing has stopped |
| **Pending recovery** (continuation owed after restart or stop) | `Plan::reflection_pending` | Durable latch that a reflection continuation is still owed. It is **not** an activity signal: it can stay set after processing stops (for example a stopped or aborted goal) and does not feed either predicate |

Both predicates read `state_`, `running_` and the activity depth in one critical section under the controller `mutex_`.

**Controller-local RAII activity tracking.** A private `GoalActivityScope` increments `goal_activity_depth_` under `mutex_` for the duration of synchronous goal work. It is the first statement of `execute_goal`, `resume_from_plan`, `continue_pending_reflection`, `ensure_stage2_evaluation_durable` and `run_post_disposition_experience_enrichment`. Scopes nest, are released on early return and exception, and stay open until the loop handoff has set `running_`, so there is no gap before asynchronous execution starts. The process-wide CM-1 foreground count is not used: it is not controller-local. `running_`, `reflection_pending`, scheduling, persistence formats and recovery semantics are unchanged.

**Memory guard wiring.** `BasicAgentPlugin` installs `is_goal_processing()` as the `Memory` goal-active checker. While a goal is processing, including the between-step `IDLE` window, `/prune status` reports `goal_active=yes`, and `/prune batch|run` and `/prune restore --rehydrate` are blocked with "Goal in progress." unless `--unsafe` is given. Once processing has finished they become available again, even though conversational context still treats the completed goal as active. Before 2026-12-24 the checker used `state != IDLE`, which missed the between-step window and kept blocking after terminal states.

**Regression coverage:** `thoth-goal-activity-predicate-tests` (PR gate) and `test-suite-dev` TC-04 / TC-07. See `completed_improvements_log.md` 2026-12-24.

**Open investigation (not resolved):** `Memory` holds its mutex while calling the checker, which takes the controller `mutex_`. The controller calls `Memory` methods while holding `mutex_`. This lock-order inversion predates the goal-activity change, which adds no new lock-order dependency. It is confirmed by code reading. A deadlock has not been reproduced. Tracked in `improvements.md` § Controller / memory correctness.

---

## M3 — operational interface (`/prune`) ✅

| Component | Detail |
|-----------|--------|
| API | `Memory::getConsolidationStatus()`, `Memory::runConsolidation()` |
| Source vs Reason | `ConsolidationSource` (AUTOMATIC/MANUAL) separate from `ConsolidationReason` (policy triggers) |
| Trace dimensions | `requested_by` + `source` + `decision.reasons` |
| CLI | `/prune` → status; `explain`, `batch`, `run`; `--ignore-thresholds`, `--unsafe` |
| Goal guard | Block manual consolidation while goal executing unless `--unsafe` (since 2026-12-24: `is_goal_processing()`, see § Goal activity predicates) |
| Tests | M3-01 – M3-09 (`THOTH_MOCK_EPISODIC=1`) |
| Future | `/memory` namespace — parser stub only in M3 |

**Public types (frozen after M3):** `ConsolidationStatus`, `ConsolidationRequest`, `ConsolidationResult`, `ConsolidationDecision`.

---

## M2 — age-based consolidation policy ✅

| Component | Detail |
|-----------|--------|
| Policy | `evaluatePolicy()` → `ConsolidationDecision` with reason bitmask |
| Triggers | `HOT_COUNT` \| `SESSION_INACTIVE` \| `OLDEST_MESSAGE` (OR logic) |
| Config | `config.json` → `memory.max_hot_messages`, `max_hot_age_days`, `prune_batch_size` |
| Clock | `Clock` / `FakeClock` injected into `MemoryPruner` |
| Loop | Up to 5 batches; stop on policy clear, no progress, or cap (`consolidation_deferred` trace) |
| Startup | Discover stale sessions (no LLM); consolidate active only; defer others until switch |
| GUI | Timestamp-preserving load; consolidate-before-trim |

Reserved (not evaluated): `TOKEN_LIMIT`, `MEMORY_PRESSURE`.

---

## M1.5 verification ✅ complete

All gate criteria passed (`episodic_memory_benchmark.md`):

| ID | Test | Status |
|----|------|--------|
| M1.5a | `testEpisodicRetrievalEndToEnd` | ✅ |
| M1.5b | `testConsolidationFailureEmbed`, `testConsolidationFailureTransaction` | ✅ |
| M1.5c | `testConsolidationLatencyRecorded` | ✅ |
| M1.5d | `testEpisodicMemoryBenchmarkNegative` | ✅ |

Run: `THOTH_MOCK_EPISODIC=1 ./build/debug/tests/thoth-unit-tests`

---

*Last updated: 2026-07-18 (M4 range restore implemented — see `M4_PROTOCOL.md`)*
