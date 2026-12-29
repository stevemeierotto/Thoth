# GRAG — Goal-Relative Adaptive Graph Retrieval
**Thoth Cognitive Retrieval Architecture**

---

## 1. Status
**Current Version:** 1.5 (dense query-only operational default 2026-12-18)
**Operational default (2026-12-18):** Retrieval without an explicit mode ranks by dense query cosine only. GRAG (`goal_directed`) and `requirement_directed` remain explicit opt-ins. Deployed to the Docker Engine image with verified 2048-token embedding capacity (`1c0c1ee`); UTF-8 evidence preservation (`75cc951`) is committed locally and pending Docker deployment. See §8.10.
**Implementation Level:** Directional core + hybrid rescoring operational; adaptive cognitive-state drive and full multi-index routing remain partial relative to original intent (see §8).
**Validation Status:** **Archived historical measurements** (2026-03-14 hardened 100-case / 311-chunk suite): mean nDCG@5 0.516 → 0.557 (**+0.041**); goal-disambiguation bucket **+0.202**. Early 100-chunk sandbox (2026-03-09) showed +0.200 mean — not representative of hardened suites. Full tables: [`benchmark_results.md`](benchmark_results.md). **Interpretation:** harness-conditioned directional-rerank comparison — see §5.0 integrity note. Not a verified claim of superiority over classical dense-only top-k RAG, nor of progress-aware α adaptation.

### [SYSTEM AUDIT NOTE]
- **Core Scoring:** Fully functional (implemented directional mathematics).
- **Adaptive cognitive behavior (progress-aware C → mid-band α):** **Unverified / deferred** — not the same as core scoring. See §8.2–§8.4.
- **Codebase Indexing:** Read-only verified. Selective re-indexing active. Production file ingest trains local TF-IDF vocabulary; research `addChunkToIndex`-only paths historically did not (see §8.5).
- **Trajectory Awareness:** **[ACTIVE — G1e KEEP]**. Compiled default and Docker seed `trajectory: -0.05` (2026-07-19). G1d DROP remains the record for positive weights. Magnitude tuning paused open — [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md). Empty-T executive zeroing remains. **Persisted workspace files may still hold historical values** until operator-aligned — see §8.6 and [`plan_reuse_tuning.md`](plan_reuse_tuning.md).
  - **G1e:** KEEP@−0.05 as accepted production polarity; further probes (e.g. `−0.40`) deferred, not abandoned.
- **Subgoal Trees:** **[DEFERRED — NOT AN ACTIVE WORKSTREAM]**. Root goal embedding is used for the entire plan duration. Hierarchical subgoals remain unscheduled.
- **Self-Modification:** **[STUB — optional future expansion]**. The `code_modify` tool exists but its `apply_diff` operation is a non-functional prototype.

**Authoritative consolidation:** §8 below. Do not treat α=1, stub C, or research null-keyword ranks as scorer defects without reading §8.

---

## 2. Architecture
GRAG (Goal-Relative Adaptive Graph Retrieval) is Thoth's directional cognition layer. It ensures that the knowledge retrieved is not just "similar" to a query, but oriented toward the active objective.

### 2.1 The Retrieval Loop (intent)
1.  **Goal (G):** Structured JSON representation of the user objective.
2.  **Current State (C):** Structured JSON representation of the plan progress, checked after every successful step and re-embedded when its text changes or no accepted vector is held.
3.  **Direction (D):** The raw difference vector $D = G - C$.
4.  **Adaptive Blend ($\alpha$):** Dynamically adjusts retrieval focus based on proximity to the goal.

**Implemented today:** G and C embeddings are produced and D/α are computed in `GragScorer`. Production C progress fields remain literal `"none"` (schema shell); mid-episode α adaptation from real plan progress is therefore **not** verified. See §8.2.

### 2.2 Dense recall versus hybrid rescoring (implemented)

| Stage | What runs | Signals |
|-------|-----------|---------|
| **Candidate recall** | `IndexManager::retrieveChunks` | Dense embedding cosine only. `recallK = max(4·top_k, 40)` with goal; larger without. TF-IDF does **not** select the pool. |
| **Hybrid rescoring** | `GragScorer::rescore` | Reorders the recall pool with α-blended vector terms + keyword TF-IDF + optional graph. |

