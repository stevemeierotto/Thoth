# GRAG-CORE-VALIDATION-v1
## Strict semantic retrieval comparison

**Protocol version:** v1.0
**Status:** 🔒 **LOCKED** — 2026-12-15
**Owner decisions:** D1–D9 and R1–R9 incorporated; §7 mutual-exclusion clarification at lock

**Pre-lock pins (preserved; do not rewrite):**

| Component | Revision |
|-----------|----------|
| **Product** | `a69a9a693f1b72f00a1b40964f5914fd5d146080` (`a69a9a6`) |
| **Engine** | `a874d6557512477738116846f3482ec36de75794` (`a874d65`) |

**Lock commit SHA:** identity of the git commit that lands this locked file (see completion report / `git log -1`).

**Grounding:** [`GRAG.md`](GRAG.md) §2–§3, §5.0, §8.9; historical benchmark integrity audit (`a69a9a6`); [`benchmark_environment.md`](benchmark_environment.md)
**Related (do not overwrite):** [`benchmark_results.md`](benchmark_results.md) 2026-03-14 archive; seals under `/home/steve/egar_research_sealed/`

> **Protocol Lock Rule:** This document is locked. Do not silently revise methodology during implementation. Changes require **v1.1**, a new lock date, and owner approval.
> **Authorization boundary:** **R9 / D9** — harness implementation, Panel F corpus/case construction, embeddings, inference, and scoring runs remain **separately authorized future work**.

---

## Document structure

| Class | Sections | Binding after lock commit? |
|-------|----------|----------------------------|
| **Normative** | §§1–9, §11, acceptance, isolation, seal, adjudication outline | **Yes** — SHALL/MUST |
| **Informative** | Risks, cost, blockers (§10, §12–§13) | **No** |

If informative text conflicts with a normative rule, the **normative** rule governs.

---

## Informative — One sentence

Measure whether goal awareness improves pure semantic retrieval versus dense RAG when keyword, trajectory, graph, and all cognitive subsystems are off—using full-corpus ranking as the primary math test and shared recallK=40 as the operational secondary test.

---

## 1. Research question (normative)

**Q:** Does introducing goal awareness improve semantic retrieval compared with conventional dense RAG, independently of all other Thoth cognitive subsystems?

**Valid outcomes:** SUPPORT / NULL / CAUTION / FAIL / INCONCLUSIVE (§7). Do **not** assume GRAG must outperform RAG. Negative, null, and inconclusive results are scientifically acceptable.

**Out of scope:** production `GragScorer` changes; A2 promotion; weight sweeps or optimization against evaluation results; planner / episodic / experience / reflection / LLM; progress-aware C; trajectory polarity; TF-IDF; graph learning; overwriting the 2026-03-14 archive; post-result threshold changes or waivers (**R6**).

---

## 2. Experimental arms (normative)

| Arm | Name | Rank-stage score | Fixed parameters |
|-----|------|------------------|------------------|
| **A0** | Pure dense RAG | \(\mathrm{score}=\cos(Q,\mathrm{chunk})\) | No G/C/T. \(w_k=w_g=w_t=0\). |
| **A1** | Existing directional GRAG core | Existing hybrid **vector** formula with **C = 0**, **D = G**, \(\alpha=\mathrm{clamp}(\|D\|/0.3,\,0,\,1)\) | **D1:** \(w_q=0.4\), \(w_d=0.4\); \(w_t=w_k=w_g=0\) |
| **A2** | Balanced goal-relative (experimental) | \(\mathrm{score}=0.5\cos(Q,\mathrm{chunk})+0.5\cos(G,\mathrm{chunk})\) | Weights **fixed**. No sweep. Research-only. |

### 2.1 A1 effective behavior under C = 0

