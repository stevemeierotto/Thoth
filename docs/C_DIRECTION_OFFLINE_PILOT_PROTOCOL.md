# GRAG C-Direction Offline Pilot Protocol

**Protocol version:** 1.0  
**Locked:** 2026-11-28  
**Status:** LOCKED — exploratory pilot. Fixtures frozen under `tests/fixtures/grag_c_direction/`.  
**Harness / scoring:** Not started. No embeddings or scoring may run until a separate implementation approval.  
**Production:** No changes to live C builders, retrieval weights, or GRAG mathematics. Preserve unrelated uncommitted work.

> **Immutability:** Methodology and fixture bytes must not change during an in-flight pilot run. Revisions require **Protocol v1.1** with a new lock date.  
> **Framing:** This pilot cannot definitively validate production C population. Outcomes are **encouraging / inconclusive / discouraging** for further C work — not production KEEP/DROP.

---

## 1. Research questions (separated)

### H1 — Primary: missing-knowledge retrieval

At stages where at least one chunk remains labeled **MISSING**, does a C embedding built only from knowledge acquired so far improve **missing-evidence-only nDCG@5** relative to **zero-C** (\(C=\mathbf{0}\), \(D=G\)), when both arms are scored with the **same stage-specific relevance labels** and identical scoring weights / fixed \(\alpha\)?

### H2 — Secondary: progressive adaptation

As predetermined MISSING facts transition to KNOWN across stages, does the **paired stage-wise delta** \(\delta^{(k)}=m(\mathrm{C}^{(k)})-m(C=\mathbf{0})\) under stage-\(k\) labels remain non-negative on average (adaptation of \(D\) as knowledge accumulates)?  
**Do not** require raw missing-nDCG to increase monotonically across stages: relevance sets change as labels flip.

### H3 — Diagnostic only (not retrieval quality)

At the **fully acquired** stage (no MISSING labels remain), report geometry only (\(\|D\|\), \(\cos(D,\cdot)\) vs former MISSING / KNOWN / DISTRACTOR).  
**Do not** treat missing-nDCG at this stage as a retrieval-quality measurement (undefined / vacuous when no MISSING remain).

### H4 — Diagnostics (reported, not mandatory for “encouraging”)

Contaminated C, unrelated C, norm-matched random directions (multi-seed), and production formatting appendix — see §7–§8. These inform mechanism; failure of any single diagnostic does **not** alone force “discouraging” unless it contradicts H1’s effect-size gate.

---

## 2. Frozen optional choices

| Choice | Lock |
|--------|------|
| **\(C^{(0)}\)** | **Zero vector** \(C=\mathbf{0}\) (same as published benchmark zero-C). No embedded “empty state” string. |
| **G encoding (core)** | **Plain goal string** only. One cached `G` per problem. |
| **Keyword scoring** | **On**, production \(w_k=0.3\). TF-IDF vocabulary fit **only** on that problem’s fixed candidate chunk texts (deterministic). |
| **Weights** | \(w_q=0.4\), \(w_d=0.4\), \(w_t=0.0\), T empty/zero. |
| **Fixed \(\alpha\) (Phase 1)** | \(\alpha=0.5\). Enforce without changing production defaults by **rescaling** \(D\leftarrow D\cdot(0.5\cdot\tau/\|D\|)\) with \(\tau=0.3\) when \(\|D\|>0\); if \(\|D\|=0\), skip directional term for that call and record `direction_degenerate=true`. |
| **Adaptive \(\alpha\) (Phase 2)** | Production `direction_threshold=0.3`, no rescaling. Mechanism report only. |
| **Random seeds** | Predetermined: **101, 202, 303, 404, 505**. |
| **top_k** | 5 |
| **Tie / flat \(\varepsilon\)** | 0.001 on missing-nDCG@5 |
| **Practically meaningful effect** | \(\Delta_{\min}=0.05\) absolute missing-nDCG@5 on the mean paired H1 contrast (see §9) |
| **Bootstrap** | ≥2000 resamples of problems; percentile 95% CI for mean \(\bar\delta\) |
| **Candidate pool** | Fixed per problem for all arms/stages; no pool mutation |

---

## 3. Fixtures and knowledge transition