On tiny research packs (corpus ≤ recallK), recall is effectively the full set — ranking alone decides order.

### 2.3 Multi-Index Routing (intent vs partial implementation)
**Original intent** routes across modes with an automated fallback chain:
1.  **PLAN_AWARE (Mode A):** Active goal + Active step. Scans all relevant indexes based on step type.
2.  **GOAL_ONLY (Mode B):** Active goal, no active step. Scans all major indexes with reduced K.
3.  **CONVERSATIONAL (Mode C):** No active goal. Fallback to `conversations_index` using standard RAG.

**Implemented today:** Mode labels exist in diagnostics/`GragRoutingMode`. Runtime behavior is primarily goal-present vs goal-absent branching (recallK, chat filename coverage, warm-memory gates) — **not** a full separate multi-index scan suite as the original text described. Treat full multi-index routing as **partial / unverified** relative to this section's historical wording.

### 2.4 Planner retrieval modes (implemented opt-in)
- *(Superseded 2026-12-18 — the default is now `dense_query`; see §8.10.)* Default executive RETRIEVAL under an active goal is **goal_directed** (directional embeddings applied).
- Opt-in `payload.retrieval_mode=requirement_directed` suppresses G/C/T for that call → empty D → α=0 → dense **query vector** weight restored **without** changing GRAG weights.
- **α=0 is not dense-only ranking:** keyword TF-IDF and optional graph terms may still contribute at rescoring unless explicitly disabled. A genuine dense-only baseline must also zero or bypass those channels (see §8.9).
- Opt-in `query_from_depends_on` resolves the effective query from successful LLM `depends_on` responses.

---

## 3. Scoring Formula
The authoritative scoring formula as implemented in `GragScorer::rescore`:

$$score = \text{HybridVectorScore} + (w_k \times \text{KeywordScore}) + (w_g \times \text{GraphScore})$$

### 3.1 Hybrid Vector Score (The GRAG Core)
Uses the adaptive blend weight $\alpha$:
- $m = \|G - C\|$ (Direction Magnitude)
- $\alpha = \text{clamp}(m / \text{THRESHOLD}, 0.0, 1.0)$

$$\text{HybridVectorScore} = (1 - \alpha) \times w_q \times \text{cos}(Q, \text{chunk}) + \alpha \times w_d \times \text{cos}(D, \text{chunk}) + w_t \times \text{cos}(T, \text{chunk})$$

**Notes (implementation):**
- Field `goal_sim` in diagnostics is **cos(D, chunk)**, not cos(G, chunk).
- When α ≈ 0, `semantic_weight` is forced to 1.0 (full query semantic).
- When α ≈ 1, the dense query term is suppressed (`(1−α)w_q = 0`); keyword TF-IDF remains the residual query-text channel at ranking time.
- Empty C (or size mismatch) → D = G (start-of-plan convention) → |D| typically ≥ threshold → α = 1.
- `query_embedding` argument to `rescore` is unused; `query_sim` is the recall score.

### 3.2 Confirmed Weights
Optimized during Phase 4 weight sweep; trajectory polarity updated by G1e:
- **$w_q$ (Query):** 0.4
- **$w_d$ (Direction):** 0.4
- **$w_t$ (Trajectory):** −0.05 **[G1e KEEP 2026-07-19 — polarity production weight; inactive when T empty/zero]**
- **$w_k$ (Keyword/TF-IDF):** 0.3
- **$w_g$ (Graph):** 0.3 **[PROTOTYPE]** — often inactive in research cells; not loaded from `retrieval_config.json` today
- **THRESHOLD:** 0.3

Lifecycle of $w_t$: compiled default → optional workspace `retrieval_config.json` override → synced into `RetrievalConfig` on retrieve → term inert unless T is non-degenerate. See §8.6.

---

## 4. Embedding Pipeline
- **Backend:** `InferenceClient` embed path. Empty `THOTH_INFERENCE_BACKEND` selects `llama_cpp` (embed server). Set `THOTH_INFERENCE_BACKEND=ollama` to use the retained Ollama adapter. An older revision of this section named Ollama REST as the only embed path; that sentence is superseded (2026-09-25).
- **Model:** `nomic-embed-text`
- **Dimensions:** 768
- **Normalization:** Vectors are normalized during retrieval but stored raw. $D$ is a raw difference vector.