Expect \(\alpha \approx 1\), hence \(\mathrm{score}_{A1} \approx 0.4\cdot\cos(G,\mathrm{chunk})\) (monotone in \(\cos(G,\cdot)\)). Diagnostics MUST record \(\alpha\), \((1-\alpha)w_q\), and zero non-core contributions (§3).

### 2.2 Goal encoding (D6)

Plain-text goals only; identical text and embedding for A1 and A2; A0 MUST NOT inject goals.

### 2.3 Evaluation regimes (D7)

| Regime | Role | Candidate set | `top_k` |
|--------|------|---------------|---------|
| **R-FULL** | **Primary** mathematical comparison | All corpus chunks | 5 |
| **R-POOL** | **Mandatory secondary** operational comparison | Shared dense-\(Q\) pool, `recallK=40` | 5 |

R-POOL recall MUST be dense \(\cos(Q,\cdot)\) only and identical across A0/A1/A2. Report regimes separately.

### 2.4 Embedding cache (normative)

Embed each unique chunk, query, and goal **once**; reuse across all arms and both regimes; seal cache manifest (content hash → vector checksum + embedding version).

---

## 3. Isolation contract (normative)

| Component | Requirement |
|-----------|-------------|
| Keyword / TF-IDF | Off; contribution to final score = 0 |
| Trajectory | Empty T; \(w_t=0\); no TrajectoryBuilder |
| Graph | \(w_g=0\); no edge activation; contribution = 0 |
| Episodic / planner / experience / reflection / LLM | Not invoked |
| A0 | Empty G/C/T; dense cosine only (**not** goal-injected + \(w_d=0\)) |
| α≈0 alone | **Insufficient** for A0 if keyword/graph remain |

**Isolation gate:** Per case × arm × regime, persist breakdowns and assert zero keyword/graph/trajectory contribution; A0 empty goal; A1/A2 identical goal embedding hash. **100% pass required** or the run is invalid (outcome FAIL for isolation).

---

## 4. Datasets (normative)

### 4.1 Panel H — historical continuity (D2, R7) — **secondary only**

- **Corpus:** Historical five-paper pack (311 chunks), pinned by file hashes + chunker + `index_hash`.
- **Cases:** All **100** registry cases.
- **Metric (R7):** Document-level scoring against historical `expected_source` (filename match)—**continuity only**.
- **Limitations (MUST be stated in any Panel H report):**
  - Not independently adjudicated essential evidence.
  - File-level hits allow multiple chunks from one paper to inflate metrics.
  - `"N/A"` goals and trajectory-dependent cases are poorly matched to this isolation design.
  - MUST NOT establish SUPPORT, NULL-as-equivalence, or production decisions.
- **Flags:** `na_goal`, `trajectory_dependent`, optional `multi_hop_flag`; break out flagged subsets.

### 4.2 Panel F — fresh primary (D3, D4, R1, R2)

| Item | Value |
|------|--------|
| Corpus | **Fresh**, separate from historical five papers (**D4**, **R2**) |
| Size target | **500–1,000 chunks** |
| Domains | Technical troubleshooting; software; natural sciences; geography/history; educational reference |
| Licensing | Redistributable public-domain, permissively licensed, or appropriately original; **record provenance**; **exclude prior benchmark overlap** (including historical GRAG paper suite) |
| Cases | **100** total; **20 per category** |
| Labels | Frozen before any scoring (**R3**) |

#### 4.2.1 Categories and matched quota (R1)

| Code | n | Composition |
|------|---|-------------|
| **AMB** | 20 | **10 M-DISAMB pairs** (20 cases): same \(Q\), different \(G\), different essential \(E\) |
| **UNA** | 20 | **10 M-INTERF pairs** (20 cases): same precise \(Q\), different goals, **unchanged** essential \(E^*\) |
| **REQ** | 20 | Independent where practical |
| **CMP** | 20 | Independent where practical |
| **DIST** | 20 | Independent where practical |
| **Total** | **100** | |