**Location:** `tests/fixtures/grag_c_direction/`  
**Manifest:** `manifest.json` (SHA-256 of each problem file).  
**Pack size:** 8 problems, ≥4 domains (locked with this protocol).

### 3.1 Chunk labels (stage-specific)

Per stage \(k\), each chunk is exactly one of:

- `MISSING` — not yet acquired; still needed for the goal  
- `KNOWN` — already acquired (includes facts that **transitioned** from MISSING at an earlier stage)  
- `DISTRACTOR` — never relevant; never transitions  

**Transition rule:** A predetermined ordered list `acquisition_order` of chunk IDs starts as MISSING at stage 0 (along with any other initial MISSING). At stage \(k\ge 1\), the first \(k\) IDs in `acquisition_order` are labeled **KNOWN**; remaining acquisition_order IDs stay **MISSING**. Initial KNOWN (background) and DISTRACTOR labels never flip.

### 3.2 C text at stage \(k\ge 1\)

Deterministic summary of **only** chunks labeled KNOWN at that stage (background KNOWN + acquired-so-far). Must not paraphrase remaining MISSING content.

### 3.3 Fully acquired stage

When `acquisition_order` is exhausted, **no** chunk is MISSING. That stage is **H3 geometry only**.

---

## 4. Primary metric

**Missing-evidence-only nDCG@5:** relevance 1 if label==MISSING, else 0, at the **evaluation stage’s** labels.  
Computed on the fixed candidate pool (full pool ranked; nDCG truncated at 5).

Secondary (report only): MISSING MRR; graded nDCG (MISSING=2,KNOWN=1,DISTRACTOR=0); \(\|D\|\); \(\alpha\); mean \(\cos(D,\text{chunk})\) by label.

---

## 5. Arms (Phase 1 — H1 / H2)

Shared: plain G, \(w_t=0\), T empty, keyword on, fixed \(\alpha=0.5\) via §2, same candidate pool.

| ID | Arm | C | Use |
|----|-----|---|-----|
| P0 | Query-only | n/a (\(\alpha=0\) or \(w_d=0\)) | Non-directional baseline (report) |
| P1 | Zero-C | \(C=\mathbf{0}\) | Control for every stage contrast |
| P2\(^{(k)}\) | Populated C | embed(\(C^{(k)}\) text) for \(k\ge 1\); for \(k=0\) identical to P1 | H1/H2 treatment |
| P3 | Contaminated | \(C^{(K_{\mathrm{mid}})}\) text plus remaining MISSING paraphrases at a chosen mid stage* | H4 diagnostic |
| P4 | Unrelated | Other problem’s \(C^{(1)}\) text | H4 diagnostic |
| P5\(_s\) | Random D | Seeds §2; \(\|D\|\) matched to P2 at same stage | H4 diagnostic |

\*Contamination stage: the latest stage with ≥1 MISSING remaining (pre-full). Contam text = that stage’s known summary + verbatim or close paraphrase of still-MISSING chunk bodies (sealed in fixture).

**H1 contrast (mandatory):** For each stage \(k\) with ≥1 MISSING:  
\(\delta_i^{(k)}=m_i(\mathrm{P2}^{(k)})-m_i(\mathrm{P1})\) under **identical** stage-\(k\) labels.  
For \(k=0\), P2≡P1; \(\delta^{(0)}=0\) by construction (sanity check only).

**Removed from core:** duplicate “direct goal” arm (P1 already \(D=G\)). Production stub C → formatting appendix only.

---

## 6. Progressive adaptation (H2)

For each problem, over stages \(k=1,\ldots,k_{\mathrm{last}}\) where MISSING remain:

- Report \(\delta_i^{(k)}\) table.  
- Summarize mean \(\bar\delta^{(k)}\) per stage index.  
- **Adaptation signal (descriptive):** fraction of problems with \(\delta^{(k)}\ge -\varepsilon\) for all such \(k\) (no large regressions vs zero-C).  

**Not required for “encouraging”:** monotonic increase of raw \(m(\mathrm{P2}^{(k)})\) across \(k\).

---

## 7. Random direction (H4)

