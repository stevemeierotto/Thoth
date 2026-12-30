# Plan Reuse & Trajectory Tuning Reference

**Purpose:** Single reference for tunable thresholds affecting plan history reuse, trajectory-aware GRAG, and reflection replan. Constants live in `external/basic_agent/include/plan_reuse_config.h`.

**Last updated:** 2026-12-15 (G1e defaults vs persisted workspace overrides; see `GRAG.md` §8.6)

---

## Plan history reuse (`past_plans` table)

| Constant | Default | Location | Effect |
|----------|---------|----------|--------|
| `PlanReuse::kMinSuccessScore` | **0.6** | `memory.cpp` → `retrieveSimilarPlans()` | Plans below this `success_score` are never injected |
| `PlanReuse::kSuccessBoostThreshold` | **0.8** | `memory.cpp` | Plans at/above this get a ranking boost |
| `PlanReuse::kSuccessBoost` | **0.1** | `memory.cpp` | Added to cosine similarity for high-success plans |
| `PlanReuse::kDefaultRetrieveLimit` | **3** | `ExecutiveController::execute_goal` | Top-K similar plans retrieved |
| `PlanReuse::kOutlineMaxChars` | **500** | `build_plan_reuse_context()` | Max outline JSON chars in planner injection |

**Tuning notes:**
- Raise `kMinSuccessScore` to **0.8** if low-quality plans leak into prompts.
- Lower `kSuccessBoost` if high-success plans dominate unrelated goals.
- Increase `kDefaultRetrieveLimit` for richer context (prompt size cost).

**Storage:** `SQLiteMemoryRepository::storePastPlan()` → table `past_plans` (embedding v2).  
**Not used for reuse:** `cognate_plans` (active snapshots / LLMPlanner `save_plan`). As of 2026-12-30, `save_plan` no longer writes `plans.embedding`.

---

## Trajectory-aware GRAG (`w_t`)

| Constant / config | Default | Location | Effect |
|-------------------|---------|----------|--------|
| `TrajectoryReuse::kMinEpisodeStepsForEmbedding` | **3** | `trajectory_builder.cpp` | Fewer steps → zero T vector |
| `TrajectoryReuse::kZeroVectorEpsilon` | **1e-6** | `executive_controller.cpp` | Forces `wt=0` when T is effectively zero |
| `Config::wt` default | **−0.05** | `config.h` / `config.cpp` | G1e compiled default |
| `docker/experiment/retrieval_config.json` → `trajectory` | **−0.05** | Tracked Docker/EGAR seed | Copied into new isolated volumes by `isolated-up.sh` |
| Workspace `retrieval_config.json` → `trajectory` | **On-disk value** | Under active workspace root | Overrides `Config::wt` at plugin load when file exists; **not** auto-migrated |

**Load order (effective $w_t$):** compiled default (−0.05) → `loadRetrievalConfig(workspace/retrieval_config.json)` if present (may be historical +0.20) → synced into `RetrievalConfig` on retrieve → trajectory term contributes only when T is non-degenerate (≥3 episode steps and non-zero embedding). `testG1eTrajectoryDefault` locks non-migration of existing files.

**Workspace root:** `THOTH_WORKSPACE_PATH` if set; else `<project_root>/agent_workspace`. Cursor agent shells may retain a research-run export across turns — do not confuse that override with the host product workspace (`docs/GRAG.md` §8.6).

**G1d close-out (2026-07-18):** Positive-weight ablation → **DROP**. Superseded for production by G1e Phase 4.

**G1e Phase 4 (2026-07-19):** Accepted polarity `trajectory: -0.05` (KEEP). Evidence: `run-1784408754379`. Magnitude tuning **paused, not dropped** (e.g. `−0.40` later). Empty-T executive zeroing remains.

**Host operator note (2026-12-15):** P0 aligned this host’s gitignored `agent_workspace/retrieval_config.json` from +0.20 → −0.05 (backup retained). Restart required for already-loaded processes; not performed in P0/P1.

**Tuning notes:**
- Resume magnitude probes only under a locked G1e amendment / owner approval.
- Empty-T executive zeroing remains as defense in depth.
- Prefer aligning on-disk workspace files to the Docker seed rather than changing compiled defaults.

---

## Reflection replan

| Constant | Default | Location | Effect |
|----------|---------|----------|--------|
| `Reflection::kScoreThreshold` | **0.6** | `executive_controller.cpp` | Below this trajectory score → reflection replan |
| `Reflection::kMaxReflections` | **2** | `executive_controller.h` (`MAX_REFLECTIONS`) | Max reflection cycles per goal |

Reflection replan now also calls `retrieveSimilarPlans()` (same thresholds as above).

---

## Observability — where to look

### Structured logs (`agent_workspace/app_log.jsonl`)

| Event | Component | When |
|-------|-----------|------|
| `PLAN_REUSE_INJECTION` | `executive` | Past plans injected (`source`: `execute_goal` or `reflection_replan`) |
| `REFLECTION_REPLAN` | `executive` | Low score triggers replan |
| `PLAN_HISTORY_STORED` | `executive` | Plan written to `past_plans` + `cognate_plans` + trajectory |
| `PLANNER_CONTEXT_ASSEMBLY` | `planner` | LLMPlanner summarizes all context sources |
| `TRAJECTORY_INJECTION` | `planner` | Similar trajectories injected |
| `STRATEGY_INJECTION` | `planner` | Strategies injected |
| `COGNATE_PLAN_PERSISTED` | `planner` | Snapshot saved to `cognate_plans` |

### Decision trace (`agent_workspace/decision_trace.jsonl`)

Same events via `ControllerEvent` types:
- `PLAN_REUSE_INJECTION`
- `REFLECTION_REPLAN`
- `PLAN_HISTORY_STORED`

Metadata includes thresholds used at runtime (e.g. `min_success_score`, `reflection_threshold`).

### GUI pipeline

```
ExecutiveController → BasicAgentPlugin::onEvent → AgentInterface → MainFrame
```

- **AgentInterface:** `[AgentInterface] bridge event ...` for the three plan-reuse event types
- **MainFrame:** status bar + stderr for `PLAN_REUSE_INJECTION`, `REFLECTION_REPLAN`, `PLAN_HISTORY_STORED`

---

## Changing constants

1. Edit values in `plan_reuse_config.h` (plan reuse + reflection + trajectory builder).
2. For GRAG `wt`, edit `agent_workspace/retrieval_config.json` (not `memory.db`).
3. Rebuild: `cmake --build --preset build-debug`
4. Re-run benchmarks if changing retrieval weights: `./build/debug/external/basic_agent/run_grag_benchmark`

---

## Related docs

- `docs/GRAG.md` — scoring formula
- `docs/TESTING.md` — unit tests and reflection testing
- `docs/cursor_list.md` — alignment backlog