### 4.1 Structured State Schema
**Intent:** To prevent semantic drift, $G$ and $C$ are embedded as structured JSON carrying plan progress:

```json
{
  "schema_version": 2,
  "goal": "...",
  "completed_steps_summary": "...",
  "remaining_steps_summary": "...",
  "constraints": "...",
  "known_blockers": "..."
}
```

**Implemented production builders:** Progress fields are hard-coded `"none"` (present since structured-state introduction). Successful steps check C but embed it again only when its text changed or no accepted vector is held (2026-12-29), so an unchanged goal normally embeds C once. Populated production C was **deferred** after the 2026-11-28 C-direction pilot closeout ([`c_direction_pilot_v1/RESEARCH_CLOSEOUT_2026-11-28.md`](c_direction_pilot_v1/RESEARCH_CLOSEOUT_2026-11-28.md)).

---

## 5. Benchmark Results

Full run archive: [`benchmark_results.md`](benchmark_results.md). **Always cite corpus size and case mix** when quoting a delta.

### 5.0 Historical benchmark integrity (2026-12-15)

Evidence classes for the March 2026 GRAG retrieval suite:

| Class | Content |
|-------|---------|
| **Archived numerical results** | Tables in [`benchmark_results.md`](benchmark_results.md) (overall Precision@5 / MRR / nDCG@5; transcribed goal-disambiguation and distractor bullets). Numbers below are **preserved unchanged**. |
| **Source-based reconstruction** | `runComparison` injected goals and zero **C** on both arms → α≈1; labeled “RAG” arm set \(w_d=w_t=0\) but did **not** retain dense query weight at rescoring (≈ keyword ± graph inside dense recall-40). Engine tree best matching the research-paper harness: `f1f3ca7` (committed 2026-03-23 with the archive). |
| **Missing runtime provenance** | Exact Mar 14 engine SHA / binary; sealed per-case and `by_type` jsonl — **not recovered** in a bounded 2026-12-15 search of project-related workspaces, archives, and seals. |
| **Conditional arithmetic** | Technical audit only (`benchmark_results.md` § integrity); **not** an experimental finding for external claims. |
| **Demonstrated** | Directional hybrid math in `GragScorer`; archived harness A/B deltas on the stated suite. |
| **Unverified** | Progress-aware mid-band α; classical dense-only baseline superiority; non-zero graph contribution on that run; independent recomputation of +0.202. |

### 5.1 Canonical — Hardened 100-case suite (2026-03-14)

*Archived measurements (preserved). 311-chunk research paper corpus; weights used in that run were $w_q=0.4, w_d=0.4, w_k=0.3, w_t=0.2, w_g=0.3$. Those run weights are historical. Current accepted production polarity `w_t` is −0.05 (G1e). Cite with §5.0 integrity note.*

| Metric | RAG (Baseline) | GRAG (Optimized) | Delta |
| :--- | :---: | :---: | :---: |
| Mean Precision@5 | 0.510 | 0.546 | +0.036 |
| Mean MRR | 0.608 | 0.679 | +0.071 |
| Mean nDCG@5 | 0.516 | 0.557 | **+0.041** |

- **Goal-disambiguation bucket (archived transcription):** +0.202 nDCG@5 — strongest reported bucket signal on that suite; per-case/`by_type` jsonl **missing**
- **Distractor noise resistance (archived transcription):** +0.050 nDCG@5

### 5.2 Historical — Early 100-chunk sandbox (2026-03-09)

*Smoke test only; optimistic mean deltas on a small corpus. Do not use as the general GRAG claim.*

| Metric | RAG (Baseline) | GRAG (Optimized) | Delta |
| :--- | :---: | :---: | :---: |
| Mean Precision@5 | 0.500 | 0.700 | +0.200 |
| Mean MRR | 0.400 | 0.600 | +0.200 |
| Mean nDCG@5 | 0.450 | 0.650 | +0.200 |

---