Seeds `{101,202,303,404,505}`. At each H1 stage \(k\ge 1\), for each seed \(s\): construct \(D_s\) with same \(\|D\|\) as P2\(^{(k)}\)’s unscaled direction (then apply the same \(\alpha=0.5\) rescaling as other arms). Report mean±SD of missing-nDCG across seeds; \(\delta^{\mathrm{rnd}}=m(\mathrm{P2})-\overline{m(\mathrm{P5})}\).

---

## 8. Formatting appendix (H4; separate from H1)

Not mixed into H1 decision:

- **F1:** production G JSON (`schema_version/type/content`) vs plain G, both with \(C=\mathbf{0}\), fixed \(\alpha=0.5\).  
- **F2:** production stub C JSON (goal + `"none"`×4) vs plain \(C^{(k)}\) text at one mid stage, plain G.

---

## 9. Decision criteria (exploratory)

**Unit of analysis:** problem. Report all problems; no dropping.

**Primary aggregate (H1):** Over all pairs \((i,k)\) with stage \(k\) having ≥1 MISSING and \(k\ge 1\), or equivalently average within problem then across problems — **freeze:**  

1. Per problem, define \(\delta_i=\mathrm{mean}_{k\in\mathcal{K}_i}\delta_i^{(k)}\) where \(\mathcal{K}_i=\{k\ge 1:\exists\,\mathrm{MISSING}\}\).  
2. Across problems, \(\bar\delta=\mathrm{mean}_i\delta_i\), sign counts \(n_+/n_0/n_-\) with \(|\delta|<\varepsilon\Rightarrow\) tie, bootstrap 95% CI for \(\bar\delta\).

| Label | Criteria |
|-------|----------|
| **Encouraging** | (1) \(\bar\delta\ge\Delta_{\min}\) **and** (2) 95% CI lower bound \(>0\) |
| **Inconclusive** | Point estimate positive but CI includes 0, or \(0<\bar\delta<\Delta_{\min}\) |
| **Discouraging** | \(\bar\delta\le 0\) or CI entirely \(\le 0\) |

**H2 / H3 / H4:** Always report. They **may upgrade language** in the discussion (e.g. “encouraging but contamination diagnostic failed”) but **do not** redefine the H1 three-way label above. Exception: if contamination **systematically** raises missing-nDCG vs known-only at the same stage (\(\bar\delta^{\mathrm{sup}}>+\Delta_{\min}\)), annotate **“H1 encouraging but suppression diagnostic failed”** — still not a production KEEP.

Phase 2 adaptive \(\alpha\): report saturation rate and whether \(\bar\delta\) sign agrees with Phase 1; **not** used to set the pilot label alone.

---

## 10. Anti-cherry-picking

1. Protocol + fixtures + `manifest.json` hashes frozen **before** any embed/score.  
2. Independently authored problems (distinct domains/goals); no post-hoc label or text edits after scoring begins.  
3. Publish full per-problem / per-stage / per-arm tables.  
4. Primary metric and \(\Delta_{\min}\) pre-registered here.  
5. BenchmarkEnvironment-style env hash / embed backend recorded at first scoring run (future harness).

---

## 11. Out of scope (this lock)

- Implementing the ablation harness  
- Running embeddings or scoring  
- Modifying production `executive_controller` C population  
- Changing production `retrieval_config` / GRAG formula  
- Generative LLM calls  

---

## 12. Fixture pack inventory

See `tests/fixtures/grag_c_direction/manifest.json`.

| ID | Domain |
|----|--------|
| p01 | networking / VPN DNS |
| p02 | storage / LVM boot |
| p03 | auth / OAuth redirect |
| p04 | CI / flaky tests |
| p05 | research / attention vs RNN |
| p06 | config / systemd unit |
| p07 | database / replication lag |
| p08 | security / TLS cipher |

---

## 13. Lock record

- **Protocol file:** `docs/C_DIRECTION_OFFLINE_PILOT_PROTOCOL.md` v1.0  
- **Fixtures:** `tests/fixtures/grag_c_direction/` (`manifest.json`)  
- **Manifest SHA-256:** `afadd915beb5ac53841516454f9e48a0e143280e17f33a3d5269a3a2b21efea4`  
- **Locked date:** 2026-11-28  
- **Harness / embeds / scoring:** not started  
- **Next allowed step after review:** harness implementation approval (separate), then embed+score under this lock  