Matched sets carry `match_group_id` and `match_role`. Remaining 60 (REQ/CMP/DIST) are independent where practical (no shared Q/G/E pairing required).

**M-DISAMB:** measure beneficial goal disambiguation.
**M-INTERF:** measure unnecessary goal interference.

#### 4.2.2 Label layers and adjudication (R3, R4)

1. **Document relevance**
2. **Essential evidence** (chunks + required evidence groups)

**R4:** **Binary** essential relevance is **primary** for nDCG@5 and coverage. Graded relevance is **optional secondary** only if defined before freeze; graded results SHALL NOT replace binary primary endpoints.

**R3 adjudication procedure (define and freeze before corpus scoring):**

1. Two **independent blinded** assessors label document relevance and essential chunks/groups without seeing arm rankings.
2. Disagreements enter a documented reconciliation log; unresolved items escalate to a named human overseer.
3. Final frozen labels are the post-reconciliation set; pack hash sealed.
4. **Any AI-assisted labeling MUST be explicitly disclosed** (tool, prompt scope, human acceptance step). AI assistance does not replace dual human assessment unless the owner revises this protocol (v1.1).
5. No label edits after scoring begins.

---

## 5. Essential evidence metrics (normative)

### 5.1 Sets and groups

- \(E\): essential chunk set (binary primary).
- Required evidence groups \(G_1,\ldots,G_m\): each fact needed; group members are interchangeable satisfiers of that fact.

### 5.2 Coverage and ranking

| Metric | Definition |
|--------|------------|
| Hit@5 | \(1\) iff \(\mathrm{top5}\cap E\neq\emptyset\) |
| Essential Precision@5 | \(\lvert\mathrm{top5}\cap E\rvert/5\) |
| Essential nDCG@5 (primary) | nDCG@5 with binary essential relevance |
| Partial group coverage | Fraction of groups hit in top-5 |
| **Complete evidence-group coverage** | \(1\) iff every \(G_j\) has ≥1 member in top-5 |

### 5.3 Per-case evidence dynamics vs A0 (normative; R7 addendum)

For each case, regime, and arm \(\in\{A1,A2\}\), with top-5 sets \(T_{A0}\), \(T_{\mathrm{arm}}\):

| Quantity | Definition |
|----------|------------|
| **Gained** | Essential chunks in \(T_{\mathrm{arm}}\setminus T_{A0}\) (i.e. \(E\cap T_{\mathrm{arm}}\setminus T_{A0}\)) |
| **Retained** | Essential chunks in \(T_{\mathrm{arm}}\cap T_{A0}\) (i.e. \(E\cap T_{\mathrm{arm}}\cap T_{A0}\)) |
| **Displaced** | Essential chunks in \(T_{A0}\setminus T_{\mathrm{arm}}\) (i.e. \(E\cap T_{A0}\setminus T_{\mathrm{arm}}\)) |

Report **counts and identities** per case, and means/sums **separately for A1 and A2**, under both R-FULL and R-POOL. Do not collapse A1/A2 into one table.

---

## 6. Measurement plan (normative)

### 6.1 Dependence and bootstrap (R5)

- Primary analysis uses **paired** case-level differences \(\Delta_i\) within each arm contrast.
- **Bootstrap:** resample **matched groups as intact units** (each M-DISAMB / M-INTERF pair is one unit; each independent case is a singleton unit).
- Preserve **category representation** via stratified resampling (resample within category, or use stratified bootstrap weights so AMB/UNA/REQ/CMP/DIST composition is respected).
- Account for other shared-case dependencies (e.g. shared documents) in the seal analysis note; if additional clustering is used, pre-declare in the analysis script frozen with the seal.

### 6.2 Contrasts

| ID | Contrast | Primary endpoint | Regime |
|----|----------|------------------|--------|
| **P1** | A1 − A0 | Paired mean Δ essential nDCG@5 | **R-FULL** primary; R-POOL secondary |
| **P2** | A2 − A0 | Paired mean Δ essential nDCG@5 | **R-FULL** primary; R-POOL secondary |