## 6. Known Gaps & Planned Upgrades
1.  **[DEFERRED] Hierarchical Subgoals (Upgrade 1):** Moving from a single $G$ to an active subgoal embedding $G_{active}$ would be a GRAG design change. It is not an active workstream. Root goal embedding remains the scorer input.
2.  **[ACTIVE — G1e KEEP] Trajectory Awareness (Upgrade 2):** Accepted polarity `w_t=−0.05` (2026-07-19). G1d DROP remains historical for positive weights. Magnitude tuning paused open — see [`plan_reuse_tuning.md`](plan_reuse_tuning.md), [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md).
3.  **[COMPLETE] Dynamic Graph Learning:** Graph edges are dynamically updated via `GraphRefiner` based on execution success. Edge weights are adjusted using a logistic learning rule (learning_rate=0.2) that rewards successful trajectories and penalizes failures. Graph density metrics (node count, edge count, avg weight, activations) are logged in `grag_benchmark.jsonl`. Contribution magnitude in typical research cells remains **often unverified / inactive**.
4.  **[DEFERRED] Populated production C:** Schema shell only; Nov 2026 pilot discouraging for missing-evidence ranking. New protocol + owner decision required to revisit.
5.  **[STUB — optional future expansion] Code Modification:** `CodeModifyTool` needs a functional `apply_diff` before self-building claims apply.

---

## 7. Changelog
- **2026-12-29:** Correctness fix: T is cleared between goals, which changes controller-run `goal_directed` scores early in a goal (§8.7.1). Scoring formula and weights unchanged.
- **2026-12-18 (v1.5):** Dense query-only ranking is the operational default; GRAG and `requirement_directed` are explicit opt-ins (§8.10). Engine `3dfb6eb`, parent `19500d8`. Docker deployment pending. Historical §5 tables and sealed Panel F results unchanged.
- **2026-12-15 (v1.4):** Historical benchmark integrity qualification (§5.0); claim language scoped to harness-conditioned archive; §8.7/§8.9 dense-baseline and α=0 caveats. Numerical tables unchanged.
- **2026-12-15:** §8 architectural consolidation (intent vs implemented; recall vs rescore; α/C/TF-IDF/G1e workspace lifecycle). Version 1.3.
- **2026-09-25:** Status reconciliation. Embed path is `InferenceClient` (`llama_cpp` when unset). Production `w_t=-0.05` unchanged. Hierarchical subgoals marked deferred.
- **2026-06-17:** Benchmark §5 split canonical vs. sandbox runs; trajectory audit updated to PARTIAL; corpus-qualified validation status.
- **2026-03-10:** Integrated `ConstraintChecker` into retrieval pipeline. Added `ScoreBreakdown` for explainable retrieval.
- **2026-03-09:** Config Locking: weights moved to `retrieval_config.json`.
- **2026-03-05:** Phase 1-4 completed. Adaptive alpha blending stabilized.
- **2025-12-15:** Initial GRAG Specification draft (Original $G - C$ concept).

---

## 8. Architectural consolidation (2026-12-15)

Investigation baseline: commit `ea854ebd` (IEGR research harness) + P0 host `w_t` alignment. Sealed reviews under `/home/steve/egar_research_sealed/` (`iegr_grag_alpha_semantics_review_v1_20261215`, `iegr_c_infoflow_review_v1_20261215`, `iegr_keyword_tfidf_role_review_v1_20261215`, `iegr_index_tfidf_ab_v0_20261215`) are preserved and not rewritten here.

### 8.1 Original intent versus implemented behavior

| Layer | Original intent | Implemented / demonstrated |
|-------|-----------------|----------------------------|
| Directional score $D=G-C$ | Orient retrieval toward remaining goal | **Fulfilled** in `GragScorer` |
| Adaptive α from plan progress | Mid-plan blend band as C approaches G | **Partial** — math works; progress-aware C not populated |
| Dense recall + hybrid rank | Separate stages | **Fulfilled** (§2.2) |
| Keyword residual | Lexical channel in hybrid score | **Fulfilled** on production ingest; research historically bypassed (§8.5) |
| Trajectory term | Experience-aware pressure via $w_t$ | **Partial** — G1e polarity accepted; active only when T non-degenerate |
| Graph term | Relational boost | **Partial / prototype** |
| Multi-index routing | PLAN_AWARE / GOAL_ONLY / CONVERSATIONAL scans | **Partial** (§2.3) |
| Hierarchical subgoals | Active subgoal as G | **Deferred** |

