# Thoth Improvements Register

**Version:** 2.0
**Status:** Authoritative detailed open-work register  
**Architectural sequence:** [`master_roadmap.md`](master_roadmap.md)  
**Historical record:** [`completed_improvements_log.md`](completed_improvements_log.md)

This file holds item-level upcoming work, open findings, deferred optimizations, and the M0 security register. Architectural responsibilities A–L and the architectural development sequence M0–M9 live in `master_roadmap.md`. Completed repairs live in `completed_improvements_log.md`. Architectural M0–M9 is distinct from memory consolidation M1–M4.

---

## Rules for This Document

1. Completed work must be moved to `docs/completed_improvements_log.md`.
2. Architecture specifications live in: `PLAN.md`, `GRAG.md`, `NODE.md`, `cognate.md`. Architectural sequencing lives in `master_roadmap.md`.
3. Implementation status lives in: `GRAG.md` (spec + audit), `completed_improvements_log.md`, `architectural_facts.md`, and `benchmark_results.md`. Before implementing any work that touches GRAG or ExecutiveController, read both the relevant spec AND the relevant status file. Status takes precedence on what already exists — do not re-implement or regress completed work.
4. Register items must not contradict architecture documents or `master_roadmap.md`.
5. This register keeps the historical phase order: core infrastructure → observability → capabilities → memory → research. Current development sequence is in `master_roadmap.md`.
6. **Gemini must pause for confirmation between every step and every phase.**

---

## How to Use This Document (For Gemini)

You are implementing items from the Thoth open-work register. Architectural sequence is in `master_roadmap.md`.

Before making any changes:
- Read `AGENTS.md` in full.
- Read the architecture document referenced in the phase you are implementing.
- Confirm all naming conventions: `snake_case` filenames, `PascalCase` class names.
- New source files → `external/basic_agent/src/`
- New headers → `external/basic_agent/include/`
- Do NOT touch GUI files.
- Do NOT add new external dependencies unless explicitly stated.
- Add all new `.cpp` files to `external/basic_agent/CMakeLists.txt`.

**At every step:**
- Output only what the step requests.
- Explain reasoning clearly.
- Keep implementation minimal and testable.
- **Wait for explicit confirmation before proceeding to the next step.**

**At every phase boundary:**
- Summarize what was completed.
- List files created or modified.
- **Wait for explicit confirmation before starting the next phase.**

---

## Phase Order

**Legend:** ✅ Complete · 🔶 Partial · 📋 Not started · 🚫 Stub

| # | Phase | Priority | Status |
|---|---|---|---|
| 3 | Memory Stability | High | 🔶 Partial |
| 4 | Advanced Reasoning | High | 🔶 Partial |
| 5 | Self-Building Capability | — | 📋 Future expansion (optional) |
| 9 | LLM-Driven Step Generation | Critical | ✅ Complete (see completed_improvements_log.md) |
| 10 | Resume Completeness | High | ✅ Complete (see completed_improvements_log.md) |
| 11 | Dynamic Plan Revision | High | ✅ Complete (see completed_improvements_log.md) |
| 12 | Extended Agent & Tool Re-enablement | Medium | ✅ Complete (see completed_improvements_log.md) |

**Active work:** Architectural **M0** is closed as the initial security baseline, with documented deferred limitations; see the M0 security register below. Next active development milestone: architectural **M1** cognitive lifecycle scoring. The scoring contract remains undecided. Research forks that still need an owner decision are **B1** freeze ([`B1_PROTOCOL.md`](B1_PROTOCOL.md) v1.1 candidate), **E3** SCR harness, and memory-track **M5** vector benchmarks. **G1e** production weight is KEEP@−0.05; magnitude probes stay paused. Memory consolidation **M4 ✅**. **E1 ✅**; **E2 Phases A–E ✅**. **C6 Phase 3 ✅** (sealed; no official window). **C6.4 v1.0** 🔒 2026-09-27 — Phases 1 and 3–7 machinery are on `main`; Phase 8 is not approved; no official window is open ([`C6_phase4_protocol.md`](C6_phase4_protocol.md)). Incremental cognitive scoring remains architectural M1 and is not started. **GUI client/server:** Phase 0–12A ✅; Phase 12B+ remains a placeholder, not active work. **CSG-A** A.1–A.3 ✅; automatic cross-restart retrieval **deferred 2026-09-25** (Engine refactor). Supported path is the goal-banner **Run** button — [`CHAT_SESSION_GOAL_PROTOCOL.md`](CHAT_SESSION_GOAL_PROTOCOL.md). **CSG-B ✅ B.1–B.4** including manual acceptance 2026-09-13. Hierarchical subgoals, F-series, `apply_diff`, NODE, F+1, L3, and the DWP editor stay deferred. See `cursor_list.md`.

**EGAR extraction research (2026-12-26):** Stage 3.1 identification and Stage 3.2 methodology extraction research is **CLOSED**. Further extraction development is **deferred, not abandoned**. Mechanical capture/sanitizer behavior remains; semantic extraction effectiveness is unproven. Stage 3.1 skeleton extraction and Stage 3.2 methodology extraction are both default-off as of 2026-12-30 (`THOTH_SKELETON_EXTRACTION`, `THOTH_METHODOLOGY_EXTRACTION`). See [`EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md`](EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md) and `completed_improvements_log.md`. Independent remaining EGAR objectives: **E3** SCR harness, **B1** freeze, and **C6.4** longitudinal observation. Recommended return point: **E3**.

---

## M0 security register (2026-12-31)

**Status:** ✅ 2027-01-01 — M0 closed as the initial security baseline. Owner decision 2026-12-31: local-only operation on Anubis; no direct remote Engine API access. M0.2–M0.5 repairs are deployed on DEV image `thoth-engine:m06-candidate` (`sha256:280a517a8799eb2d691fa687321db82e7141ebd65ff33fd2508899d89003a352`). M0.6 live containment, connectivity, empty-index, and original-volume checks passed. M0.7 closed from existing repair and verification evidence. Deferred limitations remain outstanding security items. Firewall and router settings are unchanged. See `completed_improvements_log.md`.
**Sequence:** Architectural M0 in [`master_roadmap.md`](master_roadmap.md). Next active development milestone: architectural M1 cognitive lifecycle scoring.
**Supporting facts:** [`audit.md`](audit.md) (2026-06-18 historical snapshot; M0.7 updated only the status banner), [`TOOLS.md`](TOOLS.md), [`plan_f_engine_runtime_http.md`](plan_f_engine_runtime_http.md), [`plan_i_docker_compose_v1.md`](plan_i_docker_compose_v1.md), [`THOTH_ARCHITECTURE_INTEGRITY_REMEDIATION_PLAN.md`](THOTH_ARCHITECTURE_INTEGRITY_REMEDIATION_PLAN.md).

M0 established a verified initial security baseline. Enforcement in the repaired gates is deterministic and independent of model judgment, cognitive scoring, or experiential learning. Documenting a placeholder control is not a repair unless effective enforcement already exists elsewhere. Deferred limitations below remain outstanding and are not treated as closed repairs.

This register does **not** authorize starting an unauthenticated Engine with unrestricted port publishing merely to demonstrate exposure. Legitimate remote-access requirements and existing protections are established first. Containment changes are proposed only after that record exists.

### Existing protections to reuse

| Protection | Current fact |
|---|---|
| Host `--serve` default bind | `127.0.0.1` unless `--bind` or `THOTH_ENGINE_BIND` is set |
| Compose llama host publishes | `127.0.0.1:8080` and `127.0.0.1:8081` in `docker-compose.yml` |
| Compose Engine host publish | `127.0.0.1:${THOTH_ENGINE_PUBLISH_PORT:-8090}:8090`. Isolated 8091/8092 and TOKEN-CHAR 8093 inherit that mapping |
| Planner tool interlock | Default `LLMPlanner` / `PlanValidator` reject `TOOL` steps |
| Shell gate | `allow_shell_exec` defaults false on `run_tests` and `code_modify` build |
| RAG sandbox | `IndexManager` rejects paths outside `agent_workspace/`; corpus names are sanitized |
| Chat `evaluate` | Blocked on the chat path before registry dispatch |
| Chat confirmation | Model JSON `confirmed` is ignored. Confirmation-required tools need a single-use in-process operator grant bound to the stored pending operation |
| `web_scrape` destination policy | M0.4 enforces `allow_web` and `allow_network` at execution, allows only HTTP/HTTPS, denies non-public destinations after DNS, revalidates redirects, disables environment proxies, pins resolved addresses, and bounds the operation to 10 seconds and 1 MiB |
| Registry and tool policy gates | M0.5 enforces `enable_tools` in `ToolRegistry::executeTool` after containment and before confirmation. Gmail tools require `allow_network`. `project_analyze`, `store_fact`, and `code_modify` file operations require `allow_file_io`. `code_modify` build remains gated by `allow_shell_exec`. `code_modify` and `project_analyze` resolve paths and reject symlink escapes |
| Retrieval admission | Scope / ALP / fixed-evidence containment when those modes apply |
| HTTP library | Published engine vendors cpp-httplib 0.72.0 (`d244374` / parent `e96d180`) |