### 6.3 Also report

Complete evidence-group coverage Δ; Precision@5; MRR; per-category Δ and win/loss/tie; M-DISAMB / M-INTERF summaries; gained/retained/displaced (§5.3); Panel H continuity (secondary); isolation pass rate.

### 6.4 Ties (R6)

\(\varepsilon = 0.001\). TIE if \(\lvert s_i-s_j\rvert < \varepsilon\). Report explicit ties. Win rate excluding ties SHALL NOT alone establish improvement.

### 6.5 Multiple comparisons

Primary family = {P1, P2} on R-FULL. Category and matched-set analyses are safeguards / descriptive unless elevated by v1.1. No SUPPORT from unplanned peeks.

### 6.6 Candidate-level diagnostics

Full candidate scores (R-FULL: all chunks; R-POOL: 40); essential ranks; group coverage; A1 coefficients; embedding cache keys.

---

## 7. Acceptance outcomes (normative) — D5, R6

**Locked diagnostic thresholds (R6) — no post-result changes or waivers:**

| Symbol | Value |
|--------|-------|
| \(\delta_{\mathrm{fail}}\) | **0.02** |
| \(\varepsilon_{\mathrm{null}}\) | **0.01** |
| \(\varepsilon\) (tie) | **0.001** |

Let \(\mathrm{CI}=[L,U]\) be the pre-registered 95% paired interval for \(\bar\Delta\) (match-group bootstrap, §6.1).

### 7.1 Shared gates

| Gate | Requirement |
|------|-------------|
| **Ties visibility** | Win/loss/tie table published |
| **Category safeguard** | No category mean \(\bar\Delta_c \le -\delta_{\mathrm{fail}}\) |
| **Interference safeguard** | On M-INTERF, mean \(\bar\Delta \ge -\delta_{\mathrm{fail}}\) |
| **Isolation** | 100% proofs pass |
| **Safeguards** | Ties visibility **and** category **and** interference |

### 7.2 Practical equivalence vs failure to demonstrate improvement (R6)

| Concept | Normative meaning |
|---------|-------------------|
| **Practical equivalence** | \(\mathrm{CI} \subseteq [-\varepsilon_{\mathrm{null}},\,+\varepsilon_{\mathrm{null}}]\). Requires the **entire confidence interval** inside the pre-registered margin—not merely \(\lvert\bar\Delta\rvert \le \varepsilon_{\mathrm{null}}\) or “CI contains 0.” |
| **Failure to demonstrate improvement** | Material-SUPPORT conditions (§7.3) are not met. Includes NULL, INCONCLUSIVE, FAIL, and CAUTION. Does **not** by itself assert practical equivalence. |

A **positive** CI that lies **entirely inside** \((0,\,\varepsilon_{\mathrm{null}}]\) (hence inside \([-\varepsilon_{\mathrm{null}},\,\varepsilon_{\mathrm{null}}]\)) is **practical equivalence (NULL)**, not SUPPORT.

### 7.3 Mutually exclusive classification (apply in order)

Evaluate P1 and P2 separately on Panel F / **R-FULL**. Stop at the first matching row.