**Retain this distinction:** implemented directional mathematics ≠ verified adaptive cognitive behavior.

### 8.2 Alpha saturation and query-semantic suppression

- $\alpha = \mathrm{clamp}(|D| / 0.3,\ 0,\ 1)$. With empty/zero C, $D=G$ and α typically **saturates at 1.0** — formula-intended for “far from goal,” not a clamp bug.
- At α ≈ 1, dense **query** vector weight is zero; ranking is driven by direction (+ keyword + optional traj/graph).
- `requirement_directed` restores query semantic by suppressing directional embeddings (α → 0) without retuning weights.
- α is a **blend coefficient**, not retrieval success or relevance.

### 8.3 Deferred cognitive-state (C) population

- Production builders leave `completed_steps_summary` / `remaining_steps_summary` / `constraints` / `known_blockers` as `"none"`.
- Progress content exists elsewhere in the engine (plan steps, trajectory, briefs) but is **not wired** into the C embed payload.
- 2026-11-28 closeout: do not implement populated production C this cycle (pilot discouraging).
- Research harnesses that force zero C also yield α=1 by construction — harness init, not proof of production stub semantics.
- 2026-12-29: unchanged C text is no longer re-embedded after each step. If progress fields are ever populated, the changed text triggers a refresh with no further change to the lifecycle.

#### 8.3.1 Finding for future research: placeholder C is not neutral (2026-12-29)

**Status:** Recorded only. No scoring change was made and none is proposed. Any follow-up needs a new protocol and an owner decision, as the 2026-11-28 closeout requires.

**Measured** from archived pilot Nomic vectors (`c_direction_pilot_v1/cache/`), without new inference, using the production G text and the placeholder C text for the 8 pilot goals:

| Quantity | Range over 8 goals |
|---|---|
| \|G − C\| | 0.464 – 0.566 (α = 1.00 for all 8; saturation threshold is 0.3) |
| cos(D, G), G as the production JSON text | 0.232 – 0.283 (always \|D\|/2; see below) |
| cos(D, plain goal text), same goal without JSON | 0.084 – 0.155 |

**The two cosine ranges are different quantities.** They use the same D but compare it with different goal vectors. The first is not independent evidence: G and C are unit vectors, so $\cos(D, G) = |D|/2$ for any C, populated or not. It restates the distance between G and C and says nothing about what C contains. The second is a separate measurement, and it is the one that shows how little D resembles the goal as a user would write it.

With an empty C, $D = G$. With the placeholder C, $D$ is a residual that only weakly resembles the plain goal, while α = 1 gives the dense query vector zero weight. Opt-in `goal_directed` ranking therefore leans on that residual rather than on the goal itself.

**Inferred, not measured:** the residual probably reflects the difference in JSON structure between the G and C texts more than any plan progress.

**Not known:** the effect on ranking quality, and whether empty C, placeholder C or populated C ranks better. Eight goals from one embedding model is a small sample. The default dense mode does not use D and is unaffected.

### 8.4 Production TF-IDF versus research indexing

- **Production file ingest** updates `IndexManager` local TF-IDF vocabulary and stored keyword magnitudes; rescore computes query–chunk TF-IDF cosine.
- **Research** paths that only `addChunkToIndex` without vocabulary training historically produced all-zero `keyword_score` → identical α=1 ranks across distinct queries (indexing-conditioned). Qualified by sealed A/B; standard IEGR path is `tests/iegr_research_index.h` (`ProductionEquivalent`; dense-only requires explicit ablation reason) — baseline `ea854ebd`.

### 8.5 G1e defaults versus persisted workspace overrides

| Source | Typical `trajectory` / $w_t$ |
|--------|------------------------------|
| `Config` / `RetrievalConfig` compiled default | **−0.05** |
| `docker/experiment/retrieval_config.json` (tracked seed) | **−0.05** |
| Fresh missing file → `saveRetrievalConfig` | Writes current defaults (**−0.05**) |
| Existing workspace file on load | **Whatever is on disk** — load does **not** auto-migrate (locked by `testG1eTrajectoryDefault`) |
| Historical pre-G1e / pre-align host files | May still be **+0.20** until operator-aligned |