### Confirmed from code and configuration

| Item | Fact |
|---|---|
| Engine HTTP authentication | Plan F and Plan I excluded API authentication. Registered HTTP routes accept unauthenticated requests |
| Compose Engine publish form | M0.2 changed the host mapping to `"127.0.0.1:${THOTH_ENGINE_PUBLISH_PORT:-8090}:8090"`. Isolated 8091/8092 and TOKEN-CHAR 8093 inherit that mapping. Container bind `0.0.0.0` remains the Plan I requirement |
| Chat confirmation | M0.3 removed model self-confirmation. `ToolRegistry` ignores JSON `confirmed`. Local GUI approval is in-process only. HTTP and remote GUI confirmation stay fail-closed. No unauthenticated approval endpoint was added |
| Goal-path confirmation | M0.3 removed `WorkflowEngine` automatic `confirmed=true`. Confirmation-required executive tools fail closed. Evaluate-only dispatch is unchanged. Resume and hand-built plans still skip `PlanValidator`, so dispatch remains the mandatory gate |
| `web_scrape` | M0.4 enforces destination policy in `WebScrapeTool`. `requires_confirmation()` remains false. Flag defaults remain true. Inference HTTP stays on the existing backend path |
| `ConstraintChecker` | Placeholder prefix/substring denylist. Executive `TOOL` steps are labeled `tool_call`, so the domain list is not applied there. The tool-call cap never fires because `current_call_count` is unset. Direct registry execution skips the checker. M0.5 left this checker unchanged and does not treat it as an effective security control |
| Chat tool execution flags | M0.3 enforces `enable_tools` in `processToolCall`. M0.5 also enforces `enable_tools` at registry execution. `looksLikeToolIntent` remains a prompt-assembly heuristic |

### Potential exposures

- Unauthenticated `/v1/chat` remains reachable to local clients on the published loopback port
- Resume of a stored non-confirmation `TOOL` plan on the flag-off executive path
- DEV Engine currently runs repaired candidate `thoth-engine:m06-candidate`, which contains the local M0.2–M0.5 repairs. Recreating from the old `thoth-engine:local` tag would revert those repairs. `thoth-engine:pre-m06` is the same December 18 image.

### Deferred limitations and outstanding security items

- Live Docker permission enforcement of confirmation, `enable_tools`, operation flags, path sandbox, and `web_scrape` destination policy. Offline **163/163** remains the enforcement evidence.
- `/config` is unregistered. Loaded permission flags are not observable through that HTTP command.
- Host firewall and router inbound IPv4/IPv6 policy. Settings were unchanged.
- Backup restoration test of `~/Thoth/build/backups/pre-m06-20261231-163427/`. Archive checksum verification passed. Restore was not executed.
- Live scrape behavior on the DEV Engine. Candidate image `curl -V` lists HTTP and HTTPS.
- `ConstraintChecker` remains a placeholder and is not an effective security control.
- Unauthenticated `/v1/chat` remains reachable to local clients on the published loopback port.
- Resume of a stored non-confirmation `TOOL` plan on the flag-off executive path.

Verified during M0.6: live DEV Engine publish is IPv4 loopback-only. Stage 3.1 loopback `/health` returned HTTP 200. Six exclusion probes — LAN IPv4, `::1`, and four GUA/ULA probes — returned connection failure and HTTP 000. Internal inference connectivity, original named volumes, `memory.db` presence, 768-dimensional empty index, and empty corpus were confirmed. On 2026-12-31, before the repair, host 8090/8091/8092 were not listening.

Host `eno1` has global IPv6 addresses and a default IPv6 route. That is host context. It is not itself proof of Engine exposure.

### Investigation and repair sequence

Each step stops for approval before repair, deployment, or firewall/router change. M0 closeout requires actual deterministic enforcement, not documentation alone.

| Step | Work | Class |
|---|---|---|
| **M0.1** | ✅ 2026-12-31 — local-only operation on Anubis; no direct remote Engine API access. Future authenticated school LAN access is outside M0. | Requirements and protections |
| **M0.2** | ✅ 2026-12-31 — configuration repair verified. Compose Engine publish is loopback-only; resolved-config regression covers DEV, C6, EGAR, TOKEN-CHAR, CI, P100, and port override. Live DEV containment verified 2027-01-01 in M0.6: loopback HTTP 200; six exclusion probes returned HTTP 000. | Containment |
| **M0.3** | ✅ 2026-12-31 — local authorization repair verified. Model-supplied `confirmed` is not authorization. Local GUI approval is in-process and single-use. HTTP confirmation stays fail-closed. Offline PR suite **159/159**. DEV candidate deployment completed 2027-01-01. Live Docker permission enforcement remains a deferred limitation. | Authorization enforcement |
| **M0.4** | ✅ 2026-12-31 — local network-boundary repair verified. `web_scrape` enforces `allow_web` / `allow_network`, HTTP/HTTPS only, public-destination DNS checks, bounded redirects, proxy disable, address pinning, a 10-second deadline, and a 1 MiB body cap. Offline PR suite **161/161**. DEV candidate deployment completed 2027-01-01. Live scrape checks remain a deferred limitation. | Network-boundary enforcement |
| **M0.5** | ✅ 2026-12-31 — local policy-enforcement repair verified. Engine `fc2115f`. `ToolRegistry` enforces `enable_tools`. Remaining operation flags and a resolved-path sandbox cover the previously ungated tools. `ConstraintChecker` placeholder policies were left unchanged and documented as ineffective. Offline PR suite **163/163**. DEV candidate deployment completed 2027-01-01. Live flag/sandbox checks remain a deferred limitation. | Policy enforcement |
| **M0.6** | ✅ 2027-01-01 — candidate image deployed to DEV; see `completed_improvements_log.md`. Stage 1 isolated UTF-8 and HTTP approval-route checks reused. Stage 2/3 confirmed candidate identity, original volumes, loopback containment, six exclusion probes, internal inference connectivity, existing database presence, and empty 768-dimensional index. Empty DEV corpus; no reindex. | Deployment and live containment |
| **M0.7** | ✅ 2027-01-01 — closed from existing repair and verification evidence. M0 is closed as the initial security baseline with documented deferred limitations. `docs/audit.md` remains the historical 2026-06-18 snapshot; only its status banner was updated. | Closeout |

M0 does not include cognitive scoring, GRAG research, EGAR changes, or GUI restoration beyond confirmation authorization. Next active development milestone: architectural M1 cognitive lifecycle scoring.

---

## Retrieval — dense query-only default (2026-12-18)

**Status:** 🔶 Dense default ✅ deployed to Docker Engine with verified 2048-token embedding capacity (`1c0c1ee`); Stage 0/E results accepted as sanitized-evidence baselines. PR-gate isolation (`8e30ec5`), TC-03 (`8117043`), fail-closed robustness mocks (`7706b21` / `17fb07e`), and UTF-8 evidence preservation (`75cc951` / `d5d48d2`) are published and verified (**127/127** offline PR gate, including separately uncommitted `copied_index`) — see `completed_improvements_log.md` 2026-12-18 and [`GRAG.md`](GRAG.md) §8.10. **`copied_index` publication regression closed 2026-12-31** as parent `07ede68`. **UTF-8 Docker Engine deployment + reindexing pending.** GRAG research stays paused; sealed Panel F results preserved.

| Item | Status | Notes |
|------|--------|-------|
| Dense `dense_query` default; GRAG / `requirement_directed` explicit opt-in | ✅ Deployed | Engine `3dfb6eb`, parent `19500d8` |
| Docker Engine rebuild + persistent `/workspace/prompt_templates` sync | ✅ Done (dense) / 📋 Pending (UTF-8) | Dense deployed; rebuild needed for UTF-8 engine `75cc951` + corpus reindexing |
| Embedding context and physical batch capacity | ✅ Verified (2048 tokens) | `1c0c1ee` (`-c 2048 -b 2048 -ub 2048`); see [`EMBEDDING_CAPACITY_INTEGRITY_RETROSPECTIVE_2026-12-16.md`](EMBEDDING_CAPACITY_INTEGRITY_RETROSPECTIVE_2026-12-16.md) |
| Live integration and evidence-delivery verification | ✅ Baseline accepted | Stage 0/E results accepted as sanitized-evidence baselines prior to UTF-8 deployment |
| PR-gate isolation, TC-03, fail-closed robustness mocks, UTF-8 preservation | ✅ Published | `8e30ec5`, `8117043`, `7706b21`/`17fb07e`, `75cc951`/`d5d48d2`; 127/127 offline PR gate. UTF-8 Docker deployment remains pending |
| Scope-filter oversampling (`IndexManager::retrieveChunks`) | 🔮 Deferred | Authorized candidates can be crowded out before scope filtering; see `completed_improvements_log.md` for other deferred items |

