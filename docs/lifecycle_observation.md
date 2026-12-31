# Lifecycle observation projection (F.1 / F.2 / F.3 / F.4.1 / F.4.2 / F.4.3 / F.5.1 / F.5.2 / F.5.3 / F.5.4)

**Status:** F.1 through F.5.4 are published 2026-12-30/31. Publication checkpoint parent `07ede68` / engine `aacb037`. F measurement is complete. Incremental scoring remains pending. Offline PR gate 156/156. Diagnostic only. Not a scoring change.  
**Code:** `external/basic_agent/include/lifecycle_observation.h`, `external/basic_agent/src/lifecycle_observation.cpp`, `external/basic_agent/include/lifecycle_assembly.h`, `external/basic_agent/src/lifecycle_assembly.cpp`  
**Tests:** `tests/lifecycle_observation_tests.cpp`, `tests/embedding_request_telemetry_tests.cpp`, `tests/mid_episode_assessment_tests.cpp`, `tests/in_plan_information_gap_recovery_tests.cpp`, `tests/egar_stage3_skeleton_tests.cpp`, `tests/egar_stage32_methodology_tests.cpp`, `tests/cm1_telemetry_tests.cpp`, `tests/lifecycle_assembly_tests.cpp` (F.4.3)  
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
- embedding-request `plan_id` / `request_id`
- retrieval diagnostics `plan_id` when present

Duplicate `metrics_id`, `generation_id`, and `request_id` rows are counted once. The first cognitive-metrics row for a `metrics_id` / `plan_id` wins, even if a later duplicate disagrees. Generation-call joins ignore non-`GENERATION_CALL` events so generation counts stay generation-only. Generation rows with an empty `plan_id` stay in `unowned_generation_calls` and are not attached to a plan.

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

F.5.1 keeps three satisfaction judgments distinct:

| Judgment | Source |
|---|---|
| Mechanical completion | Trajectory status and `success_score` (`execution_success`) |
| Model-assessed satisfaction | Stage 2 `goal_satisfaction` (`objective_satisfaction`) |
| Verified satisfaction | Stored `goal_satisfaction.verified` polarity, only when verification is authoritative |

`verification_status` reports whether the stored axis is unverified, verified, or conflicting. An unverified axis leaves `verified_satisfaction` unmeasured. A verified axis preserves its recorded polarity. Conflicting verification does not produce an authoritative verified-satisfaction judgment. `outcome_quality.verified` does not become verified satisfaction.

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

## F.3 embedding request telemetry

Provider embedding requests are logged at the shared `EmbeddingEngine` boundary after each actual `InferenceClient::embed` call. Rows go to a sibling append-only file, `embedding_calls.jsonl` (`THOTH_EMBEDDING_CALLS_LOG` override). They are not written to `generation_calls.jsonl`. Harvest readers that treat every generation-call JSONL row as a generation call therefore keep historical generation-only counts. Sealed research artifacts were not modified.

Each row records `request_id`, `input_count`, `provider_ok`, `elapsed_ms`, `output_usable`, `fallback_used`, and available `plan_id` / `session_id` / `task_id`. Source text and vectors are not stored. A G+C batch is one request with `input_count=2`. Reuse that skips `embed()` writes no row. Local TfIdf work is not a provider request.

Provider success and usable output stay separate. A successful provider response with the wrong dimension is `provider_ok=true` and `output_usable=false`. Non-strict TfIdf fallback is recorded on that same request.

Ownership is copied onto the thread that performs the embed. `WorkflowEngine::executeStep` installs the dispatched `plan_id`, `session_id`, and `task_id`. Worker threads do not inherit the launching thread-local stack and do not read the currently active plan. Resume installs the resumed plan id before resume embeddings. `create_plan` assigns `plan_id` before the planner raw-goal embed. `execute_goal` still embeds the structured goal before `create_plan`; that request keeps session/task metadata and an empty `plan_id`. The projection records those unowned rows separately and does not attach them to the later plan.

