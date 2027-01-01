# Completed Improvements Log

Last updated: 2027-01-01 (M0 initial security baseline closed)



## 2027-01-01 — M0.6 DEV candidate deployment, M0.7 closeout, and M0 initial security baseline

**Status:** M0.6 and M0.7 complete. Architectural M0 is closed as the initial security baseline, with documented deferred limitations. Parent `89f8d48`, engine `fc2115f`, DEV image `thoth-engine:m06-candidate` (`sha256:280a517a8799eb2d691fa687321db82e7141ebd65ff33fd2508899d89003a352`). Not pushed. Offline PR suite **163/163** reused. Completed Docker verification was not rerun. Next active development milestone: architectural M1 cognitive lifecycle scoring. Cognitive development resumes separately; this security record does not start that work.

**Owner decision:** Complete M0.7 from existing repair and verification evidence. Close M0 as the initial security baseline with documented deferred limitations. `docs/audit.md` remains the 2026-06-18 historical snapshot. Only its status banner was updated; the 2026-06-18 findings were not rewritten.

**Current DEV image:** DEV currently runs repaired candidate `thoth-engine:m06-candidate` (`sha256:280a517a8799eb2d691fa687321db82e7141ebd65ff33fd2508899d89003a352`). Recreating the Engine from the old `thoth-engine:local` tag would revert the M0.2–M0.5 repairs, because that tag still points at the December 18 image.

**M0.6 live DEV observations:** Stage 2 recreated only `thoth-engine` onto the candidate image. Original volumes `thoth_thoth-workspace` and `thoth_thoth-logs` remained mounted. Engine `/health`, `/ready`, and `/version` succeeded. `/ready` reported embedding dimension 768. Stage 3.1 used six exclusion probes: LAN IPv4, `::1`, and four GUA/ULA probes. Loopback `/health` returned HTTP 200. All six exclusion probes returned connection failure and HTTP 000. Engine and inference listeners remained IPv4 loopback-only. Stage 3.2 confirmed in-container health for `llama-embed-server:8081` and `thoth-qwen2.5-7b-p100:8080`, presence of `memory.db`, a 768-dimensional index with `chunk_count=0`, and an empty corpus. No reindex and no DEV test ingest. Empty DEV corpus required no UTF-8 reindex. The host development workspace was not modified.

**Stage 1 evidence reused:** Isolated UTF-8 session-bound retrieval and complete `CHAT_RAG_CONTEXT` delivery. Isolated HTTP approval routes returned `NOT_FOUND`. Fixture config loaded from `/workspace/config.json`. Bound-session model wording remained ambiguous about the load threshold; UTF-8 delivery was scored from the assembled prompt. See the 2027-01-01 Stage 1 entry below.

**Offline enforcement evidence:** M0.3–M0.5 confirmation, `enable_tools`, operation flags, path sandbox, and `web_scrape` destination policy remain covered by the reused **163/163** suite. Those controls are deterministic code and configuration gates. They do not depend on model judgment, cognitive scoring, or experiential learning.

**M0.7:** Re-audit completed from the existing M0.1–M0.6 repair and verification record. No new investigation, test run, rebuild, or deployment change was performed for M0.7.

**Deferred limitations, preserved as outstanding security items:** Live Docker permission enforcement of confirmation, `enable_tools`, operation flags, path sandbox, and `web_scrape`. `/config` observability: the command is advertised and unregistered. Host firewall and router inbound IPv4/IPv6 audit. Backup restoration test of `~/Thoth/build/backups/pre-m06-20261231-163427/`. `ConstraintChecker` remains a placeholder and is not an effective security control. Unauthenticated `/v1/chat` remains reachable to local clients on the published loopback port. Resume of a stored non-confirmation `TOOL` plan on the flag-off executive path remains recorded. The December 18 `thoth-engine:local` / `thoth-engine:pre-m06` image lacks the M0.2–M0.5 repairs. Rollback remains a separate approval.

**Out of scope:** Source changes, rebuild, push, commit, further deployment, persistent-volume modification, inference interruption, `ConstraintChecker` rewrite, firewall/router changes, backup restoration, and cognitive scoring implementation.



## 2027-01-01 — M0.6 Stage 1 isolated Docker verification

**Status:** Isolated candidate runtime verification complete. Parent `89f8d48`, engine `fc2115f`, image `thoth-engine:m06-candidate` (`sha256:280a517a8799eb2d691fa687321db82e7141ebd65ff33fd2508899d89003a352`). Not pushed. DEV Engine not deployed. Offline PR suite **163/163** reused. Completed Blocks 1–2 were not rerun.

**Verified:** Candidate image identity, Engine 0.2, HTTP/HTTPS in the image `curl`, and shared-library resolution. Isolated UTF-8 indexing produced one 768-dimensional chunk and preserved `×`, `≥`, and `日本`. Session-bound `POST /v1/rag/documents` ingest, default Agent Context retrieval, complete UTF-8 prompt delivery through `CHAT_RAG_CONTEXT`, and cross-session exclusion passed on fixture `~/Thoth/build/m06-stage1/utf8/`. Security fixture loaded `/workspace/config.json` with `project_root=/workspace/project`. HTTP probes of `/v1/tools/approve`, `/v1/confirm`, `/approve`, and `/v1/chat/confirm` returned `NOT_FOUND`. Evidence checksums passed. Fixture containers were stopped. Inference on `8081`/`8082` remained healthy and loopback-only.

**Failed-scope record:** The first live UTF-8 chat indexed with `--index-directory` and no session bind. Retrieval ran against a loaded index and returned `candidates_found=0` because default Agent Context admits only `session_attachment`. That failure is fixture ownership, not a framework regression. The original evidence is preserved at `~/Thoth/build/m06-stage1/utf8/preserved-failed-scope/`.

**Answer wording, recorded separately from UTF-8 delivery:** The bound-session prompt contained the complete source statement, including `日本`. The model answer stated `25 °C` and that load `× 2` is greater than or equal to `10` units, and also called `10 units` the load threshold. That threshold wording is ambiguous relative to the source condition `load × 2 ≥ 10 units`. The answer did not restate the `日本` lab. UTF-8 delivery is scored from the assembled prompt, not from that answer.

**Observability deficiency:** `/config` is advertised by `/help` and is not a registered command. HTTP `/config` returned `Unknown command '/config'`. Startup logs print resolved paths, not `enable_tools` or the allow flags.

**Not established live:** Independent Docker enforcement of confirmation, `enable_tools`, operation flags, path sandbox, or `web_scrape` destination policy. Block 5 flag-reset restarts were skipped because they would not add enforcement evidence. Those controls remain covered by the offline **163/163** suite. The December 18 `thoth-engine:local` / `thoth-engine:pre-m06` image lacks the M0.2–M0.5 repairs.

**Remaining:** Stage 2 DEV recreate of `thoth-engine` with the existing candidate image, then Stage 3 live loopback, connectivity, and remaining DEV checks. Empty DEV corpus; no reindex. Rollback requires separate approval. Do not automatically restart the older insecure image.

**Out of scope:** Source changes, rebuild, push, commit, DEV deployment, persistent-volume modification, inference interruption, and `ConstraintChecker` rewrite.

## 2026-12-31 — M0.5 deterministic policy enforcement

**Status:** Local policy-enforcement repair verified. Engine `fc2115f` and the parent commit that records this entry are local. Not pushed. Not deployed. Docker image identification and live flag/sandbox checks remain pending M0.6. Cognitive scoring contract remains undecided. `ConstraintChecker` placeholder policies were left unchanged.

**Change:** `ToolRegistry` binds runtime config and denies `executeTool` when config is unbound or `enable_tools` is false, after fixed-evidence containment and before confirmation. Operator grant does not override that gate. Chat and executive dispatch bind the registry config pointer without re-registering tools. Gmail tools require `allow_network`. `project_analyze`, `store_fact`, and `code_modify` file operations require `allow_file_io`. `code_modify` build remains gated by `allow_shell_exec`. File-I/O and shell permissions stay independent. Confirmation requirements are unchanged. `code_modify` and `project_analyze` share a resolved-path sandbox that rejects absolute paths, `..` components, and symbolic-link escapes. Flag defaults, M0.3 authorization, M0.4 scrape policy, and executive evaluate restrictions are unchanged. `ConstraintChecker` code was not modified; its prefix/substring denylist and unused tool-call cap are documented as ineffective.

**Verification:** `thoth-m05-policy-tests` passed, covering symlink escapes, directory traversal, disabled permissions, missing config, confirmation, containment precedence, and legitimate permitted operations. `thoth-tool-auth-tests`, `thoth-evaluate-auth-tests`, `thoth-evaluate-tool-tests`, `thoth-evaluate-operand-binding-tests`, `thoth-web-scrape-policy-tests`, and all 16 containment cases passed. Offline PR suite `ctest --test-dir build/debug -L '^pr$' -LE live` passed **163/163**.

**Remaining:** Identify and deploy the Engine image in M0.6. Live Engine flag and sandbox checks belong to M0.6.

**Out of scope:** `ConstraintChecker` rewrite, API authentication, TLS, firewall/router changes, container start, image rebuild, pushes, and deployment.

## 2026-12-31 — M0.4 web_scrape network-boundary enforcement

**Status:** Local network-boundary repair verified. Engine `e114462` and the parent commit that records this entry are local. Not pushed. Not deployed. Docker image identification and live scrape checks remain pending M0.6. Cognitive scoring contract remains undecided. M0.5 was not started.

**Change:** `WebScrapeTool` now binds config through `ToolRegistry::setConfig`, matching the shell-tool pattern. Execution requires `allow_web` and `allow_network`. URLs must be HTTP or HTTPS without userinfo. Destinations are resolved, denied if any address is non-public, and pinned with `CURLOPT_RESOLVE`. IPv4-mapped IPv6 and mixed public/private DNS answers are covered. Redirects are revalidated, limited to three hops, and share one 10-second operation deadline with DNS and connections. Environment proxies are disabled. Response bodies are capped at 1 MiB. `THOTH_MOCK_SCRAPE` skips only the HTTP fetch after those policy checks. Flag defaults, confirmation behavior, inference HTTP, and fixed-evidence containment are unchanged.

**Verification:** `thoth-web-scrape-policy-tests` passed with controlled offline DNS and HTTP fixtures, including mapped IPv6, mixed DNS, proxy disable, pinning, redirects, body cap, mock-path policy, and the shared deadline. `thoth-evaluate-auth-tests`, `thoth-tool-auth-tests`, and all 16 containment cases passed. Offline PR suite `ctest --test-dir build/debug -L '^pr$' -LE live` passed **161/161**.

**Remaining:** Identify and deploy the Engine image in M0.6. Live Engine scrape destination checks belong to M0.6. `ConstraintChecker` enforcement remains M0.5.

**Out of scope:** M0.5, API authentication, TLS, firewall/router changes, container start, image rebuild, pushes, and deployment.

## 2026-12-31 — M0.3 deterministic tool authorization

**Status:** Local authorization repair verified. Engine `aadee44` and the parent commit that records this entry are local. Not pushed. Not deployed. Docker image identification remains pending M0.6. Cognitive scoring contract remains undecided. M0.4 and M0.5 were not started.

**Change:** `ToolRegistry` no longer treats JSON `confirmed` as authorization. Confirmation-required tools run only with an in-process operator grant. Chat `processToolCall` strips model `confirmed`, enforces `enable_tools` at execution, and stores a single-use pending operation for confirmation-required tools. The local GUI approves or denies that exact pending id in-process and does not regenerate the request through the model. HTTP and remote GUI confirmation stay fail-closed. No unauthenticated approval endpoint was added. The prompt no longer instructs the model to self-confirm. `WorkflowEngine` no longer auto-sets `confirmed=true`. Chat `evaluate` denial remains before registry dispatch. Fixed-evidence containment and `allow_shell_exec` still apply after any grant. Evaluate-only executive policy is unchanged.

**Verification:** `thoth-evaluate-auth-tests` passed, including the original chat `evaluate` error contract. `thoth-tool-auth-tests` passed, including altered-request, replay, operator denial, session reset, and cancellation. All 16 containment cases passed. Offline PR suite `ctest --test-dir build/debug -L '^pr$' -LE live` passed **159/159**.

**Remaining:** Identify and deploy the Engine image in M0.6. `web_scrape` network policy remains M0.4. `ConstraintChecker` enforcement remains M0.5.

**Out of scope:** M0.4, M0.5, API authentication, TLS, firewall/router changes, container start, image rebuild, pushes, and deployment.

## 2026-12-31 — M0.2 loopback-only Engine host publishing

**Status:** Configuration repair verified. Committed locally. Not pushed. Not deployed. Containers were not started. Firewall and router settings were unchanged. Live containment and connectivity verification pending M0.6. Cognitive scoring contract remains undecided.

**Owner decision:** Thoth operates locally on Anubis. Direct remote Engine API access is not required. Future authenticated school LAN access is a separate architectural requirement and is outside M0.

**Change:** `docker-compose.yml` now publishes the Engine as `127.0.0.1:${THOTH_ENGINE_PUBLISH_PORT:-8090}:8090`. Isolated C6/EGAR stacks and TOKEN-CHAR inherit that mapping through `THOTH_ENGINE_PUBLISH_PORT`. Container bind remains `THOTH_ENGINE_BIND=0.0.0.0`. Internal Docker DNS, existing llama/P100 loopback publishes, port-number overrides, and local GUI/`curl` access on `127.0.0.1` are preserved. `scripts/test_compose_loopback_publish.py` checks resolved Compose configs for DEV, C6, EGAR, TOKEN-CHAR, CI, P100, and a port override without starting containers.

**Verification:** `python3 scripts/test_compose_loopback_publish.py` passed. CTest `thoth-compose-loopback-publish` passed. Resolved configs for DEV, C6, EGAR, TOKEN-CHAR, CI, and P100 published the Engine on `127.0.0.1` and kept `THOTH_ENGINE_BIND=0.0.0.0`.

**Out of scope:** API authentication, TLS, firewall/router changes, container start, image rebuild, live containment and connectivity verification (pending M0.6), M0.3–M0.7, pushes, and deployment.

## 2026-12-31 — Architectural roadmap reconciliation and M0 security register

**Status:** Documentation only. No source, Compose, container, firewall, router, scoring, prompt, ranking, inference, or runtime-cognition change. Cognitive scoring contract remains undecided. Unrelated working-tree research artifacts were left untouched.

**Change:** `docs/master_roadmap.md` keeps A–L as the architectural responsibility structure and adopts architectural M0–M9 as the development sequence. Architectural M0–M9 is distinct from memory consolidation M1–M4. `docs/improvements.md` now holds the M0 security register. Current-status text that contradicted published git history was corrected: 2026-12-18 repairs and Section A are published; C6.4 Phases 3–7 machinery are on `main`; F.4.3 is complete. Historical commit-time “not pushed” / “not merged” lines in this log were preserved. `docs/audit.md` is marked a 2026-06-18 snapshot pending M0 re-audit. `AGENTS.md`, `docs/INDEX.md`, and a `docs/cursor_list.md` pointer record the new document roles.

**M0 constraints recorded:** do not start an unauthenticated Engine with unrestricted port publishing merely to demonstrate exposure; establish legitimate remote-access requirements and existing protections before proposing containment; ConstraintChecker documentation alone is not a repair unless effective enforcement exists elsewhere.

**Out of scope:** M0 investigation execution, containment repairs, Docker deployment, commits, and cognitive scoring design.

The previously unlogged 2026-12-22 cpp-httplib 0.72.0 upgrade is recorded below in date order.

## 2026-12-31 — copied_index publication regression closed

**Status:** Published. Parent `07ede68` on `main`. Engine gitlink remains `aacb037` on `fix/g1e-trajectory-default`. This closeout changes documentation only. No scoring, prompt, ranking, inference, retrieval, or runtime-cognition change.

**Problem:** F.4.3 published a CMake registration for `fixed-evidence-scope-copied_index` while the test implementation stayed uncommitted. Local PR gates counted that dirty file. The Section F publication CI at parent `c5b4eca` failed 155/156 with `unknown case: copied_index`.

**Change:** Parent `07ede68` publishes only `tests/fixed_evidence_retrieval_scope_tests.cpp`, adding `testCopiedIndex()` and its `main()` dispatch. Published CMake already listed the case. Required CI jobs `build-and-test`, `gui-tests`, `vulnerability-scan`, and `compose-packaging` passed after that repair. `static-analysis` remains a separate clang-format failure. Historical log notes that counted the then-uncommitted `copied_index` test are unchanged.

**Publication checkpoint:** parent `07ede68` / engine `aacb037`. Section F measurement remains parent `c5b4eca` / engine `aacb037`. Docker deployment of those commits is pending.

**Out of scope:** Incremental scoring, Docker deployment, UTF-8 engine deployment, isolation repairs, and unrelated working-tree changes.



## 2026-12-31 — F.5.4 intermediate reasoning and checkpoints

**Status:** Committed locally: engine `basic_agent` `aacb037` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, ranking, inference, or runtime-cognition change. F measurement is complete. Incremental scoring remains pending.

**Change:** The read-only lifecycle projection now joins recorded model-generated conclusions, intermediate-conclusion delivery, checkpoint assessments, and extraction status. `generated_reasoning` records model-generated conclusions; it is not proof of meaningful or correct reasoning. Incomplete-output qualifications stay on the recorded conclusion. An explicit boolean `synthesis_output_incomplete` flag measures completeness. Missing or null flags leave conclusion completeness unmeasured. Intermediate-conclusion delivery classifications, source identity, and recorded character counts are checked for consistency. Conflicting records are preserved without authoritative delivery measurements. Checkpoint assessment is distinct from Stage 2 satisfaction. Later LLM results do not record checkpoint-brief delivery. Extraction status is copied without grading extraction. Verified reasoning correctness stays unmeasured. Predecessor reasoning observations are preserved without aggregate counts. F.5.3 recovery observations are not duplicated.

**Verification:** Focused lifecycle tests passed, including true, false, missing, and null incomplete-output coverage. Debug build succeeded. Offline `ctest -L '^pr$' -LE live` passed 156/156. Live tests were not run.

**Out of scope:** Incremental scoring, extraction research, isolation repairs, and pushes.



## 2026-12-31 — F.5.3 correction and recovery

**Status:** Committed locally: engine `basic_agent` `caaf5d6` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, ranking, inference, or runtime-cognition change. F.5.4 intermediate reasoning and checkpoints follows.

**Change:** The read-only lifecycle projection now joins revision, `self_correct`, reflection/Slice C continuation, and information-gap recovery records. Assessment, initiation, action completion, substantive change, and verified resolution stay distinct. Accepted revision does not establish substantive plan change. Recovery-step presence does not establish successful retrieval. Outcome changes require comparable before-and-after observations; otherwise subsequent outcomes stay separate. Predecessor and successor correction relationships are preserved without aggregate counts. When the successor trajectory is missing or predecessor links conflict, predecessor correction observations stay on the lifecycle record.

**Verification:** Focused lifecycle tests passed. Debug build succeeded. Offline `ctest -L '^pr$' -LE live` passed 156/156. Live tests were not run.

**Out of scope:** F.5.4 intermediate reasoning and checkpoints, incremental scoring, isolation repairs, and pushes.



## 2026-12-31 — F.5.2 information delivery and operation contribution

**Status:** Committed locally: engine `basic_agent` `b60adca` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, ranking, inference, or runtime-cognition change. F.5.3 correction and recovery follows.

**Change:** The read-only lifecycle projection now joins stored retrieval chunks, LLM included-evidence references, omission relationships, and tool/computation records. Chunk delivery and omission use `source_step_id`, `chunk_index`, and `content_sha256`. Duplicate content does not collapse acquisition occurrences. Incomplete acquisition, count/content mismatches, and malformed or unresolved delivery references keep established observations without claiming complete omission totals. Explicit computation omission is distinct from absent delivery records. Delivery is not semantic reliance or actual contribution. Lifecycle F.5.2 fields copy the terminal attempt and are withheld when the successor trajectory is missing or predecessor links conflict.

**Verification:** Focused lifecycle tests passed. Debug build succeeded. Offline `ctest -L '^pr$' -LE live` passed 156/156. Live tests were not run.

**Out of scope:** F.5.3 correction and recovery, F.5.4 intermediate reasoning and checkpoints, incremental scoring, isolation repairs, and pushes.



## 2026-12-31 — F.5.1 objective satisfaction and unresolved requirements

**Status:** Committed locally: engine `basic_agent` `11d9987` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, ranking, inference, or runtime-cognition change. F.5.2 information delivery and operation contribution follows.

**Change:** The read-only lifecycle projection now joins durable Stage 2 capture for mechanical completion, model-assessed `goal_satisfaction`, verification status, verified satisfaction, `goal_progress`, post-attempt `information_requirements`, and a diagnostic `AssessmentContinuation::classify` result. Verification status is separate from verified satisfaction. An unverified axis leaves verified satisfaction unmeasured. A verified axis preserves its recorded polarity. Conflicting verification does not produce an authoritative judgment. Classification names assumed diagnostic context and unavailable runtime constraints. Unavailable satisfaction is not treated as evidence of a blocked objective. Tool-capability classification stays unmeasured because tool permission is not recorded. Lifecycle F.5.1 fields copy the terminal attempt and are withheld when the successor trajectory is missing or predecessor links conflict. Existing lineage qualifications are preserved.

**Verification:** Focused lifecycle tests passed. Debug build succeeded. Offline `ctest -L '^pr$' -LE live` passed 156/156. Live tests were not run.

**Out of scope:** F.5.2 information delivery and operation contribution, F.5.3 correction and recovery, F.5.4 intermediate reasoning and checkpoints, incremental scoring, isolation repairs, and pushes.



## 2026-12-30 — F.4.3 read-only lifecycle assembly

**Status:** Committed locally: engine `basic_agent` `f5d360c` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, ranking, inference, or runtime-cognition change. F.4 is complete. F.5 investigation of missing cognitive observations follows.

**Change:** `thoth-engine --inspect-lifecycle <plan_id|trajectory_id>` assembles one goal lifecycle read-only (`lifecycle_assembly.{h,cpp}`) and prints one JSON document. It runs before `EngineRuntime::create()`, so no inference client is created. Trajectories come from a private snapshot of `memory.db`, including WAL-only rows; the snapshot directory is created with `mkdtemp` under the system temporary directory and removed on every exit path. Workspace, log, and telemetry paths use new non-creating resolvers with unchanged precedence. Exit codes: 0 found, 1 usage or internal error, 2 not found, 3 indeterminate.

The projection gained optional assembly inputs, off by default. An unavailable or incomplete trajectory source, checked against the snapshot row count, malformed rows, and rows without a plan id, marks lineage incomplete. A successor without a trajectory is linked from `plans.experience_capture` or from an `active_plans` checkpoint and marked `successor_trajectory_missing`, with lifecycle judgments and retrieval totals unmeasured. Conflicting links attach to neither predecessor and mark both candidate lifecycles `conflicting_predecessor_links`. Attempts carry `record_origin` (`trajectory`, `unrecorded_successor`, `log_only`), and cycle roots are stable. Retrieval diagnostics no longer supply delivered counts, and `grag_benchmark.jsonl` is excluded with a reason. A recorded zero stays zero. A retrieval step without a count leaves the attempt and lifecycle totals unmeasured with reason `retrieval_step_count_missing`; recorded counts are kept in `observed_retrieved_chunk_count` with `complete_total: false`.

**Verification (2026-12-30, no inference):** `thoth-lifecycle-observation-tests` and the new isolated `thoth-lifecycle-assembly-tests` passed. The assembly tests cover selection, branches, stable cycles, a WAL-only row, missing, corrupt, malformed, and short trajectory reads, log problems, unrecorded successors from `plans` and from checkpoints, conflicting links, unchanged file lists, hashes, and modification times, no created directories, cleanup, CLI JSON and exit codes including invalid UTF-8, and no connections to a local inference listener. Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **156/156**, including the separately uncommitted `copied_index` test; live tests were excluded. A traced inspection of a copied workspace wrote only inside its temporary directory, made no connections, and left the live workspace and logs unchanged. The gate itself appends to the live `agent_workspace/` and `logs/` through the unisolated `containment-*` and `thoth-iegr-acquisition-harness-tests` runners; the focused lifecycle runs left those files unchanged.

**Open items registered, not repaired:** successor predecessor-link loss after a full plan revision, stale retrieval-diagnostic ownership, and unisolated PR-gate writers (`containment-*` and `thoth-iegr-acquisition-harness-tests`). Affected workspace files were preserved. See `improvements.md`.

**Limits:** See [`lifecycle_observation.md`](lifecycle_observation.md), "F.4.3 read-only lifecycle assembly".

## 2026-12-30 — F.4.2 remaining generation telemetry

**Status:** Committed locally: engine `basic_agent` `a120166` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, extra inference, or runtime-cognition join of diagnostic logs. F.4.3 is not started.

**Change:** `mid_episode_assess`, `information_gap_assess`, `experience_skeleton`, `experience_methodology`, and `cm1_discovery` now append existing `GenerationCallLog` rows after each actual returned `generateCall`. Parse classification reuses the same parsers apply uses. Provider, parse, validation, acceptance, and durable persistence stay separate. Discarded mid-episode and information-gap results log provider telemetry without forcing parse or apply; unperformed parse and validation stay unmeasured. Discovery preserves empty ownership and stays unowned. Yield or budget rejection before inference writes no row. A later retry `generateCall` is a new `generation_id`. Default-off flags, token ceilings, extraction closeouts, and chat `query()` traffic are unchanged.

**Coverage:** After this change, every production engine `generateCall` site appends a row. Intentional exclusions remain chat/`query()` traffic, direct test `generateCall`s, logging inside `generateCall` itself, and paths that never enter inference.

**Verification (2026-12-30, mock inference only):** Focused suites `thoth-mid-episode-assessment-tests`, `thoth-in-plan-information-gap-recovery-tests`, `thoth-egar-stage3-skeleton-tests`, `thoth-egar-stage32-methodology-tests`, and `thoth-cm1-tests` passed, covering success, provider failure, malformed output, schema failure, persistence distinct from generation, retry as a second `generation_id`, reuse/already-attempted no extra row, flag-off, extractor budget rejection, discarded checkpoint logging, and unowned discovery rows. Confirmed fixture repairs: scripted mock `popFailure()` is consumed before queued successes, so extract-call provider failures are injected after the Stage 2 pop; completed publication deletes the active plan, so skeleton retry initially resumed the in-memory COMPLETED, graph-reinforced plan (superseded below). Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **154/154**, including isolation resets, the F.1–F.4.2 suites, and the separately uncommitted `copied_index` test. Live tests were excluded.

**Pre-commit test corrections (2026-12-30, test-only):** Review before commit found three test issues that the 154/154 run did not expose. Production code was not changed.

- **Skeleton retry fixture (`tests/egar_stage3_skeleton_tests.cpp`).** Defect: after a failed skeleton save, the test asserted that completed publication had deleted the `active_plans` row, then passed the in-memory `get_current_plan()` result directly to `resume_from_plan()`. The controller accepts any COMPLETED, `graph_reinforced` plan there, but the only production caller, `BasicAgentPlugin::checkResumablePlan()`, loads the plan through `get_resumable_plan()` from `active_plans`. Normal completion deletes that row before skeleton extraction, so the fixture exercised an unreachable state. Fix: `failNextActivePlanStoresForTests(1)` is armed during the Stage 2 call so the publication-marker write fails and the runtime retains the COMPLETED checkpoint; the skeleton save failure is unchanged. The test now resumes the plan returned by `get_resumable_plan()` and checks its id, COMPLETED status, `graph_reinforced`, and absent durable marker. The second-row and distinct-`generation_id` assertions are unchanged. The clean-publication deletion assertion moved to the successful-run case, and a matching check follows recovery. A failed skeleton save after clean completion is still not retried in production; that behavior predates F.4.2.
- **CM-1 worker yield (`tests/cm1_telemetry_tests.cpp`, `testIdleDiscoveryRetryCooldown`).** Missing: a check that the discovery worker writes no generation row when it yields before inference. The earlier check in `testIdleDiscoveryLifecycle` followed a direct `generateCall` before any controller existed, so it could not observe the worker. Added: after the worker yields at `cm1DiscoveryBeforeCallForTests`, a private generation log holds no `cm1_discovery` row.
- **CM-1 unstored judgment (same test).** Missing: the approved check that an unstored judgment stays distinct from `provider_ok`; only the stored case was covered. Added: when the worker receives `not-json` and stores no corroboration row, exactly one unowned `cm1_discovery` row is logged with `provider_ok=true`, `parse_ok=false`, `validation_ok=false`, `failure_class=parse`, and no `attempt_disposition`. A valid judgment whose insert is `rejected` remains untested.

Existing CM-1 assertions are unchanged. After these corrections, `thoth-egar-stage3-skeleton-tests` and `thoth-cm1-tests` passed. The full offline suite was not rerun.

**Limits:** See [`lifecycle_observation.md`](lifecycle_observation.md). Historical goals without these rows stay unmeasured. Discovery remains an unowned measurement. Append-failure counters remain deferred. F.4.3 still assembles trajectories and default log paths.

## 2026-12-30 — F.4.1 measurement integrity

**Status:** Committed locally: engine `basic_agent` `84474e1` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, extra inference, or runtime-cognition join of diagnostic logs. F.4.2 and F.4.3 are not started.

**Change:** `loadSourcesReadOnly()` now records JSONL source availability, loaded row counts, and malformed skip counts. The projection surfaces that status. Generation rows with an empty `plan_id` stay in an unowned bucket and are not attached to a plan. Completeness restrictions apply only to measurements that depend on an unavailable or malformed source. Independently supported trajectory, Stage 2, and surviving owned-row observations stay available. A clean source does not establish telemetry completeness.

**Duplicate metrics:** First-record-wins is retained. Runtime delivery uses `metrics_id = plan_id` and `appendIfNotDelivered`. No defect was established in which a later metrics row is a correction. Conflicting duplicates keep the first payload and set `duplicate_metrics`.

**Verification (2026-12-30, mock inference only):** Focused `thoth-lifecycle-observation-tests` passed, covering malformed skip counts, omitted/missing/empty sources, source-scoped completeness restrictions, independently supported observations, unowned generation rows, and conflicting duplicate metrics with first-record-wins. Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **154/154**, including isolation resets, the F.1/F.3/F.4.1 suites, and the separately uncommitted `copied_index` test. Live tests were excluded.

**Limits:** Append-failure counters and pre-plan goal-embedding identity remain deferred. Remaining unlogged `generateCall` paths are F.4.2. Assembling trajectories and default log paths is F.4.3.

## 2026-12-30 — F.3 embedding request telemetry

**Status:** Committed locally: engine `basic_agent` `2369949` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, extra embedding, retrieval, or runtime-cognition join of diagnostic logs. Incremental scoring is not started.

**Change:** Each actual External `InferenceClient::embed` call now appends one `EMBEDDING_REQUEST` row with unique `request_id`, `input_count`, `provider_ok`, `elapsed_ms`, `output_usable`, `fallback_used`, and available ownership metadata. Provider success stays distinct from usable output. Telemetry write failures are swallowed and do not change embedding results or fallback. Rows go to sibling `embedding_calls.jsonl` rather than `generation_calls.jsonl`, because active harvest readers count every generation-call JSONL row as a generation call. Sealed research artifacts were not modified.

**Ownership:** `EmbeddingOwnerScope` is copied onto worker threads. `WorkflowEngine::executeStep` uses the dispatched `plan_id`. Late prefetch or async retrieval keeps that dispatched id and is not attributed to the currently active plan. Resume installs the resumed plan id before resume embeddings. The structured-goal embed at `execute_goal` happens before `create_plan` and remains unowned.

**Projection:** F.1 now consumes owned embedding rows. Duplicate `request_id` values are counted once. Observed request counts are distinct from complete totals, which stay unmeasured. Summed request durations are not reported as wall-clock time. Unowned rows are not attached to a plan. Missing embedding telemetry stays unmeasured.

**Verification (2026-12-30, mock inference only):** Focused `thoth-embedding-request-telemetry-tests` and `thoth-lifecycle-observation-tests` passed, covering batching, reuse, provider failure, fallback, dimension mismatch, telemetry-write failure, async ownership, prefetch dispatch ownership, resume, deduplication, and unowned pre-plan rows. Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **154/154**, including isolation resets, the F.1/F.3 suites, and the separately uncommitted `copied_index` test. Live tests were excluded.

**Limits:** See [`lifecycle_observation.md`](lifecycle_observation.md). Historical goals without embedding rows stay unmeasured. The pre-plan goal embedding remains unowned. Complete embedding totals stay unmeasured. Client-unavailable fallback that never reaches the provider writes no request row.

## 2026-12-30 — F.2 Stage 2 and CM-1 evaluation telemetry

**Status:** Committed locally: engine `basic_agent` `924db93` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, extra inference, or runtime-cognition join of diagnostic logs. F.3 embedding and computational-cost measurement is not started.

**Change:** Stage 2 autonomous evaluation and CM-1 learning reevaluation now append existing `GenerationCallLog` rows after each actual `experience_eval` `generateCall`. Both callers keep `call_type=experience_eval`. Role is distinguished with existing `step_ids`: Stage 2 records `autonomous_infer:<traj_id>:0`; CM-1 records the CM-1 evidence key. Parse classification reuses `parseEvaluationModelJson()`, the same outermost-object parse used by `applyAutonomousInferResult()` and `applyLearningReevalResult()`. Provider, parse, validation, finish-reason, and durable persistence outcomes stay separate. A length-limited response that still applies remains accepted. Budget rejection and cancellation before inference write no generation row. Log append failures are swallowed and do not change evaluation or retry.

**Persistence:** A generation row is call telemetry. Stage 2 assessment remains available only after `saveTrajectoryEvaluationJson` succeeds. A failed save still leaves no durable infer key, so recovery retries once and logs a second `generation_id`. CM-1 failed save remains recoverable and does not roll back durable CM-1 evidence.

**Projection:** F.1 now consumes those rows. Duplicate `generation_id` values are still counted once. Latest Stage 2 generation outcome is distinct from durable capture status. An in-memory merge without a durable infer key does not become merged evaluation. Missing telemetry remains unmeasured.

**Verification (2026-12-30, mock inference only):** Focused `thoth-egar-stage2-evaluation-tests`, `thoth-egar-stage2-slice-b-tests`, and `thoth-lifecycle-observation-tests` passed, covering successful evaluation, provider failure, malformed output, schema failure, persistence failure, reevaluation, length-limited acceptance, budget rejection, and cancellation before inference. Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **152/152**, including isolation resets, the F.1/F.2 suites, and the separately uncommitted `copied_index` test. Live tests were excluded. A private network namespace was unavailable on this host.

**Limits:** See [`lifecycle_observation.md`](lifecycle_observation.md). Historical goals without `experience_eval` rows stay unmeasured. Embedding calls remain unlogged per goal. F.3 embedding and computational-cost measurement is not started.

## 2026-12-30 — F.1 read-only lifecycle observation projection

**Status:** Committed locally: engine `basic_agent` `1c8ba83` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No scoring, prompt, inference, or runtime-cognition changes. F.2 is not started.

**Change:** Added `LifecycleObservation::project()`, a diagnostic join of existing trajectory capture, cognitive metrics, generation-call rows, and optional retrieval diagnostics. The projection reports plan-attempt and goal-lifecycle observations separately. Revisions and resume keep one `plan_id`. Reflection and Slice C successors are new attempts linked by predecessor ids. Duplicate metrics and generation ids are counted once. Terminal metrics retrieval and tokens are counted once and are not added to predecessor attempt totals.

**Judgments:** Execution success, objective satisfaction, and learning value stay separate. Unknown, unmeasured, and inapplicable states are preserved and are not treated as failures.

**Classification repairs during verification:** Complete lineage no longer overrides `metrics_partial` or implies complete computational measurements. Absent historical skeleton or methodology records stay unmeasured. Inapplicable extraction requires supporting disabled evidence on the record. Missing trajectory steps leave synthesis delivery unmeasured.

**Verification:** `thoth-lifecycle-observation-tests` covers complete and incomplete records, missing joins, lineage, revision/resume deduplication, partial metrics, and extraction classification. Full `build-debug` succeeded. Offline `ctest -L '^pr$' -LE live`: **152/152**, including isolation resets, the F.1 suite, and the separately uncommitted `copied_index` test. Live tests were excluded.

**Limits:** See [`lifecycle_observation.md`](lifecycle_observation.md). Default generation-call logs still omit `experience_eval`. Embedding calls remain unlogged per goal.

## 2026-12-30 — Master roadmap documentation split

**Status:** Documentation only. Included in the 2026-12-30 documentation commit. No code, tests, or deployment.

**Change:** Created `docs/master_roadmap.md` as the architectural development roadmap with sections A–L. `docs/improvements.md` remains the detailed open-work register. This log remains the historical record. `AGENTS.md` now points to those three roles and records the current local baseline: parent `3a501ff`, engine `98bf482`. `docs/cursor_list.md` is unchanged.

**Section A:** Initial pass recorded complete. Representative three-step embedding calls 10 → 4. Representative default 2-step generation calls 4 → 3. Evidence stays in the 2026-12-29 and 2026-12-30 entries below.

**Section F:** Lifecycle measurement is distinguished from later incremental scoring. F.1 later added a read-only observation projection; see the 2026-12-30 F.1 entry.

**Section G:** Reusable reasoning transfer remains the architectural objective. Skeleton and methodology extraction stay research mechanisms. Extraction research remains closed pending an explicit resume decision.

## 2026-12-30 — Default-off reasoning skeleton extraction

**Status:** Committed locally: engine `basic_agent` `98bf482` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Change:** Stage 3.1 skeleton extraction is now default-off, using the same configuration pattern as methodology extraction. `Config::enable_skeleton_extraction` defaults false; env `THOTH_SKELETON_EXTRACTION=1` opts in; `config.json` can set `enable_skeleton_extraction`. When the flag is off, post-disposition enrichment omits the `experience_skeleton` generateCall and does not write `capture.reasoning_skeletons` or a `skeleton_extract` / `skeleton_extract_failed` marker. Explicit opt-in retains the previous extraction, sanitizer, persistence, and interrupt-recovery behavior.

**Preserved:** Stage 1 capture, Stage 2 evaluation, CM1 learning reevaluation, independent Stage 3.2 methodology extraction, historical skeleton readability, and offline research harnesses that call the skeleton prompt builders directly. Methodology extraction still does not read or rewrite skeletons.

**Verification (2026-12-30, mock inference only):** `thoth-egar-stage3-skeleton-tests` (148) and `thoth-egar-stage32-methodology-tests` (114) passed, together with Stage 2, Slice B/C, gap-recovery, fixed-plan, cross-plan isolation, and robustness suites. Offline `ctest -L '^pr$' -LE live`: **151/151**, counting isolation resets and the separately uncommitted `copied_index` test. A private network namespace was unavailable on this host.

**Limits:** Extraction research stays closed. Semantic skeleton fidelity remains unproven. Docker deployment is pending.

## 2026-12-30 — Saved-plan embedding computation removed

**Status:** Committed locally: engine `basic_agent` `72ea8cf` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Change:** `LLMPlanner::save_plan` no longer embeds the goal or reuses a selection vector. It still writes `plan_id`, goal, `plan_json`, status, score and timestamps. `plans.embedding` is left empty, which `saveCognatePlan` already stores as SQL NULL. The unused `GoalEmbedding` argument and save-time reuse/retry logic were removed. `create_plan` still embeds the raw goal for strategy and trajectory selection. Controller checkpoints, `active_plans` recovery, `past_plans.goal_embedding` reuse and `trajectories.embedding` experience processing are unchanged.

**Embed calls:**
- `revise_plan`: 1 → 0 goal embeds
- Failed or rejected first `create_plan` embed: 2 → 1 raw-goal embeds (no save-time retry)
- Healthy `create_plan`: still 1 raw-goal embed for selection

**Compatibility:** The `plans` table and nullable `embedding` column are unchanged. Repository load/save still round-trips a historical BLOB. No schema migration and no historical data deletion. Existing host rows were already NULL after controller checkpoints.

**Verification (2026-12-30, mock inference only):** `thoth-planner-goal-embed-reuse-tests` (239) and `thoth-embed-safety-tests` (106) passed. Offline `ctest -L '^pr$' -LE live`: **151/151**, counting isolation resets and the separately uncommitted `copied_index` test. A private network namespace was unavailable on this host.

**Limits:** External tools that might read historical `plans.embedding` blobs were not checked. The Docker database was not checked. Production latency was not measured.

## 2026-12-29 — Prefetch lifecycle: one owner per step

**Status:** Included in the 2026-12-29 publication checkpoint with the six repairs below. Engine `basic_agent` `f4d588f` (branch `fix/g1e-trajectory-default`); parent `1878df5` (gitlink, tests, this entry, documentation). **Not deployed.** Engine files: `include/executive_controller.h`, `src/executive_controller.cpp`. Parent files: `tests/cross_plan_result_isolation_tests.cpp`, this entry and `improvements.md`. No live inference. E3 remains paused; extraction research remains closed.

**Defects (all reproduced):** A running prefetch was not treated as the owner of its step.
- Dispatch ignored it, so the same retrieval ran twice whenever the dependency finished first.
- Plan revision did not clear it, so a revised step with the same ID could take evidence found by the old query. This also happened without a duplicate dispatch.
- A failed or timed-out prefetch failed its step without a normal attempt.
- With one dependency failed and another still running, a prefetch was started, dropped and started again until the running one finished.
- A `RETRIEVAL` step whose payload names a tool was prefetched, so the tool could run before its dependency, twice, or although the dependency failed. The planner's validator rejects such steps by default; hand-built and resumed plans can contain them.

**Change:**
1. **Dispatch:** a step whose prefetch is running waits for it, using the existing `stepIsInFlight` check. The wait ends at the step's own timeout, counted from the start of the prefetch. An overdue prefetch is retired and counts as failed.
2. **Revision:** running and finished prefetches are retired when the revised plan is installed. Dispatched steps are not touched.
3. **Failure:** only a successful prefetch stands in for its step. After a failed one the step is dispatched once, with its usual `max_retries`. It is not prefetched again in the same plan.
4. **Eligibility:** only steps that pass the existing `isOrdinaryReadOnlyRetrieval` check are prefetched, and none with an already failed dependency.

The deadline is needed because a timed-out step still runs to its end, and an embedding request can take up to 600 s against a default step timeout of 30 s.

**Successor cleanup** is kept as a safeguard. No known path now leaves prefetch state for a successor.

**Intentional behaviour changes:** If a prefetch is slow and then times out, its step can take up to about twice its timeout before the normal attempt's own overrun. A revision may repeat one retrieval that was still valid. A failed prefetch adds one more execution of its step.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`; tests labelled `live` excluded):**
- `thoth-cross-plan-result-isolation-tests`: 307 checks passed, repeatedly. New cases cover a slow prefetch; a prefetch that errors, finishes late or never finishes; a prefetch and step that both fail; failed and running dependencies; retrievals that name a tool; and revision with a running, slow or finished prefetch.
- The nine successor cases no longer rely on the duplicate dispatch. The predecessor's prefetch is now overdue, and finishes before planning, while planning or after the successor is installed. All ownership and inheritance checks are kept. Two more cases plant leftover prefetch state to test the safeguard directly.
- Negative control: with the previous controller (`06e9dfc`) the same test passes 288 checks and fails 19, covering every defect above.
- Mutants: removing the successor cleanup, the deadline, the block on repeated prefetch, the revision cleanup or the failed-dependency check each fails the tests written for it.
- Full debug build succeeded. Focused suites, including `thoth-core-tests`: **51/51**. Offline `ctest -L '^pr$' -LE live`: **151/151**. Both count isolation resets; the PR set also includes the separately uncommitted `copied_index` test. Two whitespace-only format fixes followed; the isolation test, `robustness-suite` and `reflection-ab-benchmark` were rebuilt and passed again.

**Outstanding risks, unchanged by design (see `improvements.md`, "Embedding information architecture"):**
- **Parallel steps during a revision:** a step still running when the plan is revised can deliver its old result to a revised step with the same ID.
- **Completed steps after a revision:** a revised plan starts with every step pending, so a completed step that the model lists again runs again, including a tool step.

**Limits:** None of the 96 plans saved in the local workspace has a retrieval that could be prefetched, or has revision on failure enabled. The Docker database was not checked. Production latency was not measured. ASan/TSan builds were not run.

## 2026-12-29 — Successor prefetch isolation

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `06e9dfc` (branch `fix/g1e-trajectory-default`); parent `96327a7` (gitlink, tests, this entry, documentation). **Not deployed.** Engine file: `src/executive_controller.cpp`. Parent files: `tests/cross_plan_result_isolation_tests.cpp`, this entry and `improvements.md`. No live inference. E3 remains paused; extraction research remains closed.

**Defect (reproduced):** A retrieval step can be dispatched while its own prefetch is still running. The step completes from the second retrieval, and the late prefetch result stays cached under its `step_id`. If the plan was then replaced by a reflection or assessment successor with a step of the same ID, that step took the predecessor's evidence and its own query never ran. This happened whether the prefetch finished before, during or after successor planning.

**Change:** `continue_pending_reflection`, the only place a successor is installed, now calls the existing `retire_in_flight_work_unlocked` once the handoff is durably stored. It clears the prefetch cache and detaches running prefetches, so a late one cannot refill the cache. If the handoff fails, the predecessor keeps its state.

**Stale state versus inherited evidence:** A successor inherits its predecessor through the continuation brief, the stored predecessor lineage (given to the planner and to its steps), T, the goal embedding, the goal clock and metrics, and the reflection count. None of these pass through prefetch state, and none changed. A prefetch belongs to one step and one query of the old plan.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`; tests labelled `live` excluded):**
- `thoth-cross-plan-result-isolation-tests`: 243 checks passed, repeatedly. Nine new cases combine reflection, assessment, and reflection resumed after a failed handoff with a prefetch that finishes before planning, while planning, or after the successor is installed. Each checks that the successor runs its own query once and stores only its own results, and that the lineage, predecessor link, brief, reflection count and predecessor evidence are intact.
- Negative control: with the engine library from before this change the same test passes 207 checks and fails 36. All 36 are ownership or retrieval-count checks in the nine new cases; every inheritance check passes in both builds.
- T inheritance is covered by `thoth-trajectory-goal-isolation-tests` (reflection successor), which passes unchanged.
- Full debug build succeeded. Focused suites: **50/50**. Offline `ctest -L '^pr$' -LE live`: **151/151**. Both count isolation resets; the PR set also includes the separately uncommitted `copied_index` test.
- clang-format 21.1.6 reports no changes needed on the introduced and modified lines.

**Not changed:** The duplicate retrieval itself still happens. Plan revision can consume the same kind of leftover prefetch, including without parallel steps (reproduced in a scratch probe, 3 of 3 runs). Parallel revision and late token attribution are as before. See `improvements.md`, "Embedding information architecture". The duplicate retrieval and the revision leftover were repaired later the same day; see "Prefetch lifecycle" above.

**Limits:** Whether past runs or the Docker database contain affected successors was not checked. ASan/TSan builds were not run.

## 2026-12-29 — Cross-plan step result isolation

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `adb5efe` (branch `fix/g1e-trajectory-default`); parent `fb89d5f` (gitlink, tests, CMake registration, this entry, documentation). **Not deployed.** Engine files: `include/executive_controller.h`, `src/executive_controller.cpp`, `src/robustness_cases.cpp` (C5-09). Parent files: `tests/cross_plan_result_isolation_tests.cpp`, its `tests/CMakeLists.txt` block, this entry and `improvements.md`. No live inference. E3 remains paused; extraction research remains closed.

**Defect (reproduced):** Step results are matched to a plan by `step_id` alone, and independent plans share step IDs. All 96 plans saved in the local workspace use `retrieve-context` and `synthesize`. A new goal started while the previous one was still answering, even after an abort, could finish `COMPLETED` with the previous goal's answer, accepted before its own retrieval began. The wrong answer was stored in its trajectory. Running tools leaked the same way and the new plan's tool never ran. Resuming a different plan on a live controller also took the old plan's prefetched evidence.

**Change:** `execute_goal`, and `resume_from_plan` when the plan is not the one already held, now detach running steps and prefetches into a retired list and clear the prefetch cache. Retired results are discarded when they finish and never reach step matching. The destructor waits for them outside the lock. Resuming a different plan also resets the session token counter, which would otherwise add the old plan's tokens to the resumed plan's totals.

**Unchanged:** resume of the held plan keeps its running step and prefetch. Plan revision and reflection, assessment and continuation successors behave as before.

**Coverage of asynchronous producers:** running steps, running prefetches and the prefetch cache are the only asynchronous results matched to plan steps. The execution loop is joined before a plan is swapped, and idle discovery writes only its own claims.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`; tests labelled `live` excluded):**
- `thoth-cross-plan-result-isolation-tests`: 107 checks passed, and the test passed six consecutive runs. Covers running tools and answers, with success and late failure, and finished and running prefetches, across a new goal, abort then new goal, and resume of another plan. Also covers an interrupted step, return to a retired plan, same-plan resume, stored trajectories, token totals and shutdown.
- C5-09 now gives both goals the same step ID and requires the second goal to keep its own result.
- Negative control: with the pre-change controller the same test passes 55 checks and fails 52, and C5-09 fails. The same-plan resume checks pass in both builds.
- Full debug build succeeded. Focused suites: **50/50**. Offline `ctest -L '^pr$' -LE live`: **151/151**. Both count isolation resets; the PR set also includes the separately uncommitted `copied_index` test. A line-wrap change to C5-09 followed; the new test and `robustness-suite` were rebuilt and passed again.
- clang-format 21.1.6 reports no other changes needed on the introduced and modified lines.

**Remaining side effects:** Retired work is not cancelled. A tool that was already running still completes its external effects and still counts in global tool statistics. Tools run one at a time and the LLM lock is held for each request, so a new goal can still wait for old work, as it could before. If a retired step makes its LLM call after the token reset, those tokens count toward the new plan.

**Not fixed (see `improvements.md`, "Embedding information architecture"):** a parallel step's old result can be accepted after a plan revision, and a leftover prefetch can be consumed by a reflection successor. Both were reproduced. The successor case was repaired later the same day; see "Successor prefetch isolation" above.

**Limits:** Whether past runs or the Docker database contain mixed results was not checked. ASan/TSan builds were not run.

## 2026-12-29 — Trajectory embedding (T) isolation between goals

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `331dd37` (branch `fix/g1e-trajectory-default`); parent `9e7cdca` (gitlink, tests, CMake registration, this entry, `GRAG.md` and `improvements.md`). **Not deployed.** Engine files: `include/executive_controller.h`, `src/executive_controller.cpp`. Parent files: `tests/trajectory_goal_isolation_tests.cpp`, its `tests/CMakeLists.txt` block, this entry, `GRAG.md` and `improvements.md`. No live inference and no GRAG experiment. E3 remains paused; extraction research remains closed.

**Defect:** T summarizes one goal's recent steps, but nothing cleared it when the next goal began. Until the new goal's first successful step replaced it, opt-in `goal_directed` retrieval (dispatched or prefetched) was scored with the previous goal's T. Resuming a different plan on a live controller, which the local GUI can do on a session switch, had the same defect.

**Change:** T is cleared in the controller and in the `RAGPipeline` slot, which retrieval falls back to when a step carries no T:
- `execute_goal` clears it before planning, retrieval or prefetch.
- `resume_from_plan` clears it only when the resumed plan is not the one already held.

**Kept for the same goal:** resume of the held plan, plan revision, and reflection or assessment successors keep T as before. Dense retrieval, scoring, weights, graph updates and episode rows are unchanged.

**Intentional baseline correction:** controller-run `goal_directed` retrieval early in a goal can score differently from before. See `GRAG.md` §8.7.1.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`; tests labelled `live` excluded):**
- `thoth-trajectory-goal-isolation-tests`: 75 checks passed. After an unrelated goal, GRAG and dense retrievals match a fresh controller in order, scores and breakdowns, both as a first step and prefetched. Also covers resume of another plan and of the held plan, revision, a reflection successor, and T built from the goal's own steps and used in scoring.
- Negative control: the same test linked with the pre-change controller passes 66 checks and fails 9, all of them isolation checks. The fresh-controller and within-goal rankings are identical between the two builds.
- Full debug build succeeded. Focused suites: **46/46**. Offline `ctest -L '^pr$' -LE live`: **149/149**. Both count isolation resets; the PR set also includes the separately uncommitted `copied_index` test.
- clang-format 21.1.6 reports no changes needed on the introduced and modified lines.

**Limits:** The effect on ranking quality was not measured. Assessment successors share the reflection handoff code and were not given a separate T check. A plan resumed in a new process, or after switching to another plan and back, starts without T until its next successful step; T is not stored. A fixed experimental plan that reuses a `plan_id` in the same database can still read the earlier run's episode rows; planner-created plans have unique IDs. ASan/TSan builds were not run.

**Deferred:** T is still computed in dense goals that never use it. See `improvements.md`, "Embedding information architecture".

## 2026-12-29 — Strategy selection score reuse

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `197db3d` (branch `fix/g1e-trajectory-default`); parent `9131a35` (gitlink, tests, this entry). **Not deployed.** Engine file: `src/llm_planner.cpp`. Parent files: `tests/planner_goal_embed_reuse_tests.cpp` and this entry. No live inference, no cache, no schema change. E3 remains paused; extraction research remains closed.

**Change:** `selectRelevantStrategy` returns the winning goal cosine with the strategy. `create_plan` uses it for the planner prompt, the `STRATEGY_INJECTION` and `PLANNER_CONTEXT_ASSEMBLY` logs, and the experience capture. It no longer embeds the winner a second time to recompute the same score. For *k* eligible strategies, a plan with a winner makes *k* strategy embeds instead of *k* + 1. Plans without a winner are unchanged.

**Vector acceptance:** The removed call checked `acceptsStoredEmbedding`, which requires a nonempty vector of the engine's dimension. Selection already implies this: the goal vector has passed that check, a vector of any other size scores 0, and a winner must score at least 0.40.

**Intentional failure-path difference:** If the repeat embed failed, the strategy was still injected, but the prompt, logs and capture reported similarity 0.00. They now report the score that passed the threshold. Failures during selection behave as before.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`):**
- `thoth-planner-goal-embed-reuse-tests`: 234 checks passed. New cases cover no, ineligible and below-threshold strategies; scores just above and below 0.40; ties; the score in all four consumers; and, in strict and non-strict modes, a failed or wrong-size strategy embed, a failed goal embed, a later embed failure, and fallback to the next qualifying strategy.
- Negative control: the same test linked with the pre-change planner passes 219 checks and fails 15: seven embed counts, and the four score consumers in each mode when the repeat embed fails. Of 19 recorded prompt hashes and captures, 17 are identical. The other two are that repeat-failure case.
- Full debug build succeeded. Offline `ctest -L '^pr$'`: **147/147**, counting isolation resets and the separately uncommitted `copied_index` test. The strategy provenance group (`THOTH_STRATEGY_TESTS=1`), which includes promotion, also passed.
- clang-format 21.1.6 was applied to the modified statements only.

**Limits:** Benefit is one embed per plan that uses a strategy. The local workspace has no eligible strategy, so nothing changes there today; the Docker database was not checked. Exact equivalence relies on deterministic mock vectors. Each plan still embeds every eligible strategy. Production latency was not measured. ASan/TSan builds were not run.

## 2026-12-29 — Cognitive-state (C) embedding reuse across steps

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `ca17c5e` (branch `fix/g1e-trajectory-default`); parent `7360c23` (gitlink, tests, CMake registration, this entry, documentation corrections). **Not deployed.** Engine files: `include/executive_controller.h`, `src/executive_controller.cpp`. Parent files: `tests/cognitive_state_embed_reuse_tests.cpp`, its `tests/CMakeLists.txt` block, the updated sequence in `tests/planner_goal_embed_reuse_tests.cpp`, this entry, `improvements.md`, `GRAG.md` and `cognate.md`. No live inference. E3 remains paused; extraction research remains closed.

**Change:** `ExecutiveController` now remembers the text C was embedded from. After a successful step it skips the embed only when that text is unchanged and `acceptsStoredEmbedding` still accepts the vector it holds. When it skips, it still writes C back to the `RAGPipeline` slot, which chat can replace. Plan start and resume always embed G and C as before. The progress fields are still `"none"` and GRAG scoring is unchanged.

**Embed requests (healthy three-step goal, mock inference):**

| Path | Before | After |
|---|---|---|
| Requests containing C | 4 | 1 |
| All embed requests in the goal | 7 | 4 |

**Intentional failure-path difference:** Each repeat embed was also a chance to fail. Previously a transient failure after a step erased an accepted C and raised `EMBEDDING_FAILED`. With unchanged text there is now no later call to fail, so the vector is kept and no event is raised. While C is missing or rejected, every successful step still retries it and reports each failure. If the text changes and the refresh fails, the old vector is dropped as before.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`):**
- `thoth-cognitive-state-embed-reuse-tests`: 48 checks passed. Covers the healthy path; one, two and total failures; wrong dimension; a transient later failure; changed goal text with a successful and a failed refresh; revision with the same goal; resume with a successful and a failed embed; restoring a cleared pipeline slot; and an explicit `goal_directed` retrieval after a completed step.
- Negative control: the same test linked with the pre-change controller passes 33 checks and fails 15, all of which depend on the number of C embeds. The `goal_directed` order, scores, score breakdowns, α and direction magnitude are identical between the two builds, with four distinct non-zero scores.
- `thoth-planner-goal-embed-reuse-tests` passes with the shorter goal sequence. All seven `embed-deadlock-*` tests pass unchanged.
- Full debug build succeeded. Focused suites: **39/39**. Offline `ctest -L '^pr$'`: **147/147**. Both count isolation resets; the PR set also includes the separately uncommitted `copied_index` test.
- clang-format 21.1.6 reports no changes needed on the introduced and modified lines.

**Limits:** Ranking equivalence was checked on one four-document fixture with deterministic mock vectors. Whether production Nomic returns bitwise-identical vectors for repeated text was not measured. Only the default non-strict embedding mode is covered by the new test. Reflection and continuation successors were not measured separately. Production latency was not measured. ASan/TSan builds were not run.

**Finding kept for future research:** the placeholder C is not neutral in opt-in GRAG. See `GRAG.md` §8.3.1.

## 2026-12-29 — Planner raw-goal embedding reuse when saving the plan

**Status:** Included in the 2026-12-29 publication checkpoint. Engine `basic_agent` `d5cac76` (branch `fix/g1e-trajectory-default`); parent `424c679` (gitlink, tests, CMake registration, this entry, findings). **Not deployed.** Engine files: `include/llm_planner.h`, `src/llm_planner.cpp`. Parent files: `tests/planner_goal_embed_reuse_tests.cpp`, its `tests/CMakeLists.txt` block, this entry, and the findings in `improvements.md`. No live inference. E3 remains paused; extraction research remains closed.

**Change:** `LLMPlanner::create_plan` embeds the raw goal for strategy and trajectory selection. It now passes that accepted vector, with its source text, to `save_plan`. `save_plan` reuses it only when the vector is nonempty and the source text exactly equals `cleanGoalForStorage(plan.goal)`, which is the text it would otherwise embed. In every other case it embeds as before. The existing `acceptsStoredEmbedding` check still runs on whichever vector is used. `revise_plan` passes no vector and is unchanged.

**Embed requests (healthy path, mock inference):**

| Path | Before | After |
|---|---|---|
| `create_plan`, raw-goal embeds, all four exits | 2 | 1 |
| `revise_plan`, raw-goal embeds | 1 | 1 (unchanged) |
| Three-step goal through `ExecutiveController` | 8 | 7 |

**Intentional failure-path difference:** The second embed was also an independent chance to fail after the first had succeeded. That chance is gone: once the first vector is accepted, a transient failure at save time can no longer leave the plan row without a vector. The opposite case is preserved. If the first embed fails or is rejected, `save_plan` still makes its own attempt, and if both fail the plan is saved without a vector.

**Verification (2026-12-29, mock inference only; no network, read-only checkout except `build/debug`, private `/tmp`):**
- `thoth-planner-goal-embed-reuse-tests`: 123 checks passed. Covers the accepted, fallback, core-overflow and undeliverable-continuation exits; stored goal, JSON, status and vector; strict and non-strict first failure, wrong dimension and total failure; strategy, trajectory and plan-reuse selection with trailing whitespace and injected reuse text; revision; and the full goal embed sequence, including the trajectory's structured-goal vector.
- Negative control: the same test linked with the pre-change planner passes 112 checks and fails exactly the 11 that describe the new behavior (seven raw-embed counts, two full-goal sequences, two second-call-failure checks). Prompt hashes and captured experience selection are identical between the two builds.
- Full debug build succeeded. Focused suites: **31/31**. Offline `ctest -L '^pr$'`: **145/145**, counting isolation resets and the separately uncommitted `copied_index` test.
- clang-format 21.1.6 reports no changes needed on the introduced and modified lines.

**Limits:** The text-mismatch guard is not exercised by a test, because every current `create_plan` exit saves the same text it embedded and `save_plan` is private. Reflection and continuation successors go through the same `create_plan`, but their embed counts were not measured. Production latency was not measured. ASan/TSan builds were not run.

**Related findings, not changed here:** the repeated cognitive-state embeddings (since resolved, see the entry above) and the saved-plan vector with no production reader are recorded in `improvements.md` § Embedding information architecture.

## 2026-12-29 — Dense retrieval query-embedding reuse

**Status:** Committed and pushed: engine `basic_agent` `4d1ee51` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, reuse tests, CMake registration, this entry). **Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Change:** In dense mode only, when `IndexManager` and `RAGPipeline` use the same `EmbeddingEngine`, `retrieveRelevant` embeds the query once and ranks through a new `IndexManager::retrieveChunks(queryVec, …)` overload. Warm-memory merge and dense ranking reuse that vector when `acceptsStoredEmbedding` accepts it. An empty or rejected initial vector still lets each later stage embed again. Engine identity is checked through a new public `IndexManager::usesEngine()` (pointer comparison); the engine pointer stays private. GRAG, `requirement_directed`, and split-engine calls keep their original embed sequence. Standalone `retrieveChunks(query, …)` still embeds internally.

**Embed calls per `retrieveRelevant` (shared engine, healthy path):**

| Ranking | With memory | Without memory |
|---|---|---|
| Dense | 3 → 1 | 2 → 1 |
| GRAG | 3 (unchanged) | 2 (unchanged) |
| `requirement_directed` | 2 (unchanged) | 1 (unchanged) |

**Failure-opportunity note:** Removing the duplicate calls also removes their independent chances to fail. After a valid initial vector, a transient failure of a later embed can no longer drop warm rows or the dense cosine rerank. This is the one intended outcome difference on a failure path, and it is covered by a test.

**Verification (2026-12-29, mock inference only):**
- `thoth-dense-query-embed-reuse-tests`: 72 checks passed. Dense results match a split-engine reference (which runs the original call sequence) in order, content, and exact scores, on the healthy path and under strict and non-strict initial failure, total failure, and wrong dimension. Warm-row delivery and pure-cosine score, and scope isolation, are asserted unconditionally.
- Negative control: the same test linked with the pre-change `rag.cpp` fails exactly the five checks that describe the new behavior (three embed counts, two second-call-failure checks). All equivalence, GRAG, and `requirement_directed` checks pass there too.
- Full debug build succeeded. Offline `ctest -L '^pr$'`: **143/143** passed, counting isolation resets and the separately uncommitted `copied_index` test. Run with no network, a read-only checkout except `build/debug`, and a private `/tmp`.
- Test artifacts are written under `build/debug/test_isolation/`; the runner refuses to start outside an isolation root.
- clang-format 21.1.6 was applied to introduced and modified lines only, after the PR gate. Code tokens are identical before and after; the full build and the 29-test focused regression set passed again on the final text.

**Limits:** Reuse is per `retrieveRelevant` call, not across prefetch or later steps. Live latency and call counts were not measured. Exact equivalence relies on a deterministic mock; whether production nomic returns bitwise-identical vectors for repeated embeds was not measured. TfIdf fallback ranking in IndexManager remains dimension-tolerant via `min(dim)` cosine. ASan/TSan builds were not run.

## 2026-12-28 — Information-gap assessment instruction refinement

**Status:** Committed and pushed: engine `basic_agent` `8e035b5` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, instruction-separation tests, this entry). Recovery, mid-episode checkpoint, and `THOTH_EXPERIMENTAL_PROMPT_CAPTURE` remain default **OFF**. **Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Change:** `information_gap_assess` now uses `buildInformationGapAssessPrompt`, which shares `buildAssessmentPrompt` with the observation-only checkpoint builder and substitutes clarified rules. `goal_accomplished` describes satisfaction of the supplied objective: `yes` when satisfied, `no` when not yet satisfied, and `unclear` when satisfaction itself cannot be assessed. Capability selection recommends retrieval when required information is missing from retrieved evidence and additional corpus retrieval could reasonably resolve it, and withholds further retrieval when existing evidence establishes that the requested fact cannot be determined. Tools must not be invented. The checkpoint builder still emits the previous observation-only prompt byte-for-byte, including “This checkpoint does not authorize another attempt or change the plan.” JSON schema, fail-closed authorization, protected packing, 4096-character body budget, 512-token assessment ceiling, attempt bounds, call counts, and opt-in capture are unchanged.

**Verification:** `thoth-mid-episode-assessment-tests` (103), `thoth-in-plan-information-gap-recovery-tests` (172), `thoth-experimental-prompt-capture-tests` (58), and `thoth-egar-stage2-slice-c-tests` (126) passed. Mock / scripted inference only. Checkpoint dump for the frozen fixture remained SHA-256 `0699a76fb1e760f4012a83e7ebf72b67b2338399b3c04aa1b0e6f99da53b4c73` (1084 bytes). clang-format 21.1.6 was applied only to newly introduced lines. Host `agent_workspace/memory.db` remained `258bd2a416a60c8495a6e66156a889c54e77062edd0894166b8817f7315f9f1e`.

**Limits:** Live 7B recognition of the clarified instructions was not measured. `unclear` remains legal JSON and still fails closed. Authorization still requires parsed `goal_accomplished=="no"`, nonempty unresolved, and `next_capability=="retrieval"`. The 4096-character packing budget can still truncate long episode bodies. Sealed packing-replication results remain historical.

## 2026-12-28 — Assessment observability and protected context packing

**Status:** Committed and pushed: engine `basic_agent` `8ccfa1a` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, capture/packing tests, this entry). Assessment instructions, recovery authorization, attempt bounds, budgets, call counts, and observation-only mid-episode behavior are unchanged. Recovery, mid-episode checkpoint, and `THOTH_EXPERIMENTAL_PROMPT_CAPTURE` remain default **OFF**. **Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Observability:** Reuses the existing opt-in experimental capture path. `mid_episode_assess` and `information_gap_assess` now write the pre-call prompt line with the existing `EXPERIMENTAL_PROMPT_CAPTURE` schema. After `generateCall` returns, a distinct `EXPERIMENTAL_RESPONSE_CAPTURE` line stores the raw assessment response, hashes, `ok`, `finish_reason`, and optional `error`, joined by `generation_id`. Plan/synthesis/eval capture remains prompt-only. Assessment text is not written to `generation_calls.jsonl`. Existing prompt-line readers remain compatible.

**Packing:** `buildCompactTrajectoryBody` no longer concatenates steps and keeps the tail. Inside the existing 4096-character budget it packs `[Retrieved Context]`, `[Delivered Evidence]` from existing trajectory `included_evidence` records, and `[Prior Intermediate Conclusions]`. Unused allocation is redistributed. Retrieved overflow keeps filenames and hashes before content. Truncation and omission are marked. UTF-8 truncation uses `Utf8::truncatePrefix`. Metadata overflow emits a compact `[overflow budget=N]` marker and stays within budget, including extremely small budgets. No new evidence schema.

**Verification:** After the packing-oracle and overflow-marker repair, `thoth-experimental-prompt-capture-tests`, `thoth-mid-episode-assessment-tests`, `thoth-in-plan-information-gap-recovery-tests`, and `thoth-egar-stage2-slice-c-tests` passed. Existing CV, Stage 2 mechanical-audit, IR synthesis, and Slice C capture readers still accept mixed prompt/response JSONL. Mock / scripted inference only. clang-format 21.1.6 was applied only to newly introduced lines; token streams were unchanged.

**Limits:** Capture remains opt-in, so default production runs still have no assessment prompt/response log. Packing changes what an enabled assessor sees; live recognition was not remeasured. The 4096-character body budget and 512-token assessment ceiling are unchanged. Instruction text, including “This checkpoint does not authorize another attempt or change the plan,” is unchanged.

## 2026-12-27 — Default-OFF bounded in-plan information-gap recovery

**Status:** Committed and pushed: engine `basic_agent` `d2b9230` (branch `fix/g1e-trajectory-default`); parent commit on `main` (gitlink, recovery tests, CMake registration, this entry). Production default remains **OFF**. **Not deployed.** No live inference, no production enablement. E3 remains paused; extraction research remains closed.

**Behavior:** After a successful LLM commit, when `THOTH_IN_PLAN_INFORMATION_GAP_RECOVERY` / `enable_in_plan_information_gap_recovery` is ON and the controller is quiescent, one mid-episode-schema assessment may authorize a single append-only recovery on the same `plan_id`. Authorization requires an explicitly recognized unresolved state: parsed assessment, `goal_accomplished=="no"`, nonempty bounded `unresolved`, and `next_capability=="retrieval"`. `unclear`, `yes`, empty unresolved, other capabilities, and malformed assessments fail closed. The recovery query is the bounded unresolved text (400 chars), not synthesis text and not `query_from_depends_on`.

**Mutation:** Completed steps stay `SUCCESS` with stored results. One recovery RETRIEVAL is appended, pending LLM consumers are rewired onto it, and a recovery LLM is appended only when no pending LLM remains. Persist of plan + working trajectory is atomic; persist failure rolls back and dispatches no recovery work. Recovery count is bounded to 1 per plan attempt and resets on Slice C / mechanical-reflection successors. In-plan recovery does not set `reflection_pending` or consume reflection budget.

**Evidence packing:** Existing `synthesis_max_context_chars` is unchanged. Recovery consumers pack newly acquired recovery chunks first, then earlier retained chunks if budget remains. Tests distinguish retained step-result chunks from delivered `included_evidence` / prompt text.

**When OFF:** Existing two-step and multi-LLM behavior, observational mid-episode checkpoint (including last-LLM skip), Slice C, mechanical scoring, and failure-triggered `revise_plan` are unchanged.

**Verification:** `thoth-in-plan-information-gap-recovery-tests` plus mid-episode, Slice C, reflection recovery, episode recovery, synthesis-prompt, synthesis-computation, predecessor-lineage, and `thoth-core-tests` all passed. Mock / scripted inference only.

**Final verification addendum (2026-12-27):** Three narrow repairs. (1) No-new-content-hash termination: when the recovery retrieval completes, the envelope records `recovery_added_new_content` by comparing recovery chunk SHA-256 hashes with earlier retrieval hashes. A recorded `false` blocks further consideration and recovery for that plan. (2) Attempt-reservation persistence: if persisting a reserved assessment attempt fails, the attempt count rolls back, `information_gap_persist_blocked_` is set, and no assessment call is issued. (3) Successor tests now assert handoff count `0` (second `PLAN_CREATED` plan metadata), bounded successor recovery (count `1`, terminal `COMPLETED`) for Slice C and mechanical-reflection successors. New controller tests cover context pressure (truncated retrieved context while both newly acquired and earlier content hashes are delivered recovery-first, and the duplicate retained on the original retrieval is not delivered), no-new-hash termination, and durable attempt bounds across resume, retry, and persistence failure. Affected suites passed: recovery (158 checks) + isolation reset, Slice C, mid-episode, reflection recovery, episode recovery, `thoth-core-tests`.

## 2026-12-26 — EGAR Stage 3.1/3.2 extraction research series closed

**Status:** Research series **CLOSED**. Further extraction development is **deferred, not abandoned**. No production change, no Stage 3.2 enablement, no Gate 1, no commit.

**Canonical record:** [`EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md`](EGAR_S31_S32_EXTRACTION_RESEARCH_CLOSEOUT.md)

**Mechanical vs semantic:** Stage 1 capture, Stage 3.1 skeleton machinery, and default-off Stage 3.2 methodology machinery remain mechanically implemented. Semantic extraction effectiveness is not established. Complete JSON, retained skeletons, and resolvable refs are not fidelity.

**Experiments preserved:**

- Gate 0 512: `~/egar_research_sealed/iegr_b22_s31_gate0_20261225` — length fail, empty sanitizer
- Gate 0 1024: `~/egar_research_sealed/iegr_b22_s31_gate0_1024_20261225` — complete skeleton, 0/15 preservation
- Stage 3.2 first extract: `build/research/iegr_b22_s32_method_extract_20261225` — one method, leakage, M1/M2 absent
- Instruction revision: `build/research/iegr_b22_s32_prompt_revision_20261226` — stopped before generation; evidence truncated
- Prompt assembly: `build/research/iegr_b22_s32_prompt_assembly_20261226` — complete prompt, length fail
- Whole-episode identification: `build/research/iegr_b22_s31_identification_20261226` — length fail
- Step-local `analyze-findings` identification: `build/research/iegr_b22_s31_steplocal_analyze_20261226` — complete local delivery, length fail

**Preserved:** trajectory capture, historical skeletons, Stage 3.2 default-off, shared `Config::max_tokens=512`, prose synthesis contract, and all research records.

**Independent remaining EGAR objectives:** E3 SCR harness, B1 freeze, C6.4 longitudinal observation, existing Stage 1/2 machinery, and existing StrategyEngine promotion/reuse. Recommended return point: E3. This closeout starts none of them.

## 2026-12-25 — EGAR Stage 3.2: provisional methodology abstraction (default off)

**Status:** Committed locally: engine `basic_agent` `f835d6c` (branch `fix/g1e-trajectory-default`, parent `9848756`). Parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed. Not production-enabled.** No live extract, promotion, injection, Gate 1, or official evaluation window.

**Change:** After Stage 3.1 skeleton capture, an opt-in extractor writes additive `capture.methodologies` (`schema_version` 1) from the original trajectory and included evidence. It does not read or rewrite reasoning skeletons. Extraction stays default off (`Config::enable_methodology_extraction`; env `THOTH_METHODOLOGY_EXTRACTION=1`). Persistence reuses `saveTrajectoryEvaluationJson`. Sanitizer is mechanical only and reuses `ExperienceSkeleton::evidenceRefResolves`. `verified` is forced false. History keys are `methodology_extract:<traj>:0` and `methodology_extract_failed:<traj>:0`.

**Owner adjustments vs the original Stage 3.2 plan:**
- Methodology `generateCall` uses an isolated ceiling of **1,024** tokens. Shared `Config::max_tokens` remains **512**. Other call budgets are unchanged. Process-wide `THOTH_GENERATION_MAX_TOKENS` still overrides every generation path, including this one.
- Prompt body fill reserves the first performed-reasoning piece and the first evidence piece whenever both fit. Evidence-first filling is not used, so a long evidence body cannot systematically drop the reasoning being extracted. Pieces remain atomic; truncation sets `eval_context_truncated`.

**Unchanged:** Stage 2 observe-only evaluation, historical skeleton capture and prompt, StrategyEngine step-pattern promotion, planner reuse, synthesis injection (still default off).

**Regression:** `thoth-egar-stage32-methodology-tests` covers sanitize, empty apply, refs, verified false, idempotency, extract_failed, prompt exclusion of skeleton JSON, dual-preserving budget truncation, 1,024 vs 512 isolation, persistence/interrupt recovery, flag-off no methodology call, and flag-on persist without altering skeleton or Stage 2. Existing Stage 1/2/3, robustness (default-off mock sequence), strategy provenance, and trajectory injection format suites remained green.

**Limits:** Runtime sanitizer does not score preservation or leakage. A complete JSON object is not acceptance. Methodology quality is unproven. No reuse path exists. Flag remains off.

## 2026-12-25 — Owner decision: retain the 512-token planner generation budget

**Status:** Decision recorded. No code, configuration, budget, protocol or sealed record was changed.

**Decision:** Keep `Config::max_tokens = 512` (compiled default; planner initial plan, plan retry, revision and revision retry resolve `-1` to it) for the current IR-02 transfer-pilot work and production.

**Basis (read-only investigation, 2026-12-24; not sealed):**
- Across the 12 Dec 24 acquisition attempts there were 16 planner calls. With Qwen3 thinking disabled (`--reasoning off`), all 6 calls finished with `stop`, using 113–240 of 512 completion tokens (plans of 2–5 steps). Qwen2.5-7B calls used 143–225 tokens, all `stop`; its attempt-3 fallback was malformed JSON at 214 tokens, not truncation.
- The only length stops (5 of 6 calls) were Qwen3 thinking-mode runs that spent the budget on reasoning; `--reasoning off` removes that cause.
- MTCP v1.1 (`MTCP_V1_1_RESULT.md`, 2026-09-29) found no material improvement at 1024 over 512 on Qwen2.5-7B.
- Seals: `~/egar_research_sealed/iegr_ir02_xfer_pilot_v1_acquisition_20261224`, `…_acq_qwen3_30b_diag_20261224`, `…_acq_qwen3_30b_nothink_20261224`, `…_acq_qwen3_30b_nothink_topk10_20261224`.

**Limits:** Plan revision (reflections 0), plan reuse and strategy injection (empty memory) were not exercised; MTCP located budget pressure in revision paths. Revisit if thinking mode returns, revision is enabled, or experience injection lengthens planner output. `max_tokens` is shared with `mid_episode_assess`, `experience_eval`, `experience_skeleton` and the `self_correct` tool; `THOTH_GENERATION_MAX_TOKENS` overrides every generation path and cannot isolate the planner. MTCP v2.1 (768) remains sealed and unrun.

## 2026-12-24 — Goal activity across controller IDLE gaps (TC-04 routing defect, memory guard)

**Status:** Committed locally: engine `basic_agent` `9848756` (branch `fix/g1e-trajectory-default`, parent `3ea795a`); parent commit on `main` (gitlink, tests, this documentation). **Not pushed. Not deployed** — the running Docker Engine image predates this change.

**Defect:** `ExecutiveController` reports `IDLE` after planning, between steps, after revision and during finalization while the plan loop is still running. `CommandProcessor` treated `state != IDLE` as "goal active". A chat turn in the between-step window of a running goal was therefore routed `CONVERSATIONAL` instead of `PLAN_AWARE`, and the chat goal heuristic could start a second goal during that window. This was exposed when `test-suite-dev` TC-04 failed intermittently under ASan. The `query_start` timing placed the turn inside the gap; that the predicate was sampled in the gap is inferred, not instrumented. The plugin's manual memory guard used the same check. It did not block `/prune` consolidation or rehydrate in those gaps, and it kept blocking them after `COMPLETED` / `FAILED` / `ABORTED`.

**Repair (engine `9848756`, 5 files, +82/−5):**
- **Conversational goal context:** `has_active_goal()` drives routing `goal_active`, chat goal detection and the plan-aware branch. It is true while the loop runs, while synchronous goal work is in progress, or in any non-`IDLE` state **including** terminal states, so TC-07 context retention is preserved. Explicit `/goal`, `Goal:` and banner **Run** starts are unchanged.
- **Active goal processing:** `is_goal_processing()` is installed by `BasicAgentPlugin` as the `Memory` goal-active checker. It is true while the loop runs, while synchronous goal work is in progress, or in a working state. It is false in `IDLE` and terminal states once processing has stopped.
- **Pending recovery:** `reflection_pending` is a durable continuation-owed latch, not an activity signal. It can stay set after processing stops and feeds neither predicate.
- **Controller-local RAII activity tracking:** a private `GoalActivityScope` (`goal_activity_depth_`, guarded by `mutex_`) covers `execute_goal`, `resume_from_plan`, `continue_pending_reflection`, `ensure_stage2_evaluation_durable` and `run_post_disposition_experience_enrichment`. It nests, is released on early return and exception, and stays open across the handoff until `running_` is set. The process-wide CM-1 foreground count is not used. Scheduling, persistence formats, recovery semantics, `running_` and `reflection_pending` are unchanged.
- **Testing accessor:** `BasicAgentPlugin::setExecutionModeForTests()` forwards to the existing public `ExecutiveController::set_execution_mode()` seam. Production code never calls it.
- Details: `memory_architecture.md` § Goal activity predicates.

**Permanent regression coverage (parent):**
- `tests/run_test_suite.cpp`: TC-04 requires exactly one new `routing_decision` for its own chat turn and asserts `PLAN_AWARE` with `goal_active=true` on that entry.
- New `thoth-goal-activity-predicate-tests` (PR gate, `pr;unit`). Its six cases:
  - a running goal held in the between-step `IDLE` window (both predicates, `PLAN_AWARE` routing, no chat-started goal, memory guard blocked);
  - synchronous resume and reflection-continuation activity;
  - activity release on a planner exception;
  - stopped and aborted goals with `reflection_pending` set (not processing);
  - the plugin's own installed checker, driven through `/prune status`, `/prune batch` and `/prune restore --rehydrate`. These must be available before the goal, blocked in the between-step window, and available again after processing ends.

**Verification (isolated trees of parent `5489ddc` + engine `3ea795a` with the verified diff, staged engine diff SHA-256 `d5bae3c4…50d9`; private network namespace, read-only host checkout):**
- **Focused runs:** 6/6 cases in three consecutive Debug and three consecutive ASan runs.
- **Negative controls** (each fails for its intended reason while the other cases pass):
  - Controller predicates reverted to `state != IDLE`: 4 of 5 controller cases fail; the stopped-pending case passes as expected.
  - Plugin wired to `has_active_goal()`: still blocked after completion.
  - Plugin wired to the pre-repair `state != IDLE`: not blocked in the gap.
  - No checker installed: not blocked in the gap.
  - Each wiring control was built in its own source tree with fresh build directories and loaded its own freshly built engine library.
- **TC-04 / TC-07:** `test-suite-dev` passed TC-04 and TC-07 under Debug and ASan.
- **PR gates:** Debug **129/129**. ASan **128/129**; the only failure is the existing `thoth-grag-core-validation-tests` 60 s timeout, the same identity as the baseline.
- **Sanitizers:** **zero sanitizer findings**. No deadlocks, leftover processes or unexpected timeouts.
- **Related suites:** recovery, budget, cognitive-metrics and deadlock suites passed in the verification run before the testing accessor was added.

**Open investigations (not resolved by this change; `improvements.md` § Controller / memory correctness):**
1. **Memory / controller lock-order inversion.** Pre-existing and confirmed by code reading; a deadlock has **not** been reproduced. `Memory` holds its mutex while calling the checker, which takes the controller `mutex_`. The controller calls `Memory` methods while holding `mutex_`. This change adds no new lock-order dependency.
2. **Abort during successor planning.** A hypothesis from code reading only, **not reproduced**. A concurrent `abort()` during unlocked successor planning in `continue_pending_reflection()` may be overwritten by the continuation handoff.

**Not changed:** the existing ASan `thoth-grag-core-validation-tests` timeout; retrieval behaviour; sealed research protocols and results; unrelated fixed-evidence `copied_index` harness, continuation-validation and research working-tree changes.

## 2026-12-22 — Vendored cpp-httplib security upgrade

**Status:** Published. Engine `d244374`; parent `e96d180`. Docker deployment of a rebuilt Engine image remains unverified in the M0 register. This entry records a previously unlogged historical repair. It does not change the 2026-07 Plan F notes that originally vendored v0.15.3.

**Change:** Vendored `external/basic_agent/third_party/httplib.h` was upgraded from cpp-httplib 0.15.3 to v0.72.0. Parent commit `e96d180` bumped the engine gitlink. HTTP regression coverage was added in parent `a27e313` before the upgrade.

**Out of scope:** Engine authentication, Compose publish bindings, and live exposure testing.

## 2026-12-18 — PR-gate isolation, TC-03 dense contract, fail-closed robustness mocks, and UTF-8 evidence preservation

**Status:** All six repair commits accepted locally (**not pushed**). Dense retrieval default is **deployed** to the Docker Engine image and production embedding capacity is **verified at 2048 tokens** (`1c0c1ee`, `-c 2048 -b 2048 -ub 2048`). Live Stage 0 / Stage E verification results are accepted as **sanitized-evidence baselines**. **UTF-8 engine deployment is still pending** (Docker Engine rebuild + corpus reindexing required for existing indexed documents to recover multibyte text).

**Commits:**
1. **Test workspace isolation and reset safety** — parent `8e30ec5`: `thoth_isolate_test()` isolates 7 PR-gate runners (`test-suite-dev`, `thoth-iegr-research-index-tests`, `thoth-cm1-tests`, `reflection-ab-benchmark`, `robustness-suite`, `trajectory-ablation-benchmark`, `episodic-learning-benchmark`) under `<build>/test_isolation/<test>` via `FIXTURES_SETUP` resets; `tests/test_isolation_reset.cmake` fails closed (anchored to `<build>/CMakeCache.txt`, canonical realpath validation, rejects symlinks, traversal, and non-direct children); 13 focused `tests/unit_tests.cpp` branches call `installCoreTestIsolation()`.
2. **TC-03 retrieval contract and documentation** — parent `8117043`: `tests/run_test_suite.cpp` resolves the executed plan's RETRIEVAL step (`plan_id` + `step_id`), trims `retrieval_mode`, asserts `dense_query` default (`alpha=0`, `direction_magnitude=0`, directional/trajectory inactive, `effective_weights.query=1.0`, others `0.0`), preserves explicit `goal_directed` and `requirement_directed` semantics, and fails on unknown modes. `docs/TEST_SUITE.md` and `docs/TEST_SUITE_GUI_CHECKLIST.md` updated (historical 2026-06-29 pass table preserved).
3. **Robustness-suite fail-closed inference and scripted mocks** — engine `7706b21` (`fix/g1e-trajectory-default`), parent `17fb07e`: every C5 harness `LLMInterface` installs `FailClosedInferenceClient` via `setInferenceClientForTests`; expected `experience_eval` and `experience_skeleton` calls are scripted via `RobustnessMockResponses` with deliberately unparseable text so no assessment continuation alters terminal state or planner calls; per-case `inference_audit` fails on unscripted requests (`UNSCRIPTED_INFERENCE`), call-type mismatch (`SCRIPTED_INFERENCE_MISMATCH`), or unconsumed responses. Existing timeouts and behavioral contracts unchanged.
4. **UTF-8 evidence preservation and regression tests** — engine `75cc951`, parent `d5d48d2`: `include/utf8_text.h` adds code-point-safe `floorBoundary`, `truncatePrefix`, and `replaceMalformedBytesPreservingLength`. `chunker.cpp`, `embedding_engine.cpp`, `prompt_factory.cpp`, and `index_manager.cpp` preserve valid multibyte UTF-8 while replacing only malformed bytes with spaces (preserving length and keeping `nlohmann::json::dump()` safe). `tests/unit_tests.cpp` adds `testUtf8EvidenceHelpers`, `testUtf8ChunkBySizeBoundaries`, and `testUtf8IndexedEvidenceReachesSynthesis` (default core suite and `THOTH_UTF8_EVIDENCE_ONLY=1`). **Reindexing implication:** corpora indexed before UTF-8 deployment were sanitized by the prior ASCII-only sanitizer and require reindexing after deployment to recover multibyte text.

**Verification:**
- **Robustness positive & negative control (offline, read-only host mounts, private network namespace, `strace -e trace=connect`):** 3/3 runs 10/10 PASS (~6.2 s each, 0 `connect()` syscalls, clean `inference_audit`). Controlled negative test omitting C5-06's second response pair failed C5-06 specifically with `UNSCRIPTED_INFERENCE` recording `chat:experience_eval,chat:experience_skeleton` (0 `connect()` syscalls, behavioral assertions intact); restored source verified by SHA-256 and passed 10/10.
- **Full PR gate (offline, read-only host mounts, private network namespace, normal user permissions):** complete debug rebuild + `ctest --test-dir build/debug -L '^pr$' --output-on-failure` → **127/127 PASS** (183.91 s test time / 183.95 s wall). All 7 isolation resets passed; UTF-8, CM1, TC-03, and robustness passed; C5-06 completed within its original contract (`FAILED`/`LOW_SCORE`, 1 reflection, 2 planner calls, 721 ms). Host `agent_workspace/`, `logs/`, `docs/`, and Git remained unchanged. *Note:* the 127-test gate included the separately uncommitted `copied_index` fixed-evidence test.

**Deferred / remaining:** (1) UTF-8 Docker Engine deployment and corpus reindexing. (2) TC-05 fallback issue (`chatRetrievalDiagnosticsPresent` GRAG-only filter). (3) Scope-filter oversampling limitation in `IndexManager::retrieveChunks`. (4) Other text truncation sites and ASCII-only minimum-content filter. (5) Unverified timing hypothesis that `thoth-core-tests` and `thoth-egar-stage2-slice-c-tests` may attempt unmocked calls (not connection-traced). (6) Robustness harness `/tmp/thoth_robustness*.db-{wal,shm}` side-file cleanup. (7) Dense plan-step observability gap (`goal_present=true` with `goal_source="none"` does not prove goal embedding reached ranking). (8) Trajectory benchmark `basic_agent_git_sha` reporting `"unknown"` under isolated project root.

## 2026-12-18 — Dense query-only retrieval default (GRAG explicit opt-in)

**Status:** Committed locally after verification: engine `basic_agent` `3dfb6eb` (branch `fix/g1e-trajectory-default`), parent `19500d8` (`main`, tests + gitlink). **Not pushed. Not deployed** — the running Docker Engine image predates this change. GRAG research remains **paused**. Sealed Panel F results (P1 and P2 **FAIL (harm)**) and the 2026-03-14 archive are preserved unchanged.

**Change:** Retrieval without an explicit mode now ranks by dense query cosine only (`dense_query`): no G/C/T, keyword, graph, trajectory, or conversational boosts. `goal_directed` (GRAG) and `requirement_directed` remain explicit opt-ins with unchanged behavior. Precedence: explicit step payload `retrieval_mode` → pipeline `RetrievalConfig.mode=GRAG` (research/benchmark callers only) → `dense_query`; `AUTO` no longer implies GRAG under a goal or plan. Dense recall is `max(12·top_k, 120)`; filename-coverage injections are re-scored by genuine cosine. Warm memory keeps its eligibility rules but dense mode requests the full 100-row `kWarmMemorySearchWindow` and ranks by pure cosine, so importance-scaled preselection cannot exclude a higher-cosine row. Tracked and embedded planner templates advertise the new default. Host `agent_workspace/prompt_templates/` synchronized (backups `agent_workspace/template_backups/prompt_templates_20261218T074500/`). Rank-stage scoring is A0-equivalent; complete retrieval is **not** A0-equivalent (pool, scope, warm rows, filename injection, embed capacity). Details: `docs/GRAG.md` §8.10.

**Verification:** `THOTH_PLAN_SCHEMA_TESTS=1 thoth-core-tests` PASS; full `thoth-core-tests` PASS; `thoth-iegr-research-index-tests` OK; fixed-evidence scope CTest 10/10 PASS under the dense default (`copied_index` belongs to a separate uncommitted harness change). New regressions: `testDenseQueryBaseline`, `testDenseWarmMemoryCosineIsolation`, `testDenseWarmPreselectionNoExclusion`, `testDenseFilenameInjectCosineIsolation`, `testDenseEmptyPoolDiagnostics`. Full `ctest -L '^pr$'`, live inference, and Docker were not run.

**Outstanding:** (1) Docker Engine rebuild and persistent `/workspace/prompt_templates` synchronization. (2) Production embed capacity (`-c 512`, `n_ubatch=512`) — oversized chunks lose dense vectors, which dense ranking cannot compensate for. (3) Live integration and evidence-delivery verification. (4) Deferred scope-filter oversampling limitation in `IndexManager::retrieveChunks`.

**Not changed:** `GragScorer` weights and formula, `requirement_directed` semantics, retrieval scope and fixed-evidence authorization, sealed research, unrelated fixed-evidence harness / continuation-validation / research changes.

## 2026-12-15 — GRAG historical-benchmark integrity documentation

**Status:** Documentation only. **No commits / push / deployment.** No benchmark execution, inference, production code, or tuning. Dirty work and seals preserved.

**Change:** Qualified interpretation of the archived 2026-03-14 hardened GRAG suite across claim surfaces (`docs/GRAG.md` §5.0/§8.7/§8.9, `docs/benchmark_results.md`, `docs/MYPAPER.md`, `AGENTS.md`, `docker/seed_rag/{AGENTS,GRAG}.md`). Phase E claims audit dispositions preserved with dated Qualification note (+ JSON `qualification_notes`). Historical measurement tables unchanged. Conditional rest-bucket arithmetic confined to technical audit notes.

**Verification:** Consistency checks that archived 0.516/0.557/+0.041 and +0.202 strings remain; external-facing paths omit −0.028/−0.041; α=0 dense-only caveat present in `GRAG.md` §2.4/§8.9.

## 2026-12-15 — GRAG documentation consolidation (P1)

**Status:** Documentation only. **No commits / push / deployment / service restarts.** No production code, inference, or tuning. Seals preserved. P0 host `retrieval_config.json` alignment (trajectory −0.05) accepted earlier; not re-done here.

**Change:** Consolidated intent vs implemented GRAG behavior into `docs/GRAG.md` §8 (dense recall vs hybrid rescoring; α saturation; deferred C; production vs research TF-IDF; G1e defaults vs persisted overrides; workspace precedence including `THOTH_WORKSPACE_PATH`). Corrected `docker/README.md` host-equivalence assumption. Updated `docs/plan_reuse_tuning.md`, `docs/architectural_facts.md` §7 pointer, and `AGENTS.md` retrieval-config notes. Documented current agent-shell override source: persisted `export THOTH_WORKSPACE_PATH` from IEGR C0 panel `runs/IR-02-r2` (not login profile; sealed path untouched).

**Verification:** Read-only path/env investigation; no Engine restart.

## 2026-12-15 — IEGR research-harness safeguards (protocol top_k, hybrid index gate, zero-overlap diagnosis)

**Status:** Implemented locally for review. **No commits / push / deployment.** No production GRAG, planner, weights, alpha, or C changes. No live LLM inference. Seals preserved.

**Change:** (1) `RunOptions::protocol_top_k` clamps RETRIEVAL payload `top_k` with `requested_top_k` / `effective_top_k` / `protocol_top_k_pin` on executed_steps and result data (requested 10 → effective 5; no pin unchanged). (2) `indexStandardIegrCorpus` is the standard hybrid path; `DenseOnlyAblation` requires nonempty `dense_only_ablation_reason` (`indexDenseOnlyAblationCorpus`). (3) `KeywordChannelStatus::ActiveZeroLexicalOverlap` distinct from `UnintentionallyInactive`; regressions for both. Research/test infrastructure only.

**Verification:** `thoth-iegr-research-index-tests` OK; `thoth-iegr-acquisition-harness-tests` all passed (incl. pinned/no-pin top_k). Adjacent fixed-plan + fixed-evidence-scope CTest (18) passed.

## 2026-12-15 — IEGR research-harness TF-IDF vocabulary init (tests only)

**Status:** Implemented locally for review. **No commits / push / deployment.** No production GRAG, planner, weights, alpha, or C changes. No live LLM inference.

**Change:** Added `tests/iegr_research_index.h` — default `KeywordMode::ProductionEquivalent` trains `IndexManager::getTfIdfEngine()` vocabulary and stored `keyword_score` magnitude (production file-ingest keyword side effects) while preserving one-file-one-chunk research boundaries; explicit `DenseOnlyAblation` retained. Diagnosis helper flags unintentionally inactive keyword scoring. Wired `iegr_acquisition_harness_tests` QFD corpus path through the helper. New `thoth-iegr-research-index-tests` (vocab, keyword semantics, dense sim preservation, top_k, inactive detection). Qualified prior IEGR seals as indexing-conditioned via `iegr_index_tfidf_ab_v0_20261215/docs/INDEXING_CONDITIONED_QUALIFICATION.md` (prior FINDINGS preserved).

**Verification:** `thoth-iegr-research-index-tests` OK; `thoth-iegr-acquisition-harness-tests` all passed.

## 2026-12-07 — `testExperienceProvenance` observability repair (structured planner provenance)

**Status:** **ACCEPTED** and selectively committed (parent pin after this commit). **Not pushed / not deployed.** No engine changes. No inference. Stage 4b.2 not started. Sealed Stage 2 A/B / generalization / EIR / Supp-1 / pilot archives preserved.

**Change:** Test-only. In `tests/unit_tests.cpp` `testExperienceProvenance`, replace brittle `app_log.jsonl` filesystem scrapes with assertions against durable `Plan.experience_capture.observed_planner_context` (`selected` / `delivered`). Preserve original intent: eligible model trajectory selected+delivered; eligible model strategy selected+delivered; ineligible experiences excluded. Missing provenance, empty IDs, or zero delivered byte counts **fail** (no vacuous pass). Experience selection, injection, production logging, and eligibility policies unchanged.

**Verification (clean environment required):** Focused `THOTH_PLAN_SCHEMA_TESTS=1` → `testExperienceProvenance: **44/44** checks, 0 failures. Full `build-debug` with `--parallel 10` BUILD_EXIT=0. Clean-env `ctest -L '^pr$'` (unset focused-test `THOTH_*` exports such as `THOTH_MOCK_LLM` / `THOTH_TEST_SUITE_DEV` / `THOTH_PLAN_SCHEMA_TESTS` before the PR gate): **115/116**. `thoth-core-tests` **Passed** under CTest isolation. A polluted-env first PR run falsely failed chat-routing and fixed-plan-spine; clean re-run recovered both — document clean-env as a verification requirement for this gate.

**Outstanding (not repaired in this change):**
1. `robustness-suite` — C5-06 intermittent `HARNESS_TIMEOUT` / reflection-budget harness outcome (sole remaining PR failure on the clean 115/116 run).

**Not changed:** Engine / selection / injection / logging / eligibility policies, Stage 4b.2, production defaults, sealed experiment trees, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` / continuation_validation paths.

## 2026-12-07 — Stage 2 generalization A/B closed + computational reasoning phase close

**Status:** **CLOSED / PRESERVED** after independent review confirmation. **No commits / push / deployment** in this closeout. No implementation. No new inference. Stage 4b.2 not started.

**Seal:** `/home/steve/egar_research_sealed/evaluate_stage2_intent_scaffold_generalization_v1_20261207`  
**Prior Stage 2 A/B seal preserved:** `/home/steve/egar_research_sealed/evaluate_stage2_intent_scaffold_ab_v1_20261207`

**Frozen panel scores:** S6 F **4/6**, S **5/6**; tokens −17.6%; wall −7.9%. S2G-05 computational restraint (R5) scored separately from insufficient-info recognition (S6); both PASS on both arms.

**Descriptive both-panel rollup (review-confirmed):** S6 **8/12** vs **10/12**; **29.1%** fewer tokens; **14.8%** lower elapsed.

**Documented limitations (scores unchanged):** S2G-01/F `round` accepted in plan payload then **ignored** by operand resolution; S2G-02 not an equality-boundary fixture; Boolean `kind:literal` failures persist; scaffold cost gains not universal. Evaluate/scaffold flags remain **default OFF**.

**Separate investigation (no repair):** `testExperienceProvenance` baseline — root cause is **test/log observability** under CTest isolation (sticky `StructuredLogger` path + scrape candidates missing `…/workspace/app_log.jsonl`), not demonstrated experience selection/delivery failure. Smallest warranted repair: assert `Plan.experience_capture` selected IDs instead of brittle `app_log` scrape (see seal `PROVENANCE_BASELINE_INVESTIGATION.md`).

## 2026-12-07 — Stage 2 intent scaffold prompt correction (arithmetic / comparison / Boolean)

**Status:** **CLOSED / ACCEPTED** after owner verification acceptance (parent `6f95f3e`, engine `b5df5ff`). Locally committed. **Not pushed / not deployed.** No live inference in the correction itself. Stage 4b.2 not started. Sealed Stage 2 A/B and prior EIR / Supp-1 / pilot archives preserved (scores unchanged). Follow-on prepare: `docs/evaluate_stage2_intent_scaffold_generalization_v1/` (protocol review; inference not authorized).

**Change:** Prompt-only edit to existing Stage 2 intent generation templates and matching intent-mode Schema-retry hints. Advertise Goal-literal **arithmetic, comparison, and Boolean** evaluate ops; require bare JSON number/boolean args (explicitly forbid `{"kind":"literal",...}` wrappers); add a compact generic Boolean schema example (`and` with `[true,false]`). Generation and retry copy stay consistent. Strict validation, IEEE-754 arithmetic semantics, authorization, provenance, and default-off flags unchanged. No new operators, aliases, subsystems, or fixture-specific coaching.

**Verification:** Focused suites PASS (`thoth-evaluate-intent-scaffold-tests`, planner, operand-binding). Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **114/116** — accepted against the documented baseline (denominator unchanged vs prior Stage 2 pin).

**Outstanding baseline failures (separate investigation; not repaired in this change):**
1. `thoth-core-tests` — `testExperienceProvenance` (2 checks: lower eligible trajectory injection; model-only strategy injection), under the CTest isolated wrapper.
2. `robustness-suite` — C5-06 intermittent `HARNESS_TIMEOUT` / reflection-budget harness outcome (9/10 in this PR run).

**Not changed:** EvaluateTool op set, operand validators, Stage 4b.2 / `llm_extract`, production defaults, sealed experiment trees, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` / continuation_validation paths.

## 2026-12-07 — Stage 2 computational intent scaffold (Path A, default-off)

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4b.2 not started. Sealed EIR / Supp-1 / pilot archives preserved.

**Change:** Operator-selected `allow_evaluate_intent_scaffold` / `THOTH_ALLOW_EVALUATE_INTENT_SCAFFOLD` (default OFF; requires evaluate-in-plans). When ON, `create_plan` asks only for a Bid envelope (`abstain` / `operations`); `EvaluateIntentScaffold` builds fixed `retrieve-context` → optional `evaluate-intent` → `synthesize` and reuses `validateAndRepair` / WorkflowEngine auth / synthesis delivery. Ops copied verbatim (no silent repair). Durable `Plan.intent_scaffold` provenance (`compute` | `abstain` | `invalid_fallback`; `structure_source=framework`; `operations_source=model|none`) survives plan_json persistence/recovery, trajectory `plan_initial`, and final trajectory `capture` stamp. Full-plan revision stays EvaluateOnly (not envelope mode), keeps evaluate/binding gates, and retains superseded intent audit when revising a scaffolded plan. Intent OFF preserves full-plan EvaluateOnly and unrestricted RETRIEVAL–LLM investigative planning.

**Pre-commit confirmation:** Persistence/recovery/trajectory capture of `intent_scaffold` PASS; revision auth+binding restrictions PASS; intent-OFF full-plan behavior PASS.

**Verification:** Focused suites PASS (`thoth-evaluate-intent-scaffold-tests`, operand-binding, planner, tool). Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **114/116**. Failures match the documented baseline: (1) `thoth-core-tests` `testExperienceProvenance`; (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT`. Denominator +1 vs Stage 1 for the new intent-scaffold target.

**Not changed:** Stage 4b.2 / `llm_extract`, live inference, production defaults (all evaluate flags remain OFF), sealed archives, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` paths.

## 2026-12-07 — Stage 1 named intra-batch `batch_op` (default-off)

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 2 intent scaffolding completed separately on 2026-12-07. Stage 4b.2 not started. Sealed EIR / Supp-1 archives preserved.

**Change:** Binding-ON evaluate plans may use named intra-batch refs `{kind:batch_op,op_id,field:result}` to earlier ops in the same `operations[]`. Plan-time validation rejects forward/self/unknown/dup targets. Runtime pass-through leaves `batch_op` args for `EvaluateTool`, which resolves them in the same left-to-right IEEE-754 loop (single arithmetic authority). WorkflowEngine sets `allow_intra_batch_refs=true` only when `allow_evaluate_operand_binding` is ON; direct `EvaluateTool` / `ToolRegistry::executeTool` calls without that flag are rejected (default-off policy cannot be bypassed via registry). Atomic batch failure returns empty `data` (no partial `ops`) and does not stamp `goal_plan_authorization`. Cross-step `framework_op` and bind-OFF literal-only paths are unchanged. Production defaults remain OFF.

**Verification:** Focused suites PASS (`thoth-evaluate-operand-binding-tests` incl. registry bypass deny, mid-batch atomicity, literal/`framework_op` non-regression; `thoth-evaluate-tool-tests`; `thoth-evaluate-planner-tests`). Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **113/115**. Failures match the documented Stage 4b.1 baseline: (1) `thoth-core-tests` `testExperienceProvenance`; (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT`.

**Not changed:** Stage 2 scaffolding, Stage 4b.2 / `llm_extract`, live inference, sealed EIR/Supp-1/pilot archives, production defaults, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` paths.

## 2026-12-07 — Offline intent-repr Supp-1 CLOSED

**Status:** Executed, independently reviewed, preserved. Frozen scores unchanged.

**Seal:** `/home/steve/egar_research_sealed/evaluate_intent_repr_offline_supp1_20261207`
**Review:** Bid usable **2/3**, Bpos **0/3**, Cp **1/3** — named ordered refs preferred.
**Follow-on (plan only):** `docs/evaluate_intra_batch_named_ops_PLAN.md`

## 2026-12-07 — Offline computational-intent representation experiment v1.0 (EIR) CLOSED

**Status:** Executed, independently reviewed, and preserved. **Not** a production enablement. No Engine/`batch_op`/parser/Stage 4b.2/commits/push/deployment.

**Seal:** `/home/steve/egar_research_sealed/evaluate_intent_repr_offline_v1_20261207`  
**Result (frozen):** Arm B usable_strict on 01–04 **2/4** vs Arm A **1/4**; tokens **−40.1%**; latency_ms **−80.9%**.  
**Closeout findings (scores unchanged):** F1 Arm C omits explicit comparison operators; F2 E4B1-02/B `gt` vs `ge` fixture-pass only. E4B1-04/B = mechanical dup-id; E4B1-03/B = semantic false abstain.

**Follow-on (plan only):** `docs/evaluate_intent_repr_offline_supp1/EXPERIMENT_PLAN.md`

## 2026-12-07 — Stage 4b.1 P0 plan-time framework_op source and op_id validation

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4b.2 not started. Both sealed Stage 4b.1 pilots preserved. Intra-batch `batch_op` not implemented.

**Change:** When operand binding is ON, plan-time `validateEvaluateOperandFields` requires each `framework_op` `from_step` to exist in the plan, to be an evaluate TOOL (`isEvaluateToolStep`), and to declare the referenced `op_id` uniquely in that source’s payload operations (`findOpById`). Closes the gap where LLM/RETRIEVAL sources could validate then fail only at runtime (repair-repeat E4B1-04/B class). Runtime authorization, `depends_on` membership, bind-OFF literal-only behavior, EvaluateTool literal-only execution, and Stage 3 delivery are unchanged.

**Verification:** Focused `thoth-evaluate-operand-binding-tests` PASS (LLM/RETRIEVAL source negatives, missing op_id negative, evaluate→evaluate positive). Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **113/115**. Failures match the documented baseline: (1) `thoth-core-tests` `testExperienceProvenance`; (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT`.

**Not changed:** Planner prompts, `batch_op` / intra-batch refs, live inference, Stage 4b.2, sealed pilot archives, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` paths.

## 2026-12-07 — Stage 4b.1 A1–A3 planner Schema-retry and binding-example repair

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4b.2 not started. Sealed Stage 4b.1 chain pilot and scores preserved.

**Change:** Binding-enabled EvaluateOnly **Schema** retry instructions now match generation/revision/Length retry operand policy (Goal literals or `framework_op` refs when binding ON; literal-only when OFF). Binding planner templates replace the prior `mul`→`eq(ref,84)` example with a meaningful chain (`mul(12,7)` → `ge(ref,90)`), include a sample Goal carrying all independent literals (12/7/90), and warn against a second evaluate that only re-checks a derived product. Bind-OFF wording, validator strictness, authorization, runtime resolution, and synthesis delivery are unchanged. Provenance terminology and harvest-reader corrections remain deferred.

**Verification:** Focused `thoth-evaluate-planner-tests` and `thoth-evaluate-operand-binding-tests` PASS. Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **113/115**. Failures match the documented Stage 4b.1 baseline: (1) `thoth-core-tests` `testExperienceProvenance`; (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT`.

**Not changed:** Sealed pilot artifacts, live inference, Stage 4b.2, provenance renames, harvest-reader work, production defaults, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` paths.

## 2026-12-06 — Stage 4b.1 evaluate operand binding (prior authorized framework_op)

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4b.2 not started.

**Change:** Shared `EvaluateStepOperands` resolves evaluate operands from Goal literals or prior authorized `framework_op` results only. New default-off `allow_evaluate_operand_binding` / `THOTH_ALLOW_EVALUATE_OPERAND_BINDING`. When binding is ON (with evaluate-in-plans), validator/planner/retry advertise unique op ids and `framework_op` refs (`from_step ∈ depends_on`); `llm_extract` remains rejected. `WorkflowEngine::executeTool(step, context)` resolves before `EvaluateTool` (which stays literal-only), stamps `operand_resolution` / lineage / `operand_binding_used` / `inputs_include_model_extracted` on success, and fail-closes on missing, ambiguous, unauthorized, wrong-tool, or invalid-type sources. Binding OFF preserves Stage 4a literal validator/planner wording and rejects refs at plan time and dispatch. Resolution does not mutate symbolic plan payloads or prior dependency results; restored reference-bearing plans cannot bypass binding authorization when the flag is OFF.

**Verification:** Full `build-debug` with `--parallel 10` BUILD_EXIT=0. Focused suites PASS (`thoth-evaluate-operand-binding-tests`, planner/auth/synthesis/tool). Pre-commit confirmation: non-mutation of plan/prior; bind-OFF restore fail-closed. `ctest -L '^pr$'`: **113/115** (denominator +1 vs Stage 4a **112/114** for `thoth-evaluate-operand-binding-tests`). Failures match previously documented classes: (1) `thoth-core-tests` `testExperienceProvenance` baseline (2 checks); (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT` (9/10 in that PR run). Neither is linked to Stage 4b.1.

**Not changed:** Stage 4b.2 extraction envelopes, live inference, EGAR, GRAG, production defaults (both evaluate flags remain OFF), chat/Slice C advertising, fixed-evidence containment, Stage 3 delivery filters, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` work.

## 2026-12-06 — Stage 4a evaluate planner advertising (goal-literal operands)

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4b.1 completed separately on 2026-12-06.

**Change:** When `allow_evaluate_tool_in_plans` is ON, plan generation, revision, and retry instructions may emit the sole allowed TOOL `evaluate` with JSON number/boolean operands taken from the Goal text. Built-in EvaluateOnly templates are used (workspace `plan_*.tmpl` bypassed while the flag is ON so stale “Do not emit TOOL” files cannot suppress advertising). Flag OFF preserves prior RETRIEVAL/LLM-only templates and retries. Validator requires literal operands, wires each evaluate step into the nearest subsequent LLM `depends_on` when missing, and after all automatic dependency wiring revalidates unknown `depends_on` and dependency cycles (fail closed). Non-cyclic forward edges remain allowed. Chat, Slice C / `getPromptAdvertisedTools`, Stage 2 dispatch authorization and provenance stamps, Stage 3 delivery, fixed-evidence containment, and other tools are unchanged.

**Limitations retained (at Stage 4a close):** No runtime operand binding from retrieved evidence or prior-step refs (addressed in Stage 4b.1 for authorized evaluate chains only). Corpus Q&A still requires a leading RETRIEVAL. Future custom workspace-only template additions are ignored under EvaluateOnly.

**Verification:** Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **112/114** (denominator +1 vs Stage 3 **112/113** for `thoth-evaluate-planner-tests`). New planner suite PASS (gated templates/retries, dependency wiring, post-wiring cycle rejection for evaluate and preceding-LLM cases, valid repairs, non-cyclic forward edges, chat/Slice C exclusion). Failures match previously documented classes: (1) `thoth-core-tests` `testExperienceProvenance` baseline (2 checks); (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT` (9/10 in that PR run). Neither is linked to Stage 4a.

**Not changed:** Stage 4b.2, live inference, EGAR, GRAG, production defaults, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` work.

## 2026-12-06 — Stage 3 dependency-scoped evaluate synthesis delivery

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 4a completed separately on 2026-12-06.

**Change:** Successful `evaluate` results authorized by Stage 2 goal-plan dispatch are delivered into LLM synthesis only when the evaluate step is in the consumer's transitive `depends_on` closure. `PriorStepContext` carries `depends_on` and resolved `tool_name`. `WorkflowEngine` stamps durable `goal_plan_authorization={authorized:true,policy:evaluate_only}` on successful evaluate-only dispatch; delivery requires that stamp plus `kind=framework_computation`, `tool_name=evaluate`, and SUCCESS. Whole records are atomic under `synthesis_max_context_chars` (`full` or `omitted`, never truncated). Prompt order remains evidence → verified computations → provisional intermediates. Absent applicable compute (or all omitted for budget), the synthesis prompt is byte-identical to the prior no-computation path. Evidence budget is never reduced for compute.

**Provenance:** The authorization stamp is framework-generated only after Stage 2 dispatch success; `EvaluateTool` does not emit it. `PlanParser` does not accept model-supplied `result` fields, so planner/revision payloads cannot forge the stamp. `PlanStep.result` persistence and `resume_from_plan` rehydrate the stamp into prior-step context. Direct-registry evaluate successes and non-evaluate forged shapes are excluded.

**Verification:** Full `build-debug` with `--parallel 10` BUILD_EXIT=0. `ctest -L '^pr$'`: **112/113**. New `thoth-synthesis-computation-tests` PASS (dependency scope, transitive closure, provenance exclusions, atomic omit-not-truncate, byte-identical empty path). The sole failure is the established `thoth-core-tests` `testExperienceProvenance` baseline failure.

**Not changed:** Stage 4 planner advertising, live inference, EGAR, GRAG, production defaults, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` work.

## 2026-12-06 — Stage 2 evaluate-only goal-plan authorization

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 3 completed separately on 2026-12-06.

**Change:** Added default-off `allow_evaluate_tool_in_plans` / `THOTH_ALLOW_EVALUATE_TOOL_IN_PLANS`. Generated and revised plans use `ToolPlanPolicy::None` when off and `EvaluateOnly` when on; the latter accepts only `evaluate` TOOL steps after the first RETRIEVAL and continues to reject all other tools and NODE. Mandatory `WorkflowEngine` dispatch enforcement covers resumed, revised, manually constructed, and legacy plans. Flag off denies `evaluate` while preserving prior non-evaluate goal dispatch; flag on is evaluate-only. Chat rejects unadvertised `evaluate` calls before registry dispatch. Fixed-evidence containment remains first and denies every tool, including `evaluate`.

**Authorization matrix:** Generated/revised plans receive validator plus dispatch enforcement. Resumed/manual/legacy plans receive dispatch enforcement even though they do not re-enter planner validation. Workflow-injected `confirmed` is added only after authorization and is ignored by `EvaluateTool`, so it cannot authorize or alter computation. Existing legitimate chat tools, direct registry use, and flag-off non-evaluate goal execution retain prior behavior.

**Verification:** Full `build-debug` BUILD_EXIT=0. `ctest -L '^pr$'`: **111/112**. New `thoth-evaluate-auth-tests` and existing `thoth-evaluate-tool-tests` PASS; all 16 containment cases PASS. The sole failure is the established `thoth-core-tests` `testExperienceProvenance` baseline failure (2 checks). The previously intermittent robustness C5-06 timeout did not occur.

**Pre-existing limitations retained:** Flag-off manual/legacy non-evaluate goal plans can execute through the existing workflow path. Direct `ToolRegistry::executeTool` is context-free and does not consult the Stage 2 flag. Workflow auto-injection of `confirmed: true` for existing tools predates Stage 2. Stage 2 does not advertise `evaluate`, modify synthesis delivery, or broaden tool authority.

**Not changed:** Planner templates/synthesis prompts, EGAR, GRAG, trajectory schemas, production default configuration, or unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` work.

## 2026-12-06 — Stage 1 deterministic `evaluate` tool (registered, not advertised)

**Status:** Locally committed after verification. **Not pushed / not deployed.** Stage 2 not started.

**Problem:** Framework lacked a side-effect-free, deterministic computation surface for arithmetic, numeric comparison, and Boolean checks. LLM-invented intermediates remain unreliable for exact relations (e.g. equality / factor checks).

**Change (engine / `basic_agent`):** New `EvaluateTool` (`evaluate`) on `ITool` / `ToolRegistry`: bounded batch (max 32) of `add|sub|mul|div|eq|ne|lt|le|gt|ge|and|or|not`; atomic failure; IEEE-754 double with exact equality; reject NaN/Inf, div0, overflow. Success payload `kind=framework_computation` with verification-scope disclaimer. `getPromptAdvertisedTools` / `isPromptAdvertised` exclude `evaluate` from `PromptFactory::getToolList` and mid-episode capability tool names. Planner `allow_tool_steps` unchanged.

**Change (parent):** `thoth-evaluate-tool-tests`; `docs/TOOLS.md` Appendix A.

**Verification:** Full `build-debug` BUILD_EXIT=0. `ctest -L '^pr$'`: **109/111**. New evaluate suite PASS. Failures match the established accepted baseline (denominator +1 for the new evaluate target vs prior **108/110**): (1) `thoth-core-tests` — `testExperienceProvenance` (2 checks under the CTest isolated wrapper); (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT` (9/10 in that PR run). Neither failure is linked to Stage 1.

**Outstanding (Stage 2+):** Prompt/capability **advertisement** is filtered; **dispatch-time execution authorization** is not. `evaluate` remains executable via `ToolRegistry::executeTool` / workflow if invoked. Mandatory dispatch allowlisting and depends_on-aware delivery deferred.

**Not changed:** Planner TOOL rejection defaults, chat behavior beyond advertise filter, EGAR, GRAG, production config. Unrelated dirty/untracked CV/IR/xlsx/`.research_runtime` work preserved.

## 2026-12-02 — Mid-episode reasoning checkpoint (Option A, trajectory-native)

**Status:** Locally committed after verification. **Not pushed / not deployed.**

**Problem:** Current understanding from completed in-episode steps could not reach later operations as a durable provisional checkpoint without ending the attempt (Slice C) or rewriting the plan (Option B).

**Change:** Append-only `capture.mid_episode_assessment` on the active trajectory (`mid_episode_assessment.h`). After successful LLM commit, when flag ON, a single focused `mid_episode_assess` call records discoveries / goal_accomplished / unresolved / next (goal supplied from plan state — not model-restated). Attempt bound counts failures/recovery via `attempts`. Tip identity checked after unlock before accept. Full accepted record retained; synthesis delivery uses truncated `StepExecutionContext.in_episode_progress_brief` only. Default OFF (`THOTH_MID_EPISODE_REASONING_CHECKPOINT`). No plan revision, Slice C latch, Stage 2 `:0`, or IRREC schema.

**Tests:** `thoth-mid-episode-assessment-tests`. Regressions PASS: Stage 2 eval/Slice B/Slice C, IR projection, lineage, reflection recovery, goal wall-clock (after rebuild for Config ABI).

**Not changed:** Slice C defaults/authority, final Stage 2, StrategyEngine, GRAG weights, Option B.

## 2026-12-02 — Observe-only Stage 2 → `capture.information_requirements` projection

**Status:** Locally committed after verification. **Not pushed / not deployed.**

**Problem:** Stage 2 `goal_progress.unresolved_reason` already records post-attempt information gaps, but trajectories had no first-class, provenance-faithful information-requirement object for later observe/analysis. Spontaneous in-episode recognition remains out of scope.

**Change:** New `external/basic_agent/include/information_requirement.h` projects nonempty Stage 2 `unresolved_reason` into `capture.information_requirements` after a successful `applyAutonomousInferResult` merge. Envelope documents `scope=post_attempt_stage2_assessment_only`. Items are `provisional` only; statement and optional next_* fields are copied verbatim; justification / affected_decision / epistemic_class are never invented. Idempotent on `requirement_id`. Persists via existing trajectory evaluation JSON write path. Unused lifecycle transitions deferred.

**Tests:** `thoth-information-requirement-tests` (IR-02/IR-03-style projection, satisfied empty-unresolved control, idempotence, Memory persistence, helper no-ops). Existing Stage 2 evaluation / Slice B / Slice C / lineage regressions PASS.

**Verification:** Full `build-debug` BUILD_EXIT=0. `ctest -L pr`: **107/109**. New IR suite PASS. Failures match the documented accepted baseline (denominator +1 for the new IR target): (1) `thoth-core-tests` — `testExperienceProvenance` (2 checks under the CTest isolated wrapper); (2) `robustness-suite` C5-06 intermittent `HARNESS_TIMEOUT` (9/10 in that PR run). Neither failure is linked to this projection. Unrelated dirty/untracked CV/IR/xlsx work preserved.

**Not changed:** Planner prompts, adaptive execution, retrieval ranking, Slice C continuation authorization, EGAR promotion.

## 2026-12-01 — Requirement-directed retrieval (opt-in RETRIEVAL mode)

**Status:** Locally committed after verification. **Not pushed / not deployed.**

**Problem:** Executive RETRIEVAL always ranked under directional GRAG (`α≈1`), so high-`query_sim` evidence needed for investigative follow-up lost to goal-aligned distractors. Discovered information requirements (prior LLM / Stage 2 narrative) never became the retrieval query, and identical-query changes alone could not fix ranking under that regime.

**Change (engine):** Opt-in `payload.retrieval_mode` (`goal_directed` default | `requirement_directed`) and `payload.query_from_depends_on` on existing `RETRIEVAL` steps. `requirement_directed` uses per-call directional embedding suppression (`retrieveRelevant` flag → empty D → existing `alpha=0` query-focused path; GRAG weights unchanged). Dynamic queries resolve only from explicitly listed successful LLM `depends_on` responses (verbatim; fallback to `payload.query`). Prefetch skipped when `query_from_depends_on` is true. Constraint checks and result telemetry use effective query + mode + provenance. Validator rejects unknown modes and `query_from_depends_on` without an LLM dependency. Planner default/rules document opt-in formulate-requirement LLM → dependent RETRIEVAL. STRICT branch unchanged for scoring; still records effective-query provenance.

**Change (templates):** Targeted two-rule insert in tracked `resources/prompt_templates/plan_{generation,revision}.tmpl` and existing workspace copies (stock Rules; no other customizations overwritten).

**Change (parent):** `tests/unit_tests.cpp` — `testRequirementDirectedRetrieval` + `testRequirementDirectedStrictAndControllerGuards` (suppression, conflicting ranking, dependency-scoped query, effective-query auth, STRICT compatibility, controller prefetch protection, validator cases).

**Verification:** Isolated repair-only tree green. Focused `THOTH_PLAN_SCHEMA_TESTS=1` (includes new requirement-directed tests) PASS. Direct `./thoth-core-tests` PASS. Full `build-debug` BUILD_EXIT=0. `ctest -L pr`: **106/108** — `thoth-core-tests` fails on documented `testExperienceProvenance` (2 checks under the CTest isolated wrapper); `robustness-suite` C5-06 once hit intermittent `HARNESS_TIMEOUT` (9/10 in that PR run). Standalone `run_robustness_suite` C5-06 verification: **5/5 PASS** (`FAILED`/`LOW_SCORE`, bounded reflection; no link to requirement-directed retrieval). No requirement-directed test failures observed in the CTest core log.

**Not changed:** GRAG weight lock, embedding models, EGAR Stage 2 schema/extraction, continuation authorization gates, unrelated dirty/untracked CV/IR/xlsx work.

## 2026-12-01 — S31-EIF series CLOSED (Stage 3.1 Extraction Input Fidelity v1+v2)

**Status:** Research experimental series **CLOSED**. Sealed under `egar_research_sealed/` (+ `/mnt/THOTH_ARCHIVE/.../egar_research_sealed/` mirror). **No production changes. No commits/pushes/deploy from this closeout.** Fidelity repair remains **committed, undeployed**.

**Scope:** Dual-arm re-extraction on frozen FP-LV episodes (`A_pre` vs `B_post` fidelity prompts), 4 cases × 2 arms × 3 seeds = 24 cells per experiment. Subject engine fidelity pin `147af168…`. Production `experience_skeleton` generation defaults unchanged.

### Accepted experiments
- **S31-EIF-v1** — verdict `reduced_reliability`. Applied **19/24**; **5/24** `extract_failed`. All five failures audited as `finish_reason=length` at **512** completion tokens with incomplete-but-meaningful raw JSON. Semantic: FP-S1 grounding-only threshold improvement; C1/C2 regressions under primary accounting; **no demonstrated reasoning improvement**.
- **S31-EIF-v2** — sole deliberate delta: harness `GenerationBudget::setForTests` ceiling **512 → 1024** (process-local). Clean capture + empty fail exports (v1 inherited traj skeletons on fail excluded from success-semantic analysis). Applied **23/24**; **1/24** fail (`FP-S1` `B_post` seed 42, length@1024). Verdict `grounding_improvement_only_partial` (FP-S1 ΔG only, both evaluators); other cases inconclusive; **no ΔR≥0.5**; no case-level regressions.

### Combined findings
- **Truncation mechanism confirmed:** longer `B_post` prompts × generation ceiling → `length` stop → malformed JSON → apply fail. Raising the experimental ceiling to **1024** materially improved extraction reliability.
- **Partial grounding only; no demonstrated reasoning improvement** on this frozen set.
- **FP-C2 / A_pre / seed 2026:** repeated strong cell (v1 ITEM-21 / v2 ITEM-16; unanimous G2/R2/K2 where scored). Same episode+arm+seed across budget settings — **not** independent population replication.
- **Budget policy:** **1024** is experimentally supported for this prompt regime; **not** an authorized production default.
- **Deferred (preserved):** `recordSkeletonExtractFailed` retained-skeleton lifecycle; any production raise of `experience_skeleton` max_tokens toward 1024 — neither authorized by this closeout.

### Archive
- Closeout: `egar_research_sealed/S31_EIF_SERIES_CLOSEOUT_20261201/` (`S31_EIF_SERIES_CLOSEOUT.md` / `.json`, `ARCHIVE_INTEGRITY.json`).
- Mirror integrity verified **MATCH** for v1, v2, and series closeout trees.

**Explicit non-actions:** no further S31-EIF experiments; no prompt tuning; no production config/default changes; no commits, pushes, or deployment.

## 2026-12-01 — EGAR Stage 3.1 extraction-input fidelity

**Status:** Engine + parent committed locally. **Not pushed.** Prompt assembly + Stage 3 regressions only. No live inference experiments. No sealed FP-LV writes. Series later closed as S31-EIF (see entry above); repair remains undeployed.

**Problem:** Stage 3.1 extraction prompts omitted Stage 2 `goal_satisfaction` / `goal_progress`, labeled conclusions indistinctly from evidence, and rendered resolved included-evidence content without citable ref metadata — so models could not address `source_step_id`+`content_sha256` refs that the sanitizer already accepts.

**Change (engine):** `include/experience_skeleton.h` — `buildBudgetedSkeletonExtractionPrompt` includes Stage 2 GS/GP when present; conclusions header `[Model-generated conclusions / responses]`; each resolved included-evidence item is one atomic budgeted piece (`ref=<json>` + `content=...`); instructions state both `type=step_id` and `source_step_id`+`content_sha256` are valid without preference. Schema, sanitizer, storage, lifecycle, body order, and eligibility unchanged.

**Change (parent):** `tests/egar_stage3_skeleton_tests.cpp` — fidelity axes/refs, atomic truncation, legacy compatibility. Submodule gitlink bumped to the engine commit.

**Verification:** Stage 1 / 2 / 3 suites PASS. Offline FP-LV reconstruction from sealed `cells/*/live/harvest/memory.db` (read-only): all **20** included-evidence refs (4 cells × 5) delivered with sha + content; sealed tree untouched. Full `build-debug` BUILD_EXIT=0. PR gate `ctest -L pr`: **107/108** — unchanged accepted baseline; only remaining failure is documented `testExperienceProvenance`.

**Not changed:** Planner context, strategy promotion, new reasoning categories, mandatory weaknesses, live re-extraction, unrelated dirty/untracked work.

## 2026-12-01 — CM1 idle-discovery test synchronization repair

**Status:** Parent committed locally. **Not pushed.** Test harness only. No engine submodule change. No production CM1 / discovery changes.

**Problem:** After the memory-limit watchdog no longer `_Exit`ed early, `testIdleDiscoveryLifecycle` intermittently failed on “a stored discovery row stays unverifiable, provisional, and excluded”. Readiness waited only for the mock inference call count (`calls >= 1`) while the discovery worker still had to assess and insert the verification row afterward — a harness race, not wrong eligibility semantics.

**Change:** `tests/cm1_telemetry_tests.cpp` — bounded `waitUntil` for the expected verification record (`size==1`, `outcome=unverifiable`, `calibration_eligibility=provisional`, `egar_eligibility=excluded`). Preserve a separate call-count expect, the timeout expect, and the original row assertions. No fixed sleep; no assertion weakening.

**Accepted development baseline (post-repair):** Full `build-debug` successful. PR gate `ctest -L pr`: **107/108**. Only remaining failure is the previously documented `testExperienceProvenance` (2 checks) in `thoth-core-tests`. Repeated CM1 (5×) and CM1 in the PR gate: PASS.

**Not changed:** Production code, Stage 3.1, provenance assertions, unrelated dirty/untracked work.

## 2026-11-30 — CM1 memory-limit test watchdog correction

**Status:** Parent committed locally. **Not pushed.** Harness/CTest timeout only. No engine submodule change. No production indexing or memory-management changes.

**Problem:** `testEnforceMemoryLimitsRebuildsWithoutDeadlock` used a 30s per-`indexFile` watchdog labeled as a deadlock. Debug Tf-IDF indexing of the 2801-chunk `limit_beta.md` fixture takes ~38s and consistently tripped the budget mid-ingest, aborting via `std::_Exit` before later CM1 cases. Isolated timing showed the call completes and eviction runs when allowed to finish.

**Change:** `tests/cm1_telemetry_tests.cpp` — raise the per-`indexFile` deadline to **90s** and report failure as a **timeout** (not a confirmed deadlock). `tests/CMakeLists.txt` — raise `thoth-cm1-tests` CTest `TIMEOUT` from 120 to **180**.

**Verification:** Memory-limit / eviction asserts all PASS: sentinel indexed; eviction reduces stored chunk count; oldest file evicted; surviving chunk copies with text; fingerprint retained when chunks remain; fully evicted file reindexed. Standalone CM1 ~41.8s; CM1 in PR gate 41.65s. Full `build-debug` BUILD_EXIT=0. PR gate 106/108 (known provenance; idle-discovery assert newly visible after the early `_Exit` was removed — not repaired here).

**Not changed:** Production `IndexManager` / `enforceMemoryLimits`, fixture size, eviction assertions, Stage 3.1, unrelated dirty work.

## 2026-11-30 — GUI test target SQLite linkage repair

**Status:** Parent committed locally. **Not pushed.** CMake test-target link only. No engine submodule change. No production code changes.

**Problem:** Debug build failed linking `thoth-gui-tests` because `alp_migration` requires SQLite symbols and the GUI test target did not pass `-lsqlite3` (unlike `thoth-core-tests`).

**Change:** `tests/CMakeLists.txt` — add `sqlite3` to `thoth-gui-tests` `target_link_libraries`. `Threads::Threads` was considered for parity with `thoth-core-tests` and **omitted**: not required for the link; retained dependency is SQLite only.

**Verification:** `thoth-gui-tests` links successfully (`libsqlite3.so.0` in NEEDED / `ldd`). Full `build-debug` BUILD_EXIT=0. PR gate `ctest -L pr` still shows known `testExperienceProvenance` failures; wall-clock suite and robustness C5-06 passed. `thoth-gui-tests` remains `LABELS "gui"` (excluded from `-L pr`).

**Not changed:** Engine submodule, production services, CM1, Stage 3.1, experience-provenance assertions, workspace/submodule data.

## 2026-11-30 — Wall-clock test harness EventTap lifetime repair

**Status:** Parent committed locally. **Not pushed.** Harness-only. No engine submodule change. No production `ExecutiveController` changes.

**Problem:** Pre-implementation PR baseline aborted in `thoth-goal-wall-clock-budget-tests` (`revision_preserves_clock`). ASan isolated a heap-use-after-free: stack `EventTap` was destroyed while the controller loop thread still emitted late events (e.g. `PLAN_COMPLETED`) into the callback. Root cause was test declaration/destruction order (`EventTap` after `ExecutiveController`), not revise/history production logic.

**Change:** `tests/goal_wall_clock_budget_tests.cpp` — document the lifetime rule; declare `EventTap` before the controller in every callback case; nest the controller in `revision_preserves_clock` so `~ExecutiveController` joins the worker while tap / captured locals remain alive. Sibling EventTap cases audited and corrected the same way. Assertions unchanged.

**Verification:** ASan `revision_preserves_clock` ×5 PASS; ASan all 11 cases PASS; Debug all 11 cases PASS.

**Not changed:** Engine submodule, production code, Stage 3.1 plan, gui-tests link, experience-provenance, other baseline items.

## 2026-11-30 — FP-LV v1 closed (flexible planning live validation + stabilization closeout)

**Status:** Research pilot **CLOSED**. Sealed under `egar_research_sealed/flexible_planning_live_v1_20261130` (+ archive mirror). During the pilot itself: **no source changes, no implementation commits, no push/deploy**, no prompt tuning, and no reruns. This log entry only records closeout and the return to EGAR Stage 3.1.

**Subject:** parent `74148fcc…` / engine `3bc44d57…` (flexible planning on wall-clock budget).

**Mechanical:** All four cells `PLAN_COMPLETED` with template gate PASS, `plan_origin=model`, Stage 1/2/3.1 present. All plans were **model-generated two-step** RETRIEVAL→LLM. Autonomous multi-step selection was **not** observed.

**Answer adequacy (independent):** Primary pair Grok + Claude; ChatGPT supplementary (knew experimental context). Grok and ChatGPT both used evaluator_1 (distinguished by name). Full agreement **8/8** each. Quality flags on FP-C1 (contradictory unit closing) and FP-C2 (attribution/RAM notes) do **not** change frozen scores.

**Stage 3.1:** Qualitative baseline only (not a formal scored skeleton experiment). Four provisional skeletons preserved; knowledge vs reasoning distinction inconsistent; supporting refs predominantly terminal LLM `step_id`s. Baseline for resumed Stage 3.1 development.

**Conclusions (do not overclaim):** Flexible planning is mechanically supported and regression-tested; do **not** attribute answer quality to multi-step planning or claim general cognitive improvement.

**Disposition:** Stabilization closeout complete. **Return development focus to EGAR Stage 3.1.** Canonical report: sealed `analysis/FINAL_REPORT.md` / `CLOSEOUT.md`.

## 2026-11-30 — Flexible multi-step RETRIEVAL/LLM planning repair

**Status:** Engine + parent committed locally. **Not pushed.** No live inference. No deployment. No StrategyEngine redesign. No retrieval API changes.

**Engine:** `3bc44d570c1a5e90cf0add16865e250aa8ba1b70` on `fix/g1e-trajectory-default` (on top of wall-clock budget `774cec4`).

**Problem:** Production planner prompts and retry text forced a two-step `RETRIEVAL`→`LLM` shape even though `ExecutiveController` already runs dependency graphs. Multi-step plans also lacked validator checks for duplicate ids, unknown deps, cycles, and unsupported `NODE` steps; empty LLM `depends_on` only wired to the first retrieval.

**Change:**
- Generation, revision, and retry instructions allow additional `RETRIEVAL` and `LLM` steps without prescribing a reasoning method. LLM steps are described as reasoning-capable (analyze / compare / synthesize). `top_k` 5 remains an example/default (execution still defaults missing `top_k` to 5).
- `PlanValidator::validateAndRepair` rejects `TOOL`/`NODE` on the corpus path, duplicate `step_id`, unknown `depends_on`, dependency cycles, and a first `RETRIEVAL` with nonempty `depends_on`. Empty LLM `depends_on` is repaired to **all preceding** step ids; explicit lists are preserved.
- Two-step C++ `createFallbackPlan` unchanged. Schema reject reasons classified for the existing one-retry path.
- Embedded defaults (`prompt_factory.cpp`) and `resources/prompt_templates/plan_{generation,revision}.tmpl` updated so new workspaces / `writeIfMissing` stay aligned.

**Workspace templates (operator note):** `PromptFactory::loadTemplate` prefers `agent_workspace/prompt_templates/` when `Rules:` / `Schema:` are present; `ensureDefaultTemplatesExist` / `writeIfMissing` **do not overwrite** an existing file. Existing customized workspace templates therefore keep their local text until an operator applies a **targeted** update. This commit does not change that load/overwrite policy and does not ship `agent_workspace/` (gitignored).

**Preserved:** fixed-plan experimental two-step constraint, tool authorization (`allow_tool_steps=false`), retrieval scope, cognitive continuity (continuation brief / lineage), and the goal wall-clock scheduling budget.

**Tests:** `testFlexibleMultiStepPlanValidation` + extended `testPlannerReliabilityEvidence` under `THOTH_PLAN_SCHEMA_TESTS=1` (PASS). Also: LLM timeout focused suite, robustness suite 10/10 (incl. C5-05 depends_on repair), fixed-plan `helpers`/`valid`, reflection recovery, episode recovery, goal wall-clock budget tests — all passed.

**Remaining limitations:**
- No new plan step-count ceiling (existing step timeout, parallel retrieval cap, synthesis budget, and optional goal wall-clock budget still bound work).
- Explicit narrow `depends_on` can start an LLM before sibling retrievals finish; the synthesis prompt only includes successful finished steps.
- `NODE` remains injectable outside `PlanValidator` (existing harnesses); corpus LLM plans reject it.
- Live workspace copies with older pair rules need the targeted template edit above before they emit flexible prompts.

**Not changed:** StrategyEngine promotion, GRAG / retrieval APIs, fixed experimental plan loader, production Slice C default, LLM step cancellation.

## 2026-11-30 — Goal wall-clock scheduling budget (resource abort, default OFF)

**Status:** Engine + parent committed locally. **Not pushed.** No live inference. No flexible multi-step planning. No deployment.

**Engine:** `774cec45e2cf90c2903b2714b0386dd5b32a853e` on `fix/g1e-trajectory-default` (on top of predecessor lineage `9c4add6`).

**Problem:** Long-running goals lacked a goal-level wall-clock stop that is distinct from cognitive `FAILED`. Operators needed a scheduling gate that aborts exhausted goals as resource exhaustion without writing experience history or feeding strategy promotion.

**Change:** Optional `Config::goal_wall_clock_budget_ms` (default **0** = off), set via config JSON or `THOTH_GOAL_WALL_CLOCK_BUDGET_SECONDS` (positive seconds → ms). When enabled, `ExecutiveController` compares `nowMs() - goal_started_at_ms_` to the budget and, on block, transitions to `ABORTED` with durable `abort_reason`:
- `goal_wall_clock_budget_exhausted` (`Thoth::GoalWallClockBudget::kReasonExhausted`)
- `goal_wall_clock_budget_timing_unavailable` (`kReasonTimingUnavailable`) when the budget is on but `goal_started_at_ms` is missing (legacy resume)

**Gates (new work only):** post-`create_plan` initial dispatch, ready-step dispatch / retrieval prefetch, revision (before and after `revise_plan`), continuation planning (before create, after create, after handoff), and resume admission. In-flight inference/retrieval futures are **not** cancelled.

**Clock survival:** `goal_started_at_ms` / `goal_metrics` checkpoint is preserved across plan revision and continuation successor handoff/restart so the original goal clock is not reset.

**Experience / strategy integrity:** Budget abort uses `begin_abort` → cognitive metrics outcome `"aborted"` + `abort_reason`; it does **not** call `store_plan_history`. Stage 2 evaluation and `StrategyEngine::processTrajectories` therefore do not treat resource-aborted goals as cognitive failures or promote patterns from them.

**Configuration:**
- Default off (`goal_wall_clock_budget_ms = 0`)
- Env: `THOTH_GOAL_WALL_CLOCK_BUDGET_SECONDS` (seconds → ms)
- Reason string constants live in `plan_reuse_config.h` under `GoalWallClockBudget` (no change to PlanReuse / Reflection numeric knobs)

**Limitation (documented, unchanged):** Active inference/retrieval may overshoot the deadline because soft-timeout cancellation remains unimplemented (timeout Phase B / AGENTS.md). The scheduling budget only refuses to **start** new work after the deadline.

**Tests:** `thoth-goal-wall-clock-budget-tests` — default disabled; resume exhausted / timing-unavailable → `ABORTED` not `FAILED`; disabled budget allows overdue resume; initial planning gate (no `STEP_STARTED`); mid-execution dispatch block; revision blocked (`revise_calls==0`); revision preserves `goal_started_at_ms`; continuation abort before/after `create_plan`; handoff preserves start; no traj/strategy residue and cognitive metrics `outcome=aborted` on resource abort. Adjacent regressions: reflection recovery, episode recovery, EGAR Stage 2 evaluation + Slice B + Slice C (continuation) — all passed.

**Not changed:** flexible multi-step RETRIEVAL/LLM planning, workspace plan templates, LLM step cancellation, production Slice C default, GRAG weights, PlanReuse numeric thresholds.

## 2026-11-30 — Immediate predecessor lineage continuity (bounded digest)

**Status:** Engine + parent committed locally. **Not pushed.** No live inference. No production Slice C enablement. No EGAR selection or retrieval-API changes.

**Engine:** `9c4add69b8c5b84414d203391661abaa0839af8f` on `fix/g1e-trajectory-default` (on top of durable brief `fc75282`).

**Problem:** Assessment/reflection successors cleared in-plan `prior_steps`, so synthesis and planning lacked deliberate access to predecessor conclusions, evidence, attempts, and unresolved requirements. Similarity-based EGAR could re-inject a predecessor only by accident and with the wrong epistemic frame.

**Change:** `predecessor_lineage.h` builds a bounded digest by walking durable `predecessor_trajectory_id` links (≤4 hops, cycle-safe). Four epistemic sections: acquired evidence (`newly_acquired` / `repeated_evidence` / `retrieval_failure` via `content_sha256`), attempted approaches, unresolved requirements (Stage 2 + mechanical score labeled separately), and provisional conclusions. Packing priority inside the digest: evidence → approaches → unresolved → conclusions. Piece-by-piece append so provenance `delivery` / `source_chars` / `delivered_chars` match rendered text (`none|full|partial|omitted`).

**Delivery:**
- Planner: truncatable `Predecessor Lineage Context:` after protected `Continuation Context:` (never sets `continuation_context_undeliverable`).
- Synthesis: after fresh `[Retrieved Context]` and **after** in-plan `[Prior Intermediate Conclusions]` (existing in-plan priority preserved); lineage uses leftover budget only. Provenance on step result.
- Executive loads digest at successor `create_plan` and rebuilds from links in `buildStepExecutionContext` (resume-safe; no parallel store).

**Tests:** `thoth-predecessor-lineage-tests` (multi-hop labels, evidence-over-conclusions, planner brief preserve, synthesis order, constrained-budget intermediate-over-lineage, digest provenance accuracy, restart rebuild, empty predecessor). Adjacent: Slice C, synthesis-prompt, Stage 1 capture, reflection recovery — all passed.

**Limitations:** No retrieval exclude/deepen APIs; examined-evidence hashes are surfaced for future query authoring only. Lineage may omit older hops/conclusions under budget. EGAR similarity selection intentionally unchanged (possible overlap with lineage text). Attempted approaches are derived from `RecordedStep` (no Stage 2 field).

**Not changed:** protected continuation brief / latch fail-closed, atomic handoff, authorization gates, EGAR ranking/inject counts, Stage 2 evaluator schema/prompts, production Slice C default (still OFF).

## 2026-11-30 — Slice C: durable authorizing continuation brief (final-cycle repair)

**Status:** Engine + parent committed locally. **Not pushed.** No production Slice C enablement. No prompt tuning. No live revalidation / CV rerun.

**Engine:** `fc7528235b730b26aac10f1bf1f42eac32a4552c` on `fix/g1e-trajectory-default` (on top of capability auth `e2ddc1e`).

**Problem (RCV-01/B forensic):** After an assessment latch incremented `reflection_count_`, `continue_pending_reflection` re-called `classify()` to rebuild the planner brief. On the final authorized cycle (`reflection_count == max_reflections`) classify returned `max_reflections_exhausted` with empty Stage 2 fields, so `REFLECTION_REPLAN` still carried the authorizing assessment while the planner inference prompt received a hollow brief.

**Change:** Format the authorizing brief from the latch-time `Classification` and persist it on `Plan::continuation_brief` together with the continuation latch (`persist_current_plan_unlocked`). Continue delivers that durable brief only — no reclassify for brief construction. Incomplete mandatory brief content fails closed (`continuation_brief_incomplete`). Latch persist failure rolls back pending/reason/brief, restores `COMPLETED`, restores reflection budget, sets `continuation_latch_persist_failed`, and does not invoke successor planning. Brief cleared on fail-clean, successor install, and non-reflection graph reinforce.

**Tests:** `thoth-egar-stage2-slice-c-tests` (two-cycle final assessment via scripted `LLMPlanner` + `experimental_prompts` capture; independent budget exhaustion after second latch; final-cycle restart recovery; hollow-brief fail-closed; latch-persist fail-closed / budget restore). Re-run: reflection recovery, experimental prompt capture, episode recovery — all passed.

**Not changed:** similarity-based trajectory experience selection, retrieval ranking, Stage 2 evaluator prompt/schema, mechanical reflection goal-suffix path, production Slice C default (still OFF), atomic continuation handoff, security/capability authorization gates.

## 2026-11-29 — Slice C: structured next_capability authorization (schema v3)

**Status:** Engine + parent committed locally. **Not pushed.** No live revalidation / no CV rerun.

**Engine:** `e2ddc1ead75cb697af363cc161162370b4c90791` on `fix/g1e-trajectory-default` (on top of prompt-capture `8f9fe5a` / Slice C `dd5d6b5`).

**Change:** Stage 2 `goal_progress` schema v3 adds closed `next_capability` (`retrieval|llm|tool|external|none`) and `next_tool` (required when capability is `tool`), emitted in the existing experience-eval call. Executive authorization validates those fields against `CapabilityContext` (tools, shell/network/web/file, fixed-plan restriction, registered tool names). Keyword-based recognition of narrative `next_action_or_blocker` is **removed**; the narrative string remains continuation-brief / repeat-detection context only. Missing, malformed, unknown, or unauthorized capabilities fail closed. Positive `goal_satisfaction` and access boundaries outrank any capability claim. Retrieval scope is unchanged — a `retrieval` capability only latches continuation; corpus admission still follows IndexManager / session / fixed-evidence roots.

**Tests:** Stage 1 capture, Stage 2 evaluation, Stage 3.1 skeleton, Slice B, Slice C (CV-02 structured retrieval, CV-06 shell deny, malformed/legacy fail-closed, continuation/recovery), and fixed-evidence goal + retrieval-scope suites — **17/17 passed**.

**Not changed:** retrieval ranking, `top_k`, reflection limits, experimental CV artifacts, production Slice C default (still OFF).

## 2026-11-29 — Experimental prompt capture (opt-in)

**Status:** Engine + parent committed locally. **Not pushed.** No scored CV cells.

**Engine:** `8f9fe5ad626471a64d92f65e13d9e9ed7b83b4e1` on `fix/g1e-trajectory-default` (instrumentation-only on top of Slice C `dd5d6b5`).

**Change:** `THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1` (default OFF) appends submitted prompt text at `LLMInterface::generateCall` to `$THOTH_LOGS_PATH/experimental_prompts.jsonl` for plan/revision/synthesis/`experience_eval` only. Does not alter memory.db, `generation_calls.jsonl`, inference requests/responses/decisions, or PROTOCOL.md. CV `prepare_cell.sh` enables the flag; `harvest_cell.sh` collects the file. Freeze amendment + `INSTRUMENTATION.md` record runtime fingerprint vs baseline `dd5d6b5`.

**Tests:** `thoth-experimental-prompt-capture-tests`; re-run generateCall chat routing, synthesis prompt, Slice C.

## 2026-11-29 — Continuation Validation pilot v1 prepared (not executed)

**Status:** Protocol + freeze completed locally. **No scored cells. No production config change.** Package committed when freeze commit lands. PROTOCOL.md frozen (no post-freeze edits).

**Package:** `docs/continuation_validation_v1/` (includes completed `freeze/FREEZE_RECORD.md`, `ARTIFACTS.md`, harvest script). **Sealed keys:** home + archive under `egar_research_sealed/continuation_validation_v1_2026-11-29/` (outside git / agent workspace).

**Arms:** Slice C OFF vs ON; both `THOTH_MAX_REFLECTIONS=2`. Live planner only (fixed-plan forbidden). Subject: parent `dc10d52` / engine `dd5d6b5`.

## 2026-11-29 — EGAR Stage 2 Slice C: assessment-guided bounded continuation (default OFF)

**Status:** Engine + parent committed locally. **Not pushed.** Includes atomic continuation handoff repair.

**Engine:** `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` on `fix/g1e-trajectory-default`.

**Change:** When `Config::enable_assessment_guided_continuation` is enabled (env `THOTH_ASSESSMENT_GUIDED_CONTINUATION`), durable Stage 2 `goal_satisfaction` / `goal_progress` may latch a Reflection-style successor after mechanical success. Classification requires a **feasible** next action under current tools/permissions/planner restrictions; `unresolved_reason` alone and `further_reasoning_productive` alone never authorize. Model confidence is provisional (uncalibrated). Mandatory continuation brief is protected **core** planner context (not droppable experience). Original goal text is preserved on successors. `PLAN_COMPLETED` / `EpisodeCompleted` are deferred while `reflection_pending`. Shared `max_reflections` / durable `continuation_reason` + `reflection_count` survive checkpoint recovery. Successor **planning** failure fails closed. Successor **handoff persist** uses `Memory::commitContinuationHandoff` (existing SQLite begin/store/delete/commit) so successor durability and predecessor retirement are atomic; persist/interruption failure retains the authorized latch without abandoning the continuation, without a durable duplicate successor, and without consuming another reflection budget slot (resume retries).

**Default:** OFF — Slice B control behavior unchanged when disabled.

**Tests:** `thoth-egar-stage2-slice-c-tests` (including handoff before-store / after-store-before-commit failure regressions). Adjacent Stage 1/2/3, Slice B, reflection/episode recovery, fixed-plan re-run.

**Not changed:** Stage 2 evaluator prompt/schema, new persistence subsystem, StrategyEngine promotion rules, GUI.

## 2026-11-29 — EGAR Stage 2 Slice B: assessments before final disposition (information flow only)

**Status:** Engine + parent committed locally. **Not pushed.** No Slice C / assessment-driven continuation.

**Engine:** `4cf5040eb89e29519c7c61fffe08fe8aaf6eb911` on `fix/g1e-trajectory-default`.

**Change:** After mechanical `store_plan_history`, the controller runs Stage 2 initial evaluation **before** terminal publication / `active_plans` deletion. Stage 3.1 + CM1 remain post-disposition enrichment. Mechanical `PlanStatus`, Reflection eligibility, strategy promotion, and fixed-plan contracts unchanged.

**Mechanical history vs executive disposition:**
- After `store_plan_history`, the trajectory row (including `mechanical_completion` / Stage 2 evidence once saved) is the immutable attempt record.
- Live abort during or after Stage 2 sets controller/plan `ABORTED` only. It must **not** rewrite traj `final_status`, mechanical completion, or durable Stage 2 keys to `ABORTED`.
- `graph_reinforced` + traj mechanical COMPLETED + plan `ABORTED` means: history committed; disposition aborted during post-history evaluation.
- `EpisodeCompleted` / `PLAN_COMPLETED|FAILED` publish only for `COMPLETED`/`FAILED`. ABORTED recovery never publishes (including never mapping to FAILED) and never starts new evaluation inference.

**Durability / recovery:**
- Trajectory table is source of truth; stale checkpoint `working_trajectory` cannot overwrite a durable Stage 2 assessment.
- `saveTrajectoryEvaluationJson` success is required for “assessment available”; failed save leaves no durable evidence key (retryable).
- Durable success/failure keys prevent duplicate inference.
- `Plan::episode_completed_published` gates republish on resume when the marker is durable.
- Stage 2 inference runs outside the executive mutex; abort remains responsive.
- Publication-marker persist failure: in-memory marker stays true; active-plan checkpoint is retained (not deleted). Retain is terminal (no step re-execution) and does not block a later `execute_goal` (new `plan_id`).

**Remaining duplicate-delivery window (at-least-once, not exactly-once):**
- Publish to the episode channel can succeed while the durable `episode_completed_published` marker is not yet on the active-plan checkpoint (crash between publish and successful persist, or persist failure).
- Resume of that checkpoint may publish `EpisodeCompleted` again. No outbox / exactly-once subsystem in this slice.

**Tests:** `thoth-egar-stage2-slice-b-tests` (mechanical ignore GS/productive; persist-failure retry; stale checkpoint; duplicate publish; resume boundary; abort-during-Stage-2; ABORTED resume no publish/infer; marker-persist retain without blocking). Stage 1/2/3, reflection recovery, episode recovery, and fixed-plan suites re-run.

**Not changed:** Prompt text, schema axes, Slice C, Reflection policy, executive authorization from assessments.

## 2026-11-29 — EGAR Stage 2: adopt validated eval-instruction variant (evaluation only)

**Status:** Engine + parent committed locally. No push. No Slice B / executive / schema expansion.

**Engine:** `f62c2c06035cdcfed409108b3974cb918bbd36c0` on `fix/g1e-trajectory-default`.

**Change:** Production `buildBudgetedEvaluationPrompt` (initial Stage 2 infer path only) now includes the exact three clarifying lines validated in the sealed instruction-variant experiment. Learning-reeval prompt unchanged. Schema, budget enforcement, inference configuration, and merge/apply mechanisms preserved. `goalProgressFromModelAssessment` remains top-level-only and rejects non-string top-level `further_reasoning_productive` so misplaced/malformed progress fields cannot become affirmative continuation signals.

**Experimental basis (sealed, not in git):**
- Baseline: `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/stage2_slice_a_semantic_val_20261128_180951/`
- Variant: `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/stage2_slice_a_instr_variant_20261129_072712/` (`ANALYSIS.md`, `results/COMPARISON.json`)

**Experiment summary (frozen fixtures/expectations; seeds 42/137/2026; 7B llama_cpp):** GS 22→23/24 (S2V-06 constraint false-positive fixed; S2V-01 verification conflation unrepaired); OQ 16→18/24; LV 14/24 unchanged; productive 16/24 unchanged (S2V-01 overfire unrepaired). Contrast 07a/07b GS still perfect.

**Remaining limitations:** 7B seed instability on diagnostic GS (S2V-01); productive overfire on already-satisfied diagnostic answers; LV calibration weak; one live nested-progress schema anomaly (now regression-guarded).

**Tests:** `thoth-egar-stage2-evaluation-tests` (instruction presence + `testMisplacedGoalProgressCannotAffirmContinuation`); Stage 1 capture and Stage 3 skeleton suites re-run.

**Not changed:** Executive lifecycle, reflection, strategy, Slice B, additional prompt tuning beyond the locked variant text.

## 2026-11-28 — EGAR Stage 2 Slice A: distinct goal satisfaction (evaluation only)

**Status:** Engine + parent committed locally. No push. Slice B (lifecycle / reflection) not started.

**Engine:** `6a010cdc7a68c1331802a5917b6e164af5403e66` on `fix/g1e-trajectory-default`.

**Change:** Stage 2 autonomous infer now distinguishes mechanical completion, `outcome_quality`, `learning_value`, and `goal_satisfaction`, plus provisional `goal_progress` (`unresolved_reason`, `further_reasoning_productive`, `next_action_or_blocker`) in the **same** evaluation call. Legacy two-axis JSON remains valid. Positive outcome does not imply goal satisfaction; negative assessments do not trigger executive action in this slice.

**Not changed:** Executive lifecycle, reflection triggers, strategy promotion, confidence estimators.

**Tests:** `thoth-egar-stage2-evaluation-tests` (incl. `testGoalSatisfactionIndependentJudgments`); Stage 1 capture and Stage 3 skeleton suites re-verified.

## 2026-11-28 — EGAR EV-1 C0/C1 research archive (ordinary materials)

**Status:** Exploratory C0/C1 closed and ordinary archive committed locally. No push. No production EGAR/retrieval change.

**Conclusion:** Experience delivery succeeded (8/8 C1 trajectory injection; 8/8 C0 `NO_INJECT`; 16/16 terminal). Meaningful diagnostic lift over C0 was **not** demonstrated (ChatGPT/Claude Combined flat; Cursor informal +2 non-confirmatory).

**In-repo archive:** [`docs/egar_ev1_c0c1_v1/`](egar_ev1_c0c1_v1/) — reports, blind responses, provenance gap notes, SHA256SUMS. Canonical reports also at `docs/EGAR_EV1_C0C1_*.md`. Harness: `tests/egar_ev1_pilot.cpp`. Fixtures: `tests/fixtures/egar_ev1/`. CMake: `thoth-egar-ev1-pilot`.

**Sealed materials (NOT in git):** `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/ev1_c0c1_2026-11-28/` (home mirror `/home/steve/egar_research_sealed/ev1_c0c1_2026-11-28/`). Includes R3 sealed keys, EV-1 sealed reviewer packs, and verified frozen acquisition DB backup (SHA `50f5d897…`). Pointer index: `docs/egar_sealed/README.md`.

**Reproducibility limitation:** Formal experiment tree `/tmp/ev1_c0c1_formal_20261121/` is missing; full run-workspace re-audit is not possible. Documented in the archive.

**Preserved uncommitted:** Unrelated sealed xlsx still present locally under `docs/egar_lx_corpus_r3_*` working tree (optional operator copies; durable copies are outside git).

## 2026-11-28 — GRAG C-direction offline pilot research archive

**Status:** Research closed this cycle. Archive committed locally. No push. No production populated-C change.

**Engine:** `95279b00db52266903d68402c2de484702c230b0` on `fix/g1e-trajectory-default` (harness + `run_c_direction_ablation`).

**Conclusion:** H1 subtraction (G−C vs G, missing nDCG@5) was **discouraging** (mean −0.092; signs (+/−/0) = 1/4/3; bootstrap-corrected 95% CI [−0.226, +0.022]). Exploratory G+C vs G was **inconclusive**. Decision: do **not** implement populated production C this cycle.

**Archive:** [`docs/c_direction_pilot_v1/`](c_direction_pilot_v1/) — closeout, SHA256SUMS, raw JSONL, run meta, corrected stats, explore results, exact Nomic embed cache, explore runner source. Protocol: [`C_DIRECTION_OFFLINE_PILOT_PROTOCOL.md`](C_DIRECTION_OFFLINE_PILOT_PROTOCOL.md). Fixtures: `tests/fixtures/grag_c_direction/`. Tests: `thoth-c-direction-pilot-tests`.

**Preserved uncommitted:** none for EV-1 ordinary archive (sealed materials remain outside git).

## 2026-11-28 — Experimental fixed-plan runner (EGAR-LX)

**Status:** Engine + parent committed locally. No push. Experimental only — not used by production Run, `/goal`, or chat.

**Engine:** `20c72b4f9dca5765e11df81d1424b731ce919a15` on `fix/g1e-trajectory-default`.

**Change:** Optional frozen RETRIEVAL→LLM plan (`--fixed-plan` / `Plan*`) bypasses live `create_plan` and plan-reuse while joining the standard admitted loop (retrieval, LLM, trajectory, Stage 1 capture, Stage 2 evaluation, normal failure handling). Fail-closed load/validate. `revise_plan_on_failure` must be false.

**Return contract:** `runFixedEvidenceGoal*` returning true means a terminal controller state was reached (`COMPLETED` / `FAILED` / `ABORTED`), not successful execution. Use `fixedEvidenceExecutionSucceeded` (requires `COMPLETED`). EngineRuntime with a nonempty fixed-plan path fails closed when terminal ≠ `COMPLETED`.

**Plan-shape restriction:** Exactly two PENDING steps — RETRIEVAL then LLM with the documented dependency/query/`top_k`/synthesis-task constraints. Other shapes are rejected; no planner redesign.

**ABI:** Adding the optional `Plan*` parameter changes the mangled `execute_goal` / `execute_fixed_evidence_goal` symbols. Dependents must rebuild against the new headers.

**Tests:** `thoth-fixed-plan-run-tests` (valid/invalid/absent/helpers/spine/cli); reactivated `embed-deadlock-fixed_fail`.

**Preserved uncommitted:** EV-1 docs/log entry and related CMake targets.

## 2026-11-28 — Defer EMBEDDING_FAILED emission outside controller mutex

**Status:** Engine + parent committed locally. No push. Soft observability only — empty rejected embeddings, goal still accepted; no event dedupe or embedBatch early-return changes.

**Engine:** `e5ddf69fe185c22e1328b8b9d782993b6965158b` on `fix/g1e-trajectory-default`.

**Change:** Embedding helpers collect `EmbeddingFailureNotice` under `mutex_` and emit `EMBEDDING_FAILED` only after release (`execute_goal`, `resume_from_plan`, `handle_step_completion`, public `update_goal_embedding` / `update_current_embedding`), fixing nested-lock deadlock on failed embeds.

**Tests:** `thoth-embedding-failure-deadlock-tests` — live_fail, healthy, resume_fail, current_fail, goal_fail, step_fail. `fixed_fail` preserved deferred under `#if 0` for fixed-plan verification.

**Preserved uncommitted:** Fixed-plan, GRAG C-direction harness/artifacts, EV-1 docs/log entry, and related CMake targets.

## 2026-11-28 — Propagate `synthesis_output_incomplete` into cognitive metrics

**Status:** Engine + parent committed locally. No push. Soft recognition only — does not demote success_score or change retrieval/EGAR.

**Engine:** `59fc80b1c23ec8fba436e7f1339e2d1e285294b6` on `fix/g1e-trajectory-default`.

**Change:** Controller reads `synthesis_output_incomplete` from LLM step results (`finish_reason=length`, already emitted by `workflow_engine`), stores it on `GoalMetricsCheckpoint`, restores it across plan JSON, and includes it in emitted cognitive-metrics JSONL via `CognitiveMetricsLogger`.

**Tests:** `thoth-synthesis-output-guard-tests` — truncated synthesis asserts emitted metrics `true`; normal `stop` completion asserts `false`; preserves STEP_COMPLETED, checkpoint serde, and no score demotion.

**Preserved uncommitted:** Fixed-plan, embedding-deadlock, GRAG C-direction harness/artifacts, EV-1 docs/log entry, and related CMake targets.

## 2026-11-28 — Synthesis context: trajectory injection, LLM→LLM continuity, footer and stop controls

**Status:** Engine + parent committed locally. No push. No deploy. Trajectory injection remains **disabled by default**. No planner/retrieval/G/C/T/Scientific Mode/EGAR Stage 2–3.1 changes.

**Engine:** `e4002f886733326af7707ea1dbe52a93aee30be4` on `fix/g1e-trajectory-default` (`workflow_engine.cpp` only).

**Change:**
- Optional synthesis trajectory injection via `THOTH_SYNTHESIS_TRAJECTORY_INJECTION=off|on|sham` (unset/empty/unknown → **off**). Evidence budget never shrinks for experience; experience is leftover-budget subordinate.
- In-episode LLM→LLM continuity: later LLM steps may receive provisional prior LLM conclusions from `prior_steps`, labeled model-generated; conflict guidance requires examining evidence and reconsidering rather than auto-accepting either source. Provenance records `full|partial|omitted` delivery with `content_sha256` of the full source and `delivered_chars` of the prompt prefix. Single-LLM prompts stay byte-identical when no prior LLM text exists.
- `THOTH_SYNTHESIS_FOOTER_VARIANT=legacy|revised` — unset/unknown → **revised**.
- `THOTH_SYNTHESIS_STOP_ON_ANSWER=1` forwards `{"\nStop."}` stop sequences; unset/other → empty (production default).

**Verification:** Isolated submodule (only `workflow_engine.cpp`) + commit-isolated `synthesis_output_guard_tests` (stop/incomplete result-path coverage; metrics-propagation test excluded). Suites PASS: `thoth-synthesis-output-guard-tests`, `thoth-synthesis-prompt-tests`, `thoth-trajectory-injection-format-tests`, `thoth-egar-stage1-capture-tests`.

**Tests:** `thoth-synthesis-prompt-tests` (footer, trajectory injection, continuity incl. exact partial prefix + Memory SQLite reload); `thoth-synthesis-output-guard-tests` (stop-on-answer + executeLLM incomplete flags); adjacent Stage 1 / trajectory-injection-format.

**Limitations:** Continuity injects all prior successful LLM conclusions (not dependency-scoped). Partial delivery has no separate delivered-slice hash. Controller→cognitive-metrics propagation of `synthesis_output_incomplete` completed in a follow-on commit (see above). Heavy retrieval can omit or truncate intermediate conclusions by design (evidence priority).

**Preserved uncommitted (at continuity commit):** Fixed-plan, embedding-deadlock, EV-1 docs/log entry, CMake EV-1/fixed-plan targets. Metrics propagation was still open then; closed above.

## 2026-11-27 — Shared `generateCall` native chat formatting

**Status:** Engine + parent committed locally. No push. No prompt/parser/structured-output/lifecycle changes. No service restart. Production `memory.db` unchanged. Provenance not repaired in this increment.

**Engine:** `6a3d212e7b8b8ca111d210ae61f7adcb2cdf252e` on `fix/g1e-trajectory-default`.

**Change:** Default `LLMInterface::generateCall` routes through existing `/v1/chat/completions` as a single unchanged `user` message (server native chat template). Caller stops/temp/timeout/max_tokens/seed preserved. CM1 `discoveryMustYield` + chat timeout parity added. Ollama / `THOTH_GENERATE_CALL_INFERENCE_MODE=completions` selected **before** inference (no post-failure completions retry). `MockInferenceClient` bridges `generateChat`→`generate` for legacy tests; dedicated `thoth-generate-call-chat-routing-tests` assert routing without that bridge.

**Verification:** Isolated tree (parent `7328740` + engine `ab4348f` + this patch only): routing 7/7 PASS; synthesis-guard, cm1-telemetry, cm1-twin, egar-stage3-skeleton, embed-safety PASS. Isolated live Anubis verify PASS (planning, synthesis, Stage2 durable, Stage3.1 durable, conversational `queryDetailedChat`). Full `thoth-core-tests` on that isolate: 1 failure in `testExperienceProvenance` (2 checks) — **identical failure on clean HEAD without this patch**; pre-existing, out of scope here.

**Tests:** `thoth-generate-call-chat-routing-tests`; fake-client bridges in core/EGAR/CM1 suites.

## 2026-11-27 — EGAR Stage 3 Increment 1: reasoning skeleton extraction

**Status:** Engine committed locally (ab4348f). Stage 1–3 regression suites PASS. No push. No StrategyEngine, cross-experience accumulation, promotion, runtime injection, Scientific Mode, retrieval, or ranking changes.

**Change:** Additive `capture.reasoning_skeletons` on trajectory envelopes. Separate budgeted `generateCall` (`experience_skeleton`) after Stage 2 assessment — does not combine JSON with Stage 2 axes. Every history-stored experience is eligible (including unsuccessful). Open-ended `structure` / summary (no method vocabulary). Mechanical evidence-ref validation only; semantic grounding marked provisional. Honest empty `reasoning_skeletons:[]` → `status=provisional` with empty list. Idempotent `skeleton_extract:` / `skeleton_extract_failed:` keys independent of Stage 2 infer keys so interrupted skeleton saves recover without disturbing completed assessments. Persistence via existing `saveTrajectoryEvaluationJson`.

**Tests:** `thoth-egar-stage3-skeleton-tests`. Stage 1 and Stage 2 suites required for compatibility (Stage 2 mocks updated for the extra generation call).

**Limitations:** Interrupted extraction recovers on evaluator re-entry; no automatic startup scan for orphaned extractions. Live 7B extraction quality remains unverified.

## 2026-11-27 — EGAR Stage 2 experience evaluation (refined corrections)

**Status:** Committed locally (engine + parent). No push. Stage 3.1 extraction implemented separately (see above). No CM2, retrieval, ranking, or promotion changes.

**Change:** Additive `capture.evaluation` on trajectory envelopes. Mechanical `success_score` unchanged and never treated as outcome quality / learning value. Both axes stamp `unevaluated` at history store. Autonomous `generateCall` (never verified) assesses provisional outcome + learning. CM1 user feedback / verified labels are durable observational evidence: transactional outcome merge only; learning is **not** auto-assigned from CM1 mappers. Learning-value updates use the same autonomous evaluator via `Memory::runPendingLearningReevaluations` with budgeted episode context and **accumulated** CM1 evidence (plus prior assessments), not only the newest event. Evidence-key idempotency blocks redundant reevaluation; failed reevaluation records `autonomous_reeval_failed:*` without rolling back CM1; interrupted evaluation saves leave no durable reeval marker so the next run recovers. Contradictory verified assessments preserve both history entries, keep latest verified polarity, and set `verified_conflict` (does **not** invent `polarity=mixed`). Prompt assembly reuses synthesis fill-until-budget (`Config::synthesis_max_context_chars` / `kEvalMinBudgetChars=8192`); optional body truncates with `eval_context_truncated`; mandatory-core overflow skips inference fail-soft. Eval char floor fits Anubis chat `n_ctx=8192` tokens.

**Deferred confidence estimator (explicit):** No active answer-time / goal-confidence estimator is implemented. CM1 remains `estimator_status=none_active`. CM2 is out of scope. Surprise / learning-from-prior-confidence awaits a durable prior confidence signal and a separate approved design. Stage 2 confidence strings on axes are categorical model/label fields only — not an estimator.

**Engine:** `5cabb861f25a16c15f42de4590eb4ceedf4f1583` on `fix/g1e-trajectory-default`. Parent commit records the gitlink, Stage 2 regressions, and this log entry.

**Tests:** `thoth-egar-stage2-evaluation-tests` — unevaluated init, autonomous infer/fail-closed, CM1 atomic/idempotent/reconcile, verified conflict vs genuine mixed, budget truncation/core overflow + Anubis floor, learning reeval idempotent + fail-safe, late-evidence reconcile→reeval, interrupted-reeval recovery. Stage 1 suite required for compatibility.

**Preserved:** Unrelated working-tree work (fixed-plan, embedding-deadlock, synthesis/workflow, EV-1 docs) left uncommitted.

## 2026-11-26 — EGAR Stage 1 experience capture

**Status:** Committed locally (engine + parent). No push. Stage 2 evaluation committed separately (see 2026-11-27).

**Change:** Additive capture on existing `Trajectory` / `Plan` / `RecordedStep` envelopes — no parallel episode store, schema migration, or retrieval ranking/promotion changes. Prompt-delivered `included_evidence` refs (same inclusion loop as synthesis truncation); planner `observed_planner_context` selected vs delivered plus `inference_delivery` (assembled experience ≠ successful model inference); forward-only reflection `predecessor_*` on successors with `reflection_observed` / mechanical completion on history write; `verified_outcome` omitted; conclusions tagged `model_generated`.

**Engine:** `1a639317779642095a03dc60f8573c3a83200418` on `fix/g1e-trajectory-default` (`experience_capture.h`, Plan/Trajectory capture fields, workflow evidence refs, planner stamp, executive reflection linkage).

**Tests:** `thoth-egar-stage1-capture-tests` — truncation/resolvable refs, selected-vs-delivered, epistemic labels, reflection forward link + resume, legacy load. Adjacent rebuilds: reflection-recovery, trajectory-injection-format, synthesis-prompt.

**Isolation:** Mixed working-tree files (`workflow_engine`, `executive_controller`, `plan` serde extras, parent `CMakeLists`) selectively staged so Stage 1 does not include EV-1 / fixed-plan / synthesis-injection / embedding-deadlock work.

## 2026-11-26 — Phase 7 compose chat n_ctx aligned to Anubis

**Status:** Committed locally. Running inference service not modified by this commit.

**Change:** Default Compose chat `llama-server` `-c` raised **2048 → 8192** via `${LLAMA_CHAT_CTX:-8192}` in `docker-compose.yml`, matching Phase 5 verified Anubis capacity. Documented in `docker/README.md` and `docker/embed.env.example`. Embedding server `-c` **512** unchanged. `compose.token-char.yml` already used 8192; P100 overlay does not set chat `-c` (Anubis is external). No engine/code, ranking, or EGAR changes.

**Validation:** `docker compose config` (base and with P100 / token-char overlays) — no container recreate or restart.

**Ops note:** Existing CPU `llama-server` containers keep their previous `n_ctx` until recreated. Hosts that relied on 2048 may need more RAM/VRAM at 8192; override with `LLAMA_CHAT_CTX` if required.

## 2026-11-26 — Phase 6 restore chat_max_context_chars

**Status:** Committed locally. Phase 5 verification accepted. Phase 7 compose `n_ctx` committed.

**Change:** Restored `Config::chat_max_context_chars` default **16384**, independent of generation `max_tokens` / `ChatPrompt::kChatMaxTokens` (**512**). `CommandProcessor::syncPromptConfig` syncs `PromptFactory::PromptConfig::maxContextLength` from `chat_max_context_chars` (non-positive falls back to `kDefaultChatMaxContextChars`). `PromptConfig::maxContextLength` default raised **4000 → 16384**. JSON load/save/get/set wired. Existing RAG fit/`buildChatPrompt` budget machinery reused; inference overflow / generation ceiling paths untouched. No Docker, runtime context, retrieval ranking, or EGAR changes. Planner Phases 0–3 constants preserved.

**Tests:** `thoth-chat-context-budget-tests` — defaults independence, JSON round-trip, sync vs `max_tokens*4`, assembly under 16384 / small budget. Dependent rebuild also covers `thoth-trajectory-injection-format-tests`, `thoth-synthesis-output-guard-tests`, and `thoth-synthesis-prompt-tests`.

**ABI note (investigation accepted):** A pre-existing `thoth-synthesis-output-guard-tests` binary (mtime 2026-11-22) segfaulted (exit 139) after Phase 6 rebuilt `libbasic_agent.so`. Root cause: `Config` layout change (`chat_max_context_chars` inserted before `max_results`) made the stale test binary ABI-incompatible with the new shared library — gdb showed `max_results == 16384` (misread of the new field) and crash in `testExecuteLlmRejectsRepetitiveResponse` / `runExecuteStepCase`. Not a Phase 6 chat-budget logic defect and not caused by unrelated uncommitted synthesis/workflow edits. Fresh rebuild of the guard test against the current library **PASS**; preserved stale binary still **SIGSEGV**. Dependent targets that compile against `Config` must be rebuilt after this field insert.

## 2026-11-25 — Phase 5 Anubis live n_ctx verification (accepted)

**Status:** Verification accepted 2026-11-26. No code change in Phase 5. Live Anubis slot `n_ctx` observed at **8192**. Repository Compose default aligned in Phase 7.

## 2026-11-25 — Phase 3 Rules/Schema integrity

**Status:** Committed locally. Phase 4 deferred; Phase 5 accepted; Phase 6 committed; Phase 7 committed.

**Change:** Removed silent `capCoreSection` truncation of planner Rules/Schema. `kMaxRulesChars` / `kMaxSchemaChars` are soft authoring thresholds (metrics + warn logs). When assembled core (Rules+Schema+Goal) exceeds the planner application budget, `LLMPlanner` skips the LLM call: `create_plan` uses programmatic RETRIEVAL→LLM fallback; `revise_plan` keeps the existing plan. Overflow is logged (`PLANNER_CORE_EXCEEDS_BUDGET`, `core_exceeds_budget` on assembly metrics). Experience remains subordinate (`experience_dropped`). Regression asserts scripted mock queue remains unconsumed for both create and revise overflow paths.

**Tests:** `trajectory_injection_format_tests` — `testRulesSchemaIntegrityAndCoreOverflow`.

**Preserved:** Phases 0–2 window constants (4096/5120/16384/2048). No revision JSON shaping, chat, Docker, retrieval, ranking, or promotion changes.

## 2026-11-25 — Anubis planner information windows Phases 0–2

**Status:** Committed locally (Phases 0–2). Phases 3–7 (Rules/Schema integrity, revision shaping, chat restore, compose) not started.

**Scope (approved Phases 0–2 only):**

- **Phase 0:** Preserved committed `kMaxPriorSynthesisChars=4096` and `kMaxTrajectoryChars=5120` and their regression asserts.
- **Phase 1:** `kMinPlanPromptBudget` raised **8192 → 16384** (`planner_injection_config.h`); plugin sync already uses this floor.
- **Phase 2:** `kMaxGoalChars` **1024 → 2048**; `kMaxStrategyContextChars` **512 → 2048**. Plan-reuse slot remains 1024. No change to retrieval, ranking, promotion, Rules/Schema truncation, revision, chat, or Docker.

**Tests:** `trajectory_injection_format_tests` — new `testAnubisPlannerWindowConstantsAndCompounding`; existing 4096/5120 and assembly/`experience_dropped` coverage retained.

**Out of scope this change:** Rules/Schema handling, revision JSON, `chat_max_context_chars`, compose `n_ctx`, EGAR ranking/promotion.

## 2026-10-19 — Phase 10 recovery checkpoint committed

**Status:** Engineering verification approved and committed. This is not an official EGAR A/B and not a C6.4 window. No 28-day window was opened.

**Commits:** engine `f2c1ceaf4ee50df12ff68b007a04163842f54916` (2026-10-19) on `fix/g1e-trajectory-default`. Parent `51f2dbc07d6690f5d31c8aeac07f06a30b6dd0fb` (2026-10-19) on `env/isolation-infra`, pointing at that engine commit. The tested library was SHA-256 `bcf1b4df78b2fd1ab594e45626bf047b6538a7f2a847e8fdd04b2011b4e7d7a6`. The development database remained `2026-10-12 11:14:35` and `logs/cognitive_metrics.jsonl` remained `2026-10-18 13:59:44`.

**What changed.** The engine commit also contains the Phase 9B provenance work described below. Phase 10 makes recovery durable. C6 window identity and counters are restored from the plan checkpoint. A resumed goal is `metrics_partial` with reason `checkpoint_gap`; incomplete counters stay under `available_counters` and are not written as exact totals. A legacy plan with no checkpoint omits unavailable values. Episode checkpoint and episode row commit together. Identical observations are not duplicated, and conflicting observations are kept. Resume backfills only steps that were already `SUCCESS` or `FAILED`. Reflection preserves the working trajectory and the recorded trajectory score through graph commit, history aging, and restart. Resume uses the recorded score when it is present and recalculates only when it is absent. Terminal cognitive metrics are inserted in `cognitive_metrics_outbox` in the same transaction as history aging when the plan is terminal and reflection is not pending. Fail-closed and abort use their own durable insert. Flush appends the stored payload to the JSONL log after an exclusive `flock` on `<log>.lock`, matching an exact parsed `metrics_id`. A truncated tail is preserved as a prefix. Restart flushes pending rows and does not invent a line for a legacy terminal plan that has no outbox row.

**Verification.** On 2026-10-19, after the file lock was in the tested library and before the commits: C6, episode, reflection, and cognitive-metrics outbox suites passed, including locked concurrent writers, crash-after-append recovery, and two databases sharing one log. The graph campaign passed in default, `gr-repair`, `gr-checkpoint`, and `gr-integrated` modes, covering GR-1 through GR-14 and the integrated case. A separate-process check killed a model-origin goal under disposable `window-a` after a durable checkpoint and resumed it under disposable `window-b`. The one metrics line kept window A, `metrics_partial`, reason `checkpoint_gap`, and omitted canonical totals. A second process reading a database written by the first retrieved and injected only model-origin plans and trajectories, promoted only the model pattern, and left the fallback strategy stored and ineligible. The commits did not change that library hash.

**Limitations.** `flock` was tested on the local filesystem. `logGoalMetrics` remains a direct append used by a unit test against a temporary log; the engine terminal path uses the outbox when memory is present. Calling the delivery scan and the append as two separate logger operations can still duplicate a line. Abort still writes its episode and deletes the active plan as two steps. Strategy-prompt selection inside a live `LLMPlanner::create_plan` call was inspected and was not executed in the cross-process eligibility run. Six identical benchmark episode rows in the development database were left in place. No official window is open.

## 2026-10-18 — Phase 9C live EGAR provenance verification (uncommitted)

**Status:** Live lifecycle PASS. Not a commit. Phase 9B source and tests were present in the working tree and were not staged. This is development verification, not the official EGAR A/B and not a C6.4 window.

**Evidence:** `/tmp/thoth-v1-live-KeWYDk`. Harness exit 0. Wall clock 200.6 seconds. `controlled_graph=PASS`, `live_nodes=PASS`, `live_edges=NOT_TESTED`. Prior evidence directories `aQvWOI`, `gNtMyi`, `MyhbGj`, and `jW5Dgh` were left in place.

**Demonstrated.** Five planner goals were model-origin, each on the first attempt with `finish_reason=stop`, requested max tokens 512, and trajectory score 1.0. Store A stored four model past plans and four model trajectories. After the third eligible trajectory, `strat-e9eb2142` (`RETRIEVAL->LLM`) was promoted with `experience_origin=model`, then updated to four occurrences at success rate 1.0. Store A goal 4 injected that strategy, model trajectory `traj-plan-1792361477831-1`, and model past plan `plan-1792361477831-1`. Store B held only its own model plan and trajectory and did not receive Store A experience. The controlled two-retrieval graph subcase wrote edge `6a25aacaadf8be90` → `e5d88a8be66b0559` at weight 0.2786 with success count 1. The graph plan’s empty origin was stored as `unknown` and `learning_eligible=false`; graph reinforcement did not consult origin. `live_report.json` library SHA-256 `599586f5e27ad944c4ec6367bbfe3134e05aa48868047d919c3e2e2c0d5cd1dd` and build ID `9c0fe2fff75a6992d932ba4ee70cd7369e4f5396` match an independent hash of the loaded `libbasic_agent.so`.

**Not shown live.** No fallback-origin plan occurred, so fallback exclusion was not exercised. Trajectory score 1.0 is execution completion, not answer correctness. One run is not a statistical comparison with `/tmp/thoth-v1-live-jW5Dgh`.

**Later checkpoint.** The Phase 9B source this run exercised was committed on 2026-10-19 as engine `f2c1ceaf4ee50df12ff68b007a04163842f54916`, together with Phase 10. This 9C entry remains a live-verification record. It was not given its own commit. The library hash above is the pre-checkpoint build, not `f2c1cea`.

## 2026-10-18 — Phase 9B EGAR experience provenance and learning integrity (uncommitted)

**Status:** Implemented and deterministically tested on 2026-10-18 while still uncommitted. Committed on 2026-10-19 inside engine `f2c1ceaf4ee50df12ff68b007a04163842f54916`, with the Phase 9B unit coverage in parent `51f2dbc07d6690f5d31c8aeac07f06a30b6dd0fb`. The original verification below was not re-run as part of the 2026-10-19 commit.

**What changed.** Queryable `plan_origin` on past plans and trajectories, and `experience_origin` on strategies, with backward-compatible `ALTER TABLE` and default `unknown`. Explicit JSON origins `model` and `fallback` are copied when the column is first added. Other legacy rows stay `unknown`. Only `model` is eligible for strategy promotion and learned planning injection. Fallback and unknown records remain stored and keep their execution scores. Promotion thresholds stay at three trajectories and mean 0.8, counted on eligible rows only. An existing unclassified strategy is not relabeled or replaced. Retrieval skips ineligible rows before the limit of one. Graph weight formulas were not changed.

**Verification.** `THOTH_PLAN_SCHEMA_TESTS=1` on `build/debug/tests/thoth-core-tests`: parser repair 18 checks, reliability evidence 25 checks, `testExperienceProvenance` 44 checks, all zero failures. `THOTH_STRATEGY_TESTS=1` passed promotion, recorded-step promotion, strategy injection, session injection, and trajectory scoring. `thoth-egar-experience-e2e` exited 0 (`egar-experience PASS`, Store A strategy `strat-9e682601`). No live inference in this phase.

## 2026-10-18 — EGAR-LX investigation records committed

**Commit:** parent `c5e9aadd9feee0724f486f1d427f28ba19224a20` (2026-10-18). Submodule pointer unchanged at `0cb11a0bba4654a80ea67b6db954f89a5c52d599`.

**What changed.** Planning documents only: `docs/EGAR_LINUX_DIAGNOSTIC_AB_PROTOCOL.md`, `docs/EGAR_LX_EXPERIENCE_PATHWAY_INVESTIGATION.md`, `docs/EGAR_LX_FAMILY_DIVERSITY_FEASIBILITY_REPORT.md`, `docs/EGAR_LX_SAMPLE_SIZE_PLANNING_REPORT.md`, `docs/THOTH_ARCHITECTURE_INTEGRITY_REMEDIATION_PLAN.md`, and `docs/THOTH_POST_P0_VERIFICATION_INVESTIGATION.md`.

**Verification.** Documentation commit. EGAR-LX v0.1 is a draft. No baseline was frozen and no experiment was authorized or run by this commit.

## 2026-10-18 — Planner repair, attempt provenance, and containment committed

**Commits:** parent `1fe3bcfee44b62a3eede070c9449caa95a5beb4c` (2026-10-18), pointing at submodule `0cb11a0bba4654a80ea67b6db954f89a5c52d599`. That submodule commit follows `dc5ec2f64552b0f21ae6749d4c3ab73bc62d76b9` (2026-10-18).

**Engine `dc5ec2f`.** Fixed-evidence containment fails closed for tool dispatch and workflow tool markers while the flag is on. It does not freeze an experiment.

**Engine `0cb11a0`.** Phase 3 accepts an embedded plan object, omits the body of a length-capped retry, and records `plan_origin` on the plan. Phase 9A states the required plan schema, separates length, parse, schema, and provider retries, and logs attempt metadata with a completion hash. Successful completion text is not stored in that log.

**Parent `1fe3bcf`.** Submodule pointer plus `tests/egar_live_lifecycle.cpp`, `tests/egar_experience_e2e.cpp`, `tests/containment_tests.cpp`, planner regression coverage in `tests/unit_tests.cpp`, and fixture `tests/fixtures/planner/aQvWOI_goal2_attempt0_completion.txt`.

**Verification.** After this checkpoint, `THOTH_PLAN_SCHEMA_TESTS=1 ./build/debug/tests/thoth-core-tests` passed (`testPlannerExtractionRepair` 18 checks, `testPlannerReliabilityEvidence` 25 checks). The earlier live directory `/tmp/thoth-v1-live-jW5Dgh` predates this committed library hash: four Store A plans were model-origin and the Store B plan was fallback. That run is not a verification of the committed Phase 9A evidence fields. Containment tests were committed with the parent change and were not re-run for this log entry.

## 2026-10-16 — Integrated V1 lifecycle recovery across restart

**Commit:** parent `5fecce9134e319da803e3ffc43d658a511dbda4e` (2026-10-16). Submodule pointer unchanged at `759bf062e579709c9cd40f9f149aac3aca227db3`.

**What changed.** `tests/graph_recovery_e2e.cpp` gained the integrated lifecycle check across process restart. The harness remains outside CTest and does not start inference servers.

**Verification.** Recorded as a committed test. This log update did not re-run the harness.

## 2026-10-16 — Graph and experience recovery across restarts

**Commits:** engine `759bf062e579709c9cd40f9f149aac3aca227db3` (2026-10-16), parent `09ec88885420b7ea517c809303dba3975b0917ed` (2026-10-16) pointing at that engine commit.

**What changed.** The engine preserves graph reinforcement and experience history across restart: plan and trajectory persistence, graph refiner updates, and memory repository recovery. The parent adds `tests/graph_recovery_e2e.cpp` (disposable GR-1..GR-5 campaign, not CTest), related unit coverage, and a small MTCP generation-check adjustment.

**Verification.** Recorded as a committed repair and harness. This log update did not re-run GR-1..GR-5.

## 2026-10-14 — Live reliability sequence verified

October 14, 2026 — Opt-in harness `thoth-reliability-harness` ran RL-01, RL-02, RL-04, and RL-03 once against live llama.cpp. It is not registered with CTest. Supervisor exit 0. Runtime 61 seconds (`2026-10-14T10:25:36-08:00` to `2026-10-14T10:26:37-08:00`). Disposable evidence remains under `/tmp/thoth-e2e-reliability-d4015efe36d129ae575361fe94abc1acd666862c/integrated` and was not committed. DEV `agent_workspace` files and sealed E2/C6 artifacts were not modified.

**Results:** RL-01 controlled failure handling PASS (`PLAN_FAILED` after a refused chat connection and bounded reflection). RL-02 completed-step resume PASS (same plan id, the successful retrieval was not repeated, live synthesis, `PLAN_COMPLETED`). RL-04 completed-session persistence PASS (no new plan or step). RL-03 interrupted retrieval recovery PASS (`recovery_verified`: crash at a committed `RUNNING` retrieval, same plan id, step persisted as `PENDING`, one retrieval after restart, live synthesis, no reflection or replacement plan, `PLAN_COMPLETED`).

**Inference:** Chat `http://172.18.0.3:8080` (`/models/chat.gguf`, llama.cpp `b9994-14d3ba45f`). Embed `http://172.18.0.2:8081` (`/models/nomic-embed-text.gguf`) with `THOTH_EMBED_STRICT=1`. RL-02 synthesis `elapsed_ms` 4588 and RL-03 synthesis `elapsed_ms` 4537, both `provider_ok` and `finish_reason` stop. RL-01 used `http://127.0.0.1:1` and recorded connection refusal.

**Recovery limits:** Resume requeues an orphaned ordinary read-only `RUNNING` retrieval on an unfinished plan. An interrupted LLM, tool, node, or tool-named retrieval fails the plan closed and does not start the loop. The guard does not change live dispatch. The terminal-plan guard for `COMPLETED`, `FAILED`, and `ABORTED` passed the non-live self-check after this integrated run. The live sequence was not rerun after that guard.

**Observability:** RL-04 replaces `rl-02/reliability_resume_result.json` with the idle result; RL-02 completion remains in the resume event log and SQLite. `PLAN_CREATED` is emitted from the pre-resume plan snapshot, so that event can still show `RUNNING`. The RL-03 judge uses `STATE_CHANGED` and the persisted status.

## 2026-10-14 — Full-tier headless TEST_SUITE passed

October 14, 2026 — Full-tier TC-01–TC-07 passed with live llama.cpp inference, session-owned RAG fixtures, isolated workspace, and effective trajectory weight +0.20.

**Status:** Pass. `./build/debug/tests/run_test_suite --full` exit 0 on `e173498538a9fb462a075d9575073469459cef66`. Workspace `/tmp/thoth-e2e-suite-e173498`. Chat `http://172.18.0.3:8080`. Embed `http://172.18.0.2:8081`. The DEV `agent_workspace/retrieval_config.json` was not copied and was not modified. No C6.4 window was opened. TC-03 recorded `alpha=1.0` and `direction_magnitude=0.6451790928840637`. The plugin created the disposable `retrieval_config.json` from `Config::Config()`, which initializes `wt(0.2f)`.

## 2026-09-30 — Production tool timeout → terminal failure verified

**Status:** End-to-end verified. The final `THOTH_SPINE_TIMEOUT_CHAIN=1` run passed all seven frozen oracles and returned exit 0 (`SPINE TIMEOUT CAUSAL CHAIN VERIFIED`). The engine-only harness uses a deterministic planner and late-returning tool with the real 30000 ms TOOL budget, production controller/workflow execution and SQLite memory, and a local TF-IDF `RAGPipeline` with a null index. The RAG pipeline outlives the controller. A non-empty goal embedding and absence of `EMBEDDING_FAILED` are required before waiting on the timeout path. This embedding precondition is harness setup, not a retrieval-quality claim. Engine revision: `2df7f0196b70ce853ef13827b4ce4b339e1f11a1`.

**Demonstrated by the seven oracles:**

1. One goal is accepted and its pending tool plan is persisted before step dispatch.
2. One tool execution starts under the 30000 ms budget, with `STEP_STARTED` in `EXECUTING_STEP` and the running step persisted.
3. At budget expiry the tool is still executing and `STEP_FAILED` has not yet been delivered.
4. The eventual stored result is `Step execution timed out after 30000ms`, with timeout metadata, a failed step and zero retries. `STEP_FAILED` carries `success=false`, `next_action=continue`, and state `OBSERVING_RESULT`; its elapsed wall time is at least 30000 ms. The late `LATE_TOOL_OK` success is discarded.
5. No retry, revision, reflection, successful completion, or abort occurs; planner creation and tool execution each occur once.
6. The controller reaches `FAILED` and emits `PLAN_FAILED`.
7. Terminal metrics record outcome `failed`, `reflection_skip_reason=timeout_failure`, trajectory score 0, zero reflections/revisions, and the unchanged reflection limit 2. One past plan has score 0; one trajectory retains the timeout error; no strategy is promoted and no active plan remains for the session.

**Architecture observed, not repaired:** this is a soft timeout. The inner `std::async` future joins the late work before the outer future delivers the timeout result to the controller. The tool is not cancelled at the deadline. This check confirms the existing join-before-delivery behavior; it does not implement timeout cancellation. See `architectural_facts.md` §4.

**Distinct paths:** the previously verified ordinary failure path reflects after a finished attempt scores below 0.6 and creates a replacement plan. The flag-gated revision path calls `revise_plan` during execution and retains the plan id. This timeout fixture takes neither recovery path: it records `timeout_failure` and terminates in failure. It does not establish timeout behavior with `revise_plan_on_failure` enabled or other failure-policy combinations.

**Observed without reclassification:** `PLAN_CREATED` state `IDLE`, final `current_index` 0, and serialized `plan_status` 0. The asserted terminal failure is the controller state and `PLAN_FAILED` event.

**Validation and separate default-suite failures:** `cmake --build --preset build-engine-only --target thoth-core-tests -j2` passed, including `libbasic_agent.so`. The separately run default suite (`ctest --test-dir build/engine-only -R '^thoth-core-tests$' --output-on-failure`, opt-in selectors unset) reported 11 failures in 98.01 seconds. Ten HTTP checks were environment-blocked: Chat, Diagnostics, GoalsAndControl, SseRouteAndReady, GracefulShutdown, Corpus, CreateDocument, Conversation, Research, and GraphStats. Direct Python and libc probes confirmed IPv4 TCP socket creation denied with `EPERM` in the restricted execution environment, before bind/listen/connect or meaningful HTTP endpoint assertions. These tests were not weakened or changed. The remaining MTCP wrapper failure is the known unrelated expectation mismatch (`to_json()` expectation versus the LLM-facing plan serialization); its frozen characterization was left untouched. The default suite is not reported as green. The subsequent separate timeout-chain rerun passed all seven oracles.

**Scope preserved:** only the timeout test and current verification documentation are closed out. Production code, `store_plan_history`, database constraints, timeout behavior, thresholds, policies, and frozen timeout oracles are unchanged. Historical exclusions in the earlier verification records and September 16 timeout Phase B deferral remain historical; cancellation is still unimplemented. The §1 event table in `architectural_facts.md` still groups `STEP_RETRYING` with `STEP_FAILED`; this run emitted no retry, and the table was not rewritten. No frozen protocol text was revised. Crash/resume, inference HTTP timeouts, real LLM cancellation, other timeout budgets, GRAG quality, and answer quality were not verified by this check.

---

## 2026-09-29 — Production failure → plan revision → resumed execution verified

**Status:** End-to-end verified 2026-09-29 for the flag-gated revision path. The check is opt-in (`THOTH_SPINE_REVISION_CHAIN=1`) because it uses the production External embedder. Generation is a deterministic fake. The frozen goal, marker `SPINEQX7F3C`, and known-good retrieval prefix match the other spine checks. The initial model JSON sets `failure_policy.revise_plan_on_failure` true on the synthesis step only. Production thresholds, prefetch, and the validator’s LLM `max_retries` override were not changed.

**Demonstrated.** `revise_plan_on_failure` is policy-gated, and the parser preserved it on the failing synthesis step. A real failed production synthesis emitted `STEP_FAILED` with `next_action=revise` and the controller entered `REVISING_PLAN`. Production `LLMPlanner::revise_plan` received the LLM-facing existing plan plus the failed-step data. The successful revision kept the original plan id, replaced the active-plan steps in place, and emitted `PLAN_REVISED`. Execution resumed through `retrieve-revised` and `synthesize-revised` and reached `COMPLETED` with `PLAN_COMPLETED`. The failed step remained in the final trajectory `RETRIEVAL->LLM->RETRIEVAL->LLM`. This run produced one past plan at score 1, one combined trajectory, `reflection_count` 0, no `REFLECTION_REPLAN`, and no strategy promotion.

**Distinct from reflection.** The verified reflection path starts after a finished plan scores below 0.6, calls `create_plan` with a `Reflection:` goal, allocates a new plan id, and stores the failed attempt as its own past plan and trajectory before the recovery plan completes. This revision path repairs the same plan id while execution is in progress and does not reflect.

**Observed and not reclassified.** `PLAN_CREATED` state remained `IDLE`, and final `current_index` remained 0.

**Left unchanged.** Frozen or historical text that describes a different revision contract was not rewritten: the MTCP direct-`revise_plan` protocol, the `StepResult` signature in `docs/PLAN.md`, and the Phase 11 trajectory wording in `docs/improvements.md`. `docs/architectural_facts.md` §1 still lists `STEP_RETRYING` with `STEP_FAILED`. This run did not emit `STEP_RETRYING`, and that table was not rewritten.

**Not verified by this check:** revision retry, a rejected revision that keeps the existing plan, `abort_on_failure`, timeout handling, crash/resume, GRAG score quality, and answer quality.

---

## 2026-09-29 — Production failure → reflection → recovery verified

**Status:** End-to-end verified 2026-09-29 for the default failure recovery path. The check is opt-in (`THOTH_SPINE_FAILURE_CHAIN=1`) because it uses the production External embedder. Generation is a deterministic fake. The frozen RETRIEVAL → LLM fixture, goal, and marker are the same as the success-path check.

**Demonstrated.** A schema-generated plan has `revise_plan_on_failure == false`. The verified path is failed execution → trajectory score below 0.6 → `REFLECTION_REPLAN` → `create_plan` → replacement plan → successful recovery. The verified run reflected once at score 0 and reached `COMPLETED`. The failed attempt and the successful attempt were both kept in history and trajectories (`RETRIEVAL->LLM`, scores 0 and 1). Reflection removes the failed plan from `active_plans` only after that history is stored and the recovery plan is persisted. Successful terminal cleanup then removes the recovery active plan. After completion the session has no resumable active plan.

**Repaired.** Reflection previously left the retired failed plan in `active_plans`. After the recovery plan completed, that leftover row could become the resume target. The repair deletes only that retired plan id. It does not delete history.

**Observed and not reclassified.** `PLAN_CREATED` state remained `IDLE`, and `current_index` remained 0.

**Not verified by this check:** the flag-gated `revise_plan` path, timeout handling, crash/resume, GRAG score quality, EGAR lift, and answer quality.

---

## 2026-09-29 — Production cognitive-spine success path verified

**Status:** End-to-end verified 2026-09-29 for the default success path only. The check is opt-in (`THOTH_SPINE_CAUSAL_CHAIN=1`) because it uses the production External embedder. It does not verify failure/revision, reflection, timeout cancellation, crash/resume, GRAG score quality, EGAR lift, or answer quality.

**Designed.** The default cognitive spine is the standard goal loop: a goal enters `ExecutiveController`, `LLMPlanner` builds the plan, `StandardExecutionMode` drives `decide_transition`, `WorkflowEngine` dispatches steps, and success ends in `COMPLETED` with `PLAN_COMPLETED`, active-plan removal, and a typed trajectory. Scientific mode, chat retrieval, and EGAR promotion are separate paths.

**Implemented and exercised.** The opt-in test uses production `LLMPlanner`, `ExecutiveController`, `StandardExecutionMode`, `WorkflowEngine`, `ConstraintChecker`, SQLite `Memory`, and `RAGPipeline` on a temporary database and workspace. Generation is a deterministic fake. Embeddings are External `nomic-embed-text:v1.5`, dimension 768, under `THOTH_EMBED_STRICT=1`. The frozen goal, marker `SPINEQX7F3C`, retrieval query, and `RETRIEVAL` then `LLM` plan fixture were unchanged.

**End-to-end verified** on that run: goal admission in `PLANNING` → parsed production plan (no fallback) → active plan persisted before step events → dense nonzero goal embedding (length 768, norm 1) → context-scoped retrieval returned the marker → the synthesis prompt contained the goal and that marker → both steps `SUCCESS` with no revision or reflection → `COMPLETED` and `PLAN_COMPLETED` → active plan removed → one past plan and one trajectory `RETRIEVAL->LLM`, with no strategy promoted from that single run.

**Verified architecture, not repaired:**

- Default Agent Context retrieval accepts only `session_attachment` chunks owned by the active context. An indexed note is not automatically eligible.
- With ALP flags unset, the live corpus path is `createCorpusDocumentLegacy`: `registerAttachmentOwner` then index. Retrieval uses `Memory::getActiveSessionId()`. ALP document/session links replace that ownership route only when `THOTH_ALP_ENABLED` and `THOTH_ALP_TX_INDEX` are both set.
- An empty scoped retrieval can still be a successful retrieval operation (`retrieval_empty` with a populated index).
- Terminal controller state can become externally observable before the matching `PLAN_COMPLETED` or `PLAN_FAILED` callback. See `architectural_facts.md` §4.

**Observed and not reclassified.** On the verified success run, `PLAN_CREATED` carried controller state `IDLE`, and `current_index` remained 0.

---

## 2026-09-29 — Production EGAR loop closure verified

**Status:** Causal chain verified 2026-09-29. Promotion rule (3 trajectories, mean success ≥ 0.8) and selection floor 0.40 unchanged. Certified E2 Phase E, including `mean_episodic_lift = 0.0` on `n=3_strict_trio`, is unchanged and is not this check.

The production path reached the model-facing planner prompt: completed goals, typed trajectories, pattern extraction, promotion, persistence, a later goal, External `nomic-embed-text` embeddings (dimension 768), cosine `0.53022629` against 0.40, `STRATEGY_INJECTION`, and prompt text `Successful pattern detected: RETRIEVAL->LLM` plus `["RETRIEVAL","LLM"]`. Generation stayed a deterministic fake. GRAG’s local TF-IDF keyword engine is separate; External embed failure falls back to TF-IDF only when `THOTH_EMBED_STRICT` is off. An earlier cosine of 0 came from an empty-vocabulary TF-IDF engine in the test, not from production dense similarity.

`RecordedStep` now persists step type, and `StrategyEngine` no longer drops a trajectory on a null `tool`. Legacy rows without `type` were not backfilled. The loop test remains opt-in (`THOTH_EGAR_LOOP_CLOSURE=1`).

Record: [`EGAR.md`](EGAR.md) §11.

---

## 2026-09-27 — C6.4 Phase 7 plan event order

**Status:** On branch `c6/phase-7` only. Not merged. No official window is open. Planner fallback and strategy threshold are unchanged.

`execute_goal` emits plan reuse and `PLAN_CREATED` before the execution loop starts. A live `/goal` run showed the plan before `STEP_STARTED`, then success on both steps. Decision Tape lines are still emitted only when the controller has an event; planning and synthesis themselves stay quiet.

---

## 2026-09-27 — C6.4 Phase 6 longitudinal analysis

**Status:** Implemented on branch `c6/phase-6` only. Not merged. No official window is open. No live inference. Engine sources are unchanged.

`scripts/c64_longitudinal_analyzer.py` reads prospective window assignments and applies the sealed C6.4 v1.0 scope, denominator, Wilson 95% interval, and trend rules. A first qualifying window is `official_baseline` with `trend=not_evaluable` and `reason=no_prior_window`. The report can record the two-window evidence pair. It does not promote Thoth. C6.3 fixtures and the sealed protocol text are unchanged.

---

## 2026-09-27 — C6.4 Phase 5 prospective window attribution

**Status:** Implemented on branch `c6/phase-5` only. Not merged. No official window is open. No live inference. Trend classification is not implemented.

A window record can be written only with a complete authoritative `c64-env-1` pin and passing mock C3/C5 records for the same git SHAs. `ExecutiveController` attributes a goal when `THOTH_C64_WINDOW_FILE` names an open window and `THOTH_C64_CURRENT_FINGERPRINT` matches the frozen fingerprint. Membership uses `goal_started_at_ms` inclusive `[window_start_ms, window_end_ms]`. Production leaves the window file unset, so no real window is open.

---

## 2026-09-27 — C6.4 Phase 4 successor episodic evaluation

**Status:** Implemented on branch `c6/phase-4` only. Not merged. No live inference. No official window. Historical E2, including `mean_episodic_lift = 0.0` on `n=3_strict_trio`, is unchanged. The old `--full` path still requires Ollama.

`episodic_authoritative_v2` validates a paired E2-01..03 record through `InferenceClient` and accepts a Phase 3 `c64_cohort_fingerprint` without recomputing it. Mock runs cannot be marked authoritative. Provider mismatch and missing identity fail closed. llama.cpp and Ollama stay separate strata.

---

## 2026-09-27 — C6.4 Phase 3 prospective environment identity

**Status:** Implemented on branch `c6/phase-3` only. Not merged. No official window. C6.4 v1.0 protocol text unchanged. Engine sources unchanged; Product pin records checked-out Engine `5b878ff`.

`scripts/c64_environment_identity.py` builds a `c64-env-1` pin and `c64_cohort_fingerprint` from the sealed input set. `evaluation_tier` is supplied separately from `inference.backend_name`. Historical `BenchmarkTier` values are rejected as tiers. `environment_hash` is stored beside the fingerprint and is not an input to it. Retrieval weights and the runtime memory policy (`max_hot_messages`, `max_hot_age_days`, `prune_batch_size`) are digested. Compile-time strategy and plan-reuse thresholds stay inside `basic_agent_git_sha`.

---

## 2026-09-27 — C6.4 Phase 1 instrumentation

**Status:** ✅ Phase 1 only. No official window. Phases 3–8 not started. C6.4 v1.0 protocol text unchanged.

Shared app-log and decision-trace rows that are not C6 candidates no longer count as invalid. Recognized `STRATEGY_INJECTION`, `PLANNER_CONTEXT_ASSEMBLY`, and `memory_consolidation` rows that lack required identity or time fields still fail closed. Planner evidence emitted from `ExecutiveController` carries that goal’s `session_id` on a thread-local log context that is restored after `create_plan`. Historical JSONL rows were not rewritten.

---

## 2026-09-27 — C6.4 v1.0 protocol locked

**Status:** 🔒 **C6.4 v1.0 locked.** Documentation only. No production source, tests, harnesses, fixtures, or historical C6.3 artifacts were changed. No official window was opened. Phases 1–8 are not started.

Prospective longitudinal contract: [`C6_phase4_protocol.md`](C6_phase4_protocol.md). `protocol_version` `C6.4 v1.0`. `metric_schema_version` `1.0`. `environment_schema_version` `c64-env-1`. This repository does not assign a separate protocol-file hash.

A first qualifying window with no qualifying prior is `official_baseline`, with `trend=not_evaluable` and `reason=no_prior_window`. Promotion requires two official windows in total: that baseline, then one `official_longitudinal` window that uses it as the prior, plus an owner-signed record. C6.3 v0.2.1 stays sealed. No official C6.3 window was collected.

---

## 2026-09-27 — ALP1 certified

**Status:** **ALP1 CERTIFIED — 2026-09-27.** Documentation seal after the verification campaign. No production source changes in this seal.

Certified product baseline `e5d5e24e877931165593ca67693445d47f824abe`. Engine `a308ef493cb2a1ccdb4c59c898bb068575941803`. G0 and G2a passed on parent `ab969f60924c2552d5ab84a20251f17b42fe9a48` (`alp_g_report.json` timestamp `2026-09-27T19:23:59Z`). G3 remains **VERIFIED**. G2b remains **SUPERSEDED/CLOSED** and was not marked PASS. Same-session `link_only` after X passed. Accepted force-replace commit passed. INV-11 HTTP 409 `revision_in_flight` passed in test commit `ad34c3ed2e7f37522ae72edb5f91b538ebe17c93` (`testAlpRevisionInFlightRejectsSecondAccept`). That test commit is not a new product baseline.

This seal does not complete Timeout Phase B, optional R3/R4 GUI sign-off, deferred CSG-A automatic retrieval, or unlocked DWP work.

Record: [`ATTACHMENT_LIFECYCLE_PROTOCOL.md`](ATTACHMENT_LIFECYCLE_PROTOCOL.md) § ALP1 Certification Record.

---

## 2026-09-27 — GUI restoration R6 closed

**Status:** **R6 CLOSED.** Documentation only. No source or test changes. Phase 0 was not re-run. G3 was not re-run. Deferred CSG-A.4 automatic retrieval was not tested.

R6-04 was the only still-current criterion without direct verification after the 2026-09-27 audit. Targeted Plan Execution observation on isolated workspace `/tmp/thoth-r6-04-gui`, GUI PID `105077`:

- `r6-04-goal-20260927`, persisted `active_goal` `R6-04 persisted goal alpha` → `Active Goal: R6-04 persisted goal alpha`, `State: Session (chat retrieval)`, no step rows
- `r6-04-nogoal-20260927`, empty `active_goal` → `Active Goal: None`, `State: Idle`, column headers only

The other R6 findings keep the dispositions in [`GUI_RESTORATION_PROTOCOL.md`](GUI_RESTORATION_PROTOCOL.md) § Phase R6 Closeout. The 2026-07-24 Phase 0 record stays historical. G3 remains **VERIFIED** against `e5d5e24`. G2b remains **SUPERSEDED/CLOSED**. Full ALP1 remains unsigned. Timeout Phase B remains separate unfinished implementation. Optional R3 and R4 GUI sign-off remain open.

---

## 2026-09-27 — ALP-G G2b superseded/closed

**Status:** **G2b — SUPERSEDED/CLOSED.** Documentation only. No source or test changes. The obsolete manual EGAR procedure was not executed and did not pass.

The 2026-09-13 owner deferral stands as history. Local Note **X** no longer preserves the session link (ALP amend 2026-09-10, parent `ba61069`). Still-valid G2b obligations are covered by the sealed G3 record (product baseline `e5d5e24`) and the committed tests named in [`ATTACHMENT_LIFECYCLE_PROTOCOL.md`](ATTACHMENT_LIFECYCLE_PROTOCOL.md) § ALP-G G2b Superseded Closeout. G3 remains **VERIFIED**. This entry does not change the G3 certification record and does not certify full ALP1.

---

## 2026-09-27 — ALP-G G3 certified

**Status:** ✅ **G3 VERIFIED.** Documentation only. No source, test, Docker, volume, or corpus changes in this seal.

One coherent manual G3 run against parent `e5d5e24e877931165593ca67693445d47f824abe` and Engine gitlink `a308ef493cb2a1ccdb4c59c898bb068575941803`. Isolated Engine `thoth-g3-engine` `692169b9ac18` on `http://127.0.0.1:8091`, image `thoth-engine:local` `sha256:98da282ca45485728b55042b3eb1b297da914e9143f8f7c270ee9d08121ad2b4`. GUI workspace `/tmp/thoth-g3-gui-e5d5e24-final`. Session `session-1790528962216-c4f8a4c1`. PIDs `74422` then `80181`.

G3-1 through G3-7 passed, including the side-note **X** lifecycle and the positive/negative retrieval pair (`req-1790530424803-0`, `req-1790530728467-1`).

`G3-3 criterion corrected before this run: single-candidate no_op uses the documented auto-select path; chooser-only label is not required.`

This seal does not sign G2b and does not claim full ALP1 certification. G2b remains the 2026-09-13 owner deferral.

Record: [`ATTACHMENT_LIFECYCLE_PROTOCOL.md`](ATTACHMENT_LIFECYCLE_PROTOCOL.md) § ALP-G G3 Certification Record.

---

## 2026-09-25 — GUI Restoration R5 verified

**Status:** ✅ Verified. Documentation only. No source, test, Docker, volume, or corpus changes.

Live Remote GUI checks on 2026-09-25 against Engine `/version` `{"engine":"0.2","git":"unknown","protocol":"v1"}`, container `thoth-thoth-engine-1` (`4dc93c83cdaa`), image `thoth-engine:local` `sha256:1f625454c661353f4edbdc9356ad1f77453ff37b22e1b651ce28d05f804ab8c1`. Parent `dd4c24f520e1ab253f19e4d4867620f2d6a15e95`. Engine gitlink `a308ef493cb2a1ccdb4c59c898bb068575941803`.

**R5 VERIFIED.** V1–V5 and V8 passed. V6 helpers were present and were not re-executed. V7 was not required. `HOWTO.md` was in the Engine inventory and was absent from the observed scope, candidate set, and grounded set. Session A `session-1789096382966-5978ca5f` / `req-1790391699780-3` cleared when session B `session-1788628805319-1bc0b0a8` was selected. Follow-up `req-1790391883509-4` for A while B was current was logged `active=NO` and was not shown on B’s panel.

Record: [`GUI_RESTORATION_PROTOCOL.md`](GUI_RESTORATION_PROTOCOL.md) § Phase R5 Verify Record. R6 closeout was not part of this seal.

---

## 2026-09-25 — Documentation status reconciliation

**Status:** ✅ Docs only. No feature, scoring, retrieval, or test changes.

Reconciled status text with `main` at `de6811b` and engine gitlink `a308ef4`.

- Shipped Decision Tape uses committed `EventType`s only. September 12 `COGNITION_STAGE` / `STRATEGY_INJECTION` / `TRAJECTORY_INJECTION` draft rows below are marked superseded. They were never committed to `controller_event.h`. The Phase 2b test names in that draft (`testPhase2bCognitionStagesBeforePlanCreated`, `testPhase2bAbortDuringPlanningDiscardsCommit`) are not present in `tests/unit_tests.cpp` on this tree. `formatCognitionStageLine` remains in `includes/cognitive_status_display.h` with no callers. It was left in place because this pass does not change code.
- CSG-A automatic cross-restart chat retrieval is deferred (Engine refactor out of that stage). The goal-banner **Run** button is the supported path. The 2026-09-13 A.4 observation stays in the record as history.
- Headers that still said Phase C/D/D5, M1, ALP, or B.4 were waiting were updated to point at the later seal or acceptance without deleting the lock-time wording.
- `docker/seed_rag/AGENTS.md` and `docker/seed_rag/GRAG.md` were aligned so the retrieval corpus does not state the 2026-07-15 snapshot as current truth.

---

Source: previous `docs/improvements.md` and `docs/next_steps.md` plan entries marked completed

## 2026-09-15 — Inference default llama_cpp; backend-neutral test gates

**Status:** ✅ Implemented

Aligned library/test preflight with the Compose/GUI stack:

- Empty `THOTH_INFERENCE_BACKEND` → `llama_cpp`; default URLs `127.0.0.1:8080` / `:8081` (Ollama `:11434` only when backend is `ollama`)
- Full test suite / episodic / chat-RAG / E2 gates use `probeInferenceBackend` / `isInferenceBackendReachable` instead of Ollama `/api/tags`
- `OLLAMA_MODEL` / `OLLAMA_EMBED_MODEL` kept (historical names); documented as API model names for llama-server too
- `OllamaClient` retained; nightly CI forces `THOTH_INFERENCE_BACKEND=ollama` until GGUFs exist on runners

---

## 2026-09-13 — Banner Run goal control

**Status:** ✅ Implemented

The active-goal banner now provides **Run**, which starts or restarts an
executive plan using the already displayed session goal without opening the
Revise dialog. Run and Revise share the same session-identity, optimistic
planning, and `executeGoal` dispatch path. Plain **Send** remains chat-only;
it does not automatically execute the banner goal.

---

## 2026-09-13 — CSG-B manual acceptance; remaining manual status clarified

**CSG-B B.4:** ✅ Operator accepted the `architectural_facts.md` regression
scenario: chat responses were coherent, used RAG files, did not expose retrieval
scaffold, and showed almost no hallucination. The locked CSG-B protocol now
records B.4 as manually accepted.

**CSG-A A.4:** 🔶 Observation on 2026-09-13: the post-restart banner persists and the GUI sends
`active_goal`, but observed chat retrieval does not use it. **Superseded 2026-09-25:** that automatic path is deferred because it needs an Engine refactor. It is not an open integration task. Supported behavior is the banner **Run** button.

**ALP-G:** ⏸️ Full ALP1 certification is owner-deferred. G2b/G3 manual operator
sign-off has not been performed; the existing automated harness remains available.

---

## 2026-09-12 — Observability right-column notebook (tabs)

**Status:** ✅ Implemented

**Problem:** Stacked independent AUI panes on the right crushed/hid panels; no reliable column scroll. User wanted full height per panel (like System State tabs) while staying on the right.

**Changes:**
- Single right AUI pane `Observability` → `wxNotebook` tabs: Cognitive State, Plan Execution, GRAG Diagnostics, Strategy Engine
- Each tab gets full column height (inner list/tape scroll + wheel)
- Future panels = new tabs; bottom System State notebook unchanged
- `architectural_facts.md` §8 / `AGENTS.md` updated

---

## 2026-09-12 — GTK-1 Observability AUI geometry (dual column + sash room)

**Status:** ✅ Implemented (superseded for layout by Observability notebook above)

**Problem:** Four panes stacked on one Right dock (large MinSize) crushed to 1px → `GtkScrolledWindow` negative height / pixman invalid rect; vertical sashes dead; no outer scroll column.

**Changes:**
- Right Observability: **two columns** (`Row(0)` Cognitive+Plan, `Row(1)` GRAG+Strategy)
- Observability MinSize **220×100**; larger BestSizes; default frame **1280×900** (min 1100×750)
- System State bottom MinSize **200** (was 300) to leave vertical room for sashes

---

### 2026-09-12 — Day rollup (Cognitive GUI + GTK + AUI)

| Item | Status |
|------|--------|
| Cognitive State panel (decision tape) | ✅ |
| Phase 1 optimistic “Planning started” + Phase 2a `COGNITION_STAGE` schema | Recorded 2026-09-12; **superseded 2026-09-25** — those event types are not in the committed engine |
| Phase 2b live mid-plan stages (unlock / epoch / planner progress) | Recorded 2026-09-12; **superseded 2026-09-25** with the uncommitted event-type draft |
| Engine image rebuild for remote live stages | ✅ (ops) |
| GTK-0 Class A–D hardening (buttons, mins, FitInside defer) | ✅ (partial; nested B/C remained until AUI) |
| Observability → top-level AUI panes; tape → `wxTextCtrl` | ✅ (hosting → notebook) |
| GTK-1 dual-column right AUI + sash room | ✅ superseded by notebook |
| Observability right `wxNotebook` (4 tabs, full height) | ✅ |
| Bottom System State notebook | unchanged (held) |

---

## 2026-09-12 — Observability panels → top-level AUI (post-GTK-0)

**Status:** ✅ Implemented

**Problem:** Nested Observability collapsibles under a right `wxScrolledWindow` caused GTK Class B/C scrollbar assertions and limited independent resize. User requirement: panels stay visible (no collapse-to-hide).

**Changes:**
- Cognitive State, Plan Execution, GRAG Diagnostics, Strategy Engine registered as **top-level AUI panes** (`CloseButton(false)`)
- Removed right Observability `wxScrolledWindow` host + `DeferRightSidebarFit`
- Cognitive decision tape: `wxListBox` → read-only `wxTextCtrl`
- Bottom **System State** notebook unchanged (explicitly held)
- Docs: `architectural_facts.md` §8, `AGENTS.md` (left-sidebar `AddCollapsiblePane` only), `GUI_RESTORATION_PROTOCOL.md` pointer

---

## 2026-09-12 — GTK layout warning hardening (Classes A–D)

**Status:** ✅ Implemented (Class A improved; nested Class B/C fully addressed by AUI promotion above)

**Problem:** Pre-existing wxGTK stderr noise (`GtkButton` negative content width, `GtkScrollbar` gadget distribute, negative height allocate, `GtkNotebook`/`GtkScrolledWindow` at 1px) — not introduced by Cognitive State Phase 2b. Captured in `logs/chat_send_trace.log`.

**Changes:**
- Goal-banner / Local Note **X** buttons: `wxDefaultSize` (restore theme-aware sizing from 2026-03-26)
- Observability host AUI `MinSize` **150 → 350** (later removed with host); System State bottom notebook `MinSize` **280 → 300**
- Collapsible toggle (left sidebar): `FitInside` + `m_auiManager.Update()` (§8)
- Defer right-sidebar `FitInside` via `CallAfter` (superseded when right host removed)

---

## 2026-09-12 — Cognitive State Phase 2b (live mid-plan COGNITION_STAGE)

**Status:** Recorded 2026-09-12 as implemented. **Superseded 2026-09-25:** `COGNITION_STAGE` is not in committed `controller_event.h`. The shipped Decision Tape is `de6811b`. The behavior paragraph below is the historical draft, not the current contract.

**Behavior (historical draft):** `ExecutiveController` unlocks around plan-reuse search and `create_plan`; `planning_epoch_` + `planning_in_progress_` commit/discard aborted or superseded plans; progress hook on `IPlanner` → live `COGNITION_STAGE` for strategy / trajectory / llm_plan during planning (and reflection). Planner never takes controller `mutex_`.

**Tests:** `testPhase2bCognitionStagesBeforePlanCreated`, `testPhase2bAbortDuringPlanningDiscardsCommit` (`THOTH_PHASE2B_ONLY=1`)

**Note:** Remote Docker Engine must be rebuilt to surface live stages in the GUI (done same day).

---

## 2026-09-12 — Cognitive State Phase 1 + 2a (optimistic Planning + COGNITION_STAGE schema)

**Status:** Phase 1 optimistic “Planning started” remains part of the shipped tape. **Phase 2a `COGNITION_STAGE` schema is superseded 2026-09-25** — that event type was not committed. See the reconciliation entry at the top of this log.

**Phase 1:** Goal submit (`/goal`, Run Goal, Revise Goal) immediately paints **Planning started** on the Cognitive State panel (clears prior tape); consecutive duplicate Engine echo is suppressed; paint forced before deferred `RefreshAllPanels`.

**Phase 2a:** `EventType::COGNITION_STAGE` + SSE map; display helpers for stage/phase started|finished (planning, plan_reuse, trajectory, strategy, llm_plan); timeline capacity 24; step lines prefer description; unit tests extended.

---

## 2026-09-12 — GUI cognitive-state panel (goal / executive decision tape)

**Status:** ✅ Shipped panel. Hosting later moved to the Observability notebook. **2026-09-25:** the bullet that says the Engine emits `STRATEGY_INJECTION` / `TRAJECTORY_INJECTION` as controller events describes the uncommitted draft. The committed tape uses `PLAN_REUSE_INJECTION`, step events, `REFLECTION_REPLAN`, `STATE_CHANGED`, and related types in `controller_event.h`. `STEP_FAILED` does carry `next_action` and `timeout_ms`.

**Problem:** During `/goal` runs, operators only saw chat “Waiting for Engine…” / thin status lines — not live cognitive decision points (trajectory/strategy inject, plan context, step revise vs fail, reflection score).

**Behavior:**

- **Cognitive State** panel: current phase + decision tape (capacity 24; originally right-sidebar collapsible, now top-level AUI)
- Distinct from chat-turn waiting chrome (conversation HTTP); goal events still must not blank an owned chat turn
- Session-scoped: chat switch clears panel + executive strip
- Engine now always emits plan-reuse (including miss), `STRATEGY_INJECTION` / `TRAJECTORY_INJECTION` (hit and miss), `STEP_FAILED.next_action`, terminal `trajectory_score`, and `STATE_CHANGED` on revise

**Thresholds (display from events / headers — semantics unchanged):** strategy floor 0.40, reflection 0.6, trajectory inject floor 0.55

**Delivered:** `CognitiveStatusPanel`, `cognitive_status_display.h`, Engine event promotions + SSE map, unit test `testCognitiveStatusDisplayHelpers`

---

## 2026-09-11 — Late Engine success paints transcript (watchdog unlock-only)

**Status:** ✅ Implemented

**Problem:** Slow chat turns (>3 min) unlocked Send via watchdog, marked the turn terminal, then ignored Engine success — reply existed on Engine but GUI stayed blank until restart.

**Delivered:**

- Watchdog / Esc: unlock Send **without** dropping `request_id` or terminal-failing the turn (`UnlockSendKeepInFlightTurn`)
- Watchdog timeout **900s** (aligned with chat HTTP)
- Late success still refreshes originating session; second GET verify attempt
- Optimistic local **user** bubble on Engine send so chat isn’t only “Waiting for Engine…”

---

## 2026-09-11 — Chat-turn status chrome (Engine success ≠ transcript visibility)

**Status:** ✅ Implemented

**Problem:** Long Engine chat turns could clear “Agent thinking…” while the transcript was still blank — HTTP success arrived before the assistant row was visible (or refresh raced), so the UI looked finished with no reply.

**Behavior (what you see):**

- After Send: **Waiting for Engine… (elapsed)** while the turn is in flight
- After Engine success: **Loading reply…** until that turn’s assistant text appears in the originating session
- Then chrome clears; if the reply never appears after one short retry → explicit failure status
- Send blocked while a reply is in progress: **Waiting — another reply is in progress.**
- Goal/executive events do not blank an owned chat turn

**Delivered:** `includes/chat_turn_ui_status.h`, MainFrame owner + refresh/verify/retry, unit tests `testChatTurnUiStatusHelpers`

---

## 2026-09-10 — Raise chat prompt budget (stop RAG truncation)

**Status:** ✅ Implemented

**Problem:** Chat RAG retrieved ~10k chars of `completed_improvements_log.md` (correctly ranked) but `PromptFactory` truncated injection to ~500 chars because `maxContextLength = max_tokens * 4` → **2048** chars. Model never saw “Test Suite Expansion”.

**Delivered:**

- `Config::chat_max_context_chars` default **16384** (JSON load/save); decoupled from `max_tokens`
- `CommandProcessor::syncPromptConfig` uses `chat_max_context_chars`
- `PromptFactory::PromptConfig::maxContextLength` default **16384**
- `docker-compose.yml` llama-server `-c` **8192** (`LLAMA_CHAT_CTX`, was 2048)

**Ops:** Rebuild Engine image; recreate `llama-server` + `thoth-engine` so n_ctx and new binary are live.

---

## 2026-09-10 — ALP amend: Local Note X unlinks session + Send reset

**Status:** ✅ Implemented

**Problem:** After removing a Local Note and re-adding the same file, **Send to Engine** stayed disabled (`no_op` excluded from picker) while the chat still retrieved the document via a **persisting session link**.

**Protocol amend:** `ATTACHMENT_LIFECYCLE_PROTOCOL.md` ALP1 P0 — Local Note **X** now removes the **session↔document link** for the active chat (document/storage/chunks unchanged). Re-add + Send restores via `link_only`. Picker also treats `no_op` as eligible (“Already on Engine — confirm”).

**Delivered:**

- `DocumentRegistry::removeSessionLink` + `IndexManager::unlinkSessionDocument`
- Engine `POST /v1/rag/session-links/remove` (`CorpusCreate::kHttpPathSessionLinkRemove`)
- GUI/Remote/Local backends + `AgentInterface::unlinkSessionDocument`
- MainFrame Local Note **X** → unlink + reconcile / Send chrome refresh
- `isPickerEligibleAction` includes `no_op`
- Unit tests: `testAlpFLocalNoteDeleteUnlinksSession`, picker/`EGAR` lifecycle updates

**Ops:** Rebuild **Engine image** and **GUI** so unlink HTTP is live; restart Engine container after deploy.

---

## 2026-07-30 — CSG-B chat response regurgitation handling

**Status:** ✅ B.1–B.3 implemented · B.4 manual verify pending at the time of this entry. **Later:** B.4 accepted 2026-09-13 (see the entry above).

**Protocol:** [`CHAT_RESPONSE_REGURGITATION_PROTOCOL.md`](CHAT_RESPONSE_REGURGITATION_PROTOCOL.md)

**Delivered:**

- Prompt anti-regurgitation rules + refined grounding (`chat_prompt_config.h`, `prompt_factory.cpp`)
- Layer 1 scaffold assess + Layer 2 answer-quality assess + chunk sanitize (`chat_generation_safety.{h,cpp}`)
- Quality-gated regurgitation retry (one max) + generation diagnostics (`regurgitation_retry_reason`, `retry_due_to_regurgitation`, etc.)
- Unit tests: `testCsgB*` suite; all `thoth-core-tests` pass

**Out of scope preserved:** retrieval ranking, GRAG scoring, CSG-A, `formatChunkForPrompt` unchanged.

**Manual verify (B.4):** Reproduce `architectural_facts.md` query via Engine/GUI — expect concise conversational prose, not scaffold or pasted chunk collage.

---

**Status:** 🔶 Automated gates shipped; **full ALP1 certification pending G2b/G3 operator sign-off**

**Delivered:**

- `scripts/alp_g_verify.sh` — `preflight` (forbidden-source guard), `gate` (G0+G2a), optional `engine` (G1)
- `scripts/alp_egar_lifecycle_verify.sh` — EGAR lifecycle G2a (isolated workspace)
- `agent_workspace/alp_certification/alp_g_report.json` — certification artifact template
- `docker/alp.env.example` + `docker/README.md` item **19** (G2b/G3 manual checklist)
- ALP-G safety review in `docs/ATTACHMENT_LIFECYCLE_ALP1_IMPLEMENTATION_PLAN.md`
- G2a strengthened: registry invariants + ALP-F session A/B retrieval isolation

**Automated minimum:** `./scripts/alp_g_verify.sh gate`

**Full certification requires:** G2b EGAR GUI scenario + G3 reconcile smoke (README item 19) + operator field in report + log update.

---

| Track | What shipped | Status |
|-------|----------------|--------|
| **Embedding — llama.cpp** | Dedicated `llama-embed-server`; startup embed probe; compose/docs Phase C–D | ✅ 2026-07-25 — see entry below · `docker/README.md` |
| **GUI Restoration R2** | Engine indexing honesty: COMPLETE metadata, corpus `failed`, minimal GUI | ✅ 2026-07-21 — `docs/GUI_RESTORATION_PROTOCOL.md` · `docs/ENGINE_EVENTS.md` |
| **GUI Phase 12A** | Graph statistics resource API (singleton) | ✅ 2026-07-21 |
| **GUI Phase 11** | Research resource read APIs (Strategies, Trajectories, Episodes) | ✅ 2026-07-21 |
| **GUI Phase 10** | Conversation / session authority (Engine owns conversation) | ✅ 2026-07-20 |
| **GUI Phase 9** | Corpus document creation (Send to Engine) | ✅ 2026-07-20 |
| **GUI Phase 8** | Engine corpus listing (corpus document model) | ✅ 2026-07-20 |
| **GUI Phase 7** | Operation result honesty (one-outcome rule) | ✅ 2026-07-20 |
| **GUI Phase 6** | SSE resilience (reconnect state machine) | ✅ 2026-07-20 |
| **GUI Phase 5** | Progress reporting discipline (backend signals only) | ✅ 2026-07-19 |
| **GUI Phase 4** | Decision summary resource (Explain Plan only) | ✅ 2026-07-19 |
| **GUI Phase 3** | Backend authority for cognitive diagnostics (D11) | ✅ 2026-07-19 |
| **GUI Phase 2** | Mode banner · `BackendCapabilities` · panel presentation states | ✅ 2026-07-19 |
| **GUI Phase 1** | Remote RAG honesty (Option A; no fake indexing) | ✅ 2026-07-19 |
| **GUI Phase 0** | Client/server ownership freeze (`GUI_integration.md`) | 🔒 2026-07-19 |
| **B1 Phase 1** | Candidate `b1_v1` membership + Selection Audit + Corpus Manifest | ✅ Candidate 2026-07-19 (not frozen) |
| **B1 Phase 0** | Publication benchmark protocol lock | 🔒 2026-07-19 (superseded methodology → v1.1) |
| **G1e Phase 4** | KEEP@−0.05 → production `trajectory: -0.05`; tuning paused open | ✅ 2026-07-19 |
| **G1e Phase 3b** | `−0.30` magnitude probe + win-rate early-stop | ✅ 2026-07-19 |
| **G1e Phase 3** | Authoritative polarity runs `{−0.05,−0.10,−0.20}` | ✅ 2026-07-18 |
| **G1e Phase 2 execute** | Operational preflight (ollama External; `fork=g1e`) | ✅ 2026-07-18 |
| **G1e Phase 2 checklist** | Preflight contract locked (v1.1) | 🔒 2026-07-18 |
| **G1e Phase 0–1** | Polarity protocol lock + harness `--wt` allowlist | ✅ 2026-07-18 |
| **G1d close-out** | A0→D; terminal **DROP**; `w_t=0.0` | ✅ 2026-07-18 |
| **G1d Phase C TUNE** | Micro-runs `w_t∈{0.05,0.1}`; harness `--wt` | ✅ 2026-07-18 |
| **G1d Phase B** | Authoritative ~30-case ablation (`ollama` External) | ✅ 2026-07-18 |
| **G1d Phase A** | Operational preflight (ollama External path) | ✅ 2026-07-18 |
| **G1d Phase A0** | Backend-neutral probe / env_hash / harness labels | ✅ code 2026-07-18 |
| **G1d close-out protocol** | A0→D contracts | 🔒 G1d-CO v1.2 |
| **M4 range restore** | Replay + rehydrate per protocol | ✅ 2026-07-18 |
| E2 Phase E | Empirical certification v0.1 (`n=3_strict_trio`, lift=0.0) | ✅ 2026-07-09 |
| C6.4 | Prospective longitudinal protocol | 🔒 C6.4 v1.0 — 2026-09-27. Not implemented. No window opened |
| C6.3 | Longitudinal track C6.3-01–06 | ✅ 2026-07-11 |
| Containerization A–E | Portable runtime / inference / consolidation prerequisites | ✅ 2026-07-12 |
| Plans F–I | Engine HTTP/SSE, Compose packaging, smoke | ✅ 2026-07-13–14 |
| Plans J–L + K Phase 1 | Hybrid docs, remote GUI client, timeouts/goals honesty, engine RAG ownership/seed | ✅ 2026-07-14–16 |
| Plan M | Grounded chat RAG (floor, greeting skip, cue B); stops later revised by N | ✅ 2026-07-16 |
| Plan N N0–N6 | Chat generation safety (sanitize, soft-empty, empty stops, source_span, CP wire) | ✅ 2026-07-17 |
| Plan N5 | GRAG diagnostics display honesty (Final Score float; Alpha N/A chat) | ✅ 2026-07-18 |

Commits (parent): `f005e25` … `e08341e`. Submodule: Plan N `405c144`; M4 `99c522f`.

Detail entries below remain the chronological source of truth; this table is the operator index.

---

---

---

### Embedding — llama.cpp dedicated embed server ✅ (2026-07-25)

**Context:** Compose stack had chat-only `llama-server` (HTTP 501 on `/v1/embeddings`); embeddings silently fell back to TfIdf during indexing. LLM already on `llama_cpp`; embeddings needed a separate llama.cpp service per Plan H adapter design.

**Delivered (Phase A — ops):**

| Item | Work |
|------|------|
| **Compose** | `llama-embed-server` — `-m` embedding GGUF, `--embeddings`, port **8081** |
| **Engine env** | `THOTH_EMBED_BASE_URL=http://llama-embed-server:8081`; `depends_on` both llama services |
| **Model** | `LLAMA_EMBED_MODEL` path (default `/models/nomic-embed-text.gguf`) on shared `llama-models` volume |
| **Re-index** | `./docker/seed-workspace.sh` documented; indexes built during embed failure must be rebuilt |

**Delivered (Phase C — observability, no GRAG/retrieval changes):**

| Item | Work |
|------|------|
| **Startup probe** | `logEmbeddingStartupProbe()` — `[Thoth] embed_probe=ok\|failed … dimension=768` |
| **Embed logging** | `embedExternal()` failures logged (parity with `embedBatch`) |
| **Strict mode** | `THOTH_EMBED_STRICT=1` — no silent TfIdf fallback (batch throws; single returns empty) |
| **Dimension guard** | Reject/warn when external vector size ≠ `getDimension()` (768) |
| **Config env** | `OLLAMA_EMBED_MODEL` / `THOTH_EMBEDDING_MODEL` → `config.embedding_model`; `OLLAMA_MODEL` → `llm_model` |
| **Tests** | `testConfigEnvironmentOverrides` |

**Delivered (Phase D — docs):**

| Item | Work |
|------|------|
| **docker/README.md** | Dual-server topology, GGUF setup, embed verify curl, re-index checklist, env table |
| **GETTING_STARTED.md** | Port map (`8090` engine vs `8080`/`8081` inference), embed env vars, strict mode |
| **docker/smoke.sh** | `wait_full_healthy` includes `llama-embed-server` |

**Explicitly unchanged:** GRAG scoring, retrieval algorithms, `EmbeddingEngine` method enum / architecture; **Ollama client retained** for transitional/host-native use.

**Key files:** `docker-compose.yml`, `docker/README.md`, `docker/smoke.sh`, `external/basic_agent/src/runtime_bootstrap.cpp`, `external/basic_agent/src/embedding_engine.cpp`, `external/basic_agent/src/config.cpp`, `tests/unit_tests.cpp`

**Verification:** `docker compose up -d --build thoth-engine` → `embed_probe=ok backend=llama_cpp … dimension=768`; embed POST to `:8081/v1/embeddings` returns 768-float vector; indexing without `Falling back … TfIdf` in logs; `thoth-core-tests` green.

---

### GUI — Phase 12A implemented ✅ (2026-07-21)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 12A — Graph Statistics Resource API.

**Delivered:** `graph_statistics.h` · singleton resource (`schema_version`, Engine-assigned `generated_at`, optional advisory `session_id`, `statistics` payload) · `GET /v1/graph/stats` · `graph_stats` on `/ready` · `getGraphStatisticsResource` on plugin/runtime · Remote `fetchGraphStatisticsResource` · MainFrame/GraphPanel D14 four-state refresh · Empty = valid zero nodes/edges · `testGuiPhase12AGraphStatistics` · `testEngineHttpGraphStatsEndpoint` · docker smoke item 18.

**Next:** Phase 12B placeholder — own Analyze → Refine → Lock cycle.

### GUI — Phase 12A locked 🔒 (2026-07-21)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 12A — Graph Statistics Resource API.

**Locked:** **Engine owns graph state and statistics** — singleton resource (not collection) · `schema_version` · **Engine-assigned** `generated_at` · optional advisory `session_id` · **`supportsGraphStats`** · D14 four states when live · **Empty** = valid resource, no meaningful graph data (≠ Error, ≠ `{}`) · GUI never caches or reconstructs locally · **12B independence** — Phase 12A assumptions do not constrain 12B.

**Next:** ✅ implemented 2026-07-21 — see entry above.

### GUI — Phase 11 implemented ✅ (2026-07-21)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 11 — Research Resource Read APIs.

**Delivered:** `research_resources.h` · collection envelope (`schema_version`, `items`, opaque `next_page`, `total_items`) · `GET /v1/research/strategies` · `/trajectories` · `/episodes` · `/ready` tokens · `supportsStrategies`/`supportsTrajectories`/`supportsEpisodes` from Remote `/ready` · `listStrategies/listTrajectories/listEpisodes` on plugin/runtime · Remote `fetchResearchCollection` (errors → Error, not `[]`) · **`getEpisodes()`** rename · MainFrame D14 four-state refresh · no authoritative GUI research cache · `testGuiPhase11ResearchResources` · `testEngineHttpResearchEndpoints` · docker smoke item 17.

**Next:** Phase 12A ✅ — see entry above.

### GUI — Phase 11 locked 🔒 (2026-07-21)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 11 — Research Resource Read APIs.

**Locked:** **Engine owns research knowledge** — GUI presents via stable versioned resources · mandatory collection envelope (`schema_version`, `items`, opaque `next_page`, `total_items`) · immutable `strategy_id` / `trajectory_id` / `episode_id` · **`getEpisodes()`** (rename from `getEpisodeSteps`) · granular **`supportsStrategies` / `supportsTrajectories` / `supportsEpisodes`** · **D14** four states (Loading/Populated/Empty/Error) when capability live · no authoritative GUI research cache · no SQLite in contract · **not** dependent on Phase 10.

**Next:** ✅ implemented 2026-07-21 — see entry above.

### GUI — Phase 10 implemented ✅ (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 10 — Conversation / Session Authority.

**Delivered:** `conversation_authority.h` · `POST /v1/conversation/sessions` · `POST /v1/conversation/turns` · `GET /v1/conversation/sessions/{id}` · `GET .../summary` · `Memory::getTimedMessages`/`getSummaryForSession` · `conversation` on `/ready` · `supportsConversation` from Remote `/ready` · `createConversationSession`/`appendConversationTurn`/`getConversation`/`getConversationSummary` on Local/Remote/`AgentInterface` · MainFrame Engine-mode send (no optimistic user bubble) · `RefreshSessionConversationFromEngine` · cache-only `chat_sessions.json` in Engine mode · Phase 7 uncommitted failure on append · `testGuiPhase10ConversationAuthority` · `testEngineHttpConversationEndpoints` · docker smoke item 16.

**Next:** Phase 11 🔒 — see entry above.

### GUI — Phase 10 locked 🔒 (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 10 — Conversation / Session Authority.

**Locked:** **Engine owns conversation** — GUI display/navigation only · append user turn (not sync/replace) · assistant turn Engine-internal · create session · get conversation · get summary · **no replace-conversation** · failed send uncommitted (Phase 7) · restart via Engine get · `chat_sessions.json` cache not truth · **`supportsConversation`** via `/ready`.

**Next:** ✅ implemented 2026-07-20 — see entry above.

### GUI — Phase 9 implemented ✅ (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 9 — Corpus Document Creation.

**Delivered:** `corpus_create.h` · `POST /v1/rag/documents` · `IndexManager::createCorpusDocument` (atomic write + async INDEXING_*) · `ingest` on `/ready` · `supportsIngest` from Remote `/ready` · `createCorpusDocument()` → `OperationResult` on Local/Remote/`AgentInterface` · MainFrame **[Send to Engine]** (explicit; no auto-ingest on drop) · acceptance ≠ SSE indexing · corpus refresh on accept · `testGuiPhase9CorpusCreate` · `testIndexManagerCreateCorpusDocumentAtomic` · `testEngineHttpCreateDocumentEndpoint` · docker smoke item 15.

**Next:** Phase 10 ✅ — see entry above.

### GUI — Phase 9 locked 🔒 (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 9 — Corpus Document Creation.

**Locked:** **Create corpus document** (not upload/multipart contract) · add only — no delete · explicit **[Send to Engine]** · Engine owns id/filename/storage/chunking/atomicity · **OperationResult** acceptance · **SSE** indexing (separate) · **`supportsIngest`** via `/ready` · document lifecycle: Local Note → Accepted → Indexing → Indexed/Failed → Available.

**Next:** ✅ implemented 2026-07-20 — see entry above.

### GUI — Phase 8 implemented ✅ (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 8 — Engine Corpus Listing.

**Delivered:** `corpus_documents.h` · `GET /v1/rag/corpus` · `IndexManager::listCorpusDocuments` · `supportsCorpusList` · `listCorpusDocuments()` on backends + `AgentInterface` · MainFrame **Engine Corpus** + collapsed **Local Notes** · Loading/Empty/Unavailable · `testGuiPhase8CorpusDocuments` · `testEngineHttpCorpusEndpoint` · docker smoke item 14.

**Next:** Phase 9 ✅ — see entry above.

### GUI — Phase 8 locked 🔒 (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 8 — Engine Corpus Listing.

**Locked:** Corpus **document model** (not filesystem listing) · normative: Engine owns corpus model; GUI presents; GUI never derives from local fs · `id`/`name`/`indexed_at`/`status`/optional `chunk_count` · **`supportsCorpusList`** · Engine Corpus + collapsed Local Notes · Loading / Empty / Unavailable distinct · Phase 4 resource pattern.

**Next:** ✅ implemented 2026-07-20 — see entry above.

### GUI — Phase 7 implemented ✅ (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 7 — Operation Result Honesty.

**Delivered:** Transport-agnostic `OperationResult` on all user-initiated ops (chat, goal, pause, resume, abort) · Local + Remote backends · `AgentInterface::onOperationComplete` · MainFrame `HandleOperationComplete` with Phase 6 correlation + UI severity (status bar / panel / modal) · removed premature pause/resume/abort success chrome · `testGuiPhase7OperationResultHonesty` · docker smoke item 13.

**Next:** Phase 8 ✅ — see entry above.

### GUI — Phase 7 locked 🔒 (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 7 — Operation Result Honesty.

**Locked:** Transport-agnostic **OperationResult** · one-outcome rule (success or failure; never neither/both) · no success before backend confirmation · UI severity (status bar / panel / modal) · Phase 6 correlation (root cause once) · pause/resume/abort/goal/chat on same path.

**Next:** ✅ implemented 2026-07-20 — see implemented entry above.

### GUI — Phase 6 implemented ✅ (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 6 — SSE Resilience (Reconnect).

**Shipped:** `engine_connection_state.h`; `RemoteAgentBackend::sseReconnectLoop` with exponential backoff, `/ready` probes, indefinite Reconnecting until intentional stop; `IAgentBackend::eventStreamSnapshot()`; MainFrame 3-field status + poll timer + degraded controls; GRAG `Last event` footer; `testGuiPhase6EventStreamResilience`; docker smoke item 12.

**Next:** Phase 7 ✅ — see entry above.

### GUI — Phase 6 locked 🔒 (2026-07-20)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 6 — SSE Resilience (Reconnect).

**Locked:** Connection state machine · connection ≠ engine health · simple v1 reconnect · last-event-age · long-outage UX · stale-live invariant.

**Implemented:** see entry above (same day).

### GUI — Phase 5 implemented ✅ (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 5 — Progress Reporting Discipline.

**Shipped:** `includes/progress_source.h` (`ProgressSource`, `mayApplyWorkProgress` / `mayApplyIndexingProgress`, grep checklist); MainFrame removes optimistic Planning… / Syncing… / drop indexing claims; work UI gated via `ApplyWorkActivity` / `ApplyWorkStatus`; host drop never claims indexing (Local waits for INDEXING_*); IndexManager pairs INDEXING_COMPLETED after STARTED on all exits; event→UI map in roadmap; unit test `testGuiPhase5ProgressReportingDiscipline`; docker smoke item 11.

**Next:** Phase 6 ✅ — see entry above. Phase 7 locked 2026-07-20.

### GUI — Phase 5 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 5 — Progress Reporting Discipline.

**Locked:** **D3a** — GUI reflects backend-reported work only; never predicts/simulates/infers progress. Engine → SSE + API responses; Local → Local backend events. Audit all work-implying UI (not indexing alone). Prefer internal `ProgressSource`. Last-event-age deferred to Phase 6. Documented grep regression guard.

**Implemented:** see entry above (same day).

### GUI — Phase 4 implemented ✅ (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 4 — Engine Decision Summary Resource (Explain Plan only).

**Shipped:** `GET /v1/diagnostics/latest-decision`; `diagnostics` on `/ready` capabilities; `decision_summary.h` (`schema_version` v1); `IAgentBackend::getLatestDecisionSummary()` on Local + Remote; Engine `supportsPlanDiagnostics=true`; Explain Plan renders structured Engine fields (D12/D13); Logs still Unavailable under Engine; unit tests `testGuiPhase4DecisionSummary`, `testEngineHttpDiagnosticsEndpoint`.

**Next:** Phase 5 locked separately — implement Phase 5 on approval.

### GUI — Phase 4 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 4 — Engine Decision Summary Resource (Explain Plan only).

**Locked:** Explain-only (no Logs/activity). `getLatestDecisionSummary()` on Local+Remote. Resource-oriented HTTP (not file/tail). Structured JSON with mandatory `schema_version`. D12/D13 — Engine produces diagnostics and owns the presentation model; GUI renders only. Flip `supportsPlanDiagnostics` when live.

**Implemented:** see entry above (same day).

### GUI — Phase 3 implemented ✅ (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 3 — Backend Authority for Cognitive Diagnostics (D11).

**Shipped:** `supportsPlanDiagnostics` on `BackendCapabilities`; `includes/cognitive_diagnostics_authority.h`; `AgentInterface::getLatestDecisionTraceSummary` returns locked Unavailable sentinel when Engine (no host `decision_trace` bytes); Explain Plan dialog title/body with why; Logs tab capability-specific why-copy; unit test `testGuiPhase3CognitiveDiagnosticsAuthority`; docker smoke item 9.

**Audit outcomes (D11):**

| Surface | Outcome |
|---------|---------|
| `decision_trace.jsonl` / Explain Plan | **Gated** — Unavailable + why |
| Logs tab / decision_trace tail | **Gated** (Phase 2 + Phase 3 why-copy) |
| `app_log` | No GUI cognitive view presenting it as Engine truth |
| Executive / plan UI | Event/SSE driven — compliant |
| GRAG diagnostics | Event metadata — compliant (no host-file fallback) |
| Benchmarks | Phase 2 `supportsBenchmarks` — compliant |
| Cached explanations | No separate cache path found |
| `chat_sessions.json` | UI chrome only — not claimed as Engine memory |

**Next:** Phase 4 ✅ (same day).

### GUI — Phase 3 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 3 — Backend Authority for Cognitive Diagnostics.

**Locked:** **D11** — GUI may only present cognitive information obtained from the active backend. Explain Plan Unavailable with why (“does not expose plan diagnostics”). Expanded cognitive-diagnostics audit list. Phase 4 stays separate (honesty before Engine read APIs). `GetDecisionTrace()` unification is future direction only.

**Implemented:** see entry above (same day).

### GUI — Phase 2 implemented ✅ (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 2 — Mode banner, capabilities & panel presentation states.

**Shipped:** Persistent `Backend: Engine` / `Backend: Local` status-bar mode field; `BackendCapabilities` v1 on backends + `AgentInterface::capabilities()`; `SetPresentationState` on Strategy / Trajectory / Experiment / Graph panels; `RefreshAllPanels` D10 gating; Benchmarks menu disabled with in-menu availability status when Engine; Logs Unavailable when `!supportsLogs`; unit test `testGuiPhase2BackendCapabilitiesAndPresentation`; docker smoke checklist items 8–9.

**Next:** Phase 3 ✅ (same day).

### GUI — Phase 2 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 2 — Mode banner, capabilities & panel presentation states.

**Locked:** User-facing `Backend: Engine` / `Backend: Local` (not “Remote”); `BackendCapabilities` v1 matrix; five-state `SetPresentationState` (Loading · Empty · Populated · Unavailable · Error); D10 no capability inference from empty data; Benchmarks menu disabled with in-menu “Available in Local backend”; Unavailable copy without Plan K / roadmap codenames.

**Implemented:** see entry above (same day).

### GUI — Phase 1 implemented ✅ (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 1 — Option A.

**Shipped:** Remote mode keeps host RAG slots as session notes with `(host-only)` labels; never claims Engine indexing; skips `setRagFiles` on drop/import/delete when remote. Helper `includes/remote_rag_honesty.h`; wired in `MainFrame.cpp`; unit test `testGuiPhase1RemoteRagHonestyPolicy`; smoke checklist line in `docker/README.md`. Local indexing path unchanged.

**Next:** Phase 2 ✅ (same day).

### GUI — Phase 1 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) Phase 1 — Remote honesty: stop fabricating indexing.

**Locked:** **Option A** — keep RAG slots as host-only session notes; never claim Engine indexing; skip `setRagFiles` when remote; host-only labels; locked status strings. Call sites: `HandleFileDrop` / Import Corpus, slot delete, `RefreshRagPanel`. Local indexing UX unchanged. No ingest API.

**Implemented:** see entry above (same day).

### GUI — Phase 0 locked 🔒 (2026-07-19)

**Roadmap:** [`GUI_integration.md`](GUI_integration.md) — client/server completion (GUI as presentation client).

**Locked (docs only):** Ownership freeze for thin-client transition — D0 Single Source of Truth; GUI may Display/Request/Cache UI only (may not chunk/retrieve/ground/store/simulate/invent); D5 No Duplicate Logic; Unavailable vs Empty; Ownership Matrix; Appendix A capability matrix; Appendix D quick ownership table. No code. Honesty-first phase order retained.

**Next:** Phase 1 locked separately — implement Phase 1 on approval.

### B1 — Phase 1 Candidate membership ✅ (2026-07-19) — awaiting freeze

**Protocol:** [`B1_PROTOCOL.md`](B1_PROTOCOL.md) **B1 v1.1**.  
**Artifact:** [`baselines/b1_v1_membership_candidate.md`](baselines/b1_v1_membership_candidate.md) (+ [`.json`](baselines/b1_v1_membership_candidate.json)).

**Produced:** Deterministic §6.5 selection → **Candidate b1_v1 Membership** (30 IDs), Selection Audit, Corpus Manifest (SHA-256), summary stats, metadata (`lifecycle=candidate`).

| Check | Result |
|-------|--------|
| Pool → eligible | 100 → 80 (20 removed: non-U/G/T types) |
| Dedup removals | 0 |
| Lex cutoff | 50 |
| Selected | **30** |
| Gap cells | **0** |
| Structure | 5 papers × 6 = 30; 10 U + 10 G + 10 T |

**Selected IDs (lex first-2 per cell):** `U1,U11,G15,G21,T15,T20` (rag); `U13,U18,G12,G14,T13,T18` (react); `U14,U19,G13,G19,T1,T10` (genagents); `U12,U17,G1,G11,T11,T19` (memgpt); `U10,U15,G10,G17,T17,T25` (cot).

**Commits at selection:** Thoth `86f71bb`; basic_agent `df13c98`.

**Not done:** Owner freeze → Frozen membership; Phase 2 wiring; E1 authoritative run; Zenodo.

**Next:** Owner confirms freeze (e.g. “freeze b1_v1”). Until then: candidate only — not citable as frozen suite content.

### B1 — Phase 0 locked 🔒 (2026-07-19)

**Protocol:** [`B1_PROTOCOL.md`](B1_PROTOCOL.md) **B1 v1.0** (methodology later extended to **v1.1** in Phase 1).

**Locked:** Methodology for the **30-case publication benchmark** (structure, objective selection algorithm, freeze/versioning, E1 authority, integrity vs reported metrics, reproducibility). Suite id structure `b1_v1`.

**Superseded for membership status:** Phase 1 Candidate materialized 2026-07-19 — see entry above.

### G1e — Phase 4 ✅ KEEP @ −0.05 (2026-07-19)

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.2** Phase 4.  
**Decision:** **KEEP** production trajectory weight at **`−0.05`** (Phase 3 `run-1784408754379`: 60% B vs A, Δ+0.00516).

**Config / defaults**

| Location | Value |
|----------|--------|
| `agent_workspace/retrieval_config.json` → `trajectory` | **−0.05** |
| `Config::wt` (`config.h`) | **−0.05** |
| `RetrievalConfig::wt` | **−0.05** |
| Empty-T executive zeroing | unchanged (still forces 0 when T empty) |

**Tuning status:** **Paused, not dropped.** Phase 3b left magnitude search open (`−0.40` gated). Owner may resume later under separate approval. Not NO_SCALAR_RESCUE; not F5 handoff.

**G1d relation:** G1d DROP remains the record for **positive** `w_t`. Production polarity weight is a **G1e** supersession.

### G1e — Phase 3b executed ✅ (2026-07-19) — `−0.30` magnitude probe

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.2**.  
**Production:** `trajectory: 0.0` unchanged.

| Item | Value |
|------|--------|
| `w_t` | **−0.30** |
| run_id | `run-1784477417536` |
| B vs A | 8 / 6 (**57.1%**) |
| mean Δ(B−A) | **+0.01406** |
| G1e KEEP | **no** (win % &lt; 60%) |
| Harness label | TUNE† (G1e: Not KEEP) |

†Harness still emits G1d matrix strings.

**Early-stop vs Phase 3 `−0.20` (8/6 = 57.1%):** win rate **equal, not worse** → early-stop **does not fire**. Per v1.2: **do not** run `−0.40` without separate owner approval.

**Lineage note:** `env_hash=7e46b1e7…` differs from Phase 2/3 `116927dd…` because git SHAs advanced (`thoth` `98e87be`, `basic_agent` `fd169e4`). Backend/endpoints/models digest unchanged (`ollama` @ `http://127.0.0.1:11434`, `diagnostic_digest=e33a310d…`).

**Phase 4 candidate:** still **KEEP @ −0.05** (`run-1784408754379`) unless owner revises selection. `−0.30` did not meet KEEP.

**STOP:** Magnitude tuning paused pending owner decision (Phase 4 and/or optional `−0.40`).

### G1e — Phase 3 executed ✅ (2026-07-18) — Checkpoint Phase 3

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.1** Phase 3.  
**Science:** Full `TRAJECTORY_DISAMBIGUATES` bucket (30 cases × arms A/B/C); no `--sample`; no TfIdf; `fork=g1e`.  
**Production:** `trajectory: 0.0` **unchanged** (Phase 4 owns optional config).

**Shared provenance (matches Phase 2):** `env_hash=116927dd257acfdbb51e863831d0e7f0ecd58f7fe3b18fd5d8d27261ea66e460`, `backend=ollama` @ `http://127.0.0.1:11434`, tier `FULL`, `index_hash=89d910caa37e48527747712db42d31d0e7a17204b73a213e1f0ed7a34c363e8d`, 311 chunks.

| `w_t` | run_id | B vs A (excl. ties) | Win % | mean Δ(B−A) | G1e KEEP? | Harness label* |
|-------|--------|---------------------|-------|-------------|-----------|----------------|
| **−0.05** | `run-1784408754379` | 6 / 4 | **60.0%** | **+0.00516** | **YES** | KEEP |
| **−0.10** | `run-1784410045867` | 8 / 6 | 57.1% | +0.00664 | no | TUNE† |
| **−0.20** | `run-1784411288514` | 8 / 6 | 57.1% | +0.01814 | no | TUNE† |

\*Harness still emits G1d matrix strings (`KEEP`/`TUNE`/`DROP`).  
†Under G1e there is **no TUNE branch** — these are **Not KEEP** only.

**Mechanism note:** All three runs have mean nDCG C = A (empty-T ≈ no-weight), so lift when present is from weight × non-empty `T`, not from the weight alone.

**No-scalar-rescue:** **Does not apply** — schedule produced a KEEP candidate at `w_t=−0.05`.

**Recommended Phase 4 decision (pending owner confirm):** **KEEP @ −0.05** as the polarity production candidate (optional config write). Do not adopt −0.10/−0.20 (failed dual KEEP). Do not hand off to F5 via no-scalar-rescue.

**STOP:** Phase 4 (decision log + optional `retrieval_config.json` write) awaits separate owner approval. Production remains `0.0` until then.

### G1e — Phase 2 executed ✅ (2026-07-18) — Checkpoint Phase 2

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.1** operational preflight.  
**Not science:** `--sample 2 --wt -0.05` path confirmation only; Phase 3 required for polarity KEEP/NO_SCALAR_RESCUE.  
**Production:** `trajectory: 0.0` unchanged.

| Step | Result |
|------|--------|
| **1 Backend gate** | `probeInferenceBackend()` → reachable; instantiated backend `ollama` |
| **2 Record** | Sidecar `logs/benchmark_env.latest.json` + `BENCHMARK_ENV`: `backend_name=ollama`, `base_url=http://127.0.0.1:11434`, `embed_base_url=http://127.0.0.1:11434`, `diagnostic_digest=e33a310d…` |
| **3 Corpus / index** | Five research docs; index built; **311 chunks** |
| **4 Path confirmation** | `embedding_method=External`, tier `FULL`; no `THOTH_TRAJECTORY_ABLATION_TFIDF`; `--sample 2 --wt -0.05` exit 0 |
| **5 Provenance** | stdout `backend=ollama fork=g1e tune_wt=-0.05`; JSONL `fork=g1e` (not Phase C TUNE); COMPLETE payload includes `fork`/`tune_wt` |
| **6 Evidence packet** | This entry |

**Persistent artifact check (Phase 2 lineage `run-1784407500480`)**

| Field | Sidecar `logs/benchmark_env.latest.json` | `benchmark_env.jsonl` (`BENCHMARK_ENV`) | Ablation JSONL |
|-------|------------------------------------------|----------------------------------------|----------------|
| `run_id` | ✅ | ✅ | ✅ |
| `env_hash` | ✅ | ✅ | ✅ |
| backend | ✅ `environment.inference.backend_name=ollama` | ✅ same | ✅ top-level `backend=ollama` |
| endpoint | ✅ `http://127.0.0.1:11434` (base + embed) | ✅ same | (via env_hash lineage) |
| tier | ✅ `FULL` | ✅ same | — |
| fork | — | COMPLETE payload `fork=g1e` | ✅ `fork=g1e` |

**Preflight record**

- **timestamp:** ~2026-07-18T20:26Z → 20:45Z (~18 min, mostly External embed index)
- **reachable:** true  
- **backend:** ollama (Ollama version 0.18.0; embed model `nomic-embed-text:v1.5`)  
- **endpoints:** `http://127.0.0.1:11434` (base + embed)  
- **run_id:** `run-1784407500480`  
- **env_hash:** `116927dd257acfdbb51e863831d0e7f0ecd58f7fe3b18fd5d8d27261ea66e460` (same lineage as G1d Phase A/B)  
- **index_hash:** `89d910caa37e48527747712db42d31d0e7a17204b73a213e1f0ed7a34c363e8d`  
- **harness:** `trajectory_ablation_benchmark`  
- **sample note:** 2 ties, indicative DROP — **not** authoritative polarity evidence  

**Checkpoint Phase 2 Conclusion:** All preflight criteria satisfied. Phase 3 may proceed without further infrastructure changes **after separate owner approval**.

**STOP:** Phase 3 remains behind its own owner approval gate (full ~30-case runs at `−0.05` → `−0.10` → `−0.20`; no `--sample`; no TfIdf; backend/`env_hash` lineage must match above). G1e is still **not scientifically executed**.

### G1e — Phase 2 preflight checklist locked 🔒 (2026-07-18) — v1.1

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.1**.

**What locked:** Normative Phase 2 operational preflight checklist (backend gate, provenance record, corpus/index, path confirmation, provenance spot-check, evidence packet). Mirror of G1d Phase A adapted for `fork=g1e`.

**Execution status:** **Phase 2 executed** (ops only). Checklist was locked in v1.1; preflight run logged. **Not scientifically executed** until Phase 3. No probe/sample/bucket science claims from Phase 2.

**Non-claim:** No KEEP / NO_SCALAR_RESCUE / production config change.

**Next:** Owner approval for Phase 3 polarity runs.

### G1e — Phase 0–1 ✅ (2026-07-18) — protocol + harness (STOP before experiments)

**Protocol:** [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md) **G1e v1.0** locked.

**Scope:** Post-G1d polarity fork only. G1d remains ✅ DROP; production `trajectory: 0.0` unchanged. No authoritative bucket runs.

| Phase | Deliverable |
|-------|-------------|
| **0** | Locked protocol; tracking in `cursor_list.md`, `GRAG.md`, `plan_reuse_tuning.md`, `improvements.md` |
| **1** | `isTrajectoryAblationG1eWt` / `isTrajectoryAblationCliWt`; CLI `--wt` accepts `{−0.05,−0.10,−0.20}` + G1d TUNE `{0.05,0.1}`; JSONL/stdout `fork=g1e`; `testG1ePolarityWtAllowlist` |

**Schedule (deferred to Phase 3):** `−0.05` → `−0.10` → `−0.20`. **No-scalar-rescue:** if no KEEP → hand off to F5.

**Next:** Phase 2+ requires separate owner approval.

### G1d — Closed ✅ DROP (2026-07-18) — Phase D

**Protocol:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) **G1d-CO v1.2** Phase D.  
**Methodology:** [`trajectory_ablation_benchmark.md`](trajectory_ablation_benchmark.md) v1.0 — arms/EPSILON/matrix unchanged.  
**Terminal decision:** **DROP** production trajectory weight on the `TRAJECTORY_DISAMBIGUATES` bucket evidence.

| Run | Role | run_id | Key result |
|-----|------|--------|------------|
| Phase B (`w_t=0.2`) | Authoritative | `run-1784399242046` | Δ(B−A)=−0.0138; pairwise 6/6 (50%) → TUNE |
| TUNE `0.05` | Micro | `run-1784401765860` | Δ=−0.0076; B vs A 2/5 → DROP |
| TUNE `0.1` | Micro | `run-1784402971475` | Δ=−0.0164; B vs A 4/6 (40%) → no KEEP |

**Shared provenance:** `env_hash=116927dd257acfdbb51e863831d0e7f0ecd58f7fe3b18fd5d8d27261ea66e460`, `backend=ollama` @ `http://127.0.0.1:11434`, tier `FULL`, 30 cases.

**Rationale:** After locked TUNE path (`w_t ∈ {0.05, 0.1}`), mean Δ(B−A) ≤ 0 and KEEP dual criteria unmet → **DROP**.

**Config:** `agent_workspace/retrieval_config.json` → `trajectory: 0.0` (was 0.2). No scorer/TrajectoryBuilder/F5 code changes.

**Docs:** `plan_reuse_tuning.md`, `GRAG.md`, `cursor_list.md`, `improvements.md` updated. F5 unblocked as decision gate only (implementation still 📋).

**Research caveat:** DROP zeros the *current* positive-weight trajectory contribution; it does not foreclose alternate formulations (calibration, normalization, polarity, F5). Observed mean Δ(B−A): `0.20` −0.014; `0.10` −0.016; `0.05` −0.008 (closer to baseline).

### G1d — Phase C TUNE micro-runs ✅ (2026-07-18) — Checkpoint C-TUNE

**Accepted from Phase B:** **TUNE** (matrix). Follow-up only: `w_t ∈ {0.05, 0.1}`.  
**Harness:** `--wt 0.05|0.1` override (Arm A=0; B/C use tune wt; C empty T). Matrix code unchanged.  
**No** production `retrieval_config.json` change.

| Micro-run | run_id | tune_wt | A/B/C wins | Ties | B vs A | mean Δ(B−A) | Harness decision |
|-----------|--------|---------|------------|------|--------|-------------|------------------|
| 1 | `run-1784401765860` | **0.05** | 0/2/0 | 28 | 2 / 5 (28.6%) | **−0.00763** | **DROP** (win rate < 40%) |
| 2 | `run-1784402971475` | **0.1** | 0/4/0 | 26 | 4 / 6 (40%) | **−0.01638** | TUNE (no KEEP; mean ≤ 0) |

**Shared provenance:** `env_hash=116927dd…` (Phase A/B), `backend=ollama` @ `http://127.0.0.1:11434`, tier `FULL`, 30 cases, `sample_mode=false`, C mean = A mean both runs.

**Phase B reference (wt=0.2):** `run-1784399242046` — Δ=−0.0138, pairwise 6/6 (50%) → TUNE.

**Matrix after micro-runs (locked):** Neither candidate meets KEEP (≥60% wins **and** mean Δ>0). Both have mean Δ(B−A) ≤ 0 after TUNE path → terminal **DROP** for production `w_t`. Not CONSTRUCTION_BUG (majority `C≈A∧B<A` not met).

**Recommended terminal decision (pending owner confirm):** **DROP** — do not keep/tune production trajectory weight from this bucket evidence.

**Checkpoint C-TUNE Conclusion:** TUNE follow-up complete. Phase D (docs + optional config) awaits owner approval of **DROP**; no config write in this phase.

**STOP:** Owner review before Phase D.

### G1d — Phase B executed ✅ (2026-07-18) — Checkpoint B

**Protocol:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) G1d-CO v1.1 Phase B (authoritative run).  
**Methodology:** [`trajectory_ablation_benchmark.md`](trajectory_ablation_benchmark.md) v1.0 — arms/EPSILON/matrix unchanged.  
**Harness decision string is indicative only** — do **not** treat as accepted until Phase C / Checkpoint C.

| Criterion | Result |
|-----------|--------|
| Full bucket | **30 / 30** `TRAJECTORY_DISAMBIGUATES`; `sample_mode=false` |
| No TfIdf | `embedding_method=External`; tier `FULL` |
| Exit | 0 (~23 min wall: 18:05:51Z → 18:29:09Z UTC) |
| Lineage vs Phase A | Same `env_hash`, backend `ollama`, endpoints `http://127.0.0.1:11434`; **new** `run_id` |

**Authoritative provenance**

- **run_id:** `run-1784399242046`  
- **env_hash:** `116927dd257acfdbb51e863831d0e7f0ecd58f7fe3b18fd5d8d27261ea66e460` (matches Phase A)  
- **index_hash:** `89d910caa37e48527747712db42d31d0e7a17204b73a213e1f0ed7a34c363e8d`  
- **backend:** `ollama` @ `http://127.0.0.1:11434` (sidecar `environment.inference.*`)  
- **chunks:** 311  
- **log:** `logs/trajectory_ablation_benchmark.jsonl`  

**Results (harness summary — not yet Phase C accepted)**

| Metric | Value |
|--------|-------|
| A / B / C wins | 0 / **6** / 0 |
| Ties | 24 |
| B vs A (non-tie pairwise) | 6 / 6 |
| mean nDCG A / B / C | 0.441745 / 0.427969 / 0.441745 |
| mean Δ (B−A) | **−0.013776** |
| Harness `decision` | **TUNE** — B win rate ≥ 40% but KEEP dual criteria not met |
| Arm C vs A | mean C = mean A (exact); C wins = 0 |

**B-win cases:** T3, T8, T18, T19, T22, T27  

**Checkpoint B Conclusion:** Authoritative evidence complete and provenance-honest. Decision matrix **not** applied (Phase C). No `retrieval_config.json` change.

**STOP:** Owner review of Checkpoint B required before Phase C.

### G1d — Phase A executed ✅ (2026-07-18) — Checkpoint A

**Protocol:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) G1d-CO v1.1 operational preflight.  
**Not close-out evidence:** `--sample 2` path confirmation only; Phase B required for decision.

| Step | Result |
|------|--------|
| **1 Measure** | `probeInferenceBackend()` → reachable; instantiated backend `ollama` |
| **1 Record** | Sidecar + `BENCHMARK_ENV`: `backend_name=ollama`, `base_url=http://127.0.0.1:11434`, `embed_base_url=http://127.0.0.1:11434`, `diagnostic_digest=e33a310d…` |
| **1 Apply** | Gate passed; same identity used for preflight sample |
| **2 Corpus** | Five research docs present; index built; **311 chunks** |
| **3 External path** | `embedding_method=External`, tier `FULL`; no `THOTH_TRAJECTORY_ABLATION_TFIDF`; `--sample 2` exit 0 |
| **4 Provenance** | Persistent artifacts verified (below); stdout `backend=ollama` matches |

**Persistent artifact check (Phase A lineage `run-1784397513912`)**

| Field | Sidecar `benchmark_env.latest.json` | `benchmark_env.jsonl` (`BENCHMARK_ENV`) | Ablation JSONL |
|-------|-------------------------------------|----------------------------------------|----------------|
| `run_id` | ✅ | ✅ | ✅ |
| `env_hash` / `environment_hash` | ✅ | ✅ | ✅ |
| backend | ✅ `environment.inference.backend_name=ollama` | ✅ same | ✅ top-level `backend=ollama` |
| endpoint | ✅ `environment.inference.base_url` / `embed_base_url` = `http://127.0.0.1:11434` | ✅ same | (via env_hash lineage) |
| tier | ✅ `environment.runtime.tier=FULL` | ✅ same | — |

Backend identity is in the persisted sidecar/`BENCHMARK_ENV` inference block (and participates in `env_hash`), not stdout-only.

**Preflight record**

- **timestamp_utc:** 2026-07-18T17:36:49Z → 17:58:41Z (~22 min, mostly External embed index)
- **reachable:** true  
- **backend:** ollama (Ollama version 0.18.0; embed model available: `nomic-embed-text:v1.5`)  
- **endpoints:** `http://127.0.0.1:11434` (base + embed)  
- **run_id:** `run-1784397513912`  
- **env_hash:** `116927dd257acfdbb51e863831d0e7f0ecd58f7fe3b18fd5d8d27261ea66e460`  
- **index_hash:** `89d910caa37e48527747712db42d31d0e7a17204b73a213e1f0ed7a34c363e8d`  
- **harness:** `trajectory_ablation_benchmark`  
- **sample note:** indicative DROP on 2 ties — **not** authoritative  

**Checkpoint A Conclusion:** All preflight criteria satisfied. Phase B may proceed without further infrastructure changes.

**STOP:** Phase B remains behind its own owner approval gate (full ~30-case run, no `--sample`, no TfIdf; backend lineage must match above).

### G1d — Phase A operational contract locked 🔒 (2026-07-18)

- **Protocol:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) **G1d-CO v1.1** — Phase A (measure / record / apply backend gate; corpus; External path; provenance spot-check; Checkpoint A evidence packet).
- **Not execution:** Phase A still requires Checkpoint A0 approval before running.
- **Phase B link:** Authoritative run backend identity MUST match Phase A recorded snapshot lineage.

### G1d — Phase A0 implemented ✅ (2026-07-18) — Checkpoint A0

- **Protocol:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) v1.0 Phase A0 (infrastructure only; methodology unchanged).
- **Probe:** `inference_backend_probe.{h,cpp}` — `probeInferenceBackend` / `snapshotFromInferenceClient` / `isInferenceBackendReachable`; identity from instantiated `InferenceClient::backendName()`.
- **env_hash:** `InferenceEnvironment` in `benchmark_environment` (backend_name, base_url, embed_base_url, diagnostic_digest) participates in canonical identity.
- **Harness:** `run_trajectory_ablation_benchmark` — preflight via probe (not `isOllamaReachable`); tier `FULL` (authoritative) / `MOCK` (TfIdf); stdout/JSONL `backend=...`.
- **Tests:** `testG1dA0EnvHashDistinguishesInferenceBackend`, `…Endpoint`, `…SnapshotUsesClientBackendName`; E1 JSON round-trip covers inference.
- **Verify:** debug build OK; `thoth-core-tests` all passed; `THOTH_TRAJECTORY_ABLATION_TFIDF=1 --sample 2` smoke prints `backend=tfidf`.
- **STOP:** Owner review of Checkpoint A0 required before Phase A/B (authoritative run).

### G1d — Close-out protocol locked 🔒 (2026-07-18)

- **Normative:** [`G1D_CLOSEOUT_PROTOCOL.md`](G1D_CLOSEOUT_PROTOCOL.md) — G1d-CO v1.0 base; **v1.1** adds locked Phase A operational contract.
- **Methodology (unchanged):** [`trajectory_ablation_benchmark.md`](trajectory_ablation_benchmark.md) v1.0 — arms, EPSILON, decision matrix immutable.
- **Key rule:** Fix infrastructure (A0 backend-neutral preflight/provenance) before authoritative run; Checkpoint A0 and Checkpoint B are mandatory review stops.
- **Backend identity:** Instantiated `InferenceClient::backendName()`, not config alone.
- **Next:** Checkpoint A0 approval → execute Phase A per v1.1 → Checkpoint A → Phase B.

---

### M4 — Range restore implemented ✅ (2026-07-18)

- **Protocol:** [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0 (locked then implemented same day).
- **Modes:** Replay (read-only, no memory-store side effects); Rehydrate (all-or-nothing transactional copy cold→hot; cold preserved).
- **API:** `RestoreRequest`/`RestoreResult`; `Memory::runRestore`; `MemoryPruner::restore(session, request)`; legacy `restore(sessionId)` = silent full-session replay.
- **Repo:** Ranged `getArchivedMessages` (order: `original_timestamp_ms ASC`, `archive_id ASC`); `rehydrateArchivedMessages` with duplicate invariant `(ts, role, content)` and `THOTH_INJECT_RESTORE_FAIL` rollback hooks.
- **CLI:** `/prune restore [--rehydrate] [--unsafe] [--start <ms>] [--end <ms>] [session]`.
- **Trace:** `memory_restore_replay` / `memory_restore_rehydrate`.
- **Tests:** M4-01–M4-10 pass under `THOTH_MOCK_EPISODIC=1` (`thoth-core-tests` green).

### M4 — Range restore protocol locked 🔒 (2026-07-18)

- **Normative:** [`M4_PROTOCOL.md`](M4_PROTOCOL.md) v1.0 — locked for implementation.
- **Modes:** Replay (read-only, no memory-store side effects); Rehydrate (all-or-nothing transactional copy cold→hot; cold preserved).
- **Scope:** Timestamp-range (`original_timestamp_ms`) only; duplicate invariant `(ts, role, content)`; stable order `(original_timestamp_ms ASC, archive_id ASC)`.
- **API:** `RestoreRequest`/`RestoreResult`; legacy `restore(sessionId)` = full-session silent replay alias; CLI `/prune restore`.
- **Trace:** Distinct events `memory_restore_replay` / `memory_restore_rehydrate`.
- **Status pointers:** `memory_architecture.md`, `improvements.md`, `cursor_list.md` updated.
- **Next:** Implemented same day — see entry above.

---

### Chat — Plan N5 (GRAG diagnostics display honesty) ✅ (2026-07-18)

**Spec:** [`plan_n5_grag_diagnostics_display.md`](plan_n5_grag_diagnostics_display.md)

Column **Final Score** as plain floats (no `%`); Alpha `N/A (chat)` when no goal embedding; magnitude stays numeric; **Mode** maps `scoring_type` (Conversational / GRAG / …). Pure helpers in `includes/grag_diagnostics_display.h`; panel wiring in `GragDiagnosticsPanel.cpp`. No engine/payload changes. Tests N5-T1–T5. `thoth-core-tests` green; `thoth-control-panel` builds.

---

### Chat — Plan N5 lock (GRAG diagnostics display honesty) 🔒 (2026-07-18)

**Superseded by Plan N5 ✅ (2026-07-18).**

**Spec:** [`plan_n5_grag_diagnostics_display.md`](plan_n5_grag_diagnostics_display.md)

N5 plan **locked** (historical — later implemented). Column **Final Score** as plain float (no `%`); Alpha `N/A` when no goal embedding; keep magnitude numeric + Mode for interpretation; **no engine / payload changes**; no bars/gauges/normalization/probability. Tests N5-T1–T5 (incl. `%` absence + unknown mode).

---

### Chat — Plan N N6 (wire chat generation safety) ✅ (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Wire chat generation safety (N6)

`CommandProcessor::runConversationalGenerate` wraps all three chat arms → `generateAndSanitizeChat`. Class A: `formatProviderError`, no `processToolCall`, one memory write. Telemetry: flags/reasons/char counts only. Tests N-T9–T12. `chat_generation_safety.*` untouched. No conversational `llm.query(` in CP. `thoth-core-tests`: all unit tests passed.

**Live note:** Docker engine was rebuilt with N6 for live testing; host GUI uses that image when `THOTH_ENGINE_URL` points at Compose.

---

### Chat — Plan N N6 lock (wire chat generation safety) 🔒 (2026-07-17)

**Superseded by Plan N N6 ✅ (2026-07-17).**

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Wire chat generation safety (N6)

N6 plan **locked** (historical — later implemented). Required one CP conversational wrapper for all three arms; Class A via `formatProviderError` (no tools); telemetry flags/reasons/counts only (no raw text); tests N-T9–T12 (N-T11: no scaffold in stored memory; N-T12: provider failure). `chat_generation_safety.*` untouched / N2 not reopened.

---

### Chat — Plan N N4 (source_span prompt header) ✅ (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Prompt-control header (N4)

`formatChunkForPrompt` emits `source_span=` (range / single / omit when `startLine<=0`); no `Lines:` as LLM-facing header. Plan M cue fixture untouched. Tests N-T8, N-T8b, N-T8c. No CP / RAG / grounding changes. `thoth-core-tests`: all unit tests passed.

---

### Chat — Plan N N4 lock (source_span prompt header) 🔒 (2026-07-17)

**Superseded by Plan N N4 ✅ (2026-07-17).**

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Prompt-control header (N4)

N4 plan **locked** (historical — later implemented). `formatChunkForPrompt` → `source_span=`; required **N-T8 / N-T8b / N-T8c**; verify no `Lines:` emit as prompt content (not whole-file grep); Plan M fixture untouched; non-goals: no citation guarantee, no RAG/ranking/grounding/citation changes.

---

### Chat — Plan N N3 (conversational empty stops) ✅ (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Conversational stop policy (N3)

`chatStopSequences()` → `{}` (L6); `kChatStopUser` / `kChatStopAgent` retained (tests / explicit non-chat). Three CP arms still call the policy function (empty stops on the chat path). Plan M stop test revised for empty omit + explicit N-T7 serialize. Tests N-T6, N-T6c, N-T7. No CP→`generateAndSanitizeChat` migration in N3 itself. `thoth-core-tests`: all unit tests passed.

**Live-path note (historical until N6):** N3 removed transcript stops from chat generate payloads. Full sanitize / retry / fallback was true until **N6 ✅** wired the helper. Unchanged scaffolding after N3 alone was not necessarily an N3 failure.

---

### Chat — Plan N N3 lock (conversational empty stops) 🔒 (2026-07-17)

**Superseded by Plan N N3 ✅ (2026-07-17).**

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Conversational stop policy (N3)

N3 plan **locked** (historical — later implemented). `chatStopSequences()` → `{}`; keep `kChatStop*` unless audit shows zero refs; three CP arms keep calling the policy function; no CP→helper migration; revise Plan M stop test only; **N-T6c required**.

---

### Chat — Plan N N2 (structured generation + empty handling) ✅ (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Structured generation + empty handling (N2)

Soft-empty llama parse (`ok=true` + empty text); `finish_reason` / Ollama `done_reason`; `LLMInterface::queryDetailed` + compatible `query()`; `generateAndSanitizeChat` (sanitize, one stop-free retry, L8 fallback, no UI error strings in result). Tests N-T3–T5 / T3b / T3c / T5b / T6b. No CommandProcessor migration in N2 itself. `thoth-core-tests`: all unit tests passed.

**Current (as of N6 ✅):** Conversational arms use `generateAndSanitizeChat` via `CommandProcessor::runConversationalGenerate`. Soft-empty and structured generation are on the live chat path.

**Historical (at N2 ship only):** N2 capability existed (`queryDetailed` + `generateAndSanitizeChat`) but was not yet the live chat path — CP still called string `llm.query(...)` until N6. Soft-empty via `query()` alone was only an interim mapping.

---

### Chat — Plan N N2 lock (structured generation + empty handling) 🔒 (2026-07-17)

**Superseded by Plan N N2 ✅ (2026-07-17).**

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Structured generation + empty handling (N2)

N2 plan **locked** (historical — later implemented). Soft-empty llama parse; `finish_reason`; `queryDetailed` + compatible `query()`; `generateAndSanitizeChat` with A–D taxonomy, one stop-free retry, L8 fallback; no UI strings in `ChatGenerationResult`; no CommandProcessor migration.

---

### Chat — Plan N N1 (helper foundation) ✅ (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Sanitization (N1)

Pure chat safety seam: `SanitizeOutcome` + `sanitizeChatAssistantText` + `ChatGenerationResult` defaults in `chat_generation_safety.{h,cpp}`; CMake registration; unit tests N-T1 / N-T2 / N-T2b. No CommandProcessor, LLMInterface, inference client, retry, stops, or telemetry wiring in N1 itself. Runtime chat behavior unchanged at N1 ship. `thoth-core-tests`: all unit tests passed.

---

### Chat — Plan N N1 lock (helper foundation) 🔒 (2026-07-17)

**Superseded by Plan N N1 ✅ (2026-07-17).**

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md) § Sanitization (N1)

N1 plan **locked** (historical — later implemented). Pure `SanitizeOutcome` + `sanitizeChatAssistantText` + `ChatGenerationResult` defaults; CMake source registration; tests N-T1 / N-T2 / N-T2b. No CommandProcessor, LLMInterface, inference client, retry, stops, or telemetry wiring. No runtime chat behavior change at lock time.

---

### Chat — Plan N N0 lock (Chat Generation Safety) 🔒 (2026-07-17)

**Spec:** [`plan_n_chat_generation_safety.md`](plan_n_chat_generation_safety.md)

Plan N **locked** (N0 documentation). One conversational generation boundary (`generateAndSanitizeChat`); soft provider-empty; sanitize-before-persist; Option A (no transcript stops on chat); N4 `source_span=` prompt-control. Revises Plan M G3 conversational stops only.

**Current (2026-07-18):** N1–N6 ✅ implemented; Plan N5 ✅ implemented (diagnostics display — separate plan). “N5 deferred” in the original N0 lock text is no longer current state.

---

### Chat RAG — Plan M ✅ Complete (G4 docs closeout) (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

**G4 is documentation/status only** — no runtime feature changes. Plan M marked **✅ Complete**.

| Shipped (G0–G3) | Deferred (new plan required) |
|-----------------|------------------------------|
| G1: fail-closed floor `0.01f` on post-boost `final_score`; `grounded` ↔ post-floor injection; attempt/success telemetry | Stronger meaningful-retrieval threshold beyond R1 |
| G2: exact-match greeting skip + `greeting_skip` telemetry | **Embedding / retrieval score analysis** (distributions, embed alignment, zero-score clusters) |
| G3: cue B (no open `[Agent]`); anti-transcript; stops `\n[User]`/`\n[Agent]`; chat max tokens 512 | Optional live Compose/GGUF smoke (not a Plan M PR gate) |

**Post-complete revision:** Conversational transcript stops superseded by [Plan N](plan_n_chat_generation_safety.md) (2026-07-17). Cue B + anti-transcript + 512 remain.

**Operator reading rule:** `grounding_mode=no_retrieval_hits` is ambiguous alone — pair with `retrieval_ran` + `retrieval_skip_reason` (see Plan M telemetry state table). Preserve Plan K/L.

---

### Chat RAG — Plan M G4 plan lock (docs closeout) 🔒 (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

G4 plan **locked** (not implemented). Docs/status closeout only: mark Plan M Complete; operator telemetry state table; name deferred stronger threshold + embedding/retrieval score analysis. No code, Compose, retrieval, greeting, or prompt changes. Awaits explicit Implement approval per AGENTS.md.

---

### Chat RAG — Plan M G3 (prompt cue B + stops) ✅ (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

Implemented and verified (`thoth-core-tests` green). Cue **B**: chat prompts end with `"[User] " + input + "\n"` (no open `[Agent]` slot). Never-truncated `kAntiTranscriptRules`. Chat generate uses stops `\n[User]` / `\n[Agent]` only and `kChatMaxTokens = 512`. Additive `stop_sequences` on Plan H request type (omit when empty) for Ollama + llama-server. Offline T4/T2 prompt + stop-payload tests. No retrieval/greeting/K/L/Docker changes. G4 not started.

---

### Chat RAG — Plan M G3 plan lock (prompt cue + stops) 🔒 (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

G3 plan **locked** (not implemented). Cue **B**: exact user block `"[User] " + user_input + "\n"` (no open `[Agent]` slot). Anti-transcript never-truncated rules. Stops: `\n[User]`, `\n[Agent]` only. Chat max tokens **512**. Additive optional `stop_sequences` on Plan H request type. No retrieval/greeting/K/L/Docker. Awaits explicit Implement approval per AGENTS.md.

---

### Chat RAG — Plan M G2 (greeting skip) ✅ (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

Implemented and verified (`thoth-core-tests` green). Exact-match `isGreetingSkipQuery` skips retrieve for locked greetings (`hello`, `hi`, `thanks`, …) after normalize; empty-index still reports `no_index` first. Skip telemetry: `retrieval_ran=false`, `retrieval_skip_reason=greeting`, `grounding_decision_reason=greeting_skip`, `grounding_mode=no_retrieval_hits` (skip reason disambiguates). Tests: must-skip / must-not-skip (T1) + skip telemetry shape (T5). G3 prompt/stops not started.

---

### Chat RAG — Plan M G2 plan lock (greeting skip) 🔒 (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

G2 plan was locked before implementation (exact-match primary; defensive interrogative wording; no new `grounding_mode`).

---

### Chat RAG — Plan M G1 (grounding floor + contract + telemetry) ✅ (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

Implemented R1 and verified (`thoth-core-tests` green). Chat `grounded=true` / `grounding_mode=retrieved_context` now require chunks that survive a **fail-closed floor** on post-boost `final_score` (`kMinGroundingFinalScore = 0.01f`, rejecting `0.0` / NaN / missing), not merely a non-empty nearest-neighbor string. `CHAT_RAG_CONTEXT` gains attempt-vs-success telemetry (`retrieval_ran`, `retrieval_skip_reason`, `candidates_found`, `candidates_passed_gate`, `grounding_decision_reason`, `grounded`, `max_score`/`min_injected_score`). New helper `applyGroundingFloor` returns injectable chunks + aligned diagnostics + stats. `no_index` path emits `empty_index`. Tests: T3 + pass + telemetry-shape. Greeting skip (G2), prompt/stops (G3), and any stronger threshold deferred as planned.

---

### Chat RAG — Plan M G0 (grounded retrieval gate lock) ✅ (2026-07-16)

**Spec:** [`plan_m_grounded_retrieval_gate.md`](plan_m_grounded_retrieval_gate.md)

Docs-only G0 complete: semantic contract (`grounded` ⇔ meaningful post-gate injection); operator telemetry field list (attempt vs success); locked score-gate default `kMinGroundingFinalScore = 0.01f`; locked Hello exact-phrase skip set + skip telemetry; tests T1–T5 reserved for G1+. Preserve Plan K/L. **No core/GUI code in G0.** Next: Implement G1.

---

### Containerization — Plan L complete ✅ Complete (L3 deferred) (2026-07-16)

**Spec:** [`plan_l_workspace_corpus.md`](plan_l_workspace_corpus.md) · **Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 10 ✅

Plan L completes the **engine workspace ownership model** and the **supported workflow** for an engine-owned RAG corpus. It does **not** alone claim to have fixed the post-migration remote GUI failure mode; that was addressed by **Phase 1 / Plan K** (timeouts, goal routing, honest remote capabilities) **together with** Plan L (ownership, seeding, verification).

| Checkpoint | Result |
|------------|--------|
| L0 | O1 engine-owned corpus; `docker/seed_rag/` source; no host mirror / memory bind / Phase 3 / Cognate |
| L1 | Seed whitelist + `seed-workspace.sh` (Compose-resolved `/workspace`) |
| L2 | Sentinel + structured `chat_rag.jsonl` / decision-trace evidence checklist |
| L3 | 🔒 Deferred — L1 reseed remains sole supported Compose corpus path |
| L4 | Closeout + Final Architecture State |

**Final architecture (remote):** GUI communicates with the engine over HTTP/SSE only (does not own or synchronize engine workspace). Engine owns `/workspace` (RAG corpus, `rag_index.bin`, `memory.db`, traces) and `/logs`. Supported workflow: `docker/seed_rag/` → `./docker/seed-workspace.sh` → engine workspace → L2 verification. This is the supported operational model for remote Compose / hybrid deployments.

---

### Containerization — Plan L L3 (dev-rag bind profile) 🔒 Deferred (2026-07-16)

**Spec:** [`plan_l_workspace_corpus.md`](plan_l_workspace_corpus.md) § L3

Locked decision: **Defer L3**. No `compose.dev-rag.yml`. L1 explicit reseeding remains the only supported Compose corpus path. Architectural justification (L1 vs file-level binds) recorded in Plan L; reopen only with a new Approve L3 lock.

---

### Containerization — Plan L L2 (retrieval evidence checklist) ✅ (2026-07-16)

**Spec:** [`plan_l_workspace_corpus.md`](plan_l_workspace_corpus.md)

Docs-only: operator checklist seed → restart → Evidence A/B/C. Sentinel `THOTH_PLAN_L_SEED_SENTINEL_7f3a9c2e` in `docker/seed_rag/HOWTO.md`. Evidence C prefers `/logs/chat_rag.jsonl` (`CHAT_RAG_*`, `grounding_mode`) and decision-trace stages over answer text. Documents unseeded `no_retrieval_hits` failure. No `SMOKE_SEED`, no smoke.sh / CI changes.

**Files:** `docker/README.md`, `docker/seed_rag/HOWTO.md`, `docker/seed_rag/README.md`, `docs/GETTING_STARTED.md`, plan + log.

---

### Containerization — Plan L L1 (seed workspace RAG) ✅ (2026-07-15)

**Spec:** [`plan_l_workspace_corpus.md`](plan_l_workspace_corpus.md) · **Roadmap:** Step 10

- `docker/seed_rag/` curated whitelist: `GRAG.md`, `HOWTO.md`, `AGENTS.md`, `cognate.md` (+ README)
- `docker/seed-workspace.sh`: fail if whitelist incomplete; ignore extras; seed via `docker compose run` into `thoth-engine:/workspace` (no hardcoded volume name; honors `COMPOSE_PROJECT_NAME`); clear `rag_index.bin`; never touch `memory.db`; `--dry-run` / `--no-restart`
- Operator docs in `docker/README.md`

**Later:** L2 ✅ · L3 deferred · L4 closeout ✅ · Phase 3 ingest / Cognate APIs still out of Plan L scope

---

### Containerization — Plan L L0 (engine workspace corpus lock) 🔒 (2026-07-15)

**Spec:** [`plan_l_workspace_corpus.md`](plan_l_workspace_corpus.md) · **Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 10

Docs-only lock: **O1 engine-owned** corpus on `thoth-workspace`; seed source = repo `docker/seed_rag/` (L1); no host `agent_workspace` mirror; no `memory.db` bind; no Phase 3 ingest; no Cognate APIs; optional dev-rag bind profile deferred until after L1. No scripts/seed files in L0.

**L1 plan lock (2026-07-15):** Whitelist-only four files (fail if missing; ignore extras); Compose-resolved `thoth-engine:/workspace` volume (no hardcoded volume name; respect `COMPOSE_PROJECT_NAME`).

---

### Remote GUI — Phase 1 timeout / goal routing ✅ (2026-07-15)

**Context:** Post–Plan K hybrid regression: `/v1/chat` client timeout (120s) vs engine LLM budget (600s); typed `goal:` blocked on chat path; host RAG/memory sync no-ops spammed while claiming success.

**Changes (Plan K boundary preserved — no cognate/RAG ingest APIs):**
- Remote HTTP chat/goals timeouts aligned with LLM budget (`kChatTimeoutSec=600`, `kGoalsTimeoutSec=1260`); override via `THOTH_REMOTE_HTTP_TIMEOUT_SECONDS`
- Explicit `goal:` / `/goal` → `executeGoal` → `/v1/goals` (SSE for progress), not `/v1/chat`
- `loadConversationMemory*` returns `false` in remote mode; MainFrame skips sync no-ops + honest status text
- Offline test asserts timeout floor

**Files:** `remote_agent_http_utils.h`, `remote_agent_backend.cpp`, `AgentInterface.*`, `MainFrame.*`, `tests/unit_tests.cpp`, `docker/README.md`

**Deferred:** Phase 2 workspace ownership (arch review); Phase 3 RAG ingest API (separate plan)

---

### Containerization — Plan K complete (GUI API client) ✅ (2026-07-15)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 9 · **Spec:** [`plan_k_gui_api_client.md`](plan_k_gui_api_client.md) 🔒

Transport-only GUI client: `IAgentBackend` + `LocalAgentBackend` (default in-process) + `RemoteAgentBackend` (libcurl HTTP/SSE). `THOTH_ENGINE_URL` selects Remote at `AgentInterface` startup only. Offline mapping/selection/SSE tests in `ctest -L pr`; manual smoke checklist in `docker/README.md`; opt-in live via `THOTH_REMOTE_LIVE_URL`. No EngineRuntime/GRAG/planner/tools/F–G contract changes; MainFrame unchanged.

| Checkpoint | Summary |
|------------|---------|
| K1 | Backend abstraction; Local owns `BasicAgentPlugin` |
| K2 | Remote HTTP (`/health`, `/ready`, chat, goals, control) |
| K3 | SSE `/v1/events` thread + pure framing helpers |
| K4 | `THOTH_ENGINE_URL` selection + hybrid docs |
| K5 | Chat/goal mapping tests, smoke docs, audit, closeout |

---

### Containerization — Plan K K4 (THOTH_ENGINE_URL selection) ✅ (2026-07-15)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 9 · **Spec:** [`plan_k_gui_api_client.md`](plan_k_gui_api_client.md) 🔒

`AgentInterface` selects Local vs Remote from `THOTH_ENGINE_URL` at startup (trim/normalize; one log line). Engine need not be up for GUI launch. Hybrid docs updated. Pure selection unit test; backends do not read env.

---

### Containerization — Plan K K3 (SSE client) ✅ (2026-07-15)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 9 · **Spec:** [`plan_k_gui_api_client.md`](plan_k_gui_api_client.md) 🔒

Single joinable `GET /v1/events` SSE thread on `RemoteAgentBackend`; pure framing/mapping helpers; serial callbacks; cancel→abort→join shutdown; no reconnect. AgentInterface still Local-only until K4.

**Files:** `includes/remote_agent_sse_utils.h`, `remote_agent_backend.*`, `tests/unit_tests.cpp` (`testRemoteSseUtilsOffline`).

---

### Containerization — Plan K K2 (RemoteAgentBackend) ✅ (2026-07-15)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 9 · **Spec:** [`plan_k_gui_api_client.md`](plan_k_gui_api_client.md) 🔒

libcurl RemoteAgentBackend for F routes (`/health`, `/ready`, chat, goals, control). Ready gate cached; no retries; no `curl_global_*`. AgentInterface still Local-only until K4. Offline utils tests in `ctest -L pr`; live opt-in via `THOTH_REMOTE_LIVE_URL`.

**Files:** `includes/remote_agent_http_utils.h`, `includes/remote_agent_backend.h`, `src/remote_agent_backend.cpp`, CMake/tests wiring.

---

### Containerization — Plan K K1 (backend abstraction) ✅ (2026-07-14)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 9 · **Spec:** [`plan_k_gui_api_client.md`](plan_k_gui_api_client.md) 🔒

Internal `IAgentBackend` + `LocalAgentBackend` (exclusive `BasicAgentPlugin` owner). `AgentInterface` public API unchanged; always Local in K1; event bridge owned by AgentInterface. No remote/HTTP/`THOTH_ENGINE_URL` yet (K2+).

**Files:** `includes/i_agent_backend.h`, `includes/local_agent_backend.h`, `src/local_agent_backend.cpp`, `AgentInterface.*`, GUI/tests CMake.

---

### Containerization — Plan J complete ✅ (2026-07-14)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 7 · **Spec:** [`plan_j_ci_compose.md`](plan_j_ci_compose.md) 🔒

| Checkpoint | Work |
|------------|------|
| **J1** | `docker/compose.ci.yml` — `depends_on: !override []` (no llama health gate) |
| **J2** | `SMOKE_MODE=ci` in `docker/smoke.sh` — engine-only packaging smoke |
| **J3** | `.github/workflows/ci-compose.yml` — parallel to native `ctest -L pr` |
| **J4** | Docs / roadmap / plan IMPLEMENTED |

**Verification:** `SMOKE_MODE=ci ./docker/smoke.sh` → PASS (no GGUF)

---

### Containerization — Step 6 hybrid docs ✅ (2026-07-14)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 6

Docs-only: host `curl`/scripts against Compose `thoth-engine` on `:8090`; clarify GUI still in-process until Plan K; persistence boundary between container volumes and host `agent_workspace/`.

**Files:** `docker/README.md`, `docs/GETTING_STARTED.md`, `docs/docker_roadmap.md`

---

### Repair — R2 test-suite-dev mutex UB ✅ (2026-07-14)

**Symptom:** Intermittent SEGV in `ExecutiveController::execute_goal` when assigning `benchmark_attribution_` (destination `std::string` with null `_M_p`).

**Cause:** `mutex_.unlock()` / `mutex_.lock()` while a `std::lock_guard` still owned the mutex (also in `resume_from_plan`) — undefined behavior.

**Fix:** Join prior loop thread outside the lock (same pattern as `~ExecutiveController`): move `loop_thread_` under lock, join outside, then continue under a fresh `lock_guard`.

**Verification:** `ctest -R test-suite-dev`; `ctest -L pr -j1`

---

### Containerization — Plan I complete ✅ (2026-07-13)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 5 · **Spec:** [`plan_i_docker_compose_v1.md`](plan_i_docker_compose_v1.md) 🔒

| Checkpoint | Work |
|------------|------|
| **I1** | `docker/Dockerfile.engine` — multi-stage Release headless build; `.dockerignore` |
| **I2** | `llama-server` — `ghcr.io/ggml-org/llama.cpp:server` digest-pinned |
| **I3** | `docker-compose.yml` — `thoth-net`, `depends_on: service_healthy`, `unless-stopped` |
| **I4** | Env table, named volumes, `entrypoint-engine.sh` dir/bootstrap |
| **I5** | Healthchecks both services; `stop_grace_period: 30s` |
| **I6** | `docker/smoke.sh`, `docker/README.md`, `GETTING_STARTED.md` |

**Key files:** `docker/Dockerfile.engine`, `docker-compose.yml`, `docker/entrypoint-engine.sh`, `docker/smoke.sh`, `docker/README.md`

**Verification:** `docker build -f docker/Dockerfile.engine -t thoth-engine:local .`; `docker run --rm thoth-engine:local --version`; isolated HTTP smoke (`/health`, `/ready`, SSE); host `ctest -L pr` — `thoth-core-tests` passed, **`test-suite-dev` SEGFAULT** (unrelated packaging; repair pending approval)

**Packaging note:** Image sets `THOTH_PROJECT_ROOT=/workspace` as a deterministic deploy override. Root-cause fix (2026-07-14): `getProjectRoot()` terminates walk at filesystem root (`parent == current`).

---

### Containerization — Plan H complete ✅ (2026-07-13)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 2 · **Spec:** [`plan_h_inference_adapter.md`](plan_h_inference_adapter.md) 🔒

| Checkpoint | Work |
|------------|------|
| **H1** | `InferenceClient` interface, provider-neutral types, `MockInferenceClient` |
| **H2** | `OllamaClient`; `LLMInterface` + `EmbeddingEngine` wired through abstraction |
| **H3** | `LlamaServerClient` — `/v1/completions`, `/v1/embeddings`, `/health` |
| **H4** | `createInferenceClient()` factory; `THOTH_INFERENCE_BACKEND=ollama\|llama_cpp` |
| **H5** | Bootstrap logging; `GETTING_STARTED.md` backend docs |
| **H6** | Inference unit tests; embedding dimension probe (integration env-gated); PR suite |

**Key files:** `inference_client.{h,cpp}`, `ollama_client.{h,cpp}`, `llama_server_client.{h,cpp}`, `inference_http.{h,cpp}`, `llm_interface.cpp`, `embedding_engine.cpp`

**Verification:** `ctest -L pr -j1`; `THOTH_INFERENCE_INTEGRATION_TESTS=1 ./tests/thoth-core-tests` (when Ollama/llama-server reachable)

---

### Containerization — Plan G complete ✅ (2026-07-13)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 4 · **Spec:** [`plan_g_streaming_observability.md`](plan_g_streaming_observability.md) 🔒

| Checkpoint | Work |
|------------|------|
| **G1** | `EngineEvent` envelope, dispatch thread, bounded ingress, subscriber isolation |
| **G2** | `plugin->onEvent` wiring, `subscribeEvents` / `unsubscribeEvents` |
| **G3** | `GET /v1/events`, `SseSessionManager`, `"events"` capability |
| **G4** | Multi-client SSE fan-out |
| **G5** | Disconnect cleanup, per-client bounded queues (drop on overflow) |
| **G6** | SSE-aware shutdown, `docs/ENGINE_EVENTS.md`, `GETTING_STARTED.md` |

**Key files:** `engine_event.{h,cpp}`, `engine_sse_session.{h,cpp}`, `engine_runtime.{h,cpp}`, `engine_http_transport.cpp`

**Verification:** `THOTH_ENGINE_RUNTIME_TESTS=1 ./tests/thoth-core-tests`; `ctest -L pr -j1`

---

### Containerization — Plan F complete ✅ (2026-07-13)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 3 · **Spec:** [`plan_f_engine_runtime_http.md`](plan_f_engine_runtime_http.md) 🔒

**Delivered (host-native HTTP transport — no Docker images yet):**

| Checkpoint | Work |
|------------|------|
| **F1** | `EngineRuntime` (plugin, worker queue, sessions) + CLI refactor via `submitChat` |
| **F2** | `EngineError` schema, session normalization, unit tests (`THOTH_ENGINE_RUNTIME_TESTS=1`) |
| **F3** | `EngineHttpTransport`, cpp-httplib v0.15.3, `--serve` / `--bind` / `--port`, `GET /health`, `/ready`, `/version` |
| **F4** | `POST /v1/chat` — parity with `submitChat` / `--execute` |
| **F5** | `POST /v1/goals`, `POST /v1/control/{pause,resume,abort}` |
| **F6** | Graceful shutdown (`beginShutdown`, bounded queue drain, `503 ENGINE_BUSY`), `sigtimedwait` signal handling in `--serve`, `GETTING_STARTED.md` HTTP section, engine runtime tests |

**Key files:** `engine_runtime.{h,cpp}`, `engine_error.{h,cpp}`, `engine_http_transport.{h,cpp}`, `thoth_engine_main.cpp`, `third_party/httplib.h`

**Locked semantics:** `POST /v1/goals` returns after acceptance + synchronous initial planning (`create_plan`); step execution continues async on the executive loop. **F+1** `submitGoalAsync()` deferred to [`improvements.md`](improvements.md) § Containerization — Future Enhancements (Plan G SSE).

**Verification:** `THOTH_ENGINE_RUNTIME_TESTS=1 ./tests/thoth-core-tests`; `timeout -s TERM` / `SIGINT` on `--serve`; `ctest -L pr -j1`.

---

### Containerization — Plan F checkpoints F1–F5 ✅ (2026-07-13)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 3 · **Spec:** [`plan_f_engine_runtime_http.md`](plan_f_engine_runtime_http.md) 🔒

**Delivered (host-native HTTP transport — no Docker images yet):**

| Checkpoint | Work |
|------------|------|
| **F1** | `EngineRuntime` (plugin, worker queue, sessions) + CLI refactor via `submitChat` |
| **F2** | `EngineError` schema, session normalization, unit tests (`THOTH_ENGINE_RUNTIME_TESTS=1`) |
| **F3** | `EngineHttpTransport`, cpp-httplib v0.15.3, `--serve` / `--bind` / `--port`, `GET /health`, `/ready`, `/version` |
| **F4** | `POST /v1/chat` — parity with `submitChat` / `--execute` |
| **F5** | `POST /v1/goals`, `POST /v1/control/{pause,resume,abort}` |

**Key files:** `engine_runtime.{h,cpp}`, `engine_error.{h,cpp}`, `engine_http_transport.{h,cpp}`, `thoth_engine_main.cpp`, `third_party/httplib.h`

**Locked semantics:** `POST /v1/goals` returns after acceptance + synchronous initial planning (`create_plan`); step execution continues async on the executive loop. **F+1** `submitGoalAsync()` deferred to [`improvements.md`](improvements.md) § Containerization — Future Enhancements (Plan G SSE).

**Superseded by:** Plan F complete entry above (F6 added graceful shutdown + docs).

---

### Containerization — prerequisite Plans A–E ✅ (2026-07-12)

**Roadmap:** [`docker_roadmap.md`](docker_roadmap.md) Step 0

| Plan | Deliverable |
|------|-------------|
| **A** | Configurable inference endpoints (`THOTH_INFERENCE_BASE_URL`, etc.) |
| **B** | Portable workspace/logs paths (`THOTH_WORKSPACE_PATH`, `THOTH_LOGS_PATH`) |
| **C** | Headless `thoth-engine` + `engine-only` CMake preset |
| **D** | `thoth-core-tests` / `thoth-gui-tests` split; wxWidgets-free PR CI |
| **E** | Runtime bootstrap, `.env` loading, `THOTH_LOG_CONFIG` |

**Verification:** `ctest -L pr` on `engine-only`; portable paths and bootstrap unit tests green.

---

### Bug fix — memory consolidation lockup / control-panel freeze ✅ (2026-07-11)

**Symptom:** Control panel froze (required kill) while stderr repeated
`[Memory] Consolidated 0 turn(s) for session … (reasons: HOT_COUNT) [deferred: batch cap reached]`.

**Root cause (confirmed from `agent_workspace/decision_trace.jsonl`):** A poisoned
SQLite transaction. `SQLiteMemoryRepository::commit()` did not roll back on a
failed `COMMIT`, so after the first COMMIT failure the single shared connection
was left mid-transaction; every subsequent `beginTransaction()` failed instantly
(`transaction_ms: 0`, "cannot start a transaction within a transaction"). Because
the batch never archived, `HOT_COUNT` never cleared, so every new message
re-ran a multi-minute, **timeout-less** LLM summary + embed on the worker thread
(`summary_ms` up to ~227 s), which manifested as a lockup. The
`[deferred: batch cap reached]` label was also misleading — the loop actually
stopped on the no-progress guard, not the batch cap.

**Fixes:**

- `sqlite_memory_repository.cpp` — `commit()` now rolls back on COMMIT failure;
  `beginTransaction()` self-heals a stale open transaction; `rollback()` is a
  no-op when no transaction is active. Connection hardened at open with
  `busy_timeout=5000`, `journal_mode=WAL`, `synchronous=NORMAL`.
- `memory_pruner.{h,cpp}` — added a no-progress circuit breaker
  (`kMaxConsecutiveNoProgress=3`): automatic consolidation that repeatedly makes
  no progress is suppressed (emits `consolidation_backoff` trace, sets
  `ConsolidationResult::blocked`) until a successful archive, a manual
  consolidation, or session (re)activation. The `consolidation_deferred` trace
  now distinguishes an honest batch-cap pause from a no-progress failure.
- `memory.cpp` — `onSessionActivated()` clears the backoff; the `[Memory]` log
  line now reports `no forward progress — consolidation failing` vs
  `batch cap reached` accurately.
- `llm_interface.cpp` — the Ollama curl handle now sets `CONNECTTIMEOUT=10s` and
  a bounded `CURLOPT_TIMEOUT` (default 600 s, override `THOTH_LLM_TIMEOUT_SECONDS`)
  so a stalled Ollama can no longer block the worker thread indefinitely.

**Verification:** Debug build clean; full `thoth-unit-tests` suite passes
(includes `testConsolidationFailureTransaction`, `testConsolidationFailureEmbed`).

### E2 track — status at a glance

| Phase | Question | Status | Close-out |
|-------|----------|--------|-----------|
| **A** | Can execution be trusted? | ✅ Complete 2026-07-02 | A1–A5 checkpoints; E2-08–E2-11 |
| **B** | Can measurement be trusted? | ✅ Complete 2026-07-04 | [`phases/PHASE_B_COMPLETE.md`](phases/PHASE_B_COMPLETE.md); fingerprint `1ce31c6aa3f6987841c1a0ddecae6f9171e5ef86fc9c88601b1a017e25f669b4` |
| **C** | Can trusted measurement become architecture? | ✅ Locked 2026-07-05 | [`phases/PHASE_C_COMPLETE.md`](phases/PHASE_C_COMPLETE.md) |
| **D** | Can architecture evolve without losing trust? | ✅ Complete 2026-07-08 | [`phases/PHASE_D_COMPLETE.md`](phases/PHASE_D_COMPLETE.md); D5 evolution trust proof |
| **E** | Can we defend the results scientifically? | ✅ Certified 2026-07-09 | [`phases/PHASE_E_COMPLETE.md`](phases/PHASE_E_COMPLETE.md) — scoped `n=3_strict_trio`; lift=0.0; paused before Zenodo V3 |

### E2 Phase C — Integration tier ✅ locked (2026-07-05)

**Authority:** [`C_PHASE_PROTOCOL.md`](C_PHASE_PROTOCOL.md) v1.1  
**Baseline:** Phase B v1 fingerprint unchanged  
**Close-out:** [`phases/PHASE_C_COMPLETE.md`](phases/PHASE_C_COMPLETE.md)

**Governing invariant:** Evaluation is a passive architectural service — it may observe execution, but must never influence execution.

| Checkpoint | Deliverable | Tests |
|------------|-------------|-------|
| **E2-C1** | `IEpisodicEvaluationService` — stateless façade over Phase B kernel | E2-C1-01..03 |
| **E2-C2** | `EpisodeCompleted` publication + `EvaluationSubscriber` + event channel | E2-C2-01..04 |
| **E2-C3** | `DiagnosticService` — presentation-only JSONL | E2-C3-01..04 |
| **E2-C4** | `PipelineTelemetryService` — architectural telemetry sink | E2-C4-01..05, E2-C4-03b |
| **E2-C5** | Path equivalence under pinned STRICT config on golden fixtures | E2-C5-01..05 |

**C5 record:** Benchmark orchestration (`runBenchmarkPathArtifacts`) and production orchestration (`runProductionPathArtifacts`) produce identical `evaluation_resolution`, scorable classification, failure/diagnosis buckets, and `fingerprint_hash` on mapping-safe fixtures (E2-01..03). Scope: pinned semantic config — not raw INTEGRATION-default vs STRICT object equality.

**Regression gates (all green):**

| Gate | Result |
|------|--------|
| `THOTH_E2_WIRING_STAGE=B` harness | E2 SUCCESS, 3/3 cases |
| Phase B fingerprint (E2-28) | Stable |
| `THOTH_E2_C5=1` equivalence matrix | E2-01/02/03 MATCH |
| Passive invariant | Publication default OFF; no eval → Executive callback |

**Key files (basic_agent):** `episodic_evaluation_service.*`, `episode_events.h`, `episode_event_channel.*`, `evaluation_subscriber.*`, `diagnostic_service.*`, `pipeline_telemetry_service.*`, `e2_path_equivalence.*`

**Review note:** E2-C5-03 aliases E2-C5-01; proof coverage unchanged via `diffPathEquivalence()`.

**Next:** Phase D — complete (see Phase D section below). Constitutional rule: Observe, Record, Replay, Present — Never Decide.

### E2 Phase E — Empirical validation tier ✅ certified (2026-07-09)

**Authority:** [`E_PHASE_PROTOCOL.md`](E_PHASE_PROTOCOL.md) E v0.1 🔒 · [`phases/E_ANALYSIS_PLAN.md`](phases/E_ANALYSIS_PLAN.md) E-AP v1.1 🔒 · [`E2_PROTOCOL.md`](E2_PROTOCOL.md) v1.2 🔒  
**Close-out:** [`phases/PHASE_E_COMPLETE.md`](phases/PHASE_E_COMPLETE.md)  
**Prerequisite:** Phase D sealed — [`phases/PHASE_D_COMPLETE.md`](phases/PHASE_D_COMPLETE.md)

**Governing question:** Are empirical claims made with the trusted evaluator specification-complete, reproducible, defensible, evidence-mapped, and publication-ready within the declared scope?

| Step | Deliverable | Status |
|------|-------------|--------|
| E0 / E1 | Protocol + analysis plan lock | ✅ |
| EP-01 / EP-01.5 | Authoritative inference harness + LLM wiring | ✅ |
| Step 2 | Authoritative STRICT trio evidence | ✅ sealed |
| Step 3 | L4 verification package | ✅ `VERIFIED` |
| Step 4 | Claims audit | ✅ |
| Step 5 | Certification | ✅ |

**Empirical observation (certified scope only):** `mean_episodic_lift = 0.0` · rollup `FAILURE` / `SCORED_FAILURE` · `evidence_scope: n=3_strict_trio`. Completion ≠ positive lift. Generalization beyond the trio is outside the certified record (B1 deferred).

**Next:** Paused before Zenodo V3 / grant submission using new numbers. Post-E forks: B1, C6 Phase 3 (C6.3-01–06 ✅), E3 (SCR), M4, G1d — see `cursor_list.md`.

### C6 Phase 3 — C6.3-06 regression fixtures ✅ (2026-07-11)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) § C6.3-06 implementation lock · § C6.3-06-5 implementation lock  
**Depends on:** C6.3-01–05 ✅ · sub-checkpoints 06-1–06-4 ✅

| Sub-checkpoint | Deliverable | Status |
|----------------|-------------|--------|
| **06-1** | Fixture catalog (`tests/fixtures/cognitive_longitudinal/README.md`) | ✅ |
| **06-2** | Intentionally absent fixture (`missing_decision_trace.jsonl` — README only) | ✅ |
| **06-3** | Official longitudinal companion corpus + `scripts/generate_c6_official_longitudinal_fixtures.py` | ✅ |
| **06-4** | `analyzer_golden_official_longitudinal.json` + F1 + `--write-official-golden` | ✅ |
| **06-5** | Documentation seal (this entry) | ✅ |

| Deliverable | Status |
|-------------|--------|
| Four `*_official_longitudinal.jsonl` companion fixtures | ✅ |
| `analyzer_golden_official_longitudinal.json` (independent of default exploratory golden) | ✅ |
| F1 via `run_official_analysis()` → `analyzer.analyze_longitudinal` | ✅ |
| Fixture README § Regression gate (authoritative command list) | ✅ |
| Implementation invariant honored (fixture/regression infrastructure only; no analyzer behavior changes during 06-1–06-4) | ✅ |

**Phase 3 exit criteria** ([`C6_phase3_protocol.md`](C6_phase3_protocol.md) § Exit criteria):

| # | Criterion | Evidence pointer |
|---|-----------|------------------|
| 1 | C6.3-01–06 sealed in this log | This entry + prior C6.3 seals |
| 2 | Four output artifacts with reproducibility metadata | C6.3-03 Step 03-5 / O1 seal |
| 3 | Report with qualifying `evidence_scope` | F1 + official golden (06-4 seal) |
| 4 | `cursor_list.md` C6 Phase 3 row ✅ | Updated in 06-5 |
| 5 | `improvements.md` references C6.3-04 | C6.3-04 seal |

**Regression evidence:** [`tests/fixtures/cognitive_longitudinal/README.md`](../tests/fixtures/cognitive_longitudinal/README.md) § Regression gate.

**Explicitly deferred beyond C6.3-06:** negative slices (`plan-negxx`), `run_c6_regression.py`, production log samples, AC/RC/JC version bumps.

### C6 Phase 3 — C6.3-05 operator invocation guide ✅ (2026-07-11)

**Authority:** [`cognitive_longitudinal_ops.md`](cognitive_longitudinal_ops.md) · [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 checkpoint C6.3-05  
**Depends on:** C6.3-03 ✅ · C6.3-04 ✅

| Deliverable | Status |
|-------------|--------|
| `docs/cognitive_longitudinal_ops.md` — procedural operator guide | ✅ |
| References AC/RC/JC; no implementation semantics duplicated | ✅ |
| Expected successful run + symptom troubleshooting | ✅ |
| Example scheduling patterns (non-prescriptive) | ✅ |
| Protocol doc map updated | ✅ |
| `improvements.md` promotion procedure linked | ✅ |
| Implementation invariant honored (docs only) | ✅ |

**Next:** (historical) superseded by C6.3-06 complete entry above

### C6 Phase 3 — C6.3-04 F-series promotion gate ✅ (2026-07-11)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 § C6.3-04 implementation lock  
**Depends on:** C6.3-03 ✅ sealed  
**Substeps:** 04-a ✅ · 04-b ✅ · 04-c ✅ · 04-d ✅

| Deliverable | Status |
|-------------|--------|
| Normative policy in `improvements.md` (7-part structure) | ✅ |
| Mandatory vs supporting gates split | ✅ |
| Owner approval governance (no auto-promotion) | ✅ |
| Two consecutive official evaluation windows definition | ✅ |
| Promotion reversibility | ✅ |
| Thresholds via AC reference only | ✅ |
| `cursor_list.md` pointers only; §9 resolved | ✅ |
| Implementation invariant honored (docs only) | ✅ |
| Protocol exit criterion #5 (`improvements.md` references C6.3-04) | ✅ |

**Next:** (historical) superseded by C6.3-05 complete entry above

### C6 Phase 3 — C6.3-04 F-series promotion gate plan 🔒 (2026-07-11)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 § C6.3-04 implementation lock  
**Depends on:** C6.3-03 ✅ sealed

| Deliverable | Status |
|-------------|--------|
| Single atomic lock (04-a–d phases, not separate locks) | ✅ locked |
| Implementation invariant (no code, schema, or auto-promotion) | ✅ locked |
| Document ownership: `improvements.md` normative; `cursor_list.md` informational only | ✅ locked |
| Mandatory vs supporting gates split | ✅ locked |
| Owner approval governance (no auto-promotion) | ✅ locked |
| Two consecutive official evaluation windows definition | ✅ locked |
| Promotion reversibility | ✅ locked |
| Thresholds via AC reference only (no duplication) | ✅ locked |
| Seven-part policy structure for `improvements.md` | ✅ locked |

**Internal phases:** 04-a `improvements.md` policy → 04-b `cursor_list.md` pointers → 04-c doc sync → 04-d log seal.

**Deferred:** C6.3-05 ops docs · C6.3-06 fixtures · observational harness markdown · auto-promotion scripts.

**Next:** (historical) superseded by C6.3-04 complete entry above

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-7 implementation lock  
**Depends on:** C6.3-03 Steps 03-0 through 03-6 ✅  
**Substeps:** 03-7a ✅ · 03-7b ✅ · 03-7c ✅ · 03-7d ✅

| Deliverable | Status |
|-------------|--------|
| `analyzer_version` `0.1.0` → `0.2.0` | ✅ |
| Diff-gated golden refresh (`analyzer_golden_summary`, report headers) | ✅ |
| Doc sync (RC, protocol, AC example JSON) | ✅ |
| RC § Step 03 success criteria 1–7 | ✅ |
| Implementation invariant (no semantic changes) | ✅ honored |
| Seven-suite + CTest regression | ✅ |

**Checkpoint summary (03-0–03-7):** RC lock · renderer · threats · gates · plots · orchestration · validation/CI · version seal.

**Next:** (historical) superseded by C6.3-04 plan lock entry above

### C6 Phase 3 — C6.3-03 Step 03-7 close-out plan 🔒 (2026-07-11)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-7 implementation lock  
**Depends on:** C6.3-03 Step 03-6 ✅

| Deliverable | Status |
|-------------|--------|
| Single atomic lock (03-7a–d implementation phases, not separate locks) | ✅ locked |
| Implementation invariant (no semantic changes; version + docs only) | ✅ locked |
| `analyzer_version` `0.1.0` → `0.2.0` | ✅ locked |
| Diff-gated golden refresh (`analyzer_golden_summary`, report headers) | ✅ locked |
| Doc sync (RC, protocol, AC example JSON) | ✅ locked |
| `completed_improvements_log.md` C6.3-03 seal | ✅ locked |
| Seven-suite + CTest regression gate | ✅ locked |

**Internal phases:** 03-7a version constant → 03-7b goldens → 03-7c docs → 03-7d log seal.

**Deferred:** C6.3-04 promotion gate · C6.3-05 ops docs · C6.3-06 fixtures · observational harness markdown · `run_c6_regression.py`.

**Next:** (historical) superseded by C6.3-03 sealed entry above

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-6 implementation lock  
**Depends on:** C6.3-03 Step 03-5 ✅  
**Substeps:** 03-6a ✅ · 03-6b ✅ · 03-6c ✅ · 03-6d ✅

| Deliverable | Status |
|-------------|--------|
| `gate_status_golden.json` + `benchmark_env_gates_green.jsonl` + `metrics_gates_green.jsonl` | ✅ |
| R3 threat parity + R4 prose guard (Layer A) | ✅ |
| R5–R7 gate assertions driven from gate golden (Layer A) | ✅ |
| R8 incomplete orchestration + JSONL immutability (Layer B) | ✅ |
| R9 required artifacts + optional PNGs (Layer B) | ✅ |
| CTest: `c6-longitudinal-join`, `c6-longitudinal-analyzer`, `c6-longitudinal-reporting` | ✅ |
| Implementation invariant (no analyzer/reporting semantic changes) | ✅ honored |

**Regression gate:** all seven C6 Python suites green; `ctest -R c6-longitudinal` after CMake reconfigure.

**Next:** (historical) superseded by 03-7 plan lock entry above

### C6 Phase 3 — C6.3-03 Step 03-6 validation/CI plan 🔒 (2026-07-11)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-6 implementation lock  
**Depends on:** C6.3-03 Step 03-5 ✅

| Deliverable | Status |
|-------------|--------|
| Single atomic lock (03-6a–d implementation phases, not separate locks) | ✅ locked |
| Implementation invariant (no analyzer/reporting semantic changes) | ✅ locked |
| Layer A: R3–R7 protocol validation + `gate_status_golden.json` | ✅ locked |
| Layer B: R8–R9 engineering validation + CTest (CI-independent RC) | ✅ locked |
| R8 strengthened (empty plot_dir, JSONL immutability) | ✅ locked |
| R9 required vs optional artifacts | ✅ locked |
| Fixture read-only / no golden self-modification | ✅ locked |

**Internal phases:** 03-6a gate golden → 03-6b R3/R4 → 03-6c R8/R9 → 03-6d CTest.

**Deferred:** `analyzer_version`, final golden refresh (03-7); `run_c6_regression.py` (future, non-normative).

**Next:** (historical) superseded by 03-6 complete entry above

### C6 Phase 3 — C6.3-03 Step 03-5 CLI orchestration ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-5 implementation lock  
**Depends on:** C6.3-03 Step 03-1 ✅ · 03-4 ✅  
**Substeps:** 03-5a ✅ · 03-5b ✅ · 03-5c ✅ · 03-5d ✅

| Deliverable | Status |
|-------------|--------|
| `WriteOptions` + extended `write_outputs()` | ✅ |
| Frozen write order + JSONL immutability | ✅ |
| Two-phase summary patch (plot flags → summary only) | ✅ |
| CLI `--no-report`, `--no-plots` | ✅ |
| Delegation to report + plot modules | ✅ |
| O1–O6 orchestration tests (tempfile isolation) | ✅ |

**Regression gate:** all seven C6 suites green.

**Next:** (historical) superseded by 03-6 plan lock entry above

### C6 Phase 3 — C6.3-03 Step 03-5 orchestration plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-5 implementation lock  
**Depends on:** C6.3-03 Step 03-1 ✅ · 03-4 ✅

| Deliverable | Status |
|-------------|--------|
| Single atomic lock (03-5a–d execution substeps, not separate locks) | ✅ locked |
| Artifact pipeline ownership (orchestrator delegates only) | ✅ locked |
| Write order + JSONL immutability | ✅ locked |
| Two-phase summary patch (plot flags → summary only) | ✅ locked |
| Markdown timing (pre-plot; no second pass) | ✅ locked |
| CLI (`--no-report`, `--no-plots`, `--dry-run`) | ✅ locked |
| `WriteOptions` API + O1–O6 + tempfile isolation | ✅ locked |

**Internal substeps:** 03-5a `write_outputs` → 03-5b CLI → 03-5c delegation → 03-5d O1–O6.

**Deferred:** R3–R9, CTest, `analyzer_version`, golden refresh (03-6–03-7).

**Next:** (historical) superseded by 03-5 complete entry above

### C6 Phase 3 — C6.3-03 Step 03-4 plot module ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-4 implementation lock  
**Depends on:** C6.3-03 Step 03-3 ✅  
**Substeps:** 03-4a ✅ · 03-4b ✅ · 03-4c ✅ · 03-4d ✅

| Deliverable | Status |
|-------------|--------|
| `plot_cognitive_longitudinal.py` + `PlotResult` API | ✅ |
| Three PNG renderers (success / segments / efficiency) | ✅ |
| Skip rules (`incomplete`, matplotlib unavailable) | ✅ |
| Standalone CLI (`--summary`, `--plot-dir`) | ✅ |
| P1–P8 test harness | ✅ |
| `analyzer_golden_summary.json` unchanged (read-only) | ✅ |

**Regression gate:** plot suite + five existing C6 suites green.

**Next:** (historical) superseded by 03-5 plan lock entry above

### C6 Phase 3 — C6.3-03 Step 03-4 plot module plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-4 implementation lock  
**Depends on:** C6.3-03 Step 03-3 ✅

| Deliverable | Status |
|-------------|--------|
| Single atomic lock (03-4a–d execution substeps, not separate locks) | ✅ locked |
| Architectural boundary (plot module vs analyzer payload-only) | ✅ locked |
| Skip behavior (`incomplete`, matplotlib unavailable) | ✅ locked |
| Decision A: current-window-only success rate chart | ✅ locked |
| Decision B: empty segments → annotation, no skip flag | ✅ locked |
| `PlotResult` API + P1–P8 test plan | ✅ locked |
| Golden discipline — read-only `analyzer_golden_summary.json` | ✅ locked |

**Internal substeps:** 03-4a skeleton → 03-4b renderers → 03-4c CLI → 03-4d P1–P8.

**Deferred:** CLI orchestration, `--no-plots`, R8/R9, CTest, `analyzer_version` (03-5–03-7).

**Next:** (historical) superseded by 03-4 complete entry above

### C6 Phase 3 — C6.3-03 Step 03-3 safety gate wiring ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-3 implementation lock  
**Depends on:** C6.3-03 Step 03-2 ✅  
**Substeps:** 03-3a ✅ · 03-3b ✅ · 03-3c ✅ · 03-3d ✅

| Deliverable | Status |
|-------------|--------|
| `evaluate_safety_gates()` + `GateEvaluation` + `REQUIRED_GATE_HARNESSES` | ✅ |
| `compute_safety()` wired — stubs removed | ✅ |
| `THREAT_IDS` 12 → 14; gate threats active | ✅ |
| Golden diff gate — `flags`, `threats_disclosed` only | ✅ |
| G1–G5 + H10–H11 + golden H10 regression | ✅ |

**03-3d golden:** diff gate passed — removed `benchmark_regression_not_wired`; added 3× `gate_evidence_missing:*`; `threats_disclosed` now 6 sorted IDs (added `gate_evidence_missing`). Zero production-source modifications.

**Regression gate:** all six C6 suites green.

**Next:** (historical) superseded by 03-4 plan lock entry above

### C6 Phase 3 — C6.3-03 Step 03-2 threat umbrella ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2 umbrella  
**Substeps:** 03-2a ✅ · 03-2b ✅ · 03-2c ✅ · 03-2d ✅

| Substep | Evidence | Regression gate |
|---------|----------|-----------------|
| **03-2a** | Provenance contract + P1–P7 | `test_c6_longitudinal_provenance.py` |
| **03-2b** | Threat engine H1–H9 (14 checks) | `test_c6_longitudinal_threats.py` |
| **03-2c** | Analyzer integration I1–I5 | `test_c6_longitudinal_analyzer.py` |
| **03-2d** | Golden seal H10 (full payload) | `test_c6_longitudinal_analyzer.py` |

**03-2d golden:** diff gate passed — only `threats_disclosed` changed to 5 engine-sorted IDs. Zero production-source modifications.

**Next:** (historical) superseded by 03-3 complete entry above

### C6 Phase 3 — C6.3-03 Step 03-2d golden seal ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2d implementation lock  
**Depends on:** C6.3-03 Step 03-2c ✅

| Deliverable | Status |
|-------------|--------|
| Golden diff gate — only `threats_disclosed` changed | ✅ |
| `analyzer_golden_summary.json` updated (5 sorted threat IDs) | ✅ |
| H10 full payload compare re-enabled | ✅ |
| Production source firewall honored | ✅ |

**Regression gate:** all six C6 suites green.

**Next:** (historical) superseded by 03-2 umbrella entry above

### C6 Phase 3 — C6.3-03 Step 03-2d golden seal plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2d implementation lock  
**Depends on:** C6.3-03 Step 03-2c ✅

| Deliverable | Status |
|-------------|--------|
| Golden diff gate — only `threats_disclosed` may change | ✅ locked |
| H10 full payload compare (not threats-only) | ✅ locked |
| Re-enable `golden_summary`; no skipped tests | ✅ locked |
| Evidence block: 03-2b H1–H9 · 03-2c I1–I5 · 03-2d H10 | ✅ locked |
| Production source firewall (analyzer/threat/reporting unchanged) | ✅ locked |

**Next:** Say **implement** to update golden + re-enable H10.

### C6 Phase 3 — C6.3-03 Step 03-2c analyzer integration ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2c implementation lock  
**Depends on:** C6.3-03 Step 03-2b ✅

| Deliverable | Status |
|-------------|--------|
| `_build_threat_inputs()` single assembly path | ✅ |
| `build_threats()` removed; `detect_threats()` wired | ✅ |
| `prior_longitudinal_path` read-before-write | ✅ |
| I1–I5 integration tests | ✅ |
| `analyzer_golden_summary.json` unchanged (03-2d) | ✅ honored |

**Default fixture threats:** `env_hash_drift`, `fingerprint_mismatch`, `prompt_evolution`, `runtime_environment_drift`, `small_sample`

**Regression gate:** `python3 scripts/test_c6_longitudinal_analyzer.py` — I1–I5 + A1–A9 green; `golden_summary` skipped until 03-2d.

**Next:** (historical) superseded by 03-2 umbrella entry

### C6 Phase 3 — C6.3-03 Step 03-2c analyzer integration plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2c implementation lock  
**Depends on:** C6.3-03 Step 03-2b ✅

| Deliverable | Status |
|-------------|--------|
| Architectural boundary — analyzer assembles only; engine detects | ✅ locked |
| `_build_threat_inputs()` single assembly path | ✅ locked |
| Frozen `ThreatInputs`; prior JSONL read-before-write | ✅ locked |
| I1–I5 integration tests (I2 delegation parity) | ✅ locked |
| `golden_summary` deferred to 03-2d | ✅ locked |
| Firewall: no golden, reporting, gates, version bump | ✅ locked |

**Next:** Say **implement** to wire `detect_threats()` into analyzer.

### C6 Phase 3 — C6.3-03 Step 03-2b threat engine ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2b implementation lock  
**Depends on:** C6.3-03 Step 03-2a ✅

| Deliverable | Status |
|-------------|--------|
| `scripts/c6_longitudinal_threats.py` — `THREAT_IDS`, frozen `ThreatInputs`, `detect_threats()` | ✅ |
| `scripts/test_c6_longitudinal_threats.py` — H1–H8, H-null-1..5, H9 (14 checks) | ✅ |
| H5 `env.prov` on `run-c601`/`run-c602`; H6 `prior_longitudinal.jsonl` | ✅ |

**Regression gate:** `python3 scripts/test_c6_longitudinal_threats.py` — 14/14 green.

**Firewall:** analyzer, `analyzer_golden_summary.json`, reporting — unchanged.

**Next:** **03-2c** — implement per § Step 03-2c lock

### C6 Phase 3 — C6.3-03 Step 03-2b threat engine plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2b implementation lock  
**Depends on:** C6.3-03 Step 03-2a ✅

| Deliverable | Status |
|-------------|--------|
| Frozen `ThreatInputs` + pure `detect_threats()` | ✅ locked + implemented |
| `THREAT_IDS` registry (12 IDs; gates deferred 03-3) | ✅ locked |
| `distinct_non_null()` + `extract_env_fields_for_threats` (join parity) | ✅ locked |
| Tests H1–H8, H-null-1..5, H9; analyzer isolated | ✅ locked + implemented |
| Firewall: no analyzer, golden, reporting, CLI, version bump | ✅ honored |

**Next:** (historical) plan superseded by implementation entry above

### C6 Phase 3 — C6.3-03 Step 03-2a provenance contract ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Provenance fields (locked)  
**Depends on:** C6.3-03 Step 03-2 umbrella 🔒

| Deliverable | Status |
|-------------|--------|
| Composite `provenance_pin` = `(thoth_git_sha, basic_agent_git_sha)` | ✅ locked + implemented |
| `scripts/c6_longitudinal_provenance.py` — normalize, extract, `prompt_evolution_detected` | ✅ |
| `scripts/test_c6_longitudinal_provenance.py` — P1–P7 | ✅ |
| H5 fixture spec (`run-c601` / `run-c602` distinct tuples; physical edits in 03-2b) | ✅ locked |

**Regression gate:** `python3 scripts/test_c6_longitudinal_provenance.py` — 7/7 checks green.

**Production survey** (`logs/benchmark_env.jsonl`, 2026-07-10): 74+ `BENCHMARK_ENV` rows; `env.prov` keys `thoth_git_sha`, `basic_agent_git_sha`, `captured_at_ms`; P7 verifies production shape; example tuple drift `("9bf8fd5", "649d32c")` vs `("0a38f22", "77508c4")`.

**Next:** **03-2c** — analyzer integration

### C6 Phase 3 — C6.3-03 Step 03-2 threat umbrella 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-2 umbrella lock  
**Depends on:** C6.3-03 Step 03-1 ✅

| Deliverable | Status |
|-------------|--------|
| Substep decomposition 03-2a → 03-2b → 03-2c → 03-2d | ✅ locked |
| `runtime_environment_drift` rename + intent (replaces draft `hardware_env_drift`) | ✅ locked |
| `THREAT_SCHEMA_VERSION` 1.0 normative for detection + reporting | ✅ locked |
| H1–H8 tests; gate threats deferred to 03-3 | ✅ locked |

**Next:** Implement **03-2b** (plan locked; await explicit **implement**)

### C6 Phase 3 — C6.3-03 Step 03-1 renderer ✅ (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-1 implementation lock  
**Depends on:** C6.3-03 Step 03-0 ✅

| Deliverable | Status |
|-------------|--------|
| `scripts/c6_longitudinal_report.py` — `REPORT_SECTIONS`, `THREAT_SCHEMA_VERSION`, `THREAT_LABELS`, `render_report_sections()`, `render_markdown_report()` | ✅ |
| `scripts/test_c6_longitudinal_reporting.py` — R1, R1b, R2 | ✅ |
| `report_header_golden.md`, `report_header_incomplete_golden.md` | ✅ |

**Regression gate:** `python3 scripts/test_c6_longitudinal_reporting.py` — 3/3 checks green.

**Next:** Implement **03-2b** (plan locked; await explicit **implement**)

### C6 Phase 3 — C6.3-03 Step 03-1 renderer plan 🔒 (2026-07-10)

**Authority:** [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 § Step 03-1 implementation lock  
**Depends on:** C6.3-03 Step 03-0 ✅

| Deliverable | Status |
|-------------|--------|
| Step 03-1 implementation plan — `REPORT_SECTIONS`, `THREAT_SCHEMA_VERSION`, R1/R1b/R2, file map, scope firewall | ✅ locked (superseded by implementation entry above) |

**Approved for implementation.** Implemented in Step 03-1 renderer entry above.

**Next:** (historical) Step 03-1 code

### C6 Phase 3 — C6.3-03 Step 03-0 reporting contract ✅ (2026-07-10)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 🔒 · [`C6_phase3_reporting_contract.md`](C6_phase3_reporting_contract.md) RC v1.0 🔒  
**Depends on:** C6.3-02 ✅

| Deliverable | Status |
|-------------|--------|
| `docs/C6_phase3_reporting_contract.md` — markdown schema, plot specs, threat table, gate semantics, CI scope, R1–R9 tests | ✅ locked |

**Locked decisions:** separate RC v1.0 (not AC v1.1); conservative missing-gate semantics; summary-JSON-only plots; skip plots on incomplete reports; `analyzer_version` → `0.2.0` at implementation (03-7); required gates `reflection_ab`, `robustness`, `episodic_learning`; `REPORT_SECTIONS` registry; `THREAT_SCHEMA_VERSION` 1.0.

**Next:** Implement **03-2b** (plan locked; await explicit **implement**)


### C6 Phase 3 — C6.3-02 longitudinal analyzer ✅ (2026-07-10)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 🔒 · [`C6_phase3_analyzer_contract.md`](C6_phase3_analyzer_contract.md) AC v1.0 🔒  
**Depends on:** C6.3-01 ✅

| Deliverable | Status |
|-------------|--------|
| `scripts/analyze_cognitive_longitudinal.py` — join → window → stats → full JSONL payload | ✅ |
| `scripts/test_c6_longitudinal_analyzer.py` — A1–A9 + A4b–A4h trend/confidence tests | ✅ |
| Fixture extensions — terminal allowlist anchor, `analyzer_*_golden.json` | ✅ |

**Regression gate:** `python3 scripts/test_c6_longitudinal_analyzer.py` — 13/13 checks green.

**Outputs:** `logs/cognitive_longitudinal.jsonl` (append, full payload) · `logs/cognitive_longitudinal_summary.json` (latest snapshot).

**Join library fix:** `validate_env_rows` skips non-`BENCHMARK_ENV` sidecar rows (harness terminal events) without invalid-row penalty — required for production `benchmark_env.jsonl`.

**Next:** Implement **03-2b** (plan locked; await explicit **implement**)

### C6 Phase 3 — C6.3-01 join library + golden regression ✅ (2026-07-10)

**Authority:** [`C6_phase3_protocol.md`](C6_phase3_protocol.md) C6.3 v0.2.1 🔒 · [`C6_phase3_join_contract.md`](C6_phase3_join_contract.md) JC v1.0 🔒  
**Checkpoint:** C6.3-01 Steps 0–4 sealed — join-only (read-only; no runtime influence)

| Step | Deliverable | Status |
|------|-------------|--------|
| 0 | Join contract + v0.2.1 errata | ✅ |
| 1 | Synthetic fixtures + `golden_join_results.json` (10 cases) | ✅ |
| 2 | `scripts/c6_longitudinal_join.py` — deterministic join library | ✅ |
| 3 | `scripts/test_c6_longitudinal_join.py` — T1–T6 golden regression | ✅ |
| 4 | `--smoke` production smoke (segment-level counters, `report_completeness`) | ✅ |

**Regression gate:** `python3 scripts/test_c6_longitudinal_join.py` — 10/10 golden cases, deterministic output, idempotence, input immutability, validation smoke, C6-05 `MISSING_ARTIFACT`.

**Smoke (non-gating):** `python3 scripts/c6_longitudinal_join.py --smoke` — production path defaults; join problems do not fail exit code.

**Key files:** `scripts/c6_longitudinal_join.py`, `scripts/test_c6_longitudinal_join.py`, `tests/fixtures/cognitive_longitudinal/*`

**Next:** Implement **03-2b** (plan locked; await explicit **implement**)

### Phase E — EP-01 episodic authoritative inference harness ✅ (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 EP-01  
**Gate:** `THOTH_E2_EP01=1` (E2-29 → E2-28 spot-check → E2-30)

- Dual-mode `run_episodic_learning_benchmark`: `--mock` (default) · `--authoritative` / `--full`
- Isolated `inferTier()` branch for `episodic_learning_benchmark`
- Infrastructure only — no Phase E benchmark evidence in EP-01

### Phase E — EP-01.5 authoritative LLM wiring & planner contract ✅ (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 EP-01.5  
**Gates:** `THOTH_E2_EP015_PHASE1`…`PHASE5`; full close-out `THOTH_E2_EP015=1`

| Phase | Deliverable | Gate |
|-------|-------------|------|
| 1 | Owned `LLMInterface` + `set_llm_interface` in harness only | E2-31 |
| 2 | Declared tier `OLLAMA` at inputs boundary | E2-31b |
| 3 | Execution + pre-summary fail-closed (`AUTHORITATIVE_LLM_NOOP`) | E2-32 |
| 4 | Planner/LLM contract in `E2_PROTOCOL.md` | docs |
| 5 | E2-29 / E2-30 regression preserved | `THOTH_E2_EP015_PHASE5=1` |

- Does **not** change scoring formulas, corpus, or thresholds
- Unblocked Step 2 redo after investigation-hold artifacts (pre-EP-01.5) were invalidated

### Phase E Step 2 — authoritative STRICT trio evidence ✅ sealed (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 Step 2 · [`phase_e_strict_v1.md`](benchmark_results/phase_e_strict_v1.md)  
**Evidence scope:** `n=3_strict_trio`  
**Status:** ✅ Sealed after EP-01.5 redo — valid empirical evidence for Phase E v0.1  
**Runs:** A `run-1783639167839` · B `run-1783639378206`  
**E2-28:** PASS (bucket #0)  
**Seal commits:** `0a38f22` (sync) · `51b9cf0` (artifact seal) · `d5df718` (empirical-observation wording)  
**Outcome:** `mean_episodic_lift = 0.0` (reported; not softened)  
**Artifacts:** `docs/baselines/artifacts/phase_e/` · `docs/baselines/phase_e_run_manifest.json`

> **Superseded HOLD:** An earlier same-day investigation hold (LLM no-op pre-flight; runs `run-1783628170667` / `run-1783628248447`) is **not** certified evidence. Only the sealed redo above is in the Phase E v0.1 record.

### Phase E Step 3 — L4 verification package ✅ (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 Step 3  
**Status:** `l4_status: VERIFIED` · `e_q2_verification: true` · execution-based reproduction **deferred**  
**Package SHA-256:** `70d25560981f9c3322e59589e5867dda77c226833b3e1e7fb395fa3aef98a6ff`  
**Artifacts:** [`phase_e_l4_status.json`](baselines/phase_e_l4_status.json) · [`phase_e_l4_verification.md`](baselines/phase_e_l4_verification.md) · [`PHASE_E_PROVENANCE.md`](baselines/PHASE_E_PROVENANCE.md)  
**Plan / implementation:** `07491b4` · `e7e60ff`

### Phase E Step 4 — claims audit ✅ (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 Step 4  
**Artifacts:** [`phase_e_claims_audit.md`](baselines/phase_e_claims_audit.md) · [`phase_e_claims_audit.json`](baselines/phase_e_claims_audit.json)  
**Plan / implementation:** `3230362` · `6fdf086`  
**Result:** Remaining publishable claims map to certified evidence; negative findings retained (no quiet softening of lift=0.0)

### Phase E Step 5 — certification close-out ✅ (2026-07-09)

**Authority:** `cursor_list.md` § E.0.0 Step 5 · plan lock `a9ee09c`  
**Artifact:** [`phases/PHASE_E_COMPLETE.md`](phases/PHASE_E_COMPLETE.md) (certification only — no new analysis)  
**E-Q1…E-Q5:** answered with outward pointers; E-Q5 = scoped publication readiness only  
**Pause:** before Zenodo V3 / grant submission using new numbers

### E2 Phase D3 — Observability without influence ✅ complete (2026-07-07)

**Authority:** [`D_PHASE_PROTOCOL.md`](D_PHASE_PROTOCOL.md) § D3, [`cursor_list.md`](cursor_list.md) § D.3.0  
**Proof obligation:** Operational observability (metrics + trace) without reverse dependency or decision influence on the cognitive pipeline.

| Step | Invariant | Gate |
|------|-----------|------|
| 1 | Subscriber skeleton + coexistence | `THOTH_E2_D3_STEP1=1` |
| 2 | Metrics sink-only (E2-D3-01) | `THOTH_E2_D3_01=1` |
| 3 | Failure isolation (E2-D3-02) | `THOTH_E2_D3_02=1` |
| 4 | Structural audit (E2-D3-03) | `THOTH_E2_D3_03=1` |
| 5 | Plugin/config integration proof | `THOTH_E2_D3_05=1` |
| 6 | Umbrella proof-suite regression | `THOTH_E2_D3=1` |

**Umbrella gate:** `THOTH_E2_D3=1` executes the complete D3 proof suite (Steps 1–5). Each step establishes a different architectural invariant.

**Step 6 close-out (2026-07-07):** `THOTH_E2_D3=1`, `THOTH_E2_D2=1`, `THOTH_E2_D1=1`, `THOTH_E2_C5=1` green; full unit suite green (~15 min); G2 `ctest -R thoth-unit-tests` **993.5s** (within 1800s budget).

**Key files:** `metrics_subscriber.*`, `trace_subscriber.*`, `basic_agent_plugin.cpp`, `config.h` / `config.cpp`, `tests/unit_tests.cpp`

**Next:** D4–D5 ✅ complete — see Phase D section below.

### E2 Phase D — Evolution tier ✅ complete (2026-07-08)

**Authority:** [`D_PHASE_PROTOCOL.md`](D_PHASE_PROTOCOL.md) · [`D5_PROTOCOL.md`](D5_PROTOCOL.md) v0.1 🔒  
**Close-out:** [`phases/PHASE_D_COMPLETE.md`](phases/PHASE_D_COMPLETE.md)

**Governing question:** Can architecture evolve without losing trust?

| Checkpoint | Deliverable | Gate |
|------------|-------------|------|
| **E2-D1** | Event channel fan-out — Executive invisibility | `THOTH_E2_D1=1` |
| **E2-D2** | Episode replay + benchmark authority isolation | `THOTH_E2_D2=1` |
| **E2-D3** | Observability without authority | `THOTH_E2_D3=1` |
| **E2-D4** | Live INTEGRATION + STRICT authority preservation | `THOTH_E2_D4=1` |
| **E2-D5** | Evolution trust meta-proof (authority + behavioral + determinism + closure) | `THOTH_E2_D5=1` |

**D5 sub-gates:** `THOTH_E2_D5_AUTHORITY=1` (E2-D5-03), `THOTH_E2_D5_C5=1` (E2-D5-01), `THOTH_E2_D5_DETERMINISM=1` (E2-D5-02).

**Closure (2026-07-08):** `THOTH_E2_D5=1` green (~4.3 min sequential). Phase seal recorded in `PHASE_D_COMPLETE.md`. Preservation only — not promotion.

**Next:** Phase E v0.1 ✅ certified 2026-07-09 — [`phases/PHASE_E_COMPLETE.md`](phases/PHASE_E_COMPLETE.md). Paused before Zenodo V3.

### Cognitive hardening roadmap (C1–C7) — status at a glance

| ID | Area | Status | Log section |
|----|------|--------|-------------|
| **C1** | Planning quality / context management | ✅ Phases 1–5 | 2026-06-27 (C1) |
| **C2** | Chat RAG / retrieval ranking | ✅ Phases 0–3 | 2026-06-27 (C2) |
| **C3** | Reflection A/B measurement | ✅ | 2026-06-26 (C3) |
| **C4** | Developer & CI latency | ✅ Phases 1–2 | 2026-06-26 (C4) |
| **C5** | Robustness & failure tests | ✅ 10 cases | 2026-06-28 (C5) |
| **C6** | Cognitive metrics | ✅ Phases 1–2 | 2026-06-27 (C6 P1), 2026-06-29 (C6 P2) |
| **C7** | Runtime / production latency | ✅ Phases 1–3 | 2026-06-26 (C7) |

**GitHub (2026-07-01):** Thoth `de5a469`, Basic_agent `4c45aca` on `main` — E1 checkpoints D3–D5 (robustness, chat-RAG, GRAG harness wiring) pushed.

**NOTE ON DOCUMENTATION ACCURACY (2026-03-30)**: An internal audit revealed that some features listed as "complete" are actually in a prototype or stub state. This document is being updated to reflect the actual implementation status:
- **Self-Building Capability**: Harness tools exist (`project_analyze`, `run_tests`, `code_modify` read); **`apply_diff` is a stub**. Treated as **optional future expansion** — not scheduled active work (2026-06-17).
- **Trajectory Awareness**: Infrastructure is implemented; production `retrieval_config.json` sets `trajectory: 0.2` (2026-06-15). Benchmark shows mixed lift on `TRAJECTORY_DISAMBIGUATES` cases — see `docs/plan_reuse_tuning.md`.
- **Hierarchical Subgoals**: This is still in the planning phase.
- **Trace Resumption**: Full resumption is currently only authoritative through the SQLite persistence layer; log replay is for observability.

### E1 — Benchmark environment pinning ✅ complete

**Spec:** `docs/benchmark_environment.md` (v3.1). **Checkpoints A–E ✅** — closed 2026-07-01.

#### Checkpoint E — 2026-07-01

- **Scope:** Step 7 narrow double-bind mismatch in `BenchmarkRun::bindIndex()`; `scripts/compare_benchmark_env.py`; `check_baseline.py --require-env` (opt-in); five-harness identity + close-out pass; E1-17.
- **Step 7:** Second `bindIndex()` with different `index_hash` populates `index_mismatch { prior_hash, new_hash }` on sidecar + `BENCHMARK_INDEX_BOUND` JSONL; `run_id` / `environment_hash` unchanged. No `IndexManager` or production path changes.
- **Tests:** E1-17 green; E1-01–E1-16 green (`THOTH_MOCK_EPISODIC=1` full unit suite); `run_test_suite --dev` 7/7; `check_baseline.py --require-env` smoke; `compare_benchmark_env.py --strict` smoke on D1 sidecar.
- **Files:** `benchmark_context.cpp`, `tests/unit_tests.cpp`, `scripts/compare_benchmark_env.py`, `check_baseline.py`, `docs/benchmark_environment.md`.

**Five-harness identity pass (single table — close-out evidence):**

| Harness | Trigger | run_id | env_hash | index_hash | Terminal | Cognitive metrics |
|---------|---------|--------|----------|------------|----------|-------------------|
| D1 `run_test_suite` | E1-12 + `--dev` smoke | ✅ sidecar + JSONL | ✅ matches sidecar | ✅ non-empty after bind | `TEST_SUITE_COMPLETE` | ✅ 1 row / goal; attribution match |
| D2 `run_reflection_ab_benchmark` | E1-13 smoke | ✅ | ✅ | ✅ | (smoke path) | ✅ attribution match |
| D3 `run_robustness_suite` | E1-14 smoke | ✅ | ✅ | ✅ | (smoke path) | ✅ attribution match (C5-09 = 6 rows documented) |
| D4 `run_chat_rag_benchmark` | E1-15 smoke | ✅ | ✅ | ✅ | (smoke path) | **0** rows (retrieval-only) |
| D5 `run_grag_benchmark` | E1-16 smoke | ✅ | ✅ | ✅ | (smoke path) | **0** rows (retrieval-only) |

**Close-out:** All 9 boxes in `benchmark_environment.md` § Close-out criteria ticked. **E1 ✅ — proceed to E2 / G1d / B1.**

#### Checkpoint D5 — 2026-07-01

- **Scope:** `run_grag_benchmark` — Ollama preflight; env capture after research corpus index; `BenchmarkRunIdentity` passed to `BenchmarkReporter::reportToFile` (adopts E1 `run_id`/`env_hash`; legacy `benchmark-{timestamp}` fallback when identity empty); `GragBenchmarkRunRecorder` RAII; `sample_mode`/`cases_run` in `GRAG_BENCHMARK_COMPLETE` payload only (not env hash).
- **Pre-flight trace:** No `execute_goal`, `LLMPlanner`, `THOTH_MOCK_LLM`, or test-suite mock plumbing. `--sample` only truncates case list. `BenchmarkRunner` “mock” episode steps are SQLite trajectory fixtures for embedding — not LLM mocks. Real Ollama External embeddings throughout.
- **E1-16:** Full JSONL row assertion via existing `THOTH_WORKSPACE_PATH` (no new FileHandler hook).
- **Metrics note:** **0** `GOAL_COGNITIVE_METRICS` rows — retrieval-only.
- **Tests:** E1-16 green; `--sample` happy path (10 cases, exit 0); `GRAG_BENCHMARK_ABORTED` via `THOTH_GRAG_BENCHMARK_ABORT_SMOKE=1`.
- **Files:** `run_grag_benchmark.cpp`, `benchmark_reporter.h/cpp`, `tests/unit_tests.cpp`, `docs/benchmark_environment.md`.
- **Safe stop — next checkpoint: E**.

#### Checkpoint D4 — 2026-07-01

- **Scope:** `run_chat_rag_benchmark` — env capture after golden corpus index (External embeddings, `BenchmarkTier::OLLAMA`, `fetchOllamaSnapshot`); single `run_id` on all `CHAT_RAG_BENCHMARK_CASE` + `CHAT_RAG_BENCHMARK_SUMMARY` rows; `ChatRagRunRecorder` RAII (`CHAT_RAG_BENCHMARK_COMPLETE` / `CHAT_RAG_BENCHMARK_ABORTED`).
- **Ollama policy:** E1-15 is Ollama-independent (probe-stack smoke). Happy-path Ollama run + abort smoke are required stop gates when Ollama is reachable; if not reachable at commit time, log **“D4 wired, happy-path verification pending”** per `benchmark_environment.md` § Ollama availability.
- **Metrics note:** **0** `GOAL_COGNITIVE_METRICS` rows — retrieval-only harness; no `execute_goal`.
- **Tests:** E1-15 green; Ollama happy path 5/5 hit@1 (`run_id` on 6 JSONL rows); `CHAT_RAG_BENCHMARK_ABORTED` verified via `THOTH_CHAT_RAG_BENCHMARK_ABORT_SMOKE=1`.
- **Files:** `run_chat_rag_benchmark.cpp`, `tests/unit_tests.cpp`, `docs/benchmark_environment.md`.
- **Safe stop — next checkpoint: D5** (`run_grag_benchmark`).

#### Checkpoint D3 — 2026-07-01

- **Scope:** `run_robustness_suite` — probe-stack capture before case loop (`THOTH_MOCK_LLM` baseline, `clearRobustnessEnv()` per-case runs after create); single `run_id` across 7 `execute_goal` calls via `runRobustnessCase(spec, attribution)` / `runExecutiveCase` / C5-09 / C5-10; `RobustnessRunRecorder` RAII; `run_id`/`env_hash` on harness JSONL rows.
- **Metrics note (verified):** 7 attributed `execute_goal` invocations produce **6** `GOAL_COGNITIVE_METRICS` rows. **C5-09** uses one `ExecutiveController` (not two): slow then fast on the same instance. Pre-D3 baseline rebuilt from `fb4fd9f` robustness sources (`THOTH_COGNITIVE_METRICS_LOG` → 6 rows, no `slow concurrent goal`) — same count as post-D3. Mechanism: second `execute_goal` sets `stop_requested_`, joins `loop_thread_`; `run_loop()` exits without COMPLETED/FAILED → no metrics emit (contrast `abort()`, which does emit). Both C5-09 calls pass the same suite-wide `BenchmarkAttribution`; slow goal never reaches terminal emit, so attribution overwrite is immaterial. **Not an E1 regression.**
- **C5-10:** `teardown goal` metrics row present with matching `run_id`/`env_hash`; case still `DESTROYED no_crash=true`.
- **Tests:** E1-14 green; harness 10/10; `ROBUSTNESS_ABORTED` verified via `THOTH_ROBUSTNESS_BENCHMARK_ABORT_SMOKE=1`.
- **Files:** `run_robustness_suite.cpp`, `robustness_cases.h/cpp`, `tests/unit_tests.cpp`, `docs/benchmark_environment.md`.
- **Safe stop — next checkpoint: D4** (`run_chat_rag_benchmark`).

#### Checkpoint D2 — 2026-07-01

- **Scope:** `run_reflection_ab_benchmark` — probe-stack env capture (empty TfIdf index) before case loop; single `run_id` across 4 `execute_goal` calls; `ReflectionAbRunRecorder` RAII (`REFLECTION_AB_COMPLETE` / `REFLECTION_AB_ABORTED`); `run_id`/`env_hash` on `REFLECTION_AB_CASE` + `REFLECTION_AB_SUMMARY`; worker-thread crash limitation documented in `benchmark_environment.md` § Harness terminal events.
- **Pre-flight (D1 crash trace):** D1's worker-thread `std::terminate` was on the **test-suite path** (`LLMPlanner` + `THOTH_TEST_SUITE_DEV` mock responses + multi-step RETRIEVAL/LLM goals). Reflection A/B uses **`ReflectionAbMockPlanner`** (deterministic plans, no LLM JSON parsing), does not wire `LLMInterface`, and does not enable `THOTH_TEST_SUITE_DEV` — **does not share the crash code path**. Shared `THOTH_MOCK_LLM` alone is not the fragility; test-suite-specific mock plumbing is.
- **Tests:** E1-13 green (direct-controller smoke + non-empty `index_hash`); harness 2/2 cases, mean lift 0.5; 4 cognitive metrics rows share `run_id`/`env_hash`; `REFLECTION_AB_ABORTED` verified via `THOTH_REFLECTION_AB_BENCHMARK_ABORT_SMOKE=1`.
- **Files:** `run_reflection_ab_benchmark.cpp`, `tests/unit_tests.cpp`, `docs/benchmark_environment.md`.
- **Safe stop — next checkpoint: D3** (`run_robustness_suite`).

#### Checkpoint D1 — 2026-07-01

- **Scope:** `BasicAgentPlugin::buildTestSuiteBenchmarkInputs()` + `benchmarkIndexEnvironment()` (engine via `rag.engine` after move); `run_test_suite` captures env after `setRagFiles`, single `run_id` for suite; all `executeGoal` calls pass `run.attribution()`; stdout one-line env summary; `TestSuiteRunRecorder` RAII emits `TEST_SUITE_COMPLETE` or `TEST_SUITE_ABORTED` on all exit paths.
- **Tests:** E1-12 green (harness helper path smoke — sidecar + `cognitive_metrics.jsonl` `run_id`/`env_hash` match); `run_test_suite --dev` all TC pass; sidecar + `benchmark_env.jsonl` + cognitive metrics aligned; `TEST_SUITE_ABORTED` verified via `THOTH_TEST_SUITE_BENCHMARK_ABORT_SMOKE=1` (main-thread early exit → JSONL terminal event).
- **Files:** `basic_agent_plugin.h/cpp`, `tests/run_test_suite.cpp`, `tests/unit_tests.cpp`.
- **Safe stop — next checkpoint: D2** (`run_reflection_ab_benchmark`).

#### Checkpoint C — 2026-06-30 (closed 2026-07-01)

- **Scope:** `execute_goal(goal, BenchmarkAttribution={})` on `ExecutiveController`; `benchmark_attribution_` stored before `loop_thread_`; `GoalCognitiveMetricsRecord` + `CognitiveMetricsLogger::toJson` emit optional `run_id`/`env_hash`; `BasicAgentPlugin::executeGoal` overload; `THOTH_COGNITIVE_METRICS_LOG` test override.
- **Tests:** E1-09 – E1-11 green (attribution present; omitted without attribution; worker-thread cross-thread guard).
- **E1-11 guard (2026-07-01):** Asserts `STEP_STARTED` on thread ≠ caller (mid-execution worker read, not post-hoc luck); waits for terminal callback before thread check; final metrics must carry attribution — would fail harness-thread thread-local regression.
- **Files:** `executive_controller.h/cpp`, `cognitive_metrics.h`, `cognitive_metrics_logger.cpp`, `basic_agent_plugin.h`, `benchmark_execution_contract.h`, `tests/unit_tests.cpp`, `docs/benchmark_environment.md`.
- **Safe stop — next checkpoint: D1** (harness wiring begins; one harness per sub-session).

#### Checkpoint B — 2026-06-30

- **Scope:** `BenchmarkRun` / `BenchmarkContext::create`, sidecar + JSONL emit, `bindIndex()` merge under mutex, `GitMetadata`, `fetchOllamaSnapshot` / `isOllamaReachable`, `benchmark_execution_contract.h` design lock.
- **Tests:** E1-07 – E1-08 green (sidecar create + concurrent bindIndex merge).
- **Files:** `benchmark_context.*`, `git_metadata.*`, `ollama_snapshot.*`, `benchmark_execution_contract.h`, `tests/unit_tests.cpp`, `external/basic_agent/CMakeLists.txt`.
- **Safe stop — next checkpoint: C** (still no harness/GUI wiring).

#### Checkpoint A — 2026-06-30

- **Scope:** Nested benchmark environment structs; pure `assembleEnvironment()`; `inferTier()` / `hasTierMismatch()`; `computeEnvironmentHash()` (index-excluded) + `computeIndexHash()`; JSON round-trip; SHA-256 helper.
- **Tests:** E1-01 – E1-06 green (`thoth-unit-tests` with `THOTH_MOCK_EPISODIC=1`).
- **Files:** `external/basic_agent/include/benchmark_environment.h`, `external/basic_agent/src/benchmark_environment.cpp`, `tests/unit_tests.cpp`, `external/basic_agent/CMakeLists.txt`.
- **Safe stop — next checkpoint: B** (no production call sites touched).

<!--
#### Checkpoint B — (date)
- **Scope:** BenchmarkContext, GitMetadata, OllamaSnapshot, design-lock headers
- **Tests:** E1-07 – E1-08 green
- **Next:** Checkpoint C

#### Checkpoint C — (date)
- **Scope:** BenchmarkAttribution → execute_goal → CognitiveMetricsLogger (all call sites)
- **Tests:** E1-09 – E1-11 green; ctest fast green
- **Next:** Checkpoint D1

#### Checkpoint D1–D5 — (date each)
- **Scope:** one harness wired per sub-session
- **Next:** D(n+1) or E

#### Checkpoint E — (date)
- **Scope:** BENCHMARK_INDEX_BOUND, Python scripts, close-out
- **Tests:** E1-12; E1 close-out checklist complete
- **Status:** E1 ✅ — move summary to permanent section below
-->

### 2026-06-26 (E1 — v3.1 spec approved; checkpoint plan)

- **Technical:** v3.1 approved — explicit `BenchmarkAttribution` via `execute_goal()` (C7 `StepExecutionContext` pattern); no `setActive()` / thread-local. Sidecar mutex for `bindIndex()`; `check_baseline.py --require-env` opt-in only.
- **Process:** Multi-session checkpoints **A–E** — each ends compile-clean, test-green, committable. **Checkpoint C isolated** — hot-path signature change must not span sessions. Harness wiring D1–D5 one per sub-session.
- **Doc:** `docs/benchmark_environment.md` — authoritative implementation spec.
- **Next:** Checkpoint **A** (E1-01–E1-06).

### 2026-06-30 (M3 — `/prune` operational interface)

- **API:** `ConsolidationSource` (AUTOMATIC/MANUAL) separate from `ConsolidationReason`; `ConsolidationStatus`, `ConsolidationRequest`, `ConsolidationResult` frozen public contract.
- **Memory:** `getConsolidationStatus()`, `runConsolidation()`, `setGoalActiveChecker()`; goal-active guard unless `--unsafe`.
- **CLI:** `/prune` (default status), `explain`, `batch`, `run`; `--ignore-thresholds`, `--unsafe`.
- **Tracing:** `admin_command` + `memory_consolidation` with `requested_by`, `source`, `decision.reasons`.
- **Fix:** `configureConsolidation` uses `rag.engine.get()` (embed engine after move).
- **Tests:** M3-01 – M3-09 pass under `THOTH_MOCK_EPISODIC=1`.

### 2026-06-29 (Reflection & analysis — eval gap, consolidated roadmap)

- **Context:** C1–C7 + M1–M2 complete; external review (×2) + implementation analysis captured in `cursor_list.md` § Reflection & analysis.
- **Core gap:** Component/per-run eval exists; **longitudinal learning eval** does not — thesis claims (strategy promotion, consolidation → behavioral lift) need C6 Phase 3 + E2/E3.
- **New proposed IDs:** E1 (env pinning), E2 (episodic learning eval), E3 (SCR harness), G1d (trajectory ablation).
- **Roadmap:** M3/M4 → G1d+E1 → C6 Phase 3+E2+E3 → B1 (V3) → F3/F1 when eval shows bottleneck.

### 2026-06-29 (External review — documentation honesty)

Independent review (2026-06): Thoth docs are **unusually candid** about limits — mock Cognate benchmarks report 0.00 task success, trajectory $w_t$ shows mixed lift, subgoal trees are not built, and the 51× Cognate reasoning-depth figure is footnoted as iteration count under mock conditions (not real task completion). Captured in `cursor_list.md` § External review and `audit.md` §5 Known Gaps.

### 2026-06-29 (M2 — Age-based consolidation policy)

- **Policy:** `ConsolidationDecision` with `ConsolidationReason` bitmask (HOT_COUNT, SESSION_INACTIVE, OLDEST_MESSAGE; TOKEN_LIMIT/MEMORY_PRESSURE reserved).
- **Clock:** `Clock` / `SystemClock` / `FakeClock` injected into `MemoryPruner`.
- **Config:** `config.json` → `memory.max_hot_messages`, `memory.max_hot_age_days`, `memory.prune_batch_size`.
- **Orchestration:** `consolidateIfNeeded()` — batch loop (cap 5, no-progress guard, deferred trace); startup discovery without LLM; deferred consolidation on session switch.
- **GUI:** Timestamp-preserving `loadConversation()`; consolidate-before-trim on sync.
- **Tests:** `testM2StaleSessionUnderCap`, `testM2FreshSessionNoOp`, `testM2StartupDeferredNonActive`, `testM2TimestampPreservation`, `testM2MultiTriggerReasons`, `testM2BatchCapDeferred`.

### 2026-06-26 (M1.5 — Episodic verification gate complete; M1 verified)

- **Status:** M1 **verified**; M1.5 **complete**. Proceed to **M2**.
- **Gate spec:** `docs/episodic_memory_benchmark.md`
- **Tests passed** (`THOTH_MOCK_EPISODIC=1`):
  - M1.5a: `testEpisodicRetrievalEndToEnd` — Apollo fact → consolidate → warm → GRAG retrieval
  - M1.5b: `testConsolidationFailureEmbed`, `testConsolidationFailureTransaction` — hot unchanged on embed/DB failure
  - M1.5c: `testConsolidationLatencyRecorded` — `summary_ms`, `embed_ms`, `transaction_ms`, `consolidation_ms`
  - M1.5d: `testEpisodicMemoryBenchmarkNegative` — positive control + unrelated-query negative + under-cap guard

### 2026-06-29 (M1 — Memory consolidation implemented; M1.5 verification gate)

- **Status:** M1 **implemented**; verification tracked as **M1.5** (`episodic_memory_benchmark.md`).
- **Design**: `docs/memory_architecture.md` — working → episodic → semantic → procedural → archival; consolidation terminology.
- **Delivered**: EpisodicMemory, SummaryGenerator, warm_memory + warm_memory_embeddings, atomic txn, GRAG merge, GUI sync path.
- **Verification:** M1.5 gate — see 2026-06-26 entry above.

### 2026-06-29 (M1 — Memory consolidation / warm episodic tier — implementation detail)

- **Design**: `docs/memory_architecture.md` — working → episodic → semantic → procedural → archival; consolidation terminology.
- **EpisodicMemory** structured source of truth; JSON persistence only; `EpisodicMemoryRenderer` for prompt prose; canonical embed text for retrieval.
- **SummaryGenerator** → LLM (or `THOTH_MOCK_EPISODIC=1` in tests); fail-open with `summary_missing` + raw cold archive.
- **Atomic txn**: LLM/embed outside txn; `consolidateSessionBatch` writes warm + embedding + archive + hot delete in one COMMIT.
- **Schema**: `warm_memory`, `warm_memory_embeddings` (separate from content); `derived_from_hash`; `MemoryScope::SESSION`.
- **GRAG**: warm memories merged with document chunks before `GragScorer::rescore`.
- **GUI**: `loadConversationMemorySync` + trim after sync (no silent JSON drops on load).
- **Fixes**: `archived_at_ms` / summary timestamps use milliseconds.
- **Tests**: `testMemoryPruning`, `testMemoryPruningIntegration` extended for warm rows.

### 2026-06-29 (V1 — Manual GUI TEST_SUITE pass)

- **Goal**: Close V1 — GUI pass for `TEST_SUITE.md` TC-01–TC-07 with observability panels.
- **Checklist**: `docs/TEST_SUITE_GUI_CHECKLIST.md`.
- **Evidence**: GUI goal `Tell me about Thoth.` — completed, `grag_alpha=1.0`, 1683 tokens, session `session-1782581237114`; Plan Execution + GRAG Diagnostics confirmed working.
- **Regression**: Headless `run_test_suite --dev` 7/7; `ctest -L fast` 3/3.
- **Trace path**: `agent_workspace/decision_trace.jsonl` (not `logs/`).

### 2026-06-29 (C6 Phase 2 — Analysis tooling, tokens, GUI export)

- **Goal**: Complete C6 Phase 2 — turn append-only metrics into analyzable time-series with real token counts and GUI export.
- **Token tracking** (`llm_interface.h/cpp`):
  - `LlmTokenUsage` struct; `resetSessionTokenUsage()`, `sessionTokenUsage()`, `lastCallTokenUsage()`.
  - Ollama: `prompt_eval_count` + `eval_count` from `/api/generate` response.
  - OpenAI: `usage` object from chat completions.
  - Mocks/dev tier: char/4 estimate when provider counts unavailable.
  - `ExecutiveController` resets session at goal start; snapshots `planning_tokens` after each `create_plan`; emits `total_tokens`, `prompt_tokens`, `completion_tokens`, `planning_tokens`, `synthesis_tokens` in `GOAL_COGNITIVE_METRICS`.
- **Plot script**: `scripts/plot_cognitive_metrics.py` — latency breakdown, retrieval quality, token usage PNGs (`logs/plots/`). Requires `matplotlib`.
- **Summarize script**: extended with token field p50/p95.
- **GUI export**: Benchmarks → **Export Cognitive Metrics…** — copy `logs/cognitive_metrics.jsonl` to user path as JSONL or CSV.
- **Test**: `testLlmTokenUsage` in `thoth-unit-tests`.
- **Verify**: `ctest -L fast` 3/3; run a goal and inspect non-zero `total_tokens` in new log rows.

### 2026-06-28 (GitHub — C4 / C5 / C7 release)

- **Thoth** `5277413` — docs sync, submodule pointer, CTest `WORKING_DIRECTORY` fix.
- **Basic_agent** `2397385` — C5 robustness suite, C7 Phase 3 prefetch, C4 CI labels, mock LLM fixes.
- **Fast gate:** `ctest -L fast` → 3/3 (~70s): `test-suite-dev`, `reflection-ab-benchmark`, `robustness-suite`.
- **Repos:** [Thoth](https://github.com/stevemeierotto/Thoth) · [Basic_agent](https://github.com/stevemeierotto/Basic_agent) on `main`.

### 2026-06-27 (GitHub — C1 / C2 / C6 cognitive hardening release)

- **Thoth** `b4b6adf` — docs backlog + submodule pointer.
- **Basic_agent** `379c0c5` — C1 planner hardening, C2 chat RAG (Phases 0–3), C6 per-goal metrics.
- **Repos:** [Thoth](https://github.com/stevemeierotto/Thoth) · [Basic_agent](https://github.com/stevemeierotto/Basic_agent) on `main`.

### 2026-06-27 (C1 — Planning quality / context management)

- **Goal**: Fix planning quality constrained by context assembly — polluted memory injection, tail truncation dropping rules/schema, missing semantic validation, and unfiltered strategy blast. Expert-reviewed priority: prompt assembly → PlanValidator → memory hygiene → scored strategies → instrumentation.
- **Scope**: Goal execution (`LLMPlanner` → `WorkflowEngine`) only; conversation path handled separately by **C2**.

#### Phase 1 — Structured prompt assembly (memory budgets)

- **`prompt_factory.cpp`**: Planner prompts assembled as fixed sections — **Rules → Schema → Goal → optional experience**. Core sections never tail-truncated; experience competes for remainder and is dropped first when over budget.
- **`planner_injection_config.h`**: Formal budgets — rules 4 KB, schema 2 KB, goal 1 KB, plan reuse 1 KB, strategy 512 B, trajectory 512 B; minimum total budget 8 KB.
- **Default template reorder**: `plan_generation.tmpl` and bundled defaults put Rules/Schema before Goal.
- **`PlannerPromptMetrics`**: Byte counts per section for observability.

#### Phase 2 — PlanValidator (reject + limited repair + C++ fallback)

- **`plan_validator.h` / `plan_validator.cpp`**: New validation layer between JSON parse and execution.
  - **Parser** (`PlanParser`): valid JSON syntax.
  - **Validator** (`PlanValidator`): valid Thoth corpus Q&A plan — requires RETRIEVAL + LLM, rejects TOOL steps, enforces RETRIEVAL-first order.
  - **Limited repair**: wire missing LLM `depends_on` to prior RETRIEVAL only (deterministic).
  - **No semantic repair**: does not insert missing steps or convert step types.
  - **`createFallbackPlan()`**: programmatic RETRIEVAL → LLM plan in C++ after one LLM retry (no third LLM call).
- **`llm_planner.cpp`**: Wired LLM → parse → validate → execute path; logs `plan_generated`, `plan_validation_failed`, `plan_fallback_used`, `depends_on_repaired`.

#### Phase 3 — Memory hygiene

- **`goal_text_utils.h`**: `cleanGoalForStorage()` strips nested `[RELEVANT PAST APPROACHES…]` markers; `sanitizePlanOutline()` emits step-type summaries only.
- **`plan_reuse_config.h`**: Similarity floor 0.55; retrieve limit 1 (one similar plan); trajectory similarity floor.
- **`memory.cpp`**: `retrieveSimilarPlans` / `retrieveSimilarTrajectories` apply similarity floor — inject nothing below threshold.
- **`executive_controller.cpp`**: Store clean goals in `past_plans`; sanitized outlines in plan-reuse injection; reflection replan gets failure summary only (no plan-reuse re-injection).

#### Phase 4 — Strategy scoring (not disable)

- **`llm_planner.cpp`**: Top-1 promoted strategy selected by goal-embedding cosine similarity to strategy description + pattern (floor 0.40); replaces `getAllStrategies()` blast.

#### Phase 5 — Planner instrumentation

- **`PLANNER_CONTEXT_ASSEMBLY`**: Logs `rules_bytes`, `schema_bytes`, `goal_bytes`, `strategy_bytes`, `trajectory_bytes`, `plan_reuse_bytes`, `total_bytes`, `experience_dropped`, `strategy_similarity`.
- **`PLANNER_REVISION_CONTEXT`**: Same byte metrics for revision prompts.
- Feeds **C6** cognitive metrics roadmap.

- **Verification**: `cmake --build build/debug --target thoth-control-panel` ✅. Headless `run_test_suite` TC-01–TC-07 ✅ (2026-06-27).
- **Operator note**: Existing `agent_workspace/prompt_templates/plan_generation.tmpl` is only written when missing — delete or update manually for Rules-first template in an existing workspace. Existing `memory.db` may retain polluted goals until new runs overwrite history.

### 2026-06-27 (C2 — Chat RAG quality — Phases 0–3 complete)

End-to-end chat Q&A pipeline: observability → benchmark → retrieval tuning → grounded prompts. User-validated: GUI “Explain GRAG” returns accurate corpus-grounded answer.

#### Phase 0 — Chat RAG observability

- **Goal**: Instrument the conversation (`processQuery`) pipeline only — no retrieval, prompt, truncation, or tool-injection behavior changes. Make chat diagnosable the same way C1 made the planner diagnosable.
- **Log sink**: `logs/chat_rag.jsonl` (append-only, one `CHAT_RAG_CONTEXT` + one `CHAT_RAG_RESPONSE` per turn, linked by `request_id`).

#### Events and metrics

- **`CHAT_RAG_CONTEXT`** (before `llm.query()`): query, ranked documents (file, rank, chunk_id, score, chars, line range), `top_k`, byte counts (retrieved, tool_schema, conversation_history, memory_context, system_prompt), `final_prompt_chars`, truncation before/after + `truncated_section`, derived ratios (`grounding_ratio`, `tool_ratio`, `history_ratio`, `memory_ratio`), `llm_model`, `grounding_mode`.
- **`CHAT_RAG_RESPONSE`** (after LLM): `answer_chars`, `retrieved_doc_count`, `grounding_mode`, `fallback_used` (always false for chat today).

#### Code locations

| Metric / event | Collected in |
|--------------|--------------|
| Retrieval scores + ranked docs | `RAGPipeline::retrieveRelevant` → `GragDiagnostics*` out-param → `command_processor.cpp` `buildDocumentMetrics()` |
| Prompt section byte counts | `PromptFactory::buildChatPrompt()` → `ConversationPromptMetrics` |
| Truncation before/after + section | Section-protected assembly in `buildChatPrompt()` (Phase 3) |
| Final prompt + grounding ratios | `command_processor.cpp` `buildChatRagContextRecord()` |
| JSONL persistence | `ChatRagLogger` (`chat_rag_logger.cpp`) |
| Structured log + decision trace stages | `StructuredLogger` + `DecisionTraceLogger` stages `chat_rag_context` / `chat_rag_response` |

- **Verification**: `cmake --build build/debug --target thoth-control-panel` ✅. Run a GUI chat query and inspect `logs/chat_rag.jsonl`.

#### Phase 1 — Golden chat-RAG retrieval benchmark

- **Tool**: `./build/debug/external/basic_agent/run_chat_rag_benchmark` (requires Ollama for embeddings).
- **Corpus**: `agent_workspace/rag/` — `GRAG.md`, `cognate.md`, `HOWTO.md`, `AGENTS.md`.
- **Golden queries (5):** Explain GRAG → GRAG.md; What is Cognate → cognate.md; How do I use Thoth → HOWTO.md; agent conventions → AGENTS.md; quote GRAG first sentence → GRAG.md.
- **Log sink:** `logs/chat_rag_benchmark.jsonl`.
- **Baseline (2026-06-27):** hit@1 **2/5**, mean nDCG@1 **0.40** — AGENTS.md dominated definitional queries.

#### Phase 2 — Conversational retrieval tuning

- **Filename-aware boosts**, coverage recall supplementation, min-chunk filter (≥80 chars), session-scoped corpus via `setActiveCorpusFiles`, chunk metadata at injection.
- **Benchmark after tuning:** hit@1 **5/5**, mean nDCG@1 **1.00**, mean MRR **1.00**.

#### Phase 3 — Chat pipeline fixes (user validated)

- **Grounding rules** when RAG context present; **Q&A tool gating** via `looksLikeToolIntent()`; **section-protected truncation** (no tail-chop); fixed `grounding_ratio` / `tool_ratio` metrics; `llm_model` config fallback.
- **User validation (2026-06-27):** GUI “Explain GRAG” — accurate grounded answer, no fabricated acronyms.
- **Key files:** `chat_prompt_config.h`, `chat_query_utils.cpp`, `prompt_factory.cpp` (`buildChatPrompt`), `command_processor.cpp`.

### 2026-06-27 (C6 Phase 1 — Per-goal cognitive metrics logging)

- **Goal**: One unified append-only metrics row per goal execution for time-series analysis (feeds C3, C4, C7, benchmarks).
- **Log sink**: `logs/cognitive_metrics.jsonl` — event `GOAL_COGNITIVE_METRICS`.
- **Emit points**: `PLAN_COMPLETED`, `PLAN_FAILED`, `PLAN_ABORTED` in `ExecutiveController`.
- **Fields**: `plan_id`, `session_id`, `goal`, `outcome`, `total_wall_clock_ms`, `planning_time_ms`, `retrieval_time_ms`, `llm_synthesis_time_ms`, `step_count`, `retrieved_chunk_count`, `grag_alpha`, `grag_routing_mode`, `trajectory_score`, `final_success_score`, `reflection_count`, `revisions_count`, `plan_reused`, `total_tokens` (reserved, 0); **C7** adds `synthesis_prompt_chars`, `synthesis_context_truncated`.
- **Files**: `cognitive_metrics.h`, `cognitive_metrics_logger.cpp`; wired in `executive_controller.cpp`, `workflow_engine.cpp` (GRAG diagnostics on RETRIEVAL steps).
- **Verify**: Run a goal; inspect `logs/cognitive_metrics.jsonl` for one `GOAL_COGNITIVE_METRICS` row with non-zero latencies.

### 2026-06-26 (C3 — Reflection A/B measurement)

- **Goal**: Prove reflection replan improves recoverable failures and does not loop on timeout failures. Compare `max_reflections=0` vs `2`; log A/B outcomes append-only.
- **Policy**: `reflectionSkipReason()` suppresses replan when trajectory contains timeout errors (`timeout_failure`), reflection disabled (`max_reflections=0`), or budget exhausted.
- **Config**: `Config::max_reflections` (default 2); env `THOTH_MAX_REFLECTIONS`; wired via `ExecutiveController::set_max_reflections()` in `basic_agent_plugin.cpp`.
- **Harness**: `run_reflection_ab_benchmark` — mock-only (`THOTH_MOCK_LLM`, `THOTH_MOCK_STEP_TIMEOUT` for `timeout-step`).
  - **C3-01**: Recoverable NODE failure → reflection on rescues to COMPLETED (planner_calls 1→2).
  - **C3-02**: Timeout step → both arms FAILED, planner_calls=1 (no reflection replan).
- **Log sink**: `logs/reflection_ab_benchmark.jsonl` — `REFLECTION_AB_CASE` + `REFLECTION_AB_SUMMARY` (`mean_reflection_lift`).
- **C6 integration**: `GOAL_COGNITIVE_METRICS` now includes `max_reflections`, `reflection_skip_reason`.
- **Verify**: `./build/debug/external/basic_agent/run_reflection_ab_benchmark` → **2/2 cases pass**, mean reflection lift **0.5** (2026-06-26).

### 2026-06-26 (C4 Phase 1 — Developer / CI test-suite dev tier)

- **Goal**: Cut `run_test_suite` feedback from ~40 min (Ollama) to seconds for daily development; keep `--full` for production regression.
- **Harness**: `./build/debug/tests/run_test_suite --dev` (default) vs `--full`.
- **Mechanisms**:
  - `test_suite_dev.cpp` — deterministic mock LLM for planner + chat when `THOTH_TEST_SUITE_DEV=1`.
  - `BasicAgentPlugin` — TfIdf embeddings in dev tier; isolated index via `THOTH_TEST_SUITE_INDEX` (`test_suite_corpus/test_suite.rag_index.bin`); auto-save after index; skip re-index when fingerprints unchanged.
  - `workflow_engine` — existing `THOTH_MOCK_LLM` for LLM synthesis steps.
  - Dev TC-03 checks goal-scoped GRAG row (`goal_present`); full tier still requires `alpha > 0` and `direction_magnitude > 0`.
  - Scoring-type filter accepts `rag_hybrid` / `grag_blended_hybrid` (matches `GragScorer` output).
- **Verify**: `run_test_suite --dev` → **7/7 pass in ~10s** (2026-06-26). Second run skips 3/3 corpus files (cached index).

### 2026-06-26 (C4 Phase 2 — CI tier wiring)

- **Goal**: Wire dev vs full regression into CTest and GitHub Actions so PRs get fast feedback and production path runs on schedule.
- **CTest** (`tests/CMakeLists.txt`):
  - `thoth-unit-tests` — label `pr;unit`
  - `test-suite-dev` — label `pr;fast;cognitive`
  - `reflection-ab-benchmark` — label `pr;fast;cognitive`
  - `robustness-suite` — label `pr;fast;cognitive` (added 2026-06-28 with **C5**)
  - `test-suite-full` — `-DTHOTH_TEST_SUITE_FULL=ON`; labels `nightly;ollama`
- **Local:** `ctest -L fast` (~70s, 3 cognitive tests); `ctest -L pr` (full PR gate)
- **GitHub Actions:**
  - PR/push: `ctest -L pr`
  - `cognitive-regression-nightly`: schedule + `workflow_dispatch`; installs Ollama, pulls `qwen2.5:3b` + `nomic-embed-text`, runs `test-suite-full`
  - Checkout uses `submodules: recursive` for `external/basic_agent`
- **Verify**: `ctest -L fast` passes locally after reconfigure.

### 2026-06-26 (C7 Phase 1–2 — Runtime latency)

- **Goal**: Speed up production goal execution (not CI mocks) while preserving GRAG quality and plan correctness.
- **Phase 1 — hot-path optimizations**:
  - `grag_scorer.cpp`: batch TF-IDF chunk embeddings during keyword rescoring (was N serial `embed()` calls).
  - `executive_controller.cpp`: `refresh_goal_state_embeddings_unlocked()` — single `embedBatch` for goal G + current state C at plan start/resume; per-step loop uses state-only `embed()` (avoids re-embedding goal every tick and fixed reflection-ab stack smash under concurrent teardown).
  - `workflow_engine.cpp`: cap retrieved context for LLM synthesis (`synthesis_max_context_chars`, default 8192).
  - `llm_interface.cpp`: send Ollama `options.num_predict`; synthesis steps use `synthesis_num_predict` (default 512).
  - `config.h`: `synthesis_max_context_chars`, `synthesis_num_predict`.
  - C6 fields: `synthesis_prompt_chars`, `synthesis_context_truncated`.
- **Phase 2 — analysis**: `scripts/summarize_cognitive_metrics.py` — p50/p95 for wall-clock, planning, retrieval, synthesis.
- **Verify**: `cmake --build build/debug --target thoth-control-panel`; `ctest -L fast` 3/3 (~70s after **C5** added robustness-suite).
- **CTest fix**: cognitive tests set `WORKING_DIRECTORY` to repo root so relative `agent_workspace/memory.db` resolves correctly.

### 2026-06-26 (C7 Phase 3 — Parallel RETRIEVAL + prefetch)

- **Goal**: Overlap independent RETRIEVAL steps and hide retrieval latency behind the last blocking dependency.
- **Embedding snapshots**: `StepExecutionContext` carries G/C/T vectors at dispatch; `executeRetrieval` passes them to GRAG (thread-safe parallel retrieval).
- **Scheduling**: `max_parallel_retrieval` cap (default 4); independent ready RETRIEVAL steps dispatch concurrently via existing async harness.
- **Prefetch**: when `enable_retrieval_prefetch=true`, PENDING RETRIEVAL steps with exactly one RUNNING dependency start early; results cached and applied on dependency success (`retrieval_prefetch_hits` tracked internally).
- **Lifecycle**: `~ExecutiveController` drains active + prefetch futures before teardown (fixes stack smash in reflection A/B harness).
- **Config**: `max_parallel_retrieval`, `enable_retrieval_prefetch` in `config.json`.
- **Test**: `testParallelRetrieval` — verifies two independent RETRIEVAL steps overlap.
- **Verify**: `ctest -L fast` 3/3; `./tests/thoth-unit-tests` (parallel retrieval test passes).

### 2026-06-28 (C4 & C7 — Latency work closed)

**C4 (Developer & CI)** and **C7 (Runtime / production)** are separate problems with separate solutions — both complete. Cross-reference: `docs/cursor_list.md` § C4, § C7, and comparison table.

| | C4 | C7 |
|--|----|----|
| **Problem** | Slow feedback loop for developers and CI | Slow per-goal execution in production |
| **Approach** | Mocks, tiny corpus, cached index, tiered CTest | Hot-path optimization, synthesis caps, parallel scheduling |
| **Success** | `run_test_suite --dev` ~10s; `ctest -L fast` ~70s | Configurable prefetch + batch embed; metrics via C6 + `summarize_cognitive_metrics.py` |
| **Regression guard** | Nightly Ollama `test-suite-full` | C1/C2/C3/C5 harnesses unchanged |

### 2026-06-28 (C5 — Robustness & failure tests)

- **Goal**: Fast mock-only regression for planning, retrieval, execution, reflection, and lifecycle failure modes. Observable outcomes only (terminal state, bounded retries, structurally valid plans).
- **Harness**: `run_robustness_suite` + `robustness_cases.*` — 10 cases in five categories; append-only `logs/robustness_suite.jsonl` with `pass_reason` per case.
- **Production tweaks** (behavioral, not test-only):
  - Empty index vs empty retrieval: populated index + zero matches → RETRIEVAL succeeds with `retrieval_empty=true`; empty index → FAILED.
  - Synthesis prompt: explicit `No relevant documents found.` when no chunks in context.
  - `THOTH_MOCK_LLM_UNAVAILABLE` + LLM `[Error]` responses fail steps cleanly.
  - Null-safe step `payload` handling in workflow engine.
  - Mock LLM path builds synthesis prompt before short-circuit (no `LLMInterface` required for mocks).
- **CI**: `ctest -L fast` → 3 tests (~70s): dev TEST_SUITE + reflection A/B + robustness suite.
- **Verify**: `./build/debug/external/basic_agent/run_robustness_suite` — 10/10 pass.

### 2026-06-18 (Tier 1 — Audit refresh + automated verification)

- **`audit.md`:** Full refresh — `allow_shell_exec` marked fixed (P1.5); portable `FileHandler` path wording; 2026-06-18 verification run documented.
- **`VERIFIED_BASELINE.md`:** §5 split automated (ctest + grep, 2026-06-18) vs historical manual TC pass (2026-03-12).
- **`AGENTS.md`:** Removed stale `allow_shell_exec` bypass note.
- **`ctest`:** 100% pass (~100s). Manual TC-01–TC-07 deferred to GUI session.

### 2026-06-17 (P2.6 — Benchmark Interpretation)

- **`benchmark_results.md`:** “How to Read These Runs” guide (corpus / case mix / when to cite which delta).
- **`GRAG.md`:** Validation status corpus-qualified; §5 split canonical (100-case, +0.041 / +0.202) vs early sandbox (+0.200); trajectory audit → PARTIAL; self-building → optional future expansion.
- **`MYPAPER.md` (Zenodo):** §4 table and claims aligned to Mar 14 hardened 100-case run; removed stale 563-chunk figures.
- **`AGENTS.md`:** GRAG empirical validation line updated to match canonical benchmark.

### 2026-06-17 (P2.5 — Scratch Doc Cleanup)

- Merged UI scratch notes into `ui_improvements.md` §9–§12; merged `TEST.md` concurrency protocol into `TESTING.md`.
- Deleted: `tmp.md`, `tmp2.md`, `tmp_ui.md`, `tmp_tools.md`, `tmp_science.md`, `qwen_reply.md`, `TEST.md`, `gemini_thoughts.md`.
- Linked `HOWTO.md`, `new_corpus_tests.md`; banner on `old_improvements.md`.

### 2026-06-17 (P2.4 — Narrative Doc Honesty)

- **`README.md`**: Known gaps table; Cognate benchmark caveat; Phase 3 partial.
- **`COGNATE_V2.md`**: Typo fix; mock-environment footnote for 51× reasoning depth.
- **`MYPAPER.md`**: §3.4 Adaptive Graph Learning marked implemented; §4 benchmark table aligned to hardened 100-case run (P2.6).
- **`cognate.md`**: §5 future frontiers aligned with graph learning complete and self-building as optional expansion.
- **Removed** `gemini_thoughts.md` (superseded by `README.md`, `audit.md`, `cursor_list.md`).

### 2026-06-17 (P2.3 — Roadmap Phase Table Alignment)

- **Goal**: Align `improvements.md` Phase 3–5 table and step headers with `completed_improvements_log.md` reality.
- **Phase Order table**: Phases 3–5 marked 🔶 Partial with status legend.
- **Per-phase rollups**: Step-level ✅ / 🔶 / 📋 / 🚫 status tables added for Phases 3, 4, 5.
- **Step headers**: Completed steps point to log entries; pause gates removed from finished work.
- **Close-outs**: Phase 3–5 close-out checklists updated to show what passes vs. deferred today.

### 2026-06-16 (P1.6 — Memory Pruning Integration + GUI Hot-Tier Trim)

- **Goal**: Wire `MemoryPruner` into runtime and stop unbounded growth in SQLite + `chat_sessions.json`.
- **Session scoping**: `Memory::setActiveSessionId()` / `getActiveSessionId()`; `BasicAgentPlugin::setSessionId()` now updates memory before controller/RAG.
- **Auto-prune**: `MemoryPruner` constructed in `Memory` constructor; `maybePruneAfterWrite()` runs after each `addMessage()` (outside `mtx` lock).
- **Shared limits**: `memory_pruning_config.h` — `kMaxHotMessages=50`, `kPruneBatchSize=10` (used by pruner, tests, and GUI).
- **GUI**: `MainFrame` trims each session to hot-tier cap on load and before save (`TrimSessionMessagesForPersistence`).
- **Tests**: `testMemoryPruningIntegration`, `testMemorySessionScoping` (added; not run in this pass).

### 2026-06-15 / 2026-06-16 (P1 Alignment: Security, Trajectory Config, Plan Reuse)

- **Branch:** `cursor/p1-plan-reuse-security-observability` → merged to `main` (2026-06-16).
- **Submodule:** `external/basic_agent` @ `2953068` (plan reuse, shell gating, observability).
- **P1.1 — Trajectory weight activated**:
    - Set `agent_workspace/retrieval_config.json` → `"trajectory": 0.2` (local runtime file; gitignored).
    - Full GRAG benchmark: overall nDCG +0.042; trajectory case type −0.037 (documented in `docs/benchmark_results.md`).
- **P1.5 — `allow_shell_exec` enforcement**:
    - `run_tests` and `code_modify build` gate on `Config::allow_shell_exec`; `ToolRegistry::setConfig()` wired from plugin; unit test `testAllowShellExecGate`.
- **P1.3 — Plan history reuse**:
    - **Goal**: Make `retrieveSimilarPlans()` operational and observable across executive, planner, storage, and GUI.
    - **Implementation**: Cosine similarity over `past_plans` (v2) with tunable thresholds in `plan_reuse_config.h`; injection in `execute_goal` and reflection replan; events `PLAN_REUSE_INJECTION`, `REFLECTION_REPLAN`, `PLAN_HISTORY_STORED`; planner logs `PLANNER_CONTEXT_ASSEMBLY`, `COGNATE_PLAN_PERSISTED`.
    - **Deadlock fix (2026-06-16)**: Observability helpers no longer call `emit_event()` while holding `ExecutiveController::mutex_`; UI events deferred until after unlock.
    - **Documentation**: `docs/plan_reuse_tuning.md` (thresholds, trajectory, observability map); `docs/cursor_list.md` updated for P1.1/P1.3/P1.5.
    - **Tests**: `testPastPlanRetrieval`, `testAllowShellExecGate`; `ctest --output-on-failure` **100% green** (2026-06-16, ~78s).

### 2026-06-13 (Fresh-Start Alignment & Reflection Test Verification)

- **Alignment Backlog (`docs/cursor_list.md`)**:
    - **Goal**: Produce a prioritized, honest gap list between documentation claims and code/test reality after returning to the project.
    - **Implementation Details**: Audited build, unit tests, specs, and roadmap docs; documented open items by priority (P1–P4). Priority 0 (reflection test + green ctest) marked resolved after verification below.
- **Reflection Loop Unit Test (`testReflectionLoop`)**:
    - **Goal**: Automate verification that low trajectory scores trigger a second `IPlanner::create_plan()` call (reflection replan).
    - **Root Cause**: The test used an all-LLM mock plan; `WorkflowEngine::executeLLM()` stub always succeeds → score 1.0 → reflection never fired. This was a **test design issue**, not an ExecutiveController regression.
    - **Fix**: First mock plan uses a failing `StepType::NODE` step; reflection replan uses `LLM`. Added assertions for `Reflection:` goal suffix, two `PLAN_CREATED` events (async-safe polling), terminal `COMPLETED` state, and active plan id `reflection-plan-2`.
    - **Documentation**: Added reflection testing guidance to `docs/TESTING.md`.
    - **Verification**: `ctest --output-on-failure` passes 100% on `main` (2026-06-13).
- **Main Integration (merged to `main`)**:
    - Consolidated pending GUI/benchmark work (`BenchmarkWindow`, `ChatSessionRenderer`, graph/session UI), thesis doc assets, `.editorconfig`, and `basic_agent` pointer update (`f5d5b37` reflection scoring hardening).

### 2026-03-29 (Cognitive Loop Stability & Score Accuracy)

- **Reflection Loop & Success Scoring Hardening**:
    - **Goal**: Resolve the "Always 0 Success Score" bug and prevent infinite reflection loops.
    - **Implementation Details**:
        - **Decoupled Scoring**: Refactored `calculate_trajectory_score` to use explicit success flags instead of relying on transient controller states, ensuring accurate scoring (1.0 for success) at the moment of plan completion.
        - **Empty Plan Guard**: Updated `decide_transition` to handle plans with 0 steps. These are now correctly scored as 0.0 and routed through the reflection loop for repair or marked as `FAILED` if unrecoverable.
        - **Terminal State Enforcement**: Guaranteed that plans with 0 steps cannot transition to `COMPLETED`, ensuring the "Success" status accurately reflects actual work performed.
    - **Verification**: Successfully recompiled; verified logic via code review. **Automated coverage completed 2026-06-13** via strengthened `testReflectionLoop` (see entry above).

### 2026-03-29 (Production-Grade Benchmark UI)

- **Benchmark Execution & Visualization Layer**:
    - **Goal**: Enable real-time execution and visualization of agent benchmarks (`run_grag_benchmark`, `run_cognate_benchmark`) directly from the Thoth UI.
    - **Implementation Details**:
        - **BenchmarkWindow**: Implemented a dedicated `BenchmarkWindow` for real-time output visualization using a multi-line, monospace `wxTextCtrl`.
        - **Thread-Safe Pipe Handling**: Developed an asynchronous pipe reading mechanism using a 100ms `wxTimer` and thread-safe `wxTheApp->CallAfter` with explicit buffer copying to prevent corruption.
        - **Process Lifecycle Management**: Implemented robust process control with `wxProcess`, supporting graceful termination (SIGTERM) and timed escalation to force-kill (SIGKILL) via a non-blocking `wxTimer`.
        - **SQLite Concurrency Guard**: Added a singleton execution constraint in `MainFrame` to prevent database contention and deadlocks during benchmark runs.
        - **Robust Path Resolution**: Implemented `AgentInterface::GetBenchmarkBinaryPath` to dynamically locate benchmark executables across multiple build configurations (Debug/Release) without hardcoding.
        - **Observability Integration**: Integrated anchored regex parsing for real-time metric extraction (`nDCG@5`, `Success Rate`) and a "View Results" handler to open `docs/benchmark_results.md`.
        - **Shutdown Protection**: Added a `MainFrame` close handler to ensure running benchmarks are terminated before application exit, preventing zombie processes.
    - **Verification**: Successfully recompiled; verified process lifecycle, path resolution, and thread-safe output streaming via integrated GUI testing.

### 2026-03-28 (Cognate V2 — Phase 5.2)

- **Thesis Validation: Strategy Adoption & Learning Curve**:
    - **Goal**: Empirically prove that the system learns from its own history and improves planning via strategy adoption.
    - **Implementation Details**:
        - **Persistence Hardening**: Resolved a multi-stage data persistence failure by implementing SQLite schema migrations for `trajectories` and `strategies` tables and fixing NULL-BLOB binding for empty embeddings.
        - **Learning Curve Benchmark**: Enhanced `run_cognate_benchmark` to perform a two-pass evaluation (Cold vs. Warm start).
        - **Empirical Proof**: Successfully demonstrated **Autonomous Strategy Promotion**:
            - Pass 1 (Cold): 0 strategies.
            - Pattern Extraction: 9 trajectories processed.
            - Promotion: 1 high-success pattern promoted to first-class Strategy (Threshold: 80% Success / 3 Runs).
            - Pass 2 (Warm): Strategy Library active and utilized by the planner.
    - **Verification**: Benchmark tool output confirmed the promotion of `RETRIEVAL -> TOOL:llm_reasoning` pattern after 3 successful runs.

### 2026-03-28 (Cognate V2 — Phase 5.1)

- **Thesis Validation: Standard vs. Scientific Benchmarks**:
    - **Goal**: Generate empirical data for comparative analysis of different cognitive execution strategies.
    - **Implementation Details**:
        - **Benchmark Tooling**: Developed a dedicated `run_cognate_benchmark` executable to automate multi-task evaluation.
        - **Comparative Metrics**: Implemented tracking for Success Rate, Average Steps, and Reasoning Depth (iterations).
        - **Infrastructure Integration**: Wired the benchmark tool to use the same `ExecutiveController` and `ScientificExecutionMode` logic as the main application.
    - **Verification**: Ran a comparative benchmark across 10 complex engineering tasks; confirmed that Scientific mode correctly utilizes iterative convergence (avg depth 198.3 steps per goal) compared to linear Standard mode. Results recorded in `docs/benchmark_results.md`.

### 2026-03-28 (Cognate V2 — Phase 4.2)

- **Observability Layer: Cognitive Loop Graph Visualization**:
    - **Goal**: Provide a real-time visual representation of the Cognate architecture's state transitions for thesis demonstration.
    - **Implementation Details**:
        - **Custom Drawing**: Implemented a directed graph rendering engine in `GraphPanel` using `wxGraphicsContext`.
        - **Architecture Mapping**: Defined 6 core cognitive nodes: Goal Ingestion, LLM Planner, Executive Controller, Scientific Mode, Strategy Engine, and Hybrid Memory.
        - **Dynamic Highlighting**: Wired `ControllerState` events to active node highlighting (e.g., the "Scientific Mode" node glows green when the scientific execution strategy is active).
        - **Sub-stage Mapping**: Mapped `reasoning_stage` metadata (Hypothesis, Feasibility, etc.) to high-level architecture nodes to ensure consistent visual feedback.
    - **Verification**: Successfully recompiled; verified state-to-node mapping via UI code review and event bus integration checks.

### 2026-03-28 (Cognate V2 — Phase 4.1)

- **Observability Layer: Trajectory Viewer 'Plan vs. Reality' Wiring**:
    - **Goal**: Visualize the evolution of goal execution by comparing initial plans with actual steps taken.
    - **Implementation Details**:
        - **ID Alignment**: Corrected a discrepancy in `ExecutiveController` where `episode_id` and `trajectory_id` prefixes were mismatched, ensuring SQLite records are correctly linked in the UI.
        - **UI Enhancement**: Upgraded `TrajectoryViewer` to render a hierarchical "Initial Plan vs. Reality" view using `wxTreeListCtrl`.
        - **Plan Visualization**: Added an "Initial Plan" child node under each trajectory to show the LLM's original reasoning before execution.
        - **Reality Visualization**: Added a "Reality (Steps Taken)" node to show the actual actions, results, and revisions performed by the controller.
    - **Verification**: Successfully recompiled both the core library and the GUI; verified data alignment via unit tests and UI code review.

### 2026-03-28 (Cognate V2 — Phase 3.2)

- **Experience-Guided Planning: Strategy Injection & Verbose Logging**:
    - **Goal**: Prove causation by explicitly injecting learned strategies into the LLM planning prompt and logging the process.
    - **Implementation Details**:
        - **Contextual Injection**: Updated `LLMPlanner::create_plan` to retrieve high-success strategies from memory and inject them as a formatted `[LEARNED STRATEGIES]` block into the prompt.
        - **Trajectory Integration**: Added simultaneous injection of relevant past trajectories to provide the LLM with full execution context.
        - **Verbose Causation Logging**: Implemented explicit `STRATEGY_INJECTION` and `TRAJECTORY_INJECTION` events in `decision_trace.jsonl` to track exactly what knowledge was provided to the planner for every goal.
    - **Verification**: Added `testStrategyInjection` to `thoth-unit-tests`; verified that the strategy retrieval and injection logic is correctly reached during plan generation.

### 2026-03-28 (Cognate V2 — Phase 3.1)

- **Strategy Engine 2.0: Semantic Promotion & Library**:
    - **Goal**: Implement rigorous strategy extraction from execution trajectories to enable experience-guided learning.
    - **Implementation Details**:
        - **Semantic Pattern Extraction**: Upgraded `StrategyEngine` to detect sequences of Tool calls (e.g., `TOOL:project_analyze`) and Step Types (e.g., `RETRIEVAL`), moving beyond raw enums.
        - **Promotion Logic**: Enforced the thesis-critical **80% success / 3-run threshold** for pattern promotion to first-class `Strategies`.
        - **Strategy Library**: Expanded the `Strategy` struct with `reasoning_stage` and metadata for better planning context.
        - **Deterministic Stability**: Implemented hash-based deterministic Strategy IDs to prevent duplication across analysis cycles.
    - **Verification**: Added `testStrategyPromotion` to `thoth-unit-tests`; verified that 3 successful simulated runs correctly trigger a strategy promotion with the expected semantic pattern string.

### 2026-03-28 (Cognate V2 — Phase 2.2)

- **Scientific Reasoning Engine: Convergence & Infinite Loop Protection**:
    - **Goal**: Define rigorous exit conditions for iterative reasoning loops to ensure genuine convergence.
    - **Implementation Details**:
        - **Convergence Logic**: Implemented `is_converged()` in `ScientificExecutionMode` based on numerical stability of confidence scores ($\Delta < 0.05$) over an observation window of 2 iterations.
        - **Confidence History**: Added `confidence_history` to `ProblemState` to track progress across iterations and restarts.
        - **Safety Gates**: Enforced a `MAX_ITERATIONS = 5` fallback to prevent infinite loops.
        - **Loop Exit Events**: Standardized logging and events for convergence detection vs. max iteration limits.
    - **Verification**: Added `testScientificConvergence` to `thoth-unit-tests`; verified the system correctly identifies convergence and transitions back to `IDLE` after 4 iterations.

### 2026-03-28 (Cognate V2 — Phase 2.1)

- **Scientific Reasoning Engine: 4-Stage Iterative Loop**:
    - **Goal**: Implement a real iterative reasoning loop that converges on solutions.
    - **Implementation Details**:
        - **Stage Logic**: Replaced the prototype stub in `ScientificExecutionMode` with a structured 4-stage loop: Hypothesis Generation, Constraint Extraction, Feasibility Evaluation, and Final Selection.
        - **State Integration**: Wired the `ProblemState` into every stage, ensuring hypotheses and constraints are tracked across iterations.
        - **Observability**: Standardized `ControllerEvent` emission for each reasoning stage, providing real-time telemetry for the UI.
    - **Verification**: Added `testScientificLoopStages` to `thoth-unit-tests`; confirmed all 4 stages are visited and the `ProblemState` is correctly updated.

### 2026-03-28 (Cognate V2 — Phase 1.3)

- **Unified Event Bus for UI Observability**:
    - **Goal**: Lock down a structured event schema to ensure consistent observability across reasoning stages.
    - **Implementation Details**:
        - **Schema Standardization**: Standardized the `ControllerEvent` metadata payload to include mandatory fields: `reasoning_stage`, `confidence_score`, `success`, and `iteration_count`.
        - **Automatic Enrichment**: Updated `ExecutiveController::emit_event` to automatically populate these fields based on `EventType` and internal state (e.g., `reflection_count_`).
        - **Terminal Handling**: Guaranteed `success: false` for `PLAN_FAILED` and `PLAN_ABORTED` events.
    - **Verification**: Added `testEventSchemaStandardization` to `thoth-unit-tests`; verified all Cognate V2 fields are present in emitted events.

### 2026-03-28 (Cognate V2 — Phase 1.2)

- **ExecutiveController Mode Switching & Persistence**:
    - **Goal**: Enable dynamic mode transitions with high-integrity state preservation.
    - **Implementation Details**:
        - **Controller Updates**: Added `current_problem_state_` to `ExecutiveController`.
        - **Mode Switching**: Enhanced `set_execution_mode` to atomically persist both the active `Plan` and `ProblemState` during transitions.
        - **Persistence Methods**: Implemented `update_problem_state` and `persist_problem_state_unlocked` in the controller.
        - **Event Emission**: Guaranteed `MODE_SWITCHED` event emission upon successful transition.
    - **Verification**: Added `testModeSwitchPersistence` to `thoth-unit-tests`; confirmed `MODE_SWITCHED` event and SQLite state verification.

### 2026-03-28 (Cognate V2 — Phase 1.1)

- **Formalized ProblemState & SQLite Persistence**:
    - **Goal**: Implement high-fidelity state persistence for scientific reasoning loops.
    - **Implementation Details**:
        - **Data Model**: Created `ProblemState` struct in `problem_state.h` with support for hypotheses, constraints, and iteration tracking.
        - **SQLite Integration**: Added `problem_states` table to the database schema.
        - **Repository Methods**: Implemented `saveProblemState`, `loadProblemState`, and `getLatestProblemState` in `SQLiteMemoryRepository`.
        - **Memory Wrapper**: Exposed the new persistence methods through the `Memory` class.
    - **Verification**: Added `testProblemStatePersistence` to `thoth-unit-tests`; verified successful save/load cycles.

### 2026-03-26 (Ollama Stability & GTK Layout Hardening)

- **Ollama CURL Initialization & Thread-Safety**:
    - **Goal**: Resolve the `Assistant: [Error] Ollama failed: CURL error: Failed initialization` error occurring during concurrent chat/plan execution.
    - **Implementation Details**:
        - **Global Lifecycle**: Added `curl_global_init(CURL_GLOBAL_ALL)` and `curl_global_cleanup()` to `src/main.cpp` ensuring the library is initialized at the process entry point.
        - **Recursive Locking**: Upgraded `LLMInterface` to use a `std::recursive_mutex` to protect the shared CURL handle, preventing deadlocks when internal methods (like `detectOllamaModel`) are called from within an active query lock.
        - **Build Linkage**: Updated the root `CMakeLists.txt` to explicitly find and link `CURL` to the main executable.
- **GTK Layout Assertion Resolution**:
    - **Goal**: Eliminate persistent `Gtk-CRITICAL` assertions regarding negative size allocations and scrollbar distribution failures.
    - **Implementation Details**:
        - **Vertical Decoupling**: Wrapped the right-side observability panels in a `wxScrolledWindow`. This prevents the "stacked list" effect from forcing negative heights when the main window is resized.
        - **Theme-Aware Sizing**: Replaced hardcoded button dimensions (e.g., `24x24`) with `wxDefaultSize` across the Sidebar, Goal Banner, and Chat Bubbles to satisfy GTK's theme-specific padding (extents) requirements.
        - **Padding Optimization**: Reduced `BUBBLE_PADDING` and added `SetMinSize` guards to all `wxDataViewCtrl` and `wxTreeListCtrl` widgets to ensure they never collapse to zero.
        - **AUI Headroom**: Increased the `MinSize` of the bottom notebook to `250px` and the right sidebar to `350px`.
- **Trajectory Viewer Implementation & Data Fallback**:
    - **Goal**: Wire up the `TrajectoryViewer` to display real execution history from SQLite.
    - **Implementation Details**:
        - **Unified Tree-List**: Swapped stacked list controls for a single `wxTreeListCtrl`, providing a hierarchical view (Goal -> Steps) with persistent column labels.
        - **Full Stack Retrieval**: Implemented `getAllEpisodeSteps()` through the entire system (`MemoryRepository` -> `BasicAgentPlugin` -> `AgentInterface`).
        - **Inferred Trajectories**: Added a fallback aggregation layer that groups raw `episode_steps` by ID if the consolidated `trajectories` table is empty, ensuring the UI always reflects recent activity.

### 2026-03-22 (Research Console & Stability Hardening)

- **Cognitive Spine Thread-Safety (ExecutiveController)**:
    - **Goal**: Resolve the "Thread-Safety Vacuum" causing UI crashes and state corruption due to concurrent access between UI (main) and Agent (background) threads.
    - **Issues Resolved**:
        - Unprotected public methods: `transition_to`, `update_goal_embedding`, `update_trajectory_embedding`, `dispatch_step`, `set_workflow_engine`.
        - Reference leakage: `get_current_plan()` returning `const Plan&`.
        - Inconsistent internal locking leading to race conditions and deadlocks.
        - Data races on GRAG embeddings (Goal, Current, Trajectory).
    - **Implementation Details**:
        - **Mutex Protection**: Applied `std::lock_guard<std::mutex>` across all shared state access in `ExecutiveController`.
        - **Snapshot Inspection**: Switched `get_current_plan()` to return by value (snapshot), ensuring UI thread memory safety.
        - **Deadlock-Free Internal Transitions**: Implemented `_unlocked` method variants for safe internal calls within the state machine's lock.
        - **Execution Reliability**: Fixed `execute_goal` execution loop start logic and joined stale threads to prevent leaks.
    - **Verification**: Successfully recompiled and passed full suite of unit tests including parallel tool batching and reflection cycles.
- **UI Restoration & Observability Hardening**:
    - **Menu Bar Implementation**: Restored the missing `SetupMenuBar` and implemented full handlers for File, Agent, Tools, Benchmarks, View, and Help menus.
    - **Plan Execution Panel**: Implemented a new vertical `PlanExecutionPanel` that exposes the real-time state of the `ExecutiveController`, showing current goal and ordered step statuses.
    - **GRAG Diagnostic Fixes**: Resolved a bug where GRAG diagnostics showed zero values by ensuring the `Config` constructor properly initializes retrieval weights ($w_q, w_d, w_t, w_k, w_g$) and the `grag_directional` toggle.
    - **Executive Control Integration**: Exposed `pause`, `resume`, `abort`, and `executeGoal` methods in `AgentInterface`, allowing direct control of the agent's cognitive loop from the UI.
    - **Contextual Explanation Buttons**: Replaced the generic `?` button with explicit `Explain Retrieval` and `Explain Plan` actions, and added a `Revise` button to the goal banner for dynamic goal steering.
- **RAG Indexer Stability & Parallelization**:
    - **Goal**: Decouple the indexing lifecycle from the cognitive loop to prevent system-wide deadlocks and multi-minute blocking during large file batch processing.
    - **Implementation Details**:
        - **Asynchronous Architecture**: Refactored `IndexManager` with a background worker thread and a thread-safe task queue. Added `indexFileAsync` and `indexProjectAsync`.
        - **CURL Handle Pool**: Upgraded `EmbeddingEngine` from a single handle to a thread-safe pool, allowing concurrent embeddings for indexing and real-time chat queries.
        - **Stateless Retrieval**: Hardened `RAGPipeline::retrieveRelevant` to support passing embeddings as arguments, removing reliance on shared internal state and reducing mutex contention.
        - **Granular Locking**: Optimized `IndexManager` to release `chunksMutex` during heavy embedding phases, allowing concurrent reads during long-running write operations.
    - **Verification**: Confirmed fix with successful project-wide compilation and verified background worker lifecycle.
- **Benchmark Integrity & Reliability**:
    - **Mock Data Isolation**: Modified `testBenchmarkReporter` in `tests/unit_tests.cpp` to prevent unit tests from polluting the production `benchmark_results.md` with hardcoded mock data.
    - **Benchmark Sampling**: Added a `--sample` flag to the `run_grag_benchmark` tool, allowing for rapid verification of real retrieval performance on a subset of test cases without environment timeouts.
    - **Log Sanitization**: Cleaned `docs/benchmark_results.md` to remove duplicate mock entries, restoring the document as a reliable source of actual research performance history.
- **Research-Oriented UI Transformation**:
...
    - **3-Column Main Workspace**: Implemented a professional layout with Knowledge Base (Left), Central Chat/Plan (Center), and Diagnostics/Strategy (Right) using `wxAuiManager`.
    - **System State Tray**: Added a tabbed bottom notebook providing dedicated views for RAG context management, Trajectory history, Experiment Lab, Knowledge Graph statistics, and live decision logs.
    - **Structured Tool Rendering**: Upgraded chat bubbles to detect and render JSON-encoded tool results (e.g., diff viewers for `code_modify`, web previews for `web_scrape`).
- **Cognitive Reliability & Persistence**:
    - **Stateful Resumption**: Fixed `checkResumablePlan` to fully restore the agent's internal state (goal, plan, embeddings) upon session activation, ensuring continuity across window reloads.
    - **Session-Aware Event Routing**: Added `session_id` to the `ControllerEvent` system, allowing the UI to accurately save goals and plans to background sessions even if the user switches chats.
    - **Cold-Start GRAG**: Optimized `GragScorer` to activate directional retrieval from Step 1 by treating empty current state as a zero vector, preventing zeroed diagnostics at plan initiation.
- **Stability & Memory Hardening**:
    - **Thread Pool Architecture**: Refactored `AgentInterface` from a leaking thread-per-operation model to a single persistent worker thread with a task queue.
    - **Micro-Batch Indexing**: Implemented batching (size 10) in `IndexManager` and `EmbeddingEngine` to eliminate memory spikes and `std::bad_alloc` crashes during large file indexing.
    - **SQLite Safety**: Deployed a `safe_col_text` helper across all repository methods to prevent crashes when encountering NULL database columns.
    - **UI Resource Guards**: Implemented character limits for chat messages (50k), generic tool outputs (5k), and log tailing (10k) to ensure smooth rendering of massive agent outputs.
    - **Window Lifetime Checks**: Added validity guards in all asynchronous `CallAfter` callbacks to prevent segmentation faults during application shutdown.

### 2026-03-16 (UI & Diagnostics Enhancements)

- **Menu Bar Integration**: Added the requested File/Agent/Tools/Benchmarks/View/Help menu structure with placeholder bindings so the UI now exposes the agent controls, benchmarking hooks, and visibility toggles while keeping the core window responsive. citeturn0exec0
- **Goal Continuity**: Persisted the active goal inside each `Thoth::ChatSession`, saved/loaded it with `chat_sessions.json`, and refreshed the banner on activation or after plan events so the goal stays visible across restarts. citeturn0exec1
- **GRAG Diagnostics Fixes**: Normalized the diagnostics payload (nested `result` & `diagnostics` blobs), restored the retrieved-chunks score column, and added percentage formatting so alpha/magnitude/scoring type reflect the telemetry instead of defaulting to zero. citeturn0exec1

### 2026-03-12 (Adaptive Graph Learning Final Implementation)

- **Adaptive Graph Learning (Phase 5.6)**:
    - **Stable Chunk Identity**: Implemented content-based hashing (SHA256) for chunks to ensure graph associations survive project re-indexing.
    - **Schema Hardening**: Updated SQLite schema to track edge weights, success/failure counts, and last-used timestamps for dormancy detection.
    - **Causal Linking**: Modified `ExecutiveController` to capture the "Active Set" of chunks (Top 5 with 0.8 relative threshold) and link them across successful step transitions.
    - **Logistic Reinforcement**: Deployed `GraphRefiner` with a logistic learning rule ($W_{new} = W + lr \times (1-W)$) to saturate weights and prevent numerical explosion.
    - **One-Hop Activation**: Upgraded `GragScorer` to perform 1-hop neighbor activation from high-confidence query hits ($Q_{sim} \geq 0.7$), ensuring experience-guided retrieval without noise.
    - **Multi-Tier Forgetting**: Integrated a global decay mechanism ($0.995$) with an additional dormancy penalty ($0.97$) for edges unused for > 30 days.
    - **Observability**: Expanded retrieval diagnostics to include `graph_source_node`, `graph_activations`, and contribution metrics in `grag_benchmark.jsonl`.

## Summary

- **Tool Confirmation System**: Implemented `requires_confirmation()` across the `ITool` interface and all 9 tools, enforcing user approval for risky operations.
- **Global Security Enforcement**: Integrated `ConstraintChecker` into the main chat loop (`CommandProcessor`), ensuring security policies apply to both standard interaction and goal execution.
- Completed project rebranding (Thoth), SQLite episodic memory migration, and full Tool System integration.
- Implemented Dynamic Planning (Phase 9) with LLM-generated, variable-length plans and robust JSON parsing.
- Verified Resume Completeness (Phase 10), ensuring the system can fully reconstruct and resume plans from trace logs.
- Implemented Dynamic Plan Revision (Phase 11), allowing the LLM to automatically repair plans after step failures.
- Implemented Extended Agent & Cognitive Spine (Phase 12), re-enabling all tools and verifying the full goal-execution lifecycle with an end-to-end integration test.
- Implemented Self-Building Capability (Phase 3 of improvements.md) — Prototype harness established for analyzing and testing the codebase; unified diff application (`apply_diff`) is currently a non-functional stub.
- **Semantic Transition & Retrieval Hardening (embedding_fix.md Phase 1-4)**:
    - **Dense Semantic Embeddings**: Integrated Ollama REST API (`/api/embed`) with `nomic-embed-text` support.
    - **Metric Hardening**: Implemented nDCG@5 and Directional Rank Lift to detect subtle ranking improvements.
    - **Hybrid Reranking**: Developed a dynamic blend of semantic and keyword-based TF-IDF scoring.
    - **Engineering Safeguards**: Added model versioning, automated re-indexing on metadata mismatch, and robust batching.
    - **Weight Optimization**: Conducted an automated weight sweep to identify optimal hybrid parameters ($w_q=0.4, w_d=0.4, w_k=0.3$).
- **Retrieval Stabilization & Observability (embedding_fix.md Phase 5-7)**:
    - **Config Locking**: Moved optimized weights ($w_q=0.4, w_d=0.4, w_k=0.3$) into `agent_workspace/retrieval_config.json`.
    - **Auto-Archiving**: Updated `BenchmarkReporter` to automatically record all benchmark runs in `docs/benchmark_results.md`.
    - **Glass Box Retrieval**: Refactored `GragScorer` to provide a detailed `ScoreBreakdown` (Query, Goal, Trajectory, Keyword, Graph) for every retrieved chunk.
    - **Reranking Optimization**: Expanded the initial retrieval pool to 40 candidates to give GRAG more semantic headroom before narrowing to the final top 5.
- Implemented Advanced Tool Orchestration (Phase 5 of improvements.md), including parallel step execution (Tool Batching), a production-grade `web_scrape` tool, and expanded Gmail integration (`gmail_read_messages`).
- Implemented Reasoning & Self-Correction (Phase 6 of improvements.md), featuring a `self_correct` reasoning tool, a global `ConstraintChecker` for security policy, and an autonomous `Reflection Loop` for goal recovery.
- **UI Enhancement**: Added individual "X" delete buttons to the RAG file slots, allowing for granular context management.
- Tool System now supports runtime dispatch, automatic prompt injection, and structured trace logging.
- Implemented and stabilized ExecutiveController with thread-safety and GRAG wiring.
- **GRAG Cognitive Retrieval (Phases 1–8)**:
    - **Foundation (Phases 1–2)**: Implemented `GragScorer`, adaptive $\alpha$ blending, and directional $G - C$ embeddings.
    - **Intelligent Routing (Phase 3)**: Added mode-based routing (PLAN_AWARE, GOAL_ONLY, CONVERSATIONAL) with automated fallback.
    - **Structured State (Phase 4)**: Migrated to JSON-structured state embeddings (v2) to prevent semantic drift.
    - **Experience Reuse (Phase 5)**: Implemented Plan History Reuse, automatically injecting past successful approaches into the planner.
    - **Index Lifecycle (Phase 6)**: Added selective re-indexing with file fingerprinting and metadata tracking.
    - **Empirical Evaluation (Phase 7)**: Integrated structured benchmarking (`grag_benchmark.jsonl`) and high-level success metrics.
    - **Relational Context (Phase 8)**: Deployed a prototype Graph Memory layer in SQLite for causal link retrieval.
- **Memory Stability (Phase 4 of roadmap)**:
    - **Fact Store**: Implemented a persistent `FactStore` for structured world knowledge and a corresponding `store_fact` tool.
    - **Vector Abstraction**: Refactored RAG to use `IVectorStore`, enabling future migration to professional vector databases.
- **Advanced Reasoning (Phase 5 of roadmap)**:
    - **Scientific Mode**: Implemented `ScientificExecutionMode` using the Strategy Pattern for iterative hypothesis testing.
    - **Strategy Engine**: Added `StrategyEngine` to process execution trajectories and optimize future plan generation.
- Hardening, security, CI, and RAG index lifecycle improvements completed in previous sessions.

## Completed Work

### 2026-03-10

- **Strict Sandbox Boundaries**:
    - **Enforcement**: Modified `IndexManager` to hard-reject and log any indexing requests outside `/home/steve/Thoth/agent_workspace/`.
    - **Bootstrap Security**: Updated `CommandProcessor::ensureInitialized` to bootstrap RAG exclusively from the `agent_workspace/rag/` sandbox rather than the project root.
    - **Benchmark Hardening**: Rewrote `run_grag_benchmark.cpp` to use a strictly sandboxed corpus and added path-guard logic to prevent accidental directory traversal.
- **External Corpus Integration (Research Papers)**:
    - **New Corpus**: Replaced project documentation with 5 high-density AI research papers (ReAct, RAG, MemGPT, Generative Agents, CoT) as the primary retrieval benchmark.
    - **Test Suite Expansion**: Designed 30 new test cases (10 per type) specifically targeting semantic overlaps between papers (e.g., "memory" in MemGPT vs. Generative Agents).
    - **Retrieval Hardening**: 
        - **Chunk Optimization**: Reduced target chunk size to 2048 chars and added a hard 8000-char truncation guard to prevent Ollama context window errors.
        - **Reliability**: Forced `127.0.0.1` for Ollama connections to prevent IPv6 resolution failures.
        - **Cold Start Fix**: Updated `IndexManager` to train the local TF-IDF engine's vocabulary before chunking, ensuring valid keyword scores even when semantic embeddings are delayed.
    - **Empirical Validation**:
        - **Goal Disambiguation**: Confirmed a massive **+0.216 nDCG@5 lift**, proving that GRAG's directional steering is highly effective at selecting the correct paper when terminology overlaps.
        - **Overall Mean RR**: Improved from 0.587 to 0.647.
        - **Stability**: Verified that the sandbox boundary is strictly enforced across the research corpus.

### 2026-03-09

- **Reranking Optimization (Phase 7)**:
    - **Candidate Expansion**: Modified `RAGPipeline` to fetch 40 candidates in the initial recall phase, allowing more semantic signal to be processed during rescoring.
    - **Verification**: Verified the multi-stage pipeline via the benchmark runner.
- **Observability & Explainable AI (Phase 6)**:
    - **Explicit Score Data Structure**: Introduced `ScoreBreakdown` to capture all retrieval signals independently.
    - **Transparency Hardening**: Modified the rescoring loop to preserve and sort individual signal scores, enabling "Why this document?" explainability.
- **Retrieval Stabilization & Observability (Phase 5)**:
    - **Empirical Weight Locking**: Optimized weights from Phase 4 are now stored in a persistent JSON config and synchronized between the global `Config` and `RAGPipeline`.
    - **Automated Performance Tracking**: Every benchmark run now appends a human-readable Markdown summary to `docs/benchmark_results.md`, including Precision, MRR, and nDCG metrics.

### 2026-03-05

- **GRAG Phase 3–8 Implementation**:
    - **Multi-Index Routing (Phase 3)**: Implemented `GragRoutingMode` logic to automatically switch between PLAN_AWARE, GOAL_ONLY, and CONVERSATIONAL retrieval based on agent state.
    - **Structured State (Phase 4)**: Enforced a strict JSON schema for state embeddings to maintain semantic focus. Completed SQLite migration to Version 2.
    - **Plan History Reuse (Phase 5)**: Wired `MemoryRepository` to retrieve past successful plans by directional similarity, reducing planning latency for recurring tasks.
    - **Index Lifecycle (Phase 6)**: Implemented `shouldReindexFile` fingerprinting to skip re-indexing unmodified source files during startup.
    - **Metrics Harness (Phase 7)**: Enabled per-retrieval diagnostic logging and established the initial performance baseline.
    - **Graph Memory Prototype (Phase 8)**: Built the SQLite `graph_nodes` and `graph_edges` schema with hybrid scoring integration in `GragScorer`.
- **Advanced Core Architecture (Roadmap Phase 4-5)**:
    - **Memory Stability (Phase 4)**: Deployed the `FactStore` and `IVectorStore` abstractions, decoupling RAG from the file-based prototype index.
    - **Scientific Reasoning (Phase 5)**: Implemented `ScientificExecutionMode` and `ProblemState` for iterative hypothesis evaluation. Verified convergence halting in unit tests.

### 2026-03-08
...


## 2026-09-15 — Shared fifteen-minute LLM timeout budget

- Added `llm_timeout_policy.h`: text generation defaults to 900 seconds and honors `THOTH_LLM_TIMEOUT_SECONDS`; malformed, nonpositive, or values too large for integer milliseconds fall back to 900 seconds.
- Both llama-server and Ollama text-generation clients use the shared policy. Goal workflow LLM steps now use the configured budget as a floor, replacing the former 120/180-second rules; longer explicit step limits are preserved, including on saved plans. Other step types retain their existing limits.
- The workflow budget still covers the entire step, including retries. Timeout does not cancel underlying asynchronous execution; this change does not alter cancellation or reflection policy.
- Verification: `cmake --build --preset build-debug -j2` passed (core library, engine, GUI, and test executables); focused `THOTH_LLM_TIMEOUT_TESTS=1` tests passed; full `thoth-core-tests` and `reflection-ab-benchmark` passed with local network access. Initial sandbox-only HTTP endpoint failures were resolved by rerunning outside the network sandbox, without code changes.
- Regression coverage includes default and overridden budgets, malformed/overflowing overrides, legacy short limits, longer explicit limits, non-LLM behavior, and successful/expired asynchronous execution using short mock delays.

## 2026-09-16 — Phase A: deploy 900s timeout alignment (Docker Engine)

**Status:** ✅ Deployed (runtime-aligned). Phase B (std::future destructor-join / cancellation) remains open.

**Problem:** Running Docker Engine (Sep 12 image) still soft-timed LLM steps at **120s** while HTTP honored `THOTH_LLM_TIMEOUT_SECONDS=900`, producing `timeout_failure` after the model had already generated tokens.

**Delivered:**
- Submodule `813c14c`: `llm_timeout_policy.h` tracked; shared 900s budget; synthesis `max_retries=0`; `timeout_ms` on step events.
- Parent `b9c58fa` + repair `7216f2b`: compose env `THOTH_LLM_TIMEOUT_SECONDS=900`; remote goals HTTP **2820s** (plan + plan-retry + synthesis + overhead); Decision Tape shows `[timeout_ms=…]` and raw error; Decision Tape no longer depends on unreleased `STRATEGY`/`TRAJECTORY`/`COGNITION` EventTypes.
- Docker image `thoth-engine:local` (`sha256:1f625454…`) recreated with volumes `thoth_thoth-workspace` / `thoth_thoth-logs` preserved.
- Runtime verify: env `900`; `nm` shows `Thoth::LlmTimeoutPolicy::timeoutSeconds()`; live goal `phase-a-timeout-verify` emitted `STEP_STARTED synthesize [timeout_ms=900000]`, synthesis `max_retries=0`, **PLAN_COMPLETED** (no `120000ms` failure). Synthesis wall for that run was ~47.7s (under 120s); a longer >120s generation pass was not completed in this session.
- Focused tests: `THOTH_LLM_TIMEOUT_TESTS=1` on `thoth-core-tests` passed after EventType isolation repair.
- **Explicitly deferred to Phase B:** `std::async` future destructor blocking after soft timeout (late work still joins before `STEP_FAILED` emission).