---

## Open item register — engine correctness and efficiency (2026-12-29)

Index of what is still open after the seven repairs of 2026-12-29 (engine `d5cac76` to `f4d588f`), published in that day's checkpoint. Evidence and options stay in the place named under "Details". Research forks and product gaps are listed elsewhere in this document and in `AGENTS.md`. **None of these is approved for implementation.**

**Confirmed: reproduced, or certain from the code**

| Item | Effect | Next step | Details |
|------|--------|-----------|---------|
| Parallel step result accepted after a plan revision | **Reproduced.** A revised step can take the answer to an old step with the same ID | Owner decision: when is old work still valid? | "Embedding information architecture" below |
| Timed-out work is not cancelled | **Reproduced.** A step timeout is reported only when the work ends. Retired steps and tools also run to their end | Timeout Phase B; not scheduled | `architectural_facts.md` §4 |
| Scope filter applied after a fixed oversample | Authorized chunks can be crowded out by better-scoring chunks outside the scope. How often is not measured | Deferred | `GRAG.md` §8.10 |
| Successor predecessor link lost after a full plan revision | **Confirmed from the code.** `LLMPlanner::revise_plan` saves an accepted full revision without `experience_capture`, so the link survives only in the `active_plans` checkpoint. `abort_on_failure` then deletes the checkpoint without storing a trajectory. If both copies are gone, the successor is invisible to the F.4.3 inspection and its predecessor appears terminal | Owner decision before any repair | `lifecycle_observation.md`, "F.4.3 read-only lifecycle assembly" |
| Stale retrieval-diagnostic ownership | **Confirmed from the code.** Chat retrieval stamps the controller's last plan id on its `grag_benchmark.jsonl` rows even when idle, and `RAGPipeline::setPlanContext` is never cleared. Some callers also inherit a stale `plan_id`. The F.4.3 inspection excludes this file | Owner decision before any repair | `lifecycle_observation.md`, "F.4.3 read-only lifecycle assembly" |
| PR-gate runners write the live workspace | **Reproduced 2026-12-30.** The offline `ctest -L '^pr$' -LE live` gate appends to the live `agent_workspace/` and `logs/` through the `containment-*` cases and `thoth-iegr-acquisition-harness-tests`. Those runners are not isolated by `thoth_isolate_test()`. The focused F.4.3 lifecycle runs left the same files unchanged. Observed writes included `decision_trace.jsonl`, `grag_benchmark.jsonl`, `grag_metrics.jsonl`, `app_log.jsonl`, `rag_attachment_registry.json`, `generation_calls.jsonl`, and `embedding_calls.jsonl`. `memory.db` and `cognitive_metrics.jsonl` hashes were unchanged | Owner decision before any repair. Do not clean or revert the affected workspace files as part of F.5 | `completed_improvements_log.md` 2026-12-30, F.4.3 verification |
| UTF-8 repair not deployed | The running Docker image still strips multibyte text, and existing indexes need reindexing | Deployment decision | `GRAG.md` §8.10 |

**Suspected: from code reading, not reproduced**

| Item | Possible effect | Next step | Details |
|------|-----------------|-----------|---------|
| Completed steps run again after a plan revision | Repeated work; repeated side effects if tools are allowed in plans | Reproduce, then decide together with parallel steps | "Embedding information architecture" below |
| Token totals after resuming the held plan | Tokens counted twice | Reproduce | Same section |
| Late tokens of a retired step | Tokens of old work counted toward the new plan | Handle with the token totals item | `completed_improvements_log.md`, "Cross-plan step result isolation" |
| Session ID changed before the old loop stops | An old plan saved under, and resumed by, the new session | Reproduce | "Embedding information architecture" below |
| Memory / controller lock order | Deadlock during a manual `/prune` | Reproduce | "Controller / memory correctness" below |
| Abort during successor planning | An aborted goal's successor saved as active | Reproduce | Same section |

**Deferred optimizations and cleanup: no known wrong result**

| Item | Condition for taking it up | Details |
|------|----------------------------|---------|
| Trajectory embedding computed in dense goals that never use it | Plans of four or more steps become common | "Embedding information architecture" below |
| Saved-plan vector (`plans.embedding`) without a known reader | ✅ 2026-12-30 — planner no longer computes or stores it; see `completed_improvements_log.md` | Same section |
| Every eligible strategy embedded for each plan | Eligible strategies exist in production and the cost is measured. It would need a cache or a schema change | `completed_improvements_log.md`, "Strategy selection score reuse" |
| Repeated edge lookups and identical node writes in graph updates | None planned; small local SQLite work | "Embedding information architecture" below |
| Smaller test, text-handling and observability items of 2026-12-18 | With related work | `completed_improvements_log.md` 2026-12-18, "Deferred / remaining" |

Cognitive-state progress fields and the GRAG directional signal are research questions, not optimizations. They stay closed until there is a new protocol and an owner decision.

**Not checked for any of the seven repairs:** ASan/TSan, production latency, and the Docker database.

**F.1 (2026-12-30):** Read-only lifecycle observation projection is published. It does not change scores, prompts, or runtime cognition. See [`lifecycle_observation.md`](lifecycle_observation.md).

**F.2 (2026-12-30):** Stage 2 and CM-1 `experience_eval` calls are now appended to the existing generation-call log and consumed by the F.1 projection. Durable evaluation remains a capture join. Missing telemetry stays unmeasured. F.2 is published.

**F.3 (2026-12-30):** Provider embedding requests are logged at the `EmbeddingEngine` boundary to sibling `embedding_calls.jsonl`. Generation-call counts stay generation-only. Observed request counts stay distinct from complete totals. The pre-plan goal embedding remains an explicit unowned limitation. F.3 is published. Incremental scoring is not started.

**F.4.1 (2026-12-30):** Measurement integrity is published. The projection surfaces JSONL source availability and malformed skip counts, preserves unowned generation observations, and restricts completeness only for measurements that depend on an affected source. First-record-wins metrics behavior is retained. A clean source does not establish telemetry completeness. F.4.3 later completed. Incremental scoring is not started.

**F.4.2 (2026-12-30):** Remaining generation telemetry is published. `mid_episode_assess`, `information_gap_assess`, `experience_skeleton`, `experience_methodology`, and `cm1_discovery` now append existing generation-call rows after each actual returned `generateCall`. Discarded checkpoint results log provider telemetry and leave unperformed parse and validation unmeasured. Discovery rows stay unowned. Chat `query()` traffic remains excluded. F.4.2 is published. Incremental scoring is not started.

**F.4.3 (2026-12-30):** `thoth-engine --inspect-lifecycle <id>` assembles one goal lifecycle read-only from a private memory snapshot and the telemetry logs. Inspection starts no inference and leaves source files unchanged. Retrieval diagnostics no longer supply delivered counts. A recorded zero stays zero. A retrieval step without a count leaves the total unmeasured and keeps the observed count as an incomplete observation. Successor links found only in `plans` or in a checkpoint are attached with incomplete lineage; conflicting links attach to neither predecessor. Predecessor-link loss and stale diagnostic ownership are registered as separate open items and are not repaired. F.4 measurement integrity is complete. F.4.3 is published. F.5 investigation of missing cognitive observations follows. Incremental scoring is not started.

**F.5.1 (2026-12-31):** Objective satisfaction and unresolved requirements are projected read-only from durable Stage 2 capture. Mechanical completion, model-assessed satisfaction, and verified satisfaction stay distinct. An unverified axis leaves verified satisfaction unmeasured. A verified axis preserves its recorded polarity. Conflicting verification does not produce an authoritative judgment. `AssessmentContinuation::classify` is reused diagnostically, with assumed context and unavailable runtime constraints named explicitly. Unavailable satisfaction is not treated as a blocked objective. F.5.1 is published. F.5.2 is published. F.5.3 is published. F.5.4 is published. F measurement is complete. Incremental scoring is not started. The scoring contract remains undecided.

**F.5.2 (2026-12-31):** Information delivery and operation contribution are projected read-only from stored retrieval chunks, included-evidence references, and tool/computation records. Chunk delivery and omission use `source_step_id`, `chunk_index`, and `content_sha256`. Duplicate content does not collapse acquisition occurrences. Incomplete acquisition sets, count/content mismatches, and malformed or unresolved delivery references keep established observations without claiming complete omission totals. Explicit computation omission is distinct from absent delivery records. Delivery is not semantic reliance or actual contribution. F.5.2 is published. F.5.3 is published. F.5.4 is published. F measurement is complete. Incremental scoring is not started. The scoring contract remains undecided.

