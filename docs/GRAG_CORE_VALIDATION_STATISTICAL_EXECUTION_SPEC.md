# GRAG-CORE-VALIDATION-v1 — Statistical execution specification

**Status:** LOCKED
**Lock date:** 2026-12-16
**Role:** Statistical parameter lock companion to the locked protocol and Panel F eligibility addendum. Does **not** revise arms, scoring, eligibility denominators, δ_fail / ε_null / tie ε, or §7 ordered classification.

**Owner lock acceptance (2026-12-16):** 20,000 official bootstrap replicates; seed 20261216; 95% percentile CI with linear quantile interpolation; shared paired draws for common sampling frames; separate nine-pair M-INTERF sampling frame; existing locked multiple-comparison and classification rules preserved.

**Depends on (locked, unchanged — do not modify):**
| Artifact | Identity |
|----------|----------|
| Protocol `docs/GRAG_CORE_VALIDATION_PROTOCOL.md` | SHA256 `9614cd095f398935a4203bcfa0577b1c43d4fd0af1bd5e1dc46478de0d6a7552` |
| Eligibility addendum | SHA256 `e305897743e8ea5498f2b2fccb291080fe0c074cbefce5a84b8063b399c989e8` |
| Panel F evidence-label freeze | `panel_f_evidence_key_v2_337c7b3d37e6a2f4` |
| Corpus freeze | `panel_f_corpus_claude_qc_0f8f492117cbf444` |

---

## 0. Compatibility verdict

| Decision | Protocol / addendum basis |
|----------|---------------------------|
| 20,000 bootstrap replicates | Fills open parameter; estimand and sampling frame unchanged |
| Percentile bootstrap 95% CI | Protocol §6.1 / §7 pre-registered 95% paired interval |
| Seed `20261216` | Reproducibility |
| Identical paired draws across shared frames | Protocol §6.1; addendum §1.2–§1.3 |
| Separate nine-pair M-INTERF frame | Addendum §1.2.1; GCE excluded |
| Preserve multiple-comparison rules | Protocol §6.5 primary family `{P1, P2}` on R-FULL |

No locked quantity in the protocol or eligibility addendum is altered by this specification.

---

## 1. Locked statistical decisions

| Parameter | Locked value |
|-----------|-------------|
| Official bootstrap replicates \(B\) | **20,000** |
| Confidence interval | **Percentile** bootstrap CI |
| Nominal level | **95%** (\(\alpha = 0.05\)) |
| Lower / upper quantiles | **0.025** / **0.975** |
| Official seed | **20261216** (`uint64`) |
| Shared draws | **Identical** unit-resampling draws for all contrasts sharing a sampling frame |
| M-INTERF frame | **Nine pairs**; separate seed stream (below) |
| Multiple comparisons | **Unchanged** from protocol §6.5 |
| §7 classification | **Unchanged** ordered mutually exclusive rules |

### 1.1 Quantile convention (normative)

For bootstrap replicates \(\{\bar\Delta^{*(b)}\}_{b=1}^{B}\), sort ascending as \(x_{(1)} \le \cdots \le x_{(B)}\).

**Linear interpolation percentile** at probability \(p \in [0,1]\):

\[
i = p\,(B-1),\quad
L = \lfloor i \rfloor,\quad
U = \lceil i \rceil,\quad
\hat q_p = (1-w)\,x_{(L+1)} + w\,x_{(U+1)},\quad w = i-L
\]

(Display uses 1-based order statistics; implementation uses 0-based indices \(x[L]\), \(x[U]\).)

\[
\mathrm{CI}_{95\%} = [\hat q_{0.025},\,\hat q_{0.975}].
\]

No BCa, basic/bootstrap-\(t\), or studentization under this lock.

### 1.2 Random generator (normative)

**SplitMix64** with official seed as the initial 64-bit state.

Per step (all arithmetic modulo \(2^{64}\)):

\[
\begin{align*}
state &\leftarrow state + \mathtt{0x9E3779B97F4A7C15} \\
z &\leftarrow state \\
z &\leftarrow (z \oplus (z \gg 30)) \times \mathtt{0xBF58476D1CE4E5B9} \\
z &\leftarrow (z \oplus (z \gg 27)) \times \mathtt{0x94D049BB133111EB} \\
z &\leftarrow z \oplus (z \gg 31)
\end{align*}
\]

Unit index within a stratum (or within the M-INTERF nine-pair list) of size \(n > 0\):

\[
\mathrm{index} = z \bmod n.
\]

### 1.3 Sampling order (normative)