P0 (2026-12-15): this host’s `agent_workspace/retrieval_config.json` was operator-aligned to **−0.05** (backup retained). Processes that already loaded Config still need a restart to pick up file changes — not performed in P0/P1.

### 8.6 Workspace selection precedence

Resolved by `FileHandler::getAgentWorkspacePath`:

1. If **`THOTH_WORKSPACE_PATH`** is set and non-empty → use that directory as the agent workspace root.
2. Else → `<project_root>/agent_workspace`.

`retrieval_config.json`, `config.json`, and RAG corpus paths are resolved under that root. Docker Compose sets `THOTH_WORKSPACE_PATH=/workspace` inside Engine containers. Host GUI/plugin with the variable **unset** uses the repo `agent_workspace/`.

**Current Cursor agent shell observation (read-only, 2026-12-15):**
`THOTH_WORKSPACE_PATH=/home/steve/egar_research_sealed/iegr_c0_panel_v0_20261215/runs/IR-02-r2`.
**Source:** persisted export from a prior agent Shell turn running the IEGR C0 panel harness (`export THOTH_WORKSPACE_PATH="$WS"` with `WS=$SEAL/runs/IR-02-r2` after `run_cell IR-02 2`). Cursor agent shells retain exported variables across turns; this is **not** a login-profile default (`env -i` clean shell: unset) and must **not** be treated as the host product workspace. Sealed path was not modified. That override’s `retrieval_config.json` already had `trajectory: -0.05`. (Cleared from the agent shell after P1 acceptance; documented here as historical provenance.)

### 8.7 Implemented versus unverified adaptive capabilities

| Capability | Status |
|------------|--------|
| $D=G-C$, α clamp, hybrid formula | **Implemented** |
| 2026-03-14 hardened suite archived deltas | **Archived measurement** (harness-conditioned; §5.0) |
| Progress-driven α mid-band over a live episode | **Unverified** (stub C) |
| Classical dense-only top-k baseline vs GRAG | **Unverified** on the historical suite (§5.0 / §8.9) |
| Full multi-index routing as originally described | **Unverified / partial** |
| Keyword residual under production ingest | **Implemented + sealed** |
| Keyword residual under raw research `addChunkToIndex` | Historically **inert** (harness); now guarded in IEGR helper |
| Trajectory term with live non-empty T at G1e −0.05 | **Implemented**; magnitude tuning **paused**; activity depends on ≥3 episode steps |
| Graph contribution in production-like goals | **Prototype**; often **unverified** in research cells |

#### 8.7.1 Baseline correction: T no longer crosses goals (2026-12-29)

**Before:** the controller kept T when a goal ended. An unrelated next goal's `goal_directed` retrievals were scored with it until that goal's first successful step replaced it. Resuming a different plan on a live controller did the same.

**Now:** T is cleared when a goal starts and when a different plan is resumed, before planning, retrieval or prefetch. Revision, reflection and assessment successors, and a resume of the plan already held keep T, because they continue the same goal. The formula, weights and the three-step minimum are unchanged.

**Effect on comparisons:** this is an intentional change to controller-run GRAG. Scores from earlier multi-goal runs in one process may include the previous goal's T and are not strictly comparable for retrievals early in a goal. No archived run was re-examined for this. `benchmark_runner.cpp` sets T for each case and does not use the controller, so the archived §5 tables and the G1e calibration are unaffected. Default dense retrieval never uses T.

**Not measured:** the effect on ranking quality. GRAG research remains paused.

### 8.8 Related operator docs
- Weights / plan-reuse thresholds: [`plan_reuse_tuning.md`](plan_reuse_tuning.md)
- Docker seed install (no host-equivalence assumption): [`../docker/README.md`](../docker/README.md)
- C-direction closeout: [`c_direction_pilot_v1/RESEARCH_CLOSEOUT_2026-11-28.md`](c_direction_pilot_v1/RESEARCH_CLOSEOUT_2026-11-28.md)
- G1e protocol: [`G1E_POLARITY_PROTOCOL.md`](G1E_POLARITY_PROTOCOL.md)

### 8.9 Future reproducible dense-query baseline (requirements)

A new protocol—not a silent re-run of historical `runComparison`—must:

1. Pin product/engine SHAs, embed backend/model, index hash, corpus and case-registry hashes, and config dump.
2. Seal summary + full per-case rows including `by_type` bucket means.
3. Define a **genuine dense baseline**: empty G/C/T **or** forced non-directional path **and** explicitly disable or bypass keyword and graph at rescoring. **α=0 alone does not guarantee dense-only ranking** while \(w_k\) / \(w_g\) remain active.
4. Document GRAG-arm G/C encoding, \(w_t\), and recallK; report all buckets (U/G/T/D/M).
5. Keep the 2026-03-14 archive as historical; do not overwrite it.

### 8.10 Dense query-only operational default (2026-12-18)

**Status:** Dense default **deployed** to the Docker Engine image with verified 2048-token embedding capacity (`1c0c1ee`, `-c 2048 -b 2048 -ub 2048`); live Stage 0 / Stage E results are accepted as **sanitized-evidence baselines**. Subsequent 2026-12-18 repairs (PR-gate isolation `8e30ec5`, TC-03 `8117043`, fail-closed robustness mocks `7706b21`/`17fb07e`, UTF-8 preservation `75cc951`/`d5d48d2`) are committed locally (not pushed) and verified by a **127/127** offline PR gate (including the separately uncommitted `copied_index` test). **UTF-8 engine deployment and corpus reindexing remain pending.**

| Repository | Commit | Content |
|------------|--------|---------|
| `external/basic_agent` (branch `fix/g1e-trajectory-default`) | `3dfb6eb` | Dense default, mode precedence, warm-memory window, planner templates (tracked + embedded) |
| Parent (`main`) | `19500d8` | Dense regression tests, explicit-mode pins for existing hybrid tests, gitlink → `3dfb6eb` |

**Context (preserved, not reinterpreted):** The GRAG core validation run on Panel F (protocol [`GRAG_CORE_VALIDATION_PROTOCOL.md`](GRAG_CORE_VALIDATION_PROTOCOL.md); seal `/home/steve/egar_research_sealed/grag_core_validation_v1_20261216_panel_f_scores`) recorded official outcomes **P1 FAIL (harm)** and **P2 FAIL (harm)**. On R-FULL, essential nDCG@5 was A0 (pure dense) 0.633, A1 (directional GRAG core) 0.327, A2 (balanced goal-relative) 0.567; paired mean Δ A1−A0 −0.306 and A2−A0 −0.066. The failure-mechanism investigation seal (`…_panel_f_failure_investigation`) is preserved unchanged. **GRAG research is paused.** The 2026-03-14 archive (§5) and its integrity qualification (§5.0) remain historical records; this change does not retract or re-score them.

#### Retrieval modes

| Mode | Rank-stage score | Notes |
|------|------------------|-------|
| `dense_query` (**default**) | \(\cos(Q,\mathrm{chunk})\) | G/C/T suppressed; effective \(w_k=w_g=w_t=0\); no GragScorer rescoring; no conversational boosts or chat injection selection. Diagnostics: `scoring_type="dense_query"`, `effective_wq=1`. |
| `goal_directed` (explicit GRAG) | §3 hybrid formula | Unchanged behavior. |
| `requirement_directed` (explicit) | Hybrid with empty G/C/T | Unchanged behavior; keyword and graph retained (§2.4). |

#### Precedence

1. A non-empty step payload `retrieval_mode` selects that mode. Unknown strings fail plan validation.
2. Omitted or empty `retrieval_mode` falls to the pipeline `RetrievalConfig.mode`: `GRAG` resolves to `goal_directed`. Only research/benchmark callers (`benchmark_runner`, `c_direction_pilot`) and tests set `GRAG`.
3. Otherwise (`AUTO` default, or `RAG`) → `dense_query`. **`AUTO` no longer implies GRAG when a goal or plan is present.**

Chat retrieval (`command_processor`), slash-command retrieval, and RETRIEVAL steps without a mode therefore all rank dense by default.

#### Candidate pool

- Dense recall depth is `recallK = max(12·top_k, 120)` regardless of goal presence.
- Filename coverage (`ensureFilenameCoverage`) is always eligible in dense mode; injected chunks are re-scored by their genuine query cosine, never the 0.55 inject constant.
- Retrieval scope is enforced after the pool is assembled; fixed-evidence and agent-context authorization are unchanged.
- If the query embedding is unavailable or incompatible, dense ranking drops warm-memory and embedding-less candidates and reuses finite dense recall scores.