**F.5.3 (2026-12-31):** Correction and recovery are projected read-only from revision, `self_correct`, reflection/Slice C continuation, and information-gap recovery records. Assessment, initiation, action completion, substantive change, and verified resolution stay distinct. Accepted revision does not establish substantive plan change. Recovery-step presence does not establish successful retrieval. Outcome changes require comparable before-and-after observations; otherwise subsequent outcomes stay separate. Predecessor and successor correction relationships are preserved without aggregate counts. F.5.3 is published. F.5.4 is published. F measurement is complete. Incremental scoring is not started. The scoring contract remains undecided.

**F.5.4 (2026-12-31):** Intermediate reasoning and checkpoints are projected read-only from stored LLM conclusions, intermediate-conclusion delivery records, mid-episode assessments, and extraction records. `generated_reasoning` records model-generated conclusions and is not proof of meaningful or correct reasoning. Incomplete-output qualifications stay on the recorded conclusion. Missing or null incomplete-output flags leave conclusion completeness unmeasured. Delivery classifications, source identity, and character counts are checked for consistency. Conflicting records are preserved without authoritative delivery measurements. Checkpoint assessment stays distinct from Stage 2 satisfaction. Extraction status is copied without grading extraction. Verified reasoning correctness stays unmeasured. F.5.3 recovery observations are not duplicated. F.5.4 is published. F measurement is complete. Incremental scoring is not started. The scoring contract remains undecided.

**Section F publication and `copied_index` closeout (2026-12-31):** Section F measurement is published as parent `c5b4eca` / engine `aacb037`. The subsequent `copied_index` CI regression is closed by parent `07ede68`; engine remains `aacb037`. Publication checkpoint: parent `07ede68` / engine `aacb037`. See `completed_improvements_log.md` 2026-12-31.

---

## Controller / memory correctness (2026-12-24)

| Item | Status | Notes |
|------|--------|-------|
| Goal activity across `IDLE` gaps (TC-04 routing defect, memory guard) | ✅ Committed (local) | Engine `9848756`; see `completed_improvements_log.md` 2026-12-24 and [`memory_architecture.md`](memory_architecture.md) § Goal activity predicates |
| Memory / controller lock-order inversion | 📋 Open investigation | **Evidence:** confirmed by code reading only; deadlock **not reproduced**. `Memory` holds its mutex while calling the goal-active checker (`getConsolidationStatus`, `runConsolidation`, `runRestore`), which takes the controller `mutex_`. The controller calls `Memory` methods (`deleteActivePlan`, `storeActivePlan`, plan/history/continuation/metrics commits) while holding `mutex_`. Possible window: a manual `/prune` operation concurrent with a controller persistence call. Predates the goal-activity change, which adds no new lock-order dependency. Next step requires approval: a deterministic reproduction, then a design choice such as evaluating the checker outside `Memory`'s lock |
| Abort during successor planning | 📋 Open investigation | **Evidence:** hypothesis from code reading only; **not reproduced**. `continue_pending_reflection()` plans the successor without the lock. A concurrent `abort()` sets `ABORTED` but leaves `reflection_pending` set, and the post-planning block does not re-check for `ABORTED`. A valid successor could then be persisted `ACTIVE`, with state overwritten to `IDLE` and `PLAN_CREATED` emitted after `PLAN_ABORTED`. Next step requires approval: a deterministic reproduction (planner probe calls `abort()` during resume continuation) |

---

## Embedding information architecture (2026-12-29)

Findings from the goal-embedding investigation, tracked separately. Completed repairs are in `completed_improvements_log.md` 2026-12-29.

| Item | Status | Notes |
|------|--------|-------|
| Cognitive-state (C) text embedded again after every successful step | ✅ 2026-12-29 | See `completed_improvements_log.md`. C is embedded again only when its text changed or no accepted vector is held. Per-step retries and `EMBEDDING_FAILED` events remain while C is missing |
| Cognitive-state progress fields are never populated | ⏸ Deferred | `completed_steps_summary`, `remaining_steps_summary`, `constraints` and `known_blockers` are always `"none"`, so C carries no progress. Deferred by the [2026-11-28 closeout](c_direction_pilot_v1/RESEARCH_CLOSEOUT_2026-11-28.md); reopening needs a new protocol and an owner decision. The placeholder also shapes the opt-in GRAG direction; that finding is kept for future research in [`GRAG.md`](GRAG.md) §8.3.1 |
| Saved-plan vector (`plans.embedding`) appears unused | ✅ 2026-12-30 | See `completed_improvements_log.md`. `LLMPlanner::save_plan` no longer embeds the goal. The nullable column, repository load/save, recovery, plan reuse and experience processing are unchanged. Historical blobs remain readable. No schema migration and no historical deletion |
| Trajectory embedding (T) carried over into the next goal | ✅ 2026-12-29 | See `completed_improvements_log.md`. T is cleared when a new goal starts or a different plan is resumed |
| Trajectory embedding (T) computed in dense goals that never use it | ⏸ Deferred | **Evidence:** a fully successful plan of *n* steps makes max(0, *n* − 3) T embeds, while the controller lock is held. A measured five-step dense goal made 2 of its 7 embedding requests for T, and no retrieval used it. All 96 plans saved in the local workspace have two steps, so none would trigger it; the Docker database was not checked. **If plans of four or more steps become common:** still build the summary text at step completion, but embed it only when a `goal_directed` retrieval is dispatched or prefetched. Skipping it because the plan has no GRAG step is unsafe, since a revision can add one |
| Graph work during dense goals | ✅ Reviewed, no change | Retrieval-set capture, node registration, edge reinforcement and aging supply later GRAG and requirement-directed retrieval, so they stay. Repeated edge lookups during reinforcement and repeated identical node writes are redundant but small local SQLite work |
| Leftover step and prefetch results after a new goal or a different plan starts | ✅ 2026-12-29 | See `completed_improvements_log.md`. Reproduced, then fixed: old work is retired and its results are discarded. Tools already running still complete their side effects |
| Parallel step result accepted after a plan revision | 📋 Open finding | **Reproduced.** Revision keeps the `plan_id` and the running work. If a parallel step is still running and the revised plan has a step with the same ID, that step can take the old result. **Decision needed:** simply discarding the result could run a tool twice, so this needs a rule for when old work is still valid. Two-step saved plans have no parallel steps |
| Leftover prefetch consumed by a reflection or assessment successor | ✅ 2026-12-29 | See `completed_improvements_log.md`. Prefetch state is retired when a successor is installed. The brief, stored lineage and T are still inherited |
| Duplicate retrieval, and leftover prefetch consumed after a plan revision | ✅ 2026-12-29 | See `completed_improvements_log.md`, "Prefetch lifecycle". A step waits for its own prefetch up to its timeout, a revision retires prefetches, a failed prefetch allows one normal attempt, and only plain retrievals are prefetched |
| Completed steps run again after a plan revision | 📋 Open finding | **From code reading, not reproduced:** the plan parser gives every revised step the pending status, and the revision prompt does not say which steps have finished. If the model lists a completed step again, it runs again. For a retrieval or LLM step this costs time. For a tool it repeats the side effect. The default planner policy allows no tool steps, and the opt-in policy allows only `evaluate`. **Decision needed** before other tools are allowed in plans: carry over results of unchanged completed steps, or state them as done in the prompt |
| Token totals after resuming the held plan on a live controller | 📋 Open finding | **From code reading, not reproduced:** the checkpointed totals and the session counter, which is not reset, may both be counted |
| Session ID changed before the old loop stops | 📋 Open finding | **From code reading, not reproduced:** a session switch may save the old plan under the new session, which could then resume it |

---

## Eval & benchmark track (E-series)

| ID | Task | Status | Notes |
|----|------|--------|-------|
| **E1** | Benchmark environment pinning | ✅ | Checkpoints A–E complete 2026-07-01 — spec `docs/benchmark_environment.md`; sidecar + JSONL + harness attribution; Step 7 double-bind mismatch; `compare_benchmark_env.py`; `check_baseline.py --require-env` (opt-in) |
| **E2** | Episodic memory learning eval | ✅ | Phases A–E complete; Phase E v0.1 certified 2026-07-09 — [`phases/PHASE_E_COMPLETE.md`](phases/PHASE_E_COMPLETE.md); scoped `n=3_strict_trio`; lift=0.0; paused before Zenodo V3 |
| **E3** | Strategy impact / SCR harness | 📋 | Automated SCR or plan-structure proxy in nightly/CI |

**E1 close-out:** All harnesses (D1–D5) emit `run_id` + `env_hash` + `index_hash`; cognitive metrics attribution on D1–D3; retrieval-only harnesses D4–D5 emit 0 metrics rows. Unblocks **B1** and **V3** under pinned environment.

**E2 close-out:** Kernel + integration + evolution trust + empirical certification complete. Protocol: **`docs/E2_PROTOCOL.md`** v1.2. Checkpoints: **`cursor_list.md` § E2**. Further E2 phase checkpoints require a new protocol version. Post-E items that remain open are **B1** freeze and **E3**. **M4**, **C6 Phase 3**, and **G1d** are done. **G1e** production weight is −0.05; magnitude tuning stays paused.