1. Partition primary units by `stratum_category` (AMB / UNA / REQ / CMP / DIST as applicable).
2. Iterate strata in **ascending `std::map` key order** on category code strings.
3. Within each stratum of \(n\) units, draw \(n\) units with replacement (one draw per slot).
4. Expand each drawn pair unit to **two** case ids; each singleton to **one**.
5. \(\bar\Delta^{*}\) = unweighted mean of case-level Δ on the expanded replicate (addendum §1.3).

BLIND-018 / unscored controls are absent from the primary frame.

### 1.4 Shared paired resampling (normative)

**Primary frame** (addendum §1.2): 79 units.

Draw plan \(\mathcal{P}_{\mathrm{primary}}(seed=20261216, B=20000)\) is computed **once** per analysis run and reused for P1 and P2 on **R-FULL** and on **R-POOL** (same unit frame). Replicate \(b\) expands to the **same multiset of case ids** for every contrast sharing that frame.

**M-INTERF safeguard frame** (addendum §1.2.1): nine eligible pairs only; GCE excluded.

\[
seed_{\mathrm{M\text{-}INTERF}} = 20261216 \oplus \mathtt{0x4D493535}
\]

Separate draw plan \(\mathcal{P}_{\mathrm{M\text{-}INTERF}}\). Shared across P1/P2 (and regimes) for the interference-safeguard mean on that frame only.

### 1.5 Multiple comparisons and §7 (preserved)

- Primary family = `{P1, P2}` on **R-FULL** (protocol §6.5).
- No Bonferroni / Holm / FDR adjustment.
- Category and matched-set analyses remain safeguards / descriptive.
- R-POOL: secondary; may strengthen CAUTION; cannot alone grant SUPPORT.
- Panel H: never grants SUPPORT / NULL-as-equivalence for production.
- §7.3 ordered classifier (including both CAUTION branches) unchanged.

### 1.6 Point estimate

Unweighted mean of case-level \(\Delta_i\) over primary-eligible cases (n = 99). Clustering affects replicate dependence only.

### 1.7 Official vs synthetic configuration (normative)

| Mode | Seed | \(B\) | May classify SUPPORT/NULL/… for acceptance? |
|------|------|------:|-----------------------------------------------|
| **Official Panel F execution** | 20261216 | **20000** | Yes, only if `requireOfficialStatisticalConfig` passes |
| Synthetic self-test / fixture smoke | 20261216 | **200** (`kSyntheticSelfTestReplicates`) | **No** |

Official acceptance paths **MUST** call `requireOfficialStatisticalConfig(seed, B)` and **refuse** if \(B \neq 20000\) or seed ≠ 20261216. The synthetic \(B=200\) constant is named and distinct so it cannot silently substitute for official execution.

---

## 2. What this spec does not lock

- Embedding model, dimension, or real corpus embedding freeze identity
- Score-from-cache CLI surface
- Persistence format for shared bootstrap draw plans (required for execution; see §5)
- Panel H historical corpus/case artifact pins beyond protocol §4.1
- Any production GRAG weight or scorer change

---

## 3. Lock record

| Field | Value |
|-------|-------|
| Status | **LOCKED** |
| Lock date | 2026-12-16 |
| Approver | Owner |
| Protocol / eligibility | Unmodified; pins in header remain authoritative |

Post-lock edits to this document require a new owner lock. Do not fold these parameters into the protocol or eligibility addendum.

---

## 4. Implementation binding (research harness)

`grag_core_validation_runner.h` (research-only; not in `libbasic_agent`):

- `kOfficialBootstrapReplicates = 20000`
- `kOfficialBootstrapSeed = 20261216`
- `kOfficialCiLowerQuantile = 0.025` / `kOfficialCiUpperQuantile = 0.975`
- `kMInterfBootstrapSeedSalt = 0x4D493535`
- `kSyntheticSelfTestReplicates = 200`
- `isOfficialStatisticalConfig` / `requireOfficialStatisticalConfig`
- `planStratifiedCaseWeightedDraws` / `planMInterfPairDraws` / `classifyContrastsSharedDraws`
- `percentileLinearSorted`

---

## 5. Remaining execution work (not part of this lock)

1. Score-from-cache CLI and real embedding orchestration (when authorized).
2. **Persist the shared bootstrap draw plan** (\(\mathcal{P}_{\mathrm{primary}}\) and \(\mathcal{P}_{\mathrm{M\text{-}INTERF}}\)) with official run artifacts for audit.
3. Panel H continuity runner + mandated limitations reporting.
4. Full sealed corpus `ChunkRef` load and per-case/category/aggregate artifact emission under official config only.

---

**End of locked statistical execution specification.**
