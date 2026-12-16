# GRAG-CORE-VALIDATION-v1 — Panel F eligibility addendum v1.0

**Status:** 🔒 **LOCKED** — 2026-12-16  
**Lock authorization:** owner approval to lock D-E1–D-E8 and this addendum text  
**Document role:** durable tracked eligibility / analysis-population addendum **alongside** the original locked protocol  

**Parent protocol (byte-for-byte preserved; do not rewrite):**  
[`GRAG_CORE_VALIDATION_PROTOCOL.md`](GRAG_CORE_VALIDATION_PROTOCOL.md) — protocol lock commit `e60e77c`; file SHA256 `9614cd095f398935a4203bcfa0577b1c43d4fd0af1bd5e1dc46478de0d6a7552`

**Evidence universe (frozen corpus):**  
`panel_f_corpus_claude_qc_0f8f492117cbf444` — 882 chunks; `chunks.jsonl` SHA256 `0f8f492117cbf444305ecaae6ee9d0da13fc315b82dc7eb769b9c873c303c106`  
Seal path: `/home/steve/egar_research_sealed/grag_core_validation_v1_20261215/panel_f_corpus/`

**Proposed evidence key (not label-frozen by this lock):**  
Panel F V2 — review pack ZIP SHA256 `8dcbfb4910751578fab44e74438a1e1295041537253b8148b48eea55e7086192`  
(`panel_f_proposed_key_v2.jsonl` inside that pack)

**Relationship to locked protocol:** This addendum defines which cases enter which denominators and how one matched unit is tagged for safeguards. It does **not** change arms, scoring equations, primary endpoints, weights, δ_fail / ε_null / tie ε, or the §7 ordered outcome classifier—except where eligibility explicitly removes a case or pair from a named denominator.

---

## 0. Locked owner decisions (D-E1–D-E8)

| ID | Decision |
|----|----------|
| D-E1 | BLIND-018 = unanswerable control; relevance metrics **undefined**; **exclude from primary relevance scoring**; no artificial zero |
| D-E2 | Include 12 partials on **supported evidence groups only**; report `missing_requirements` separately (not retrieval targets) |
| D-E3 | Primary population **n = 99**; companion **87 full** and **12 partial** sensitivity analyses |
| D-E4 | Endpoints, arms, weights, thresholds, acceptance machinery preserved except eligibility amendments herein |
| D-E5 | Limited map inspection for category/matched-pair eligibility only (completed; sole E\* conflict = 058/089) |
| D-E6 | Statistical consequences as in §3 |
| D-E7 | **058/089 GCE resolution:** preserve goal-dependent evidence; do not force identical \(E^*\); retire pair from M-INTERF interference safeguard only |
| D-E8 | V2 is the **proposed evidence key** for subsequent label freeze (freeze requires separate owner authorization) |

---

## 1. Normative clarifications

### 1.1 Category membership of the GCE pair (058/089)

**Construction / reporting category:** both cases remain **UNA**.

| Use | Treatment of BLIND-058 / BLIND-089 |
|-----|-------------------------------------|
| Category tables & case counts | **UNA** (UNA = 20 in the primary 99) |
| Category safeguard (protocol §7.1) | **Include** both case-level Δ values in the **UNA** category mean |
| M-INTERF interference safeguard (protocol §7.1) | **Exclude** this pair (GCE); safeguard uses the other **nine** M-INTERF pairs only |
| M-INTERF descriptive pairwise summaries | **Exclude**; report under **GCE** descriptive heading |
| Analysis tag | `GCE` (goal-conditioned evidence), same-query matched unit |

### 1.2 Primary stratified matched-group bootstrap (n = 99)

Protocol §6.1: resample matched groups as intact units; stratify to preserve category composition.

| Stratum | Resample units | Cases |
|---------|---------------:|------:|
| AMB | 10 pair units | 20 |
| UNA | **10 pair units** (includes GCE as one UNA pair unit) | 20 |
| REQ | 20 singleton units | 20 |
| CMP | 20 singleton units | 20 |
| DIST | 19 singleton units | 19 |
| **Total** | **79 units** | **99** |

1. GCE is **one UNA pair unit**—not a separate stratum and not split into singletons.  
2. DIST = 19 in primary stratification.  
3. BLIND-018 is absent from all relevance bootstrap resampling of Δ.

### 1.2.1 M-INTERF interference-safeguard bootstrap (nine pairs only)

Any bootstrap (or resampling CI) **specific to the M-INTERF interference safeguard** SHALL sample from the **nine eligible M-INTERF pairs directly**.

- **Sampling population:** the nine M-INTERF pairs with unchanged supported \(E^*\) under V2.  
- **Excluded from that population:** the GCE pair (BLIND-058 / BLIND-089; construction `M-INTERF-05`).  
- GCE remains inside the **primary** UNA stratum for P1/P2 (§1.2) and inside the UNA **category** safeguard mean (§1.1); it is **not** drawn when estimating the interference-safeguard distribution.

This is an eligibility restriction on the safeguard’s sampling frame, not a change to δ_fail or to primary P1/P2 bootstrap taxonomy.

### 1.3 Case-level weighting under unit resampling

P1/P2 primary estimand = mean of **case-level** paired differences \(\Delta_i\) (protocol §6.1–§6.2).

**Case-weighted cluster bootstrap:**

1. Within each category stratum, draw units with replacement to match that stratum’s unit count.  
2. Expand each drawn pair to **two** cases; each singleton to **one**.  
3. \(\bar\Delta^*\) = unweighted mean of case-level Δ in the expanded replicate.  
4. Do not unit-average pair means with singleton means as equal weights.  
5. Matched members enter or leave replicates together.

Each primary-eligible case has equal weight in \(\bar\Delta\); clustering affects resampling dependence only.