---

## C6 Phase 4 — prospective longitudinal protocol (C6.4)

**Status:** 🔒 **Locked** 2026-09-27. Phase 1 instrumentation is implemented. Phase 3 prospective identity, Phase 4 successor episodic evaluation, Phase 5 window attribution, Phase 6 analysis, and Phase 7 plan event order are on `main`. Phase 8 is not started. No window opened. No authoritative episodic stratum has been run. Historical log entries retain their commit-time “not merged” wording.
**Authority:** [`C6_phase4_protocol.md`](C6_phase4_protocol.md) C6.4 v1.0  
**Relationship to the section below:** C6.3 v0.2.1 and its promotion text stay historical. No official C6.3 window was collected. New prospective evidence and promotion eligibility follow C6.4. An owner-signed promotion record, when one exists, is still written in this file. None exists.

---

## C6 Phase 3 — F-series promotion gate (C6.3-04)

**Status:** ✅ **Normative policy** — 2026-07-11  
**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 § F-series promotion gate · § C6.3-04 implementation lock  
**Checkpoint:** C6.3-04 — promotion criteria for horizon items F1–F8

### Purpose

Define when an F-series horizon item may move from 📋 deferred to **active** roadmap work. C6 longitudinal evidence informs the decision; **promotion is a human governance act**, not an analyzer output.

Horizon descriptions for F1–F8 remain in [`cursor_list.md`](cursor_list.md) §8 (informational). **This section is the sole normative source for promotion criteria.**

### Authority

