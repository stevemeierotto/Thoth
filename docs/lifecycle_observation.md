# Lifecycle observation projection (F.1 / F.2)

**Status:** F.1 and F.2 implemented and committed locally 2026-12-30. Diagnostic only. Not a scoring change.  
**Code:** `external/basic_agent/include/lifecycle_observation.h`, `external/basic_agent/src/lifecycle_observation.cpp`  
**Tests:** `tests/lifecycle_observation_tests.cpp`  
**Roadmap:** [`master_roadmap.md`](master_roadmap.md) §F

This projection reads records the runtime already writes. It does not create a persistent store. Runtime cognition does not join these logs and does not depend on the projection.

## What it projects

`Thoth::LifecycleObservation::project()` returns two units:

| Unit | Key | Meaning |
|---|---|---|
| Plan attempt | `plan_id` | One stored plan execution, including its revisions and resumes |
| Goal lifecycle | root `plan_id` | The predecessor chain from the first attempt through the terminal successor |

Joins use existing identifiers:

- trajectory `plan_initial.plan_id`, otherwise `traj-<plan_id>`
- cognitive metrics `plan_id` / `metrics_id`
- generation-call `plan_id` / `generation_id`
- retrieval diagnostics `plan_id` when present

Duplicate `metrics_id` and `generation_id` rows are counted once.

## Identifier and lineage semantics

| Event | `plan_id` | Lineage effect |
|---|---|---|
| `create_plan` | New id | Starts a plan attempt |
| `revise_plan` | Same id | Stays inside the same attempt |
| Resume | Same id | Stays inside the same attempt; metrics may be `metrics_partial` |
| Reflection or Slice C successor | New id | New attempt; successor capture stores `predecessor_plan_id` and `predecessor_trajectory_id` |

A successor is not a second goal. Lifecycle execution, objective satisfaction, and learning value come from the terminal attempt. Mechanical scores are not summed across the chain.

Successor handoff copies the predecessor metrics checkpoint. Terminal `retrieved_chunk_count` and token counters can therefore span the chain. The projection counts those terminal metrics once and does not add predecessor attempt retrievals on top of them.

## Three judgments

These stay separate:

| Judgment | Source |
|---|---|
| Execution success | Plan/trajectory terminal status and mechanical `success_score` |
| Objective satisfaction | Stage 2 `goal_satisfaction` |
| Learning value | Stage 2 `learning_value` |

`outcome_quality` is also projected and is not a substitute for goal satisfaction. A completed plan with `success_score = 1.0` can still have unknown satisfaction and unknown learning value.

## Observation states

| State | Use |
|---|---|
| `measured` | The records contain the value |
| `unknown` | Stage 2 ran or was stamped, and the axis is unevaluated or polarity `unknown` |
| `unmeasured` | The join, field, usage report, or extraction record is missing |
| `inapplicable` | Supporting evidence shows the criterion does not apply |

Unknown, unmeasured, and inapplicable states are not failures. Failed Stage 2 infer leaves satisfaction and learning value `unknown`. An active plan leaves execution `unmeasured`.

## Measurement limitations

Complete lineage does not imply complete computational measurements. If terminal metrics are `metrics_partial`, lifecycle retrieval totals, token totals, and `computational_measurements` stay `unmeasured`. Lineage completeness is recorded separately.

Missing information is not classified `inapplicable` without supporting evidence:

- Absent `reasoning_skeletons` or `methodologies` is `unmeasured`. Current default-off extraction does not write a disabled marker, so absence alone is not evidence that extraction was disabled.
- `inapplicable` extraction requires record evidence such as `skeleton_extraction.enabled = false` or status `disabled`.
- A historical skeleton or methodology object is `measured`, including `extract_failed`.
- Synthesis delivery fields are `unmeasured` when trajectory steps are missing. They are `inapplicable` only when recorded steps show that no LLM step ran.

## F.2 evaluation telemetry

Stage 2 autonomous evaluation and CM-1 learning reevaluation now write `experience_eval` rows to the existing generation-call log after each actual `generateCall`. Both keep `call_type=experience_eval`. `step_ids` distinguishes Stage 2 (`autonomous_infer:<traj_id>:0`) from CM-1 (`feedback:` / `label:` keys). Historical rows without `step_ids` still count as evaluation calls when present.

The projection keeps these observations separate:

| Observation | Source |
|---|---|
| Latest Stage 2 generation outcome | Latest matching generation-call row: `provider_ok`, `parse_ok`, `validation_ok`, `finish_reason`, `failure_class` |
| Durable Stage 2 evaluation | Trajectory capture `autonomous_infer` / `autonomous_infer_failed` keys |
| Objective satisfaction and learning value | Durable Stage 2 axes |

An in-memory merge recorded on a generation row is not durable evaluation. If the later save fails, capture stays unevaluated and satisfaction stays unknown until a durable retry. Duplicate `generation_id` rows are counted once. Budget rejection and cancellation before inference write no generation row. Missing `experience_eval` telemetry remains unmeasured.

Other limits that remain:

- Historical goals without `experience_eval` rows stay unmeasured for evaluation-call tokens and latency.
- Embedding calls have no per-goal append log.
- `provider_usage = unavailable` and metric `total_tokens = 0` are unmeasured cost, not proven zero work.
- `chunks_retrieved` is delivery volume, not corpus coverage.
- Cognitive metrics omit Stage 2 axes. The projection joins those axes from trajectory capture.
- The projection does not grade cognitive correctness.

## Out of scope

F.1 and F.2 do not change mechanical scores, Stage 2 evaluation acceptance, retrieval ranking, prompts, or inference count. F.3 and later scoring remain unstarted.