The same expansion rule applies inside the nine-pair M-INTERF safeguard bootstrap (§1.2.1), with each drawn pair contributing two case-level Δ values.

### 1.4 Locked protocol quantities that remain intact

| Item | Protocol reference | Status |
|------|--------------------|--------|
| Arms A0 / A1 / A2 | §2 | Intact |
| Isolation contract | §3 | Intact |
| R-FULL primary, R-POOL secondary | §2.3, §6.2 | Intact |
| Primary endpoint: paired mean Δ essential nDCG@5 | §6.2 | Intact |
| Also-report metrics | §6.3 | Intact |
| δ_fail = 0.02, ε_null = 0.01, tie ε = 0.001 | §7 | Intact |
| §7.3 ordered outcome classifier | §7.3 | Intact |
| Binary essential relevance primary | R4 / §5 | Intact |
| OR-within-group / AND-across-groups | §5.1 | Intact |

**Eligibility-only amendments:** primary n = 99; partials on supported groups; M-INTERF safeguard n_pairs = 9 with sampling frame §1.2.1; 87/12 sensitivity slices are not alternate SUPPORT gates.

### 1.5 Disclosure — AI-assisted adjudication (approved R3 deviation)

Locked protocol R3 specifies two **independent blinded human** assessors, with AI assistance disclosed and not replacing dual human assessment unless the owner revises the protocol.

**Owner-approved deviation for this Panel F path (recorded at addendum lock):**

The Panel F evidence key was produced via **AI-assisted assessors** plus reconciliation, **not** two independent human dual-assessors. This path is an **explicit, approved deviation** from the original R3 human dual-assessor requirement. It is **not** represented as equivalent to human dual validation.

| Role | Record |
|------|--------|
| Assessor A | ChatGPT-assisted (`assessor_A_chatgpt.jsonl` in V2 review pack) |
| Assessor B | Grok-assisted (`assessor_B_grok.jsonl`) |
| Reconciliation / V2 proposal | Assessor A after Assessor B’s V1 Markdown review; V2 is not a fresh dual blind pass |
| Owner | Locked D-E1–D-E8 and this addendum 2026-12-16; limited construction-map inspection for matched-pair eligibility only; **label freeze not yet authorized** |

Original A/B artifacts, V1 key, decision logs, and blind packet remain preserved.

---

## 2. Eligibility classes

### 2.1 Unanswerable control (n = 1)

BLIND-018 — `answerability=none`; empty essential groups; construction DIST / `PF-DIST-04`.  
Retain record; **undefined** relevance metrics; **no artificial zeros**; exclude from primary scoring, Δ bootstrap, category safeguard means, and M-DISAMB/M-INTERF summaries.

### 2.2 Primary evidence-bearing population (n = 99)

87 full + 12 partial. Partials: score supported `essential_groups` only; report `missing_requirements` aside.

### 2.3 Sensitivity slices (mandatory companions; not primary gates)

| Slice | n | Role |
|-------|--:|------|
| Full-only | 87 | Sensitivity |
| Partial-only | 12 | Sensitivity |
| Unanswerable control | 1 | Count + narrative |

### 2.4 GCE matched unit

BLIND-058 / BLIND-089 (`PF-UNA-05A` / `PF-UNA-05B`). Preserve V2 labels. UNA category reporting and UNA category safeguard; excluded from M-INTERF interference safeguard and from that safeguard’s nine-pair bootstrap (§1.2.1).

### 2.5 Matched-pair audit

10/10 AMB: distinct essential signatures. 9/10 UNA: identical supported \(E^*\). Sole conflict M-INTERF-05 / 058–089 → GCE (D-E7).

---

## 3. Denominator summary

| Quantity | Value |
|----------|------:|
| Blinded cases in pack | 100 |
| Primary relevance n | 99 |
| DIST in primary | 19 |
| Primary bootstrap units | 79 |
| M-INTERF pairs in interference safeguard / its bootstrap | 9 |
| GCE same-query units | 1 |
| UNA pair units in primary UNA stratum | 10 (includes GCE) |

---

## 4. Artifact pins and cross-references

| Artifact | Pin |
|----------|-----|
| Parent protocol file | SHA256 `9614cd095f398935a4203bcfa0577b1c43d4fd0af1bd5e1dc46478de0d6a7552` |
| Parent protocol lock commit | `e60e77c` (`docs: lock GRAG core semantic retrieval validation protocol v1.0`) |
| Product / engine pins (protocol header) | Product `a69a9a6…`; Engine `a874d65…` (as in locked protocol header) |
| Corpus freeze id | `panel_f_corpus_claude_qc_0f8f492117cbf444` |
| Corpus `chunks.jsonl` | SHA256 `0f8f492117cbf444305ecaae6ee9d0da13fc315b82dc7eb769b9c873c303c106` |
| V2 review pack ZIP | SHA256 `8dcbfb4910751578fab44e74438a1e1295041537253b8148b48eea55e7086192` |

Structural verify of V2 against sealed corpus (2026-12-16): PASS (87 full / 12 partial / 1 none; 181 groups; 018 undefined).

---

## 5. Lock scope of this document

**Locked herein:** §0–§4 eligibility rules, clarifications §1.1–§1.5 (including §1.2.1 and approved R3 deviation), denominator summary, artifact pins.

**Not authorized by this lock:** label freeze; harness implementation; embeddings; inference; benchmark execution; edits to `GRAG_CORE_VALIDATION_PROTOCOL.md`; push; deployment.

---

## 6. Next separate authorization

Panel F **label freeze** of V2 (seal proposed key + freeze record with §1.5 disclosure). Then harness eligibility implementation, then embeddings / scoring—each under separate owner authorization.

---

**End of locked Panel F eligibility addendum v1.0.**