The projection reports observed unique request counts from owned rows. Complete totals stay unmeasured because log completeness is not established. Summed request `elapsed_ms` is not wall-clock time. Missing embedding telemetry stays unmeasured. Log append failures are swallowed and do not change embedding results, fallback, or asynchronous ownership.

Other limits that remain:

- Historical goals without `experience_eval` rows stay unmeasured for evaluation-call tokens and latency.
- Historical goals without `embedding_calls.jsonl` rows stay unmeasured for embedding requests.
- The pre-plan structured-goal embed at `execute_goal` remains unowned.
- Client-unavailable fallback that never reaches `InferenceClient::embed` writes no provider-request row.
- `provider_usage = unavailable` and metric `total_tokens = 0` are unmeasured cost, not proven zero work.
- `chunks_retrieved` in retrieval diagnostics counts scored candidates before the top-k cut. It is not a delivered count, and its `plan_id` can be stale. Since F.4.3 the projection does not use it.
- Cognitive metrics omit Stage 2 axes. The projection joins those axes from trajectory capture.
- The projection does not grade cognitive correctness.

## F.4.1 measurement integrity

`loadSourcesReadOnly()` records, for each JSONL source, whether the path was provided, whether the file could be opened, how many object rows loaded, and how many malformed lines were skipped. The projection surfaces that status under `sources`. An omitted path is `not_provided`. A provided path that cannot be opened is `unavailable`. An opened empty file is `available` with zero rows.

Completeness restrictions apply only to measurements that depend on the affected source:

- A malformed or unavailable metrics source keeps lifecycle token totals and `computational_measurements` unmeasured. Trajectory execution, Stage 2 axes, and trajectory retrieval delivery stay available when those records are present.
- A malformed or unavailable generation source keeps lifecycle generation totals unmeasured. Surviving owned generation rows may still produce attempt-level observed counts.
- A malformed or unavailable embedding source keeps lifecycle observed embedding totals unmeasured. Surviving owned embedding rows may still produce attempt-level observed counts. Complete embedding totals stay unmeasured.
- Retrieval diagnostics never supply delivered counts, whether the source is clean or malformed. Trajectory retrieval delivery remains independently measured.

A clean or available JSONL source does not establish telemetry completeness. Append-failure counters are deferred. Observed generation and embedding counts remain observations, not proven complete totals.

## F.4.2 remaining generation telemetry

The remaining production `generateCall` paths now append one existing `GenerationCallLog` row after the call returns. `LLMInterface::generateCall` still does not log on its own. Flags, prompts, parse, retry, reuse, token ceilings, extraction closeouts, and scores are unchanged.

| Call type | Ownership | Token ceiling | Notes |
|---|---|---|---|
| `mid_episode_assess` | plan / session / task | `-1` → `Config::max_tokens` 512 | Default off |
| `information_gap_assess` | plan / session / task | `-1` → 512 | Default off. Reuse of a mid-episode or prior accepted record writes no row |
| `experience_skeleton` | plan / session / task | `-1` → 512 | Default off |
| `experience_methodology` | plan / session / task | isolated 1024 | Default off. Shared `max_tokens` stays 512 |
| `cm1_discovery` | empty `plan_id` / `session_id` / `task_id` | `kCm1EvidenceNumPredict` 256 | Default off via `cm1CorroborationEnabled()`. Rows stay unowned |

Parse classification reuses each path’s existing parser: `MidEpisodeAssessment::parseModelResponse`, `parseSkeletonExtractionJson`, `parseMethodologyExtractionJson`, and the CM-1 discovery corroboration classification. Provider, parse, validation, acceptance, and durable persistence stay separate. An in-memory apply recorded on a generation row is not durable persistence.