| Order | Outcome | Rule |
|------:|---------|------|
| 1 | **FAIL** (isolation) | Isolation gate fails |
| 2 | **INCONCLUSIVE** (data) | Label/corpus freeze broken |
| 3 | **NULL** | Safeguards pass **and** isolation **and** \(\mathrm{CI} \subseteq [-\varepsilon_{\mathrm{null}},\,+\varepsilon_{\mathrm{null}}]\) |
| 4 | **CAUTION** (equivalence region) | \(\mathrm{CI} \subseteq [-\varepsilon_{\mathrm{null}},\,+\varepsilon_{\mathrm{null}}]\) **but** safeguards fail |
| 5 | **SUPPORT** | Safeguards **and** isolation **and** \(L > 0\) **and** \(U > \varepsilon_{\mathrm{null}}\) |
| 6 | **CAUTION** (material-positive) | \(L > 0\) **and** \(U > \varepsilon_{\mathrm{null}}\) **but** safeguards fail |
| 7 | **FAIL** (harm) | \(U < 0\) **and** \(L < -\varepsilon_{\mathrm{null}}\) |
| 8 | **INCONCLUSIVE** | Any remaining configuration (including \(L>0\) but \(U \le \varepsilon_{\mathrm{null}}\) that somehow failed step 3—should not occur; \(L<0<U\); CI crossing \(\pm\varepsilon_{\mathrm{null}}\) without subset; etc.) |

**Notes:**

- Step 5 excludes “significant but tiny” gains: \(L>0\) alone is insufficient; the interval must extend **above** \(\varepsilon_{\mathrm{null}}\) (\(U > \varepsilon_{\mathrm{null}}\)). Combined with step 3, a CI such as \([0.002,\,0.008]\) is **NULL**, not SUPPORT.
- Step 7 requires clear harm beyond the negative margin (\(L < -\varepsilon_{\mathrm{null}}\) and entirely negative). A CI such as \([-0.008,\,-0.002]\) falls under step 3 (**NULL**), not FAIL.
- Outcomes in this table are mutually exclusive by construction of the ordered rules.

R-POOL: operational secondary; may strengthen CAUTION if it conflicts with R-FULL SUPPORT; cannot alone grant SUPPORT.
Panel H: never grants SUPPORT / NULL-as-equivalence for production.

**No production scorer or config change** from this protocol without a separate post-seal owner decision.

---

## 8. Reproducibility and seal (normative)

When execution is later authorized, create a **new** seal, e.g.
`/home/steve/egar_research_sealed/grag_core_validation_v1_<YYYYMMDD>/`
— do not mutate prior seals or archive tables.

**Pins:** product/engine SHAs (execution-time may supersede methodology pin if engine moved under separate auth—record both), embed model/version/dim, `env_hash`, corpus/case/label hashes, equations, parameters, recallK/top_k, protocol version.

**Artifacts:** per-case metrics; candidate scores; category/match summaries; gained/retained/displaced; isolation log; cache manifest; PROVENANCE.md; SHA256SUMS; outcome tables.

**Harness:** new validation entrypoint; do not reuse historical `runComparison` unchanged.

---

## 9. Authorization boundary (normative) — R9 / D9

| Activity | Status |
|----------|--------|
| Methodology finalization (this file) | Complete pending lock commit |
| Lock commit of this protocol | Requires explicit owner “commit the lock” |
| Harness implementation | **Unauthorized** until separate auth |
| Panel F corpus + case construction + adjudication | **Unauthorized** until separate auth |
| Embeddings / scoring / seals | **Unauthorized** until separate auth |
| Production / weight changes | **Forbidden** by this protocol |

---

## 10. Unresolved methodological blockers (informative)

None that block **methodology lock** of R1–R9 as written.

**Deferred to Panel F construction authorization (expected; not methodology gaps):**

| ID | Item |
|----|------|
| **B1** | Concrete redistributable sources meeting R2 domain mix and 500–1,000 chunks |
| **B2** | Named assessors / overseer roster for R3 |
| **B3** | Written adjudication SOP worksheet (templates for disagreement codes)—procedure outline is normative in §4.2.2; operational forms are construction work |
| **B4** | Whether optional graded relevance will be collected at all (default: **no**, unless declared before freeze) |

**Consistency note (resolved):** R1 consumes all 20 AMB + all 20 UNA via matched pairs; remaining 60 = REQ+CMP+DIST—internally consistent with 20/category.

---

## 11. Internal consistency checklist (normative verification)