| Document | Role |
|----------|------|
| **`docs/improvements.md`** (this section) | **Normative** — promotion gates, procedure, record template, governance |
| [`docs/C6_phase3_protocol.md`](C6_phase3_protocol.md) | Constitutional floor |
| [`docs/C6_phase3_analyzer_contract.md`](C6_phase3_analyzer_contract.md) | **Normative for thresholds** — `evidence_scope`, trend rules, sample gates; **not duplicated here** |
| [`docs/C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) | Safety gate interpretation, required harnesses, incomplete-report rules |
| [`docs/cursor_list.md`](cursor_list.md) | **Informational only** — F-series horizon table; **shall reference, not duplicate**, this section |

### Mandatory Promotion Gates

**All mandatory gates must pass.** Failure on **any** gate **blocks** promotion, regardless of supporting evidence.

| Gate | Requirement | Verify via |
|------|-------------|------------|
| **Longitudinal evidence** | Two consecutive official evaluation windows (definition below); each summary: `evidence_scope: official_longitudinal`, `report_completeness: complete`, `confidence_label` not `low` | Latest C6 summary JSON + markdown report per window; scope rules in AC § `evidence_scope` |
| **No benchmark regression** | `categories.safety.benchmark_regression == false` | RC § Safety gate interpretation |
| **Reproducibility** | `categories.safety.reproducibility_ok == true`; no unresolved E1 hash / fingerprint drift on pinned reruns | Summary `flags`, `reproducibility`; [`benchmark_environment.md`](benchmark_environment.md) |
| **Official gates green** | `categories.safety.official_gates_green == true`; no `gate_evidence_missing:*` for required harnesses | RC required harnesses: `reflection_ab`, `robustness`, `episodic_learning` |
| **Owner approval** | Explicit owner approval recorded in a promotion record (template below) | This document — promotion record section |

**Two consecutive official evaluation windows** means two **non-overlapping** official longitudinal analyses under the **same** `protocol_version` and `metric_schema_version`, each with a valid official anchor and qualifying for `official_longitudinal` scope, with **no intervening failed official evaluation** between them.

| Term | Meaning |
|------|---------|
| **Non-overlapping** | Window `[start_ms, end_ms]` pairs do not share interior overlap (adjacent boundaries allowed) |
| **Failed official evaluation** | Any mandatory gate would have failed at close-out (regression, `reproducibility_ok: false`, `official_gates_green: false`, or scope below `official_longitudinal`) |
| **Not calendar months** | Consecutive means **evaluation windows**, not wall-clock months unless they coincide |

Retain `cognitive_longitudinal.jsonl` history; compare the two most recent qualifying official windows.

**Owner approval governance:** Promotion requires explicit owner approval recorded in the promotion record. **Analyzer output informs the decision but never authorizes promotion automatically.**

**Forbidden:** Promotion while any Safety gate is red. Incomplete longitudinal reports (RC incomplete banner) are not valid promotion evidence.

### Supporting Evidence

**Advisory only — does not block promotion when all mandatory gates pass.**

| Evidence | Role | Source |
|----------|------|--------|
| **Segment signal** | Informs *which* F-item is most justified | `segments.*` in C6 summary — trend and CI rules per AC (do not restate thresholds here) |
| **Mechanism alignment** | Informs whether the bottleneck matches the proposed F-item | E2 diagnostics / E3 SCR artifacts when present — qualitative crosswalk |

**Rule:** Supporting evidence is advisory. Unclear mechanism alignment or weak segment signal may justify deferring owner approval, but they are **not** formal veto conditions unless the owner chooses not to sign.

### Promotion Procedure

1. Run longitudinal analysis for the current official evaluation window — see [`cognitive_longitudinal_ops.md`](cognitive_longitudinal_ops.md) (C6.3-05).
2. Confirm all **five mandatory gates** against the latest summary JSON and markdown report.
3. Confirm **two consecutive official evaluation windows** via JSONL history or archived summaries.
4. Review **supporting evidence** (segments, E2/E3) to select target F-id and rationale.
5. Owner records approval using the promotion record template below.
6. Update the target F-item status in this roadmap from 📋 to active, with date and pointer to the record.

**Reversibility:** Promotion is not permanent. Later evidence may return an F-series item to deferred status if mandatory promotion criteria are no longer satisfied. Record reversals in this document with the same evidence discipline.

### Promotion Record Template

Copy and fill when promoting an F-item:

```markdown
### F-series promotion record — C6.3-04

- **Item:** F_ — _title_
- **Date:** YYYY-MM-DD
- **Approved by:** _owner name_ (explicit owner approval required)
- **Windows reviewed:**
  - W1: `generated_at_ms` / window `[start_ms, end_ms]` — summary path or commit
  - W2: `generated_at_ms` / window `[start_ms, end_ms]` — summary path or commit
- **Mandatory gates (all required):**
  - [ ] Longitudinal evidence (two consecutive official windows, `official_longitudinal`, complete, confidence not low)
  - [ ] `benchmark_regression: false`
  - [ ] `reproducibility_ok: true`
  - [ ] `official_gates_green: true`
  - [ ] Owner approval (this record)
- **Supporting evidence (advisory):**
  - Segment signal: _brief note_
  - Mechanism alignment (E2/E3): _brief note or N/A_
- **Rationale:** _why this F-item now_
```

*(No promotion records yet — F1–F8 remain 📋 until owner signs.)*

### Governance Notes

- **No causal claims:** Promotion authorizes **roadmap work**, not proof that a code change caused a trend (protocol No Causal Claims).
- **Thresholds:** Minimum sample sizes, trend rules, and `evidence_scope` qualification are defined by [`C6_phase3_analyzer_contract.md`](C6_phase3_analyzer_contract.md) AC v1.0 — **shall not be duplicated** in this section.
- **Automation:** No CI gate, script, or analyzer flag may auto-promote an F-item.
- **C6.3-04 invariant:** No executable logic, analyzer behavior changes, schema revisions, or automated promotion mechanism were introduced by this checkpoint.
- **C6.3-06 ✅:** Regression fixtures sealed — see [`completed_improvements_log.md`](completed_improvements_log.md) · [`C6_phase3_protocol.md`](C6_phase3_protocol.md) § C6.3-06. Operator invocation: [`cognitive_longitudinal_ops.md`](cognitive_longitudinal_ops.md) ✅. Fixture catalog: [`tests/fixtures/cognitive_longitudinal/README.md`](../tests/fixtures/cognitive_longitudinal/README.md).

---

# Phase 3 — Memory Stability

**Phase status:** 🔶 Partial

| Step | Status | Notes |
|------|--------|-------|
| 3.1 Pruning design | ✅ | `PruningPolicy`, `archived_turns` schema in code |
| 3.2 Pruning implementation | 🔶 | M1–M4 ✅ (consolidate + age + `/prune` + range restore); M5 vector benchmarks still open |
| 3.3 Fact Store | ✅ | `FactStore` + `store_fact` tool |
| 3.4 IVectorStore | 🔶 | `IVectorStore` + `FlatVectorStore`; full benchmark contract tests not done |

**Architecture references:** `GRAG.md`, `memory_summary.md`

**Goal:** Prevent memory bloat, add structured world knowledge, and define the vector store scalability path.

---

## Step 3.1 — Memory Pruning: Policy Design

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-05 Memory Stability).

**Description:**
Design the pruning and archival policy before writing any implementation.

Define:
- **Hot tier**: recent N raw turns (configurable, default: last 50 messages)
- **Warm tier**: compressed summaries of older sessions
- **Cold tier**: archived raw logs (kept for audit, not used in retrieval)

Policy triggers:
- Session message count exceeds threshold
- Session age exceeds threshold (e.g., 30 days)
- Manual trigger via admin command

Preservation rules:
- Key decisions, tasks, and tool results must be preserved in summary before pruning raw turns
- Summary must be searchable via RAG

**Output required:**
- Design document (inline, no code)
- Proposed SQLite schema additions: `archived_turns` table
- Proposed `PruningPolicy` struct definition (header only)

---

## Step 3.2 — Memory Consolidation (M1): Implementation

**Status:** ✅ **M1 verified** (2026-06-26) — M1.5 gate passed. See **`episodic_memory_benchmark.md`**.

**Description:**
Memory **consolidation** (design term; code: `MemoryPruner` until rename) transforms hot → warm + cold when count threshold exceeded.

**M1 deliverables:**
- `SummaryGenerator` → `EpisodicMemory` → `EpisodicMemoryRenderer` (structured source of truth; JSON is persistence only)
- `warm_memory` + `warm_memory_embeddings` tables; atomic transaction (LLM outside txn; hot delete only after DB success)
- Embed **canonical structured text**, not rendered prose
- GRAG merge-before-score for documents + warm memories (`MemoryScope::SESSION`)
- Fix `archived_at_ms` timestamp bugs; `derived_from_hash` integrity
- GUI: consolidate via agent pipeline (no silent JSON drops)
- Unit tests with `THOTH_MOCK_EPISODIC=1`

**Output:**
- `memory_architecture.md`, `summary_generator.*`, `episodic_memory.*`
- Updated `memory_pruner.cpp`, `sqlite_memory_repository.cpp`, `rag.cpp`
- Unit tests: consolidate at threshold, warm row + cold archive, GRAG recall

**Deferred (post-M4):** async queue, background repair, warm merge lifecycle; token/pressure triggers (enum reserved).  
**M4:** ✅ 2026-07-18 — [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0.

---

## Step 3.2b — Memory Consolidation (M2): Age-Based Policy

**Status:** ✅ **Complete** (2026-06-29)

**Deliverables:**
- `ConsolidationReason` bitmask + `ConsolidationDecision` (structured policy with diagnostics)
- `Clock` / `SystemClock` / `FakeClock` — injectable time for policy + tests
- `config.json` → `memory.max_hot_messages`, `memory.max_hot_age_days`, `memory.prune_batch_size`
- `evaluatePolicy()` OR triggers: HOT_COUNT | SESSION_INACTIVE | OLDEST_MESSAGE
- `consolidateIfNeeded()` batch loop (cap 5, no-progress guard, deferred trace)
- Startup stale-session discovery (no LLM); consolidate active only; defer others until access
- Timestamp-preserving `loadConversation()` + GUI sync
- Unit tests M2-01–M2-08

**Output:**
- `consolidation_policy.*`, `clock.*`
- Updated `memory_pruner.*`, `memory.cpp`, `basic_agent_plugin.cpp`, `MainFrame.cpp`

---

## Step 3.2c — Memory Consolidation (M3): Operational Interface

**Status:** ✅ **Complete**

**Description:**
Expose manual consolidation for operators via `/prune` and a stable public Memory API. M3 wires existing M1/M2 infrastructure — it does **not** introduce a second consolidation pipeline.

**Architectural invariant:**

> Consolidation is deterministic with respect to the current hot memory state. Manual consolidation changes only **when** consolidation occurs, not **how** it behaves. Whether triggered by hot count, age, startup, session switch, or `/prune`, the same pipeline executes: `SummaryGenerator` → warm row + embedding → cold archive → hot delete.

**Public contract (frozen after M3):**

| Type | Role |
|------|------|
| `ConsolidationDecision` | Policy evaluation — **why** (HOT_COUNT, SESSION_INACTIVE, …) |
| `ConsolidationSource` | Initiation mode — **how** (`AUTOMATIC`, `MANUAL`) |
| `ConsolidationStatus` | Immutable read snapshot (state + configured thresholds) |
| `ConsolidationRequest` | Write input (`ignore_thresholds`, `single_batch`, `allow_during_goal`, `requested_by`) |
| `ConsolidationResult` | Write output (`archived`, `warm_created`, `batches`, `remaining_hot`, `deferred`, `blocked`) |

Three orthogonal trace dimensions: `requested_by` (CLI/GUI/TEST/SYSTEM), `source` (AUTOMATIC/MANUAL), `decision.reasons`.

**Deliverables:**
- `Memory::getConsolidationStatus()` + `explainConsolidationStatus()`
- `Memory::runConsolidation()` — goal-active guard unless `--unsafe`
- `MemoryPruner::runConsolidation()` — `ignore_thresholds` entry gate only; safety (embed fail, SQLite rollback) unchanged
- `/prune` command: default `status`; subcommands `explain`, `batch`, `run`; flags `--ignore-thresholds`, `--unsafe`
- Tracing: `admin_command` + `memory_consolidation` with `requested_by` + `source`
- Parser structured for future `/memory` namespace (`handleMemorySubcommand`)
- Unit tests M3-01 – M3-08

**CLI:**

| Command | Behavior |
|---------|----------|
| `/prune` | Alias for `status` (no LLM) |
| `/prune status [session]` | Compact snapshot |
| `/prune explain [session]` | Human-readable policy checklist |
| `/prune batch [--ignore-thresholds] [--unsafe] [session]` | Single batch |
| `/prune run [--ignore-thresholds] [--unsafe] [session]` | Full loop (cap 5 batches) |

**M4:** ✅ 2026-07-18 — [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0 implemented (replay + rehydrate).  
**Deferred (post-M4):** warm merge lifecycle, consolidation queue.

**Output:**
- `consolidation_api.*` (Status, Request, Result, explain helper)
- Updated `memory_pruner.*`, `memory.*`, `command_processor.cpp`
- `memory_architecture.md` § M3

---

## Step 3.3 — Structured Fact Store

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-05 Memory Stability).

**Description:**
Implement a dedicated `facts` SQLite table for structured world knowledge.

This is distinct from episodic conversation memory. It is for persistent, verifiable facts about the project and environment.

Schema:
```sql
CREATE TABLE facts (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL,
  confidence REAL DEFAULT 1.0,
  source TEXT,
  last_updated_ms INTEGER NOT NULL
);
```

Requirements:
- New class: `FactStore` with methods: `upsert`, `get`, `search`, `delete`
- `search` must use substring matching on `key` and `value`
- Accessible from `CommandProcessor` as a retrieval source (alongside RAG)
- Tools may write facts via a new `store_fact` tool (implement the tool here too)
- Tool name: `store_fact`, input: `{ "key": string, "value": string, "confidence": float, "source": string }`

**Output required:**
- `fact_store.h` and `fact_store.cpp`
- `store_fact_tool.h` and `store_fact_tool.cpp`
- Unit tests: upsert, retrieval, search

---

## Step 3.4 — Vector Store Scalability Path

**Status:** 🔶 Partial — `IVectorStore` and `FlatVectorStore` implemented; ingest/latency/memory benchmark contract tests and dual-write stub remain open.

**Description:**
Define and implement the abstraction layer allowing `IndexManager` to swap vector backends.

This step defines the interface and implements the migration path — it does NOT switch the backend yet.

Requirements:
- New interface: `IVectorStore` (pure virtual)
  - Methods: `insert`, `search`, `delete_chunk`, `flush`, `chunk_count`
- Wrap current flat `rag_index.bin` implementation behind `IVectorStore`
- New class: `FlatVectorStore` (existing behavior, wrapped)
- Add benchmark contract tests:
  - Ingest throughput
  - p50/p95 retrieval latency
  - Memory usage at 10k / 50k / 100k chunks
- Document the evaluated candidates: LanceDB, ChromaDB
- Add dual-write_stub (disabled by default) for future migration

**Output required:**
- `i_vector_store.h` interface
- `flat_vector_store.h` and `flat_vector_store.cpp` (wrapped existing)
- Benchmark test scaffold
- Migration design notes (inline comments or small design doc)

---

## Phase 3 Close-Out

**Status:** 🔶 Partial — not all steps complete. Historical checklist:

Before moving to Phase 4:
- ✅ Run full build and unit tests
- ✅ Verify `facts` table exists and `store_fact` tool is accessible via tool registry
- ✅ Confirm `IVectorStore` builds cleanly and existing RAG behavior is unchanged
- 🔶 Verify `step_metrics` populated after goal execution (infrastructure exists; manual verify optional)
- ✅ Pruning: **M4** range restore ✅ ([`M4_PROTOCOL.md`](M4_PROTOCOL.md); M1 consolidate ✅; M2 age ✅; M3 `/prune` ✅)

**Deferred:** Vector store benchmark contract suite; pruning warm-tier summarization.

> Phase 3 remains **partial**. Remaining work tracked in Step 3.2 and 3.4 above.

---

---

# Phase 4 — Advanced Reasoning

**Phase status:** 🔶 Partial

| Step | Status | Notes |
|------|--------|-------|
| 4.1 ProblemState design | ✅ | `problem_state.h` + loop design |
| 4.2 Scientific execution mode | ✅ | `ScientificExecutionMode`; Cognate V2 (2026-03-28) |
| 4.3 Strategy memory / hints | ✅ | `StrategyEngine` + planner injection (not separate `StrategyMemory` class) |
| 4.4 Hierarchical subgoals | 📋 | Not implemented |
| 4.5 Trajectory awareness | ✅ G1e KEEP | Production `w_t=−0.05` (2026-07-19); magnitude tuning paused open — [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) |
| 4.6 Adaptive graph learning | ✅ | `GraphRefiner` operational |
| 4.7 Model upgrade path | 📋 | Design/doc step not closed out |

**Architecture references:** `PLAN.md`, `GRAG.md`, `cognate.md`, `README.md`

**Goal:** Implement structured scientific reasoning, strategy reuse, and advanced GRAG retrieval modes.

---

## Step 4.1 — Scientific Reasoning Engine: ProblemState Design

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-28 Cognate V2).

**Description:**
Design the `ProblemState` structure and hypothesis lifecycle before writing implementation.

Define:
```cpp
struct ProblemState {
    std::string problem_description;
    std::vector<std::string> hypotheses;
    std::vector<std::string> constraints;
    std::vector<std::string> unknowns;
    std::vector<std::string> rejected_paths;
    std::string current_hypothesis;
    int iteration_count;
};
```

Define the scientific reasoning loop:
1. Generate hypotheses (LLM call via `IPlanner`)
2. Extract constraints
3. Evaluate feasibility (score each hypothesis)
4. Generate alternatives for low-score hypotheses
5. Score options on: feasibility, cost realism, risk, novelty
6. Iterate until stable (convergence threshold configurable)

Define convergence criteria:
- No new hypotheses added in last 2 iterations
- Top hypothesis score > 0.8

**Output required:**
- `problem_state.h` header (struct + enums only)
- Written loop design (pseudocode or description)

---

## Step 4.2 — Scientific Reasoning Engine: Implementation

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-28 Cognate V2).

**Description:**
Implement the scientific reasoning loop using the Strategy Pattern (per `PLAN.md`).

Requirements:
- New class: `ScientificExecutionMode` implementing `IExecutionMode`
- Activated when `ExecutiveController` classifies goal as scientific
- Goal classification logic: keyword matching + LLM classification call
- Each iteration updates `ProblemState`
- `ProblemState` must be persisted to SQLite (new table: `problem_states`)
- Hypothesis scores returned as structured comparison table
- No single-shot answers — loop must run minimum 2 iterations

**Output required:**
- `scientific_execution_mode.h` and `scientific_execution_mode.cpp`
- `problem_state.cpp` with SQLite persistence
- Updated `ExecutiveController` to activate `ScientificExecutionMode` on classification
- Unit tests: loop runs minimum iterations, convergence halts loop

---

## Step 4.3 — Strategy Memory & Tool Metrics

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-28 strategy promotion; planner injection). Production loop closure verified 2026-09-29 — [`EGAR.md`](EGAR.md) §11; certified E2 Phase E is unchanged.

**Description:**
Expand the Plan History system to prefer historically successful strategies.

Requirements:
- New class: `StrategyMemory`
- Reads from `step_metrics` table (implemented in Phase 1)
- Computes per-tool success rates and average latency
- Exposes ranked list of preferred tools/strategies to `IPlanner`
- `Planner::createInitialPlan()` must accept a `StrategyHints` struct
- Plans generated with hints must prefer high-success tools when multiple options exist
- Hint influence must be configurable (weight 0.0–1.0)

**Output required:**
- `strategy_memory.h` and `strategy_memory.cpp`
- Updated `IPlanner` interface to accept `StrategyHints`
- Unit tests: verify strategy hints influence plan tool selection

---

## Step 4.4 — GRAG Upgrade: Hierarchical Goals

**Status:** 📋 Not started — see `GRAG.md` audit note; `cursor_list.md` P1.4.

**Description:**
Implement subgoal tree support per `grag_upgrade.md` Upgrade #1.

Requirements:
- New struct: `GoalNode` with: `description`, `embedding`, `children[]`, `status`
- `Planner` generates subgoal tree alongside plan
- `ExecutiveController` activates one subgoal at a time
- `GragScorer::rescore()` uses `active_subgoal_embedding` instead of root goal embedding
- Root goal embedding still retained for top-level direction
- Subgoal transitions logged to `decision_trace.jsonl`

**Output required:**
- `goal_node.h` (struct definition)
- Updated `GragScorer::rescore()` signature to accept optional active subgoal embedding
- Updated `ExecutiveController` to manage subgoal activation
- Unit tests: verify directional scoring uses active subgoal, not root goal

---

## Step 4.5 — GRAG Upgrade: Trajectory Awareness

**Status:** ✅ G1e KEEP 2026-07-19 — production `w_t=−0.05`. G1d DROP remains historical for positive weights. Magnitude tuning paused open — [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) v1.2. See `plan_reuse_tuning.md`, `completed_improvements_log.md`.

**Description:**
Implement progress-aware retrieval per `grag_upgrade.md` Upgrade #2.

Requirements:
- New class: `TrajectoryBuilder`
  - Input: last N `EpisodeStep` records (N configurable, default 7)
  - Output: single trajectory embedding `T`
- Structured trajectory input for embedding:
  ```json
  {
    "recent_actions": ["..."],
    "failures": ["..."],
    "progress_summary": "..."
  }
  ```
- Updated retrieval scoring:
  ```
  score = wq * cosine(Q, chunk)
        + wd * cosine(D, chunk)
        + wt * cosine(T, chunk)
  ```
  Default weights: `wq=0.4`, `wd=0.4`, `wt=0.2` (configurable)
- `ExecutiveController` updates trajectory embedding after every step
- `GragDiagnostics` must include trajectory weight and magnitude

New SQLite table: `episode_steps`
- Fields: `episode_id`, `goal_id`, `step_index`, `state_summary`, `action_taken`, `result_status`, `embedding_blob`, `timestamp_ms`

**Output required:**
- `trajectory_builder.h` and `trajectory_builder.cpp`
- Updated `GragScorer::rescore()` to accept trajectory embedding
- Updated `GragDiagnostics` struct
- Unit tests: verify trajectory shifts retrieval scores vs. baseline

---

## Step 4.6 — GRAG Hardening: Adaptive Graph Learning

**Status:** ✅ Complete — see `completed_improvements_log.md` (2026-03-05 GRAG Phase 8 / GraphRefiner).
Dynamic graph edge learning is now fully operational. Edge weights are adjusted via `GraphRefiner` based on execution success/failure using a logistic learning rule (learning_rate=0.2).

**Completed:**
- ✅ Dynamic edge weight adjustment based on successful execution trajectories (`GraphRefiner::refineFromTrajectory`)
- ✅ Graph density metrics added to `GragDiagnostics` and logged in `grag_benchmark.jsonl`:
  - Total nodes and edges
  - Average edge weight
  - Graph activations per retrieval
  - Maximum graph contribution
- ✅ Enhanced logging in `GraphRefiner` to track weight updates, edge creation/updates, and learning progress

---

## Step 4.7 — Model Upgrade Path

**Status:** 📋 Not started — design/documentation step.

**Description:**
Define the abstraction layer and migration playbook for adopting larger models.

This is a design and documentation step — no major code changes.

Requirements:
- Audit `LLMInterface` for any hard-coded model-specific assumptions
- Define a `ModelConfig` struct: `{ model_name, context_window, supports_tool_calls, temperature, max_tokens }`
- Move model selection to runtime config (already partially done — verify and complete)
- Document migration playbook:
  - How to test a new model against current prompt templates
  - How to verify tool call format compatibility
  - Rollback procedure

**Output required:**
- Updated `LLMInterface` with `ModelConfig` abstraction
- Migration playbook as inline comments or a small `.md` file

---

## Phase 4 Close-Out

**Status:** 🔶 Partial — not all steps complete. Historical checklist:

Final validation:
- ✅ Run full build and unit tests
- ✅ Run scientific goal: loop iterations and `ProblemState` persistence (Cognate V2 tests)
- ✅ Strategy hints visible in planner trace / injection events
- ✅ `grag_benchmark.jsonl` includes graph and trajectory fields
- 📋 Standard goal with subgoal tree (Step 4.4 not implemented)
- 📋 Model upgrade playbook (Step 4.7)

**Deferred:** Hierarchical subgoals (4.4); full trajectory tuning (4.5); model migration playbook (4.7).

> Phase 4 remains **partial**. Core Cognate V2 reasoning path is operational.

---

---

# Phase 5 — Self-Building Capability *(optional future expansion)*

**Phase status:** 📋 **Not scheduled** — possible expansion the owner may try later. Existing tools (`project_analyze`, `run_tests`, `code_modify` read) remain registered; **`apply_diff` is a stub** and is not on the active roadmap.

> **Owner note (2026-06-17):** Self-building is an idea for later, not current development priority. Steps below are retained as a **reference spec** if this direction is picked up again.

| Step | Status | Notes |
|------|--------|-------|
| 5.1 `project_analyze` | ✅ | Registered; unit tested |
| 5.2 `run_tests` | ✅ | Registered; `allow_shell_exec` gate (P1.5) |
| 5.3 `code_modify` read | ✅ | Read operation works |
| 5.3 `apply_diff` | 🚫 Stub | Not planned until owner schedules Phase 5 |
| 5.4 build + revert | 📋 | Future expansion only |

**Architecture references:** `PLAN.md`, `TOOLS.md`

**Priority: Medium**

**Goal:** Give Thoth the ability to read, modify, build, and test its own codebase through the standard tool interface.

> **Note for Gemini:** All tools in this phase must implement `ITool` per `TOOLS.md v1.0`. All execution must be sandboxed. No tool may directly access memory or SQLite.

---

## Step 5.1 — `project_analyze` Tool

**Status:** ✅ Complete — see `completed_improvements_log.md` (Self-Building prototype).

**Description:**
Implement a tool that scans the Thoth source directory and returns a structured project graph.

Requirements:
- Tool name: `project_analyze`
- Input schema: `{ "root_path": string }` (defaults to `./` if not provided)
- Output: structured JSON containing:
  - File list with paths and sizes
  - Class names extracted from headers
  - File dependency map (which headers each `.cpp` includes)
- Must complete within 10 seconds on the current codebase
- Read-only — must not write or modify any files

**Output required:**
- `project_analyze_tool.h` and `project_analyze_tool.cpp`
- Registration in `ToolRegistry`
- Unit test: verify output schema on a known directory structure

---

## Step 5.2 — `run_tests` Tool

**Status:** ✅ Complete — see `completed_improvements_log.md`; shell gating in P1.5.

**Description:**
Implement a tool that executes the Thoth unit test suite and returns structured results.

Requirements:
- Tool name: `run_tests`
- Input schema: `{ "filter": string (optional) }` — allows running a subset by name pattern
- Output: `{ "total": int, "passed": int, "failed": int, "failures": [ { "name": string, "message": string } ] }`
- Must capture stdout/stderr from test runner
- Timeout: 60 seconds max
- Must NOT allow arbitrary command injection via the `filter` field — sanitize input strictly

**Output required:**
- `run_tests_tool.h` and `run_tests_tool.cpp`
- Registration in `ToolRegistry`
- Unit test: verify structured output parsing on a known test result

---

## Step 5.3 — `code_modify` Tool (Read + Diff)

**Status:** 🔶 Partial — **read** ✅; **apply_diff** 🚫 stub. Phase 5 is **optional future expansion** — not active work (`cursor_list.md` P1.2).

**Description:**
Implement the read and diff-application capability of the coding agent tool.

This step implements read and diff only — no build trigger yet.

Requirements:
- Tool name: `code_modify`
- Input schema:
  ```json
  {
    "operation": "read" | "apply_diff",
    "file_path": string,
    "unified_diff": string (required for apply_diff)
  }
  ```
- `read`: returns file contents as a string
- `apply_diff`: applies a unified diff to the target file, returns success/failure with line-level error detail
- File path must be validated against an allowlist (only paths under the project root)
- Reject paths containing `..` or absolute paths outside project root
- Atomic write: apply to a temp file first, rename on success

**Output required:**
- `code_modify_tool.h` and `code_modify_tool.cpp`
- Registration in `ToolRegistry`
- Unit tests for: read, valid diff apply, invalid diff rejection, path traversal rejection

---

## Step 5.4 — `code_modify` Tool (Build + Revert)

**Status:** 📋 Not started — depends on working `apply_diff` (Step 5.3).

**Description:**
Extend `code_modify` with build verification and automatic revert on failure.

New operations:
- `build`: runs `cmake --build --preset debug`, returns structured result
- `revert`: restores the file from backup taken before last `apply_diff`

Requirements:
- Before any `apply_diff`, back up the original file to a temp location
- After `apply_diff`, optionally auto-trigger build (configurable)
- If build fails, revert automatically and return failure with build output
- Revert must be idempotent

**Output required:**
- Updated `code_modify_tool.cpp`
- Unit test: verify revert behavior on a simulated build failure

---

## Phase 5 Close-Out

**Status:** 🔶 Partial — not all steps complete. Historical checklist:

Before moving to next Roadmap iteration:
- ✅ Run full build and unit tests
- ✅ `project_analyze` and `run_tests` registered and in tool prompt
- ✅ `code_modify` read verified
- 🚫 `apply_diff` not functional (stub)
- 📋 Build + revert automation (Step 5.4)

**Deferred:** Unified diff apply (P1.2 low priority); build/revert pipeline.

> Phase 5 is **optional future expansion**, not active roadmap work. Harness tools exist; code modification is not a current goal.

---

## Containerization — Future Enhancements (Post Plan F)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) · **Plan F spec:** [`plan_f_engine_runtime_http.md`](plan_f_engine_runtime_http.md)

| ID | Enhancement | Status | Notes |
|----|-------------|--------|-------|
| **F+1** | `EngineRuntime::submitGoalAsync()` | 📋 Locked backlog | Return immediately after enqueueing the goal (fire-and-forget, analogous to `AgentInterface::executeGoal`). Acceptance and progress notifications delivered through the **Plan G** event stream (`GET /v1/events`). **Out of scope for locked Plan F and Plan G** — separate API change now that G is implemented. Spec: [`plan_f_engine_runtime_http.md`](plan_f_engine_runtime_http.md) § Plan lock; [`plan_g_streaming_observability.md`](plan_g_streaming_observability.md) 🔒 § Deferred. |

---

## Toolchain Roadmap (Ongoing — Not Phased)

These tools can be implemented independently of the phase structure above. They must comply with `TOOLS.md v1.0`.

### Web Scraping Tool
- **Priority:** High
- **Notes:** Support both static and JS-rendered content. Feed output into RAG ingestion pipeline.
- **Tool name:** `web_scrape`

### Trading Tool
- **Priority:** Low
- **Notes:** Position limits, risk caps, paper trading mode required before live use.
- **Tool name:** `place_order`

### Gmail Integration (Expanded)
- **Priority:** Medium
- **Status:** `gmail_read_labels` and `gmail_read_messages` implemented.
- **Next tools:** `gmail_send_message`, `gmail_search`

---

# Phase 9 — LLM-Driven Step Generation

**Status:** ✅ Complete — See `completed_improvements_log.md` for details

**Note:** This phase was completed. The implementation details are preserved below for reference, but work has been completed and moved to the completed log.

**Architecture references:** `PLAN.md`, `cognate.md`

**Goal:** Replace the hardcoded 3-step scaffold with a fully dynamic planning loop where the LLM generates, parses, and executes arbitrary plan steps. This is the primary unlock for full agent autonomy.

---

# Phase 10 — Resume Completeness

**Status:** ✅ Complete — See `completed_improvements_log.md` for details

**Note:** This phase was completed. The implementation details are preserved below for reference, but work has been completed and moved to the completed log.

**Architecture references:** `architectural_facts.md` (§6 Resume Compatibility), `PLAN.md`

**Goal:** Ensure the `decision_trace.jsonl` log and the SQLite persistence layer contain enough information to fully reconstruct and resume a plan after a crash or restart, eliminating the four known gaps identified in `architectural_facts.md §6`.

---

# Phase 11 — Dynamic Plan Revision

**Status:** ✅ Complete — See `completed_improvements_log.md` for details

**Note:** This phase was completed. The implementation details are preserved below for reference, but work has been completed and moved to the completed log.

**Architecture references:** `PLAN.md`, `cognate.md`

**Goal:** Replace the `revise_plan` stub with a real-time correction mechanism that uses trajectory failure data to instruct the LLM to generate a repaired plan mid-execution.

---

# Phase 12 — Extended Agent & Tool Re-enablement

**Status:** ✅ Complete — See `completed_improvements_log.md` for details

**Note:** This phase was completed. The implementation details are preserved below for reference, but work has been completed and moved to the completed log.

**Architecture references:** `TOOLS.md`, `PLAN.md`, `VERIFIED_BASELINE.md`

**Goal:** Re-enable the tool system after the cognitive spine baseline criteria in `VERIFIED_BASELINE.md` are verified met. Introduce the first production-grade extended tools and validate the agent operates safely and correctly with tools active.