Discarded mid-episode and information-gap results still log the actual call. Those discarded rows record provider telemetry and leave unperformed parse and validation unmeasured. The runtime still skips parse and apply for discarded results. Yield or a budget rejection before inference writes no row. A later retry `generateCall` is a new `generation_id`. A later save failure does not rewrite the generation row.

The F.1 projection already joins owned generation rows by `plan_id`. New owned rows therefore appear in existing attempt counts. Unowned discovery rows stay in `unowned_generation_calls` and are not attached to a plan. Missing historical telemetry stays unmeasured.

### Remaining `generateCall` coverage

| Call type | Log |
|---|---|
| `plan` / `plan_retry` / `revision` / `revision_retry` | already logged |
| `synthesis` | already logged |
| `experience_eval` | already logged |
| `evidence_judgment` | already logged |
| `memory_summary` | already logged |
| `self_correct` | already logged |
| `mid_episode_assess` | F.4.2 |
| `information_gap_assess` | F.4.2 |
| `experience_skeleton` | F.4.2 |
| `experience_methodology` | F.4.2 |
| `cm1_discovery` | F.4.2 |

Intentional exclusions:

- Chat and other `LLMInterface::query()` / `queryDetailed()` traffic. No chat telemetry expansion.
- Direct `generateCall` in unit tests. Those are not runtime lifecycle calls.
- Logging inside `LLMInterface::generateCall`. That would double-count already logged callers.
- Yield, indexing, provenance, empty-index, flag-off, reuse, already-accepted, already-attempted, and budget-rejection paths that never enter inference.
- Exceptions that never return a `generation_id`.

## F.4.3 read-only lifecycle assembly

`thoth-engine --inspect-lifecycle <plan_id|trajectory_id>` prints one goal lifecycle as JSON. It runs after argument parsing and before `EngineRuntime::create()`, so no inference client is created and startup probing does not run. `.env` loading still applies, so paths match the engine. Combining the flag with another mode or option is a usage error. Diagnostics go to stderr. Stdout carries one JSON document, serialized with invalid UTF-8 replaced.

The assembly (`lifecycle_assembly.{h,cpp}`) is diagnostic only. Stop the engine that owns the workspace before inspecting it.

**Reads.** Trajectories come from a private snapshot of `memory.db` (`createConsistentMemorySnapshot`), so rows that exist only in the WAL are included. The snapshot directory is created with `mkdtemp` under the system temporary directory (`TMPDIR` when set) and removed on every exit path. Inspection refuses a temporary directory inside the workspace or logs directory. The copy is opened directly through `SQLiteMemoryRepository`, which writes only to the copy. Workspace, logs, and log paths use non-creating resolvers with the same precedence as the engine. Telemetry logs load in full with the existing loader. A log path that is not a regular file is `unavailable`. `grag_benchmark.jsonl` is not loaded; its source reads `not_provided` with the reason.

**Trajectory source.** `sources.trajectories` reports availability, expected and loaded row counts, malformed rows, rows without a plan id, and any error. The row count must equal the snapshot's trajectory count. When the source is unavailable or incomplete, every lifecycle gets a lineage issue (`trajectory_source_unavailable` or `trajectory_source_incomplete`) and lifecycle totals are withheld.