#### Warm memory

- Eligibility is unchanged: all sessions when a plan or goal is present, otherwise the active session; rows must match the live embedding compatibility id and dimension.
- The repository scans the 100 most recent eligible rows (`kWarmMemorySearchWindow`, `memory_consolidation_config.h`) and preselects by importance-scaled cosine. Dense mode requests the **whole window**, so preselection cannot exclude a higher-cosine row; admission and ranking then use **pure cosine** (no shared-token gate, importance scaling, or beat-best-index rule).
- Non-dense modes keep the prior limit `max(top_k, 3)`, importance scaling, and goal-admission heuristics.
- Rows older than the 100-row window remain unsearchable in every mode.

#### A0-equivalent ranking ≠ complete A0 retrieval equivalence

The production dense **rank-stage score** matches the Panel F A0 arm definition (\(\cos(Q,\mathrm{chunk})\), no G/C/T, \(w_k=w_g=w_t=0\)). Production **retrieval as a whole** is not A0-equivalent, so Panel F A0 metrics must not be cited as production retrieval quality:

- Pool: production `recallK` from `IndexManager`, versus all-corpus R-FULL or the 40-candidate R-POOL.
- Scope: `IndexManager` ranks `max(8·recallK, 80)` raw candidates before scope filtering (deferred limitation below).
- Additional candidates: warm-memory rows and filename-coverage injections.
- Embeddings: production embed server capacity (`-c 512`) versus the Panel F research sidecar; oversized chunks may have no dense vector in production.
- Corpus, chunking, and fallback behavior differ from the sealed Panel F freeze.

#### Planner templates

Tracked and embedded `plan_generation` / `plan_revision` templates advertise `dense_query` as the default and GRAG / `requirement_directed` as opt-ins. The host `agent_workspace/prompt_templates/` copies were synchronized 2026-12-18 (backups in `agent_workspace/template_backups/prompt_templates_20261218T074500/`). `ensureDefaultTemplatesExist()` only writes missing files, so existing workspace copies are never refreshed automatically.

#### Regression verification (2026-12-18, debug build)

- `THOTH_PLAN_SCHEMA_TESTS=1 thoth-core-tests`: PASS.
- Full `thoth-core-tests`: PASS ("All unit tests passed.").
- `thoth-iegr-research-index-tests`: OK (GRAG calls pinned to `goal_directed`).
- Fixed-evidence scope CTest: 10/10 PASS under the dense default (9 committed cases plus `copied_index`, which comes from a separate uncommitted harness change). These cases run without an embedding engine, so they exercise the dense recall-score fallback, not the cosine recompute.
- New dense regressions: `testDenseQueryBaseline`, `testDenseWarmMemoryCosineIsolation`, `testDenseWarmPreselectionNoExclusion`, `testDenseFilenameInjectCosineIsolation`, `testDenseEmptyPoolDiagnostics`; existing hybrid tests pin `goal_directed` explicitly.
- **Not run:** full `ctest -L '^pr$'` gate, live inference, Docker build or deployment.

#### Outstanding (updated 2026-12-18)

1. **Completed for dense baseline:** Docker Engine dense deployment, persistent planner template synchronization, production embedding capacity increase to 2048 tokens (`1c0c1ee`, `-c 2048 -b 2048 -ub 2048`), and live Stage 0 / Stage E verification (accepted as sanitized-evidence baselines).
2. **UTF-8 engine deployment and reindexing (pending):** engine `75cc951` / parent `d5d48d2` preserves valid multibyte UTF-8 while replacing only malformed bytes; Docker Engine rebuild is still pending, and existing indexed corpora require reindexing after deployment to recover multibyte text stripped by the prior ASCII-only sanitizer.
3. **Deferred — scope-filter oversampling:** scoped `IndexManager::retrieveChunks` filters after ranking a fixed oversample, so authorized candidates can be crowded out by higher-scoring out-of-scope chunks. Not investigated or repaired. (Other deferred test/observability items are tracked in `docs/completed_improvements_log.md`.)