| Check | Status |
|-------|--------|
| A0 genuine dense-only (no goal inject + \(w_d=0\)) | Specified §2–§3 |
| A1 weights 0.4/0.4; non-core off | §2 |
| A2 fixed 0.5/0.5; no sweep | §2 |
| R-FULL primary; R-POOL secondary; top_k=5 | §2.3 |
| Isolation 100% gate | §3, §7 |
| Panel H secondary + limitations | §4.1 |
| Panel F 100 / 20×5 / R1 pairs | §4.2.1 |
| Dual blind adjudication + AI disclosure | §4.2.2 |
| Binary primary; graded optional secondary | §4.2.2, §5 |
| Complete evidence-group coverage defined | §5.2 |
| Gained / retained / displaced vs A0 for A1 and A2 | §5.3 |
| Match-group bootstrap + category strata | §6.1 |
| Win-rate-ex-ties not sole criterion | §6.4, §7 |
| Equivalence = CI within ±ε_null (not mean-only) | §7.2 |
| Positive CI inside margin → NULL not SUPPORT | §7.2–§7.3 |
| Ordered mutually exclusive outcomes | §7.3 |
| No post-result threshold waivers | §1, §7 / R6 |
| Embedding cache across arms/regimes | §2.4 |
| Implementation unauthorized | §9 |
| Product/engine pins recorded | Header |

---

## 12. Methodological risks (informative)

1. A1 under C=0 ≈ scaled \(\cos(G)\)—not full production GRAG.
2. R-FULL vs R-POOL disagreement diagnoses recall vs rank.
3. Fresh corpus/labels dominate validity.
4. top_k=5 limits absolute complete-group coverage; emphasize Δ vs A0.
5. Panel H may echo historical AMB lift / interference—continuity only.

---

## 13. Estimated cost (informative; zero until authorized)

Harness 2–4 eng days after impl auth; Panel F corpus/labels several rater days; embeds dominated by one-time chunk pass; analysis/seal ~1 day.

---

## 14. Resolved decision register

| ID | Resolution |
|----|------------|
| D1–D9 | As prior revision |
| R1 | 10 M-DISAMB in AMB; 10 M-INTERF in UNA; 60 independent (REQ/CMP/DIST) |
| R2 | 500–1,000 chunks; multi-domain; redistributable; provenance; no prior benchmark overlap |
| R3 | Dual independent blinded assessment; documented resolution; human oversight; disclose AI assist |
| R4 | Binary essential primary; graded optional secondary |
| R5 | Bootstrap matched groups intact; category representation; other dependence noted |
| R6 | δ_fail=0.02; ε_null=0.01; ε=0.001; no waivers; NULL requires CI ⊆ [−ε_null,+ε_null]; SUPPORT requires L>0 and U>ε_null; ordered mutual exclusion §7.3 |
| R7 | Panel H document-level `expected_source` + limitations; plus gained/retained/displaced |
| R8 | Pins above; consistency checklist §11 |
| R9 | Impl + Panel F separately authorized |

---

## 15. Changelog

| Date | Version | Change |
|------|---------|--------|
| 2026-12-15 | v1.0-DRAFT | Initial draft (D1–D9) |
| 2026-12-15 | v1.0 | R1–R9 incorporated; pins `a69a9a6` / `a874d65` |
| 2026-12-15 | v1.0 LOCK | §7 mutual exclusion + CI-bounded equivalence; status LOCKED |

---

## 16. Lock checklist

- [x] R1–R9 resolved in normative text
- [x] Pre-lock product/engine pins preserved
- [x] SUPPORT / NULL / FAIL / INCONCLUSIVE mutually unambiguous (§7.3)
- [x] Practical equivalence requires CI ⊆ [−ε_null,+ε_null]
- [x] Status → **LOCKED**
- [ ] Lock commit SHA recorded in completion report after commit
- [x] No harness / Panel F work until separate authorization

**STATUS: LOCKED — lock commit is the commit that lands this file**