**Successor links.** A successor plan without a stored trajectory is attached to its predecessor when the predecessor link survives in `plans.plan_json.experience_capture` or in an `active_plans` checkpoint (`working_trajectory.capture`, or the checkpoint's own `experience_capture`). Checkpoint contents are not fed in as trajectories. The successor attempt has `record_origin` `unrecorded_successor`, and the lifecycle issue is `successor_trajectory_missing`, so lineage is incomplete. Because the terminal attempt is unrecorded, lifecycle execution success, objective satisfaction, learning value, and retrieval totals are `unmeasured`. When the links from these sources name different predecessors, the successor is attached to none of them. The successor and every candidate lifecycle get `conflicting_predecessor_links`, and the conflicting links are listed. Existing issues such as `cycle` keep precedence; all issues are listed in `lineage_issues`. `getAllCognatePlans()` and `getAllActivePlans()` have no independent row count, so a silent short read there cannot be detected.

**Retrieval counts.** Delivered counts come only from recorded `retrieved_chunk_count` values on trajectory steps, or from cognitive metrics when the trajectory records no retrieval step. A recorded zero stays zero. A retrieval step without a count, such as a timeout, exception, empty query, blocked step, or tool-backed step, makes the attempt total `unmeasured` with reason `retrieval_step_count_missing`. Cognitive metrics skip such steps too, so they are not used to fill the gap. Counts recorded on the other steps are kept in `observed_retrieved_chunk_count` with `complete_total: false`. The lifecycle total is withheld the same way, including on the terminal-metrics path, and the observed sum across the lifecycle is kept with `complete_total: false`.

**Output.** The document contains `status`, the requested id, resolved paths, the selected `lifecycle`, its `attempts` in chain order with branches in a stable order, `sources`, `measurement_limitations`, and both unowned buckets, labeled `unowned_scope: whole_log`. `inspection_flags` lists log-only attempts, unrecorded successors, predecessor-link conflicts, each unavailable or malformed source, and the excluded retrieval diagnostics. Assembly output adds `record_origin` (`trajectory`, `unrecorded_successor`, or `log_only`), `member_plan_ids`, and `lineage_issues`. Cycle roots are the lexicographically smallest member. Callers of `project()` that do not set the assembly inputs keep the previous output.

| Status | Exit code |
|---|---|
| `found`, including incomplete lineage | 0 |
| Usage error or unexpected internal error | 1 |
| `not_found` with an intact trajectory source | 2 |
| `indeterminate`, when the id is absent and the trajectory source failed or is incomplete | 3 |

Limits:

- The database and logs are not one atomic snapshot. The snapshot helper requires the five experience tables, so an older database missing one is unavailable.
- Logs can hold plan ids from other workspaces. The `log_only` flag is the only signal for that.
- A full plan revision drops the successor link from the `plans` row, and `abort_on_failure` deletes the checkpoint. When both copies are gone, the inspection cannot detect the successor (`improvements.md`, open register).
- A continuation that has not created its successor yet is not treated as a known successor.
- A forced kill during inspection can leave a private temporary directory behind.

## F.5.1 objective satisfaction and unresolved requirements

The projection now joins durable post-attempt Stage 2 capture into each attempt and the terminal lifecycle:

| Observation | Source |
|---|---|
| `verification_status` | Stored `goal_satisfaction.verified` and `verified_conflict` |
| `verified_satisfaction` | Recorded polarity, only when verification is authoritative |
| `goal_progress` | Durable `evaluation.goal_progress` |
| `information_requirements` | `capture.information_requirements` with scope `post_attempt_stage2_assessment_only` |
| `assessment_classification` | Diagnostic `AssessmentContinuation::classify` |

Missing evaluation or capture leaves these joins unmeasured. Unevaluated `goal_progress` is unknown. An evaluated empty `unresolved_reason` is a measured empty string. An empty requirements envelope is a measured count of zero. A malformed envelope is unmeasured, not zero. The projection copies existing item fields and does not invent justification, decision, or epistemic class. It does not create requirement items from `unresolved_reason` when the envelope is absent. `mid_episode_assessment` and `information_gap_assessment` are not read.

`AssessmentContinuation::classify` is reused only as a diagnostic reading. The result records `observation_only: true` and `authorizes_continuation: false`. The projection has no Config, tool registry, or live reflection counters, so the classification names the assumed diagnostic context and the unavailable runtime constraints. Retrieval and llm feasibility can be classified from the stored capability. Tool feasibility stays unmeasured with reason `tool_permission_not_recorded`. Unavailable satisfaction is not treated as evidence of a blocked objective.

Lifecycle F.5.1 fields come from the terminal attempt. Requirement counts are not summed across the chain. When assembly marks `successor_trajectory_missing` or `conflicting_predecessor_links`, lifecycle F.5.1 fields are withheld as unmeasured with the same lineage reason used for objective satisfaction.

## F.5.2 information delivery and operation contribution

The projection now joins stored retrieval chunks, LLM `included_evidence` references, and tool/computation records into four observation layers:

| Observation | Source |
|---|---|
| `information_acquisition` | Retrieval step counts and stored chunk contents, with hashes computed from content |
| `information_delivery` | LLM `included_evidence`, hash-list agreement, truncation, and prompt size |
| `information_omission` | Prior acquired occurrences absent from that LLM step’s resolved included refs |
| `operation_records` | Tool step status, stored-result presence, and later computation delivery |

Chunk delivery and omission use `source_step_id`, `chunk_index`, and `content_sha256`. Duplicate content does not collapse acquisition occurrences. Empty chunk content is ineligible for delivery. Diagnostics, `retrieval_sets`, and cognitive metrics do not supply delivered counts or hashes.

Incomplete acquisition, count/content mismatches, and malformed or unresolved delivery references keep established observations without claiming complete omission totals. Missing `included_evidence` leaves delivery and omission unmeasured. A present empty list is a measured empty set. Disagreeing `cm1_included_content_sha256` is a conflict and is not an authoritative delivered-hash set.

Explicit computation omission is distinct from absent delivery records. A later LLM step that records `delivery=omitted` is a measured omission. A missing `included_computations` record stays unmeasured and is not treated as omission. Delivery is not semantic reliance or actual contribution; those remain unmeasured.

Lifecycle F.5.2 fields come from the terminal attempt. Occurrence and omission counts are not summed across the chain. When assembly marks `successor_trajectory_missing` or `conflicting_predecessor_links`, lifecycle F.5.2 fields are withheld as unmeasured with the same lineage reason used for objective satisfaction. `mid_episode_assessment` is not read. F.5.2 does not treat gap-recovery steps as delivery joins.

## F.5.3 correction and recovery

The projection now joins revision, `self_correct`, reflection/Slice C continuation, and information-gap recovery records into distinct correction observations:

| Observation | Source |
|---|---|
| `correction_assessment` | Information-gap envelope, mechanical `reflection_observed`, `self_correct` `{valid, reason}`, assessment-guided continuation brief |
| `correction_initiation` | Revision generation, `revisions_count`, gap-assess or `self_correct` calls, reflection trigger, successor continuation |
| `correction_action_completion` | Accepted or keep-existing revision, recorded recovery step, completed `self_correct`, recorded successor attempt |
| `substantive_change` | Comparable `plan_initial` versus plan/checkpoint snapshot step ids, executed step ids absent from `plan_initial`, or `recovery_added_new_content` |
| `verified_problem_resolution` | Remains `unmeasured`; correction records do not establish verified resolution |

Accepted revision alone does not establish substantive plan change. Keep-existing revision is action completion without substantive change. Empty trajectory `revisions[]` is not a usable revision history. `revisions_count` can increment on keep-existing revision and is initiation evidence only.

A recorded recovery step is action completion. Retrieval success is measured only when the stored result records `success`, `error`, or `failed`. Recovery-step presence alone leaves retrieval success unmeasured. `self_correct` `{valid, reason}` is assessment and completed verification, not a later repair and not verified resolution.

Attempt-level `outcome_changes` stay unmeasured because one attempt has no comparable before-and-after pair. `subsequent_outcomes` preserve later mechanical completion and Stage 2 satisfaction on that attempt. Lifecycle `correction_relationships` list each member attempt’s correction observations and pairwise predecessor/successor relationships. Outcome changes are reported only when both sides are comparable. Causality and effectiveness stay unmeasured. Correction counts are not aggregated, and the terminal attempt is not the only source.

When assembly marks `successor_trajectory_missing` or `conflicting_predecessor_links`, predecessor correction observations are preserved on `correction_relationships` and the lineage reason is recorded. F.5.3 does not copy only the terminal attempt. Plan and checkpoint snapshots join existing attempts only; an unlinked plan is not an attempt. `decision_trace` is not an inspection source. `mid_episode_assessment` is not read.

## F.5.4 intermediate reasoning and checkpoints

The projection now joins stored LLM conclusions, intermediate-conclusion delivery records, mid-episode assessments, and extraction records into distinct reasoning observations:

| Observation | Source |
|---|---|
| `generated_reasoning` | Stored LLM `data.response`, `conclusion_kind`, generation id, finish reason, and `synthesis_output_incomplete` |
| `intermediate_conclusion_delivery` | Later LLM `included_intermediate_conclusions`, overall delivery, and truncation flags |
| `intermediate_conclusion_omission` | Explicit `delivery=omitted` records on those later LLM steps |
| `checkpoint_assessment` | Durable `mid_episode_assessment` records and latest `mid_episode_assess` generation outcome |
| `checkpoint_delivery` | Remains unmeasured when a later LLM step exists, because brief delivery is not recorded on LLM results |
| `model_assessed_progress` | Accepted checkpoint records, scoped to in-episode reasoning only |
| `verified_reasoning_correctness` | Remains `unmeasured`; model-generated or provisional records are not verified correctness |
| `extraction_status` | Existing F.1 skeleton and methodology joins, plus copied `verified` when the record stores a boolean |

`generated_reasoning` records model-generated conclusions. It is not proof of meaningful or correct reasoning. Response text is hashed and counted; the recorded conclusion does not copy the response body into the observation.

Incomplete-output qualifications stay on the recorded conclusion. An explicit boolean `synthesis_output_incomplete` flag measures completeness. A `true` flag leaves the conclusion incomplete. A `false` flag can measure a complete recorded conclusion when finish reason is not `length`. Missing or null flags leave conclusion completeness unmeasured. `finish_reason=length` still records an incomplete conclusion.

Intermediate-conclusion delivery uses `step_id` and `content_sha256` against a prior recorded conclusion. Delivery classifications, source identity, and recorded `source_chars` / `delivered_chars` are checked for consistency. Full delivery requires equal positive character counts. Partial delivery is truncated delivery, not omission. Explicit omitted delivery is a measured omission. Missing provenance stays unmeasured and is not treated as omission. Conflicting classifications, unresolved source identity, hash mismatches, or character-count disagreement are preserved without an authoritative delivery measurement. Omission totals stay unmeasured in those cases.

Checkpoint assessment is distinct from Stage 2 satisfaction. Accepted mid-episode records can measure in-episode model-assessed progress. Generation success without a durable accepted record is not durable checkpoint acceptance. When a later LLM step follows an accepted checkpoint, checkpoint delivery stays unmeasured with reason `checkpoint_delivery_not_recorded`. F.5.1 still does not read mid-episode assessment as Stage 2 progress. F.5.3 recovery observations are not duplicated.

Extraction status copies F.1 skeleton and methodology status. A stored boolean `verified` is copied when present. Provisional or model-generated extraction is not verified correctness. Extraction research remains closed.

Lifecycle `intermediate_reasoning_observations` list each member attempt. Counts are not aggregated, and the terminal attempt is not the only source. When assembly marks `successor_trajectory_missing` or `conflicting_predecessor_links`, predecessor reasoning observations are preserved and the lineage reason is recorded.

## Out of scope

F.1, F.2, F.3, F.4.1, F.4.2, F.4.3, F.5.1, F.5.2, F.5.3, and F.5.4 do not change mechanical scores, Stage 2 evaluation acceptance, retrieval ranking, prompts, or inference count. F measurement is complete. Incremental scoring remains pending. Extraction research remains closed.
