# GRAG C-direction offline pilot — research closeout

**Date:** 2026-11-28  
**Status:** CLOSED for this cycle — archival documentation  
**Protocol:** [`docs/C_DIRECTION_OFFLINE_PILOT_PROTOCOL.md`](../C_DIRECTION_OFFLINE_PILOT_PROTOCOL.md) v1.0 (locked 2026-11-28; **historical lock text preserved unchanged**)  
**Fixtures:** [`tests/fixtures/grag_c_direction/`](../../tests/fixtures/grag_c_direction/) (bytes frozen; digests in `manifest.json` and [`SHA256SUMS.txt`](SHA256SUMS.txt))

This closeout clarifies post-lock **historical status**. It does not revise the locked protocol, does not edit fixture problem JSON, and does not authorize production C population.

---

## 1. What was locked vs what was executed

| Artifact | Role |
|----------|------|
| Protocol v1.0 | Methodology lock **before** scoring (anti-cherry-picking). Sections that still say “harness / embeds / scoring: not started” are **historical lock-time status**, not a claim that the pilot was never run. |
| Fixture pack | Eight frozen problems; SHA-256 in `manifest.json`. |
| Offline harness | Implemented after lock under separate approval (`c_direction_pilot*`, `run_c_direction_ablation`). |
| Unit regressions | `thoth-c-direction-pilot-tests` — harness correctness only; does **not** re-embed or re-score the pilot. |
| Live pilot run | 2026-11-28; External Nomic embed (`nomic-embed-text:v1.5`, dim 768). |
| Exploratory ops | Post-pilot G−C / G / G+C comparison using the **same frozen embed cache** (no new inference). |

---

## 2. Locked pilot primary result (H1 — subtraction / populated C)

**Contrast:** stage-wise missing-evidence-only nDCG@5 for acquired-knowledge **C** vs **zero-C** (equivalently \(D=G-C\) vs \(D=G\) under the locked Phase-1 fixed \(\alpha=0.5\) procedure).

| Quantity | Value |
|----------|-------|
| Mean paired \(\bar\delta\) | **−0.0923** |
| Signs (+ / − / 0) | **1 / 4 / 3** |
| Original JSONL CI | Collapsed (degenerate bootstrap; same point for lo/hi) |
| Corrected 95% CI (mt19937, 2000 reps, seed 42) | **[−0.2264, +0.0218]** |
| Protocol label | **Discouraging** (\(\bar\delta\le 0\); CI not entirely above 0; fails \(\Delta_{\min}=0.05\) encouraging gate) |

Sources: [`results/c_direction_pilot_v1.jsonl`](results/c_direction_pilot_v1.jsonl), [`results/c_direction_pilot_v1_run_meta.txt`](results/c_direction_pilot_v1_run_meta.txt), [`results/c_direction_pilot_v1_corrected_stats.json`](results/c_direction_pilot_v1_corrected_stats.json).

**Bootstrap correction.** The first execute summary reported a collapsed percentile CI. Aggregates were recomputed from preserved per-problem H1 stage deltas with `std::mt19937` + `uniform_int_distribution` (2000 replicates). The corrected CI still supports **discouraging**, not encouraging. Original JSONL rows were not rewritten.

Supporting diagnostics from the locked run (also discouraging / non-supportive of populated C this cycle): Phase-2 adaptive-\(\alpha\) mean delta **−0.282** (saturation rate 1.0; sign agrees with Phase 1); mean suppression diagnostic delta **−0.249**.

---

## 3. Exploratory addition result (G+C — not part of the locked H1 gate)

Post-pilot exploration compared **G−C**, **G**, and **G+C** on the frozen cache ([`results/c_direction_explore_gminus_g_gplus.jsonl`](results/c_direction_explore_gminus_g_gplus.jsonl); runner source [`explore/c_direction_ops_explore.cpp`](explore/c_direction_ops_explore.cpp)).

On **missing-evidence** nDCG@5 vs **G**:

| Contrast | Mean \(\Delta\) | 95% CI | Label vs \(\Delta_{\min}\) |
|----------|-----------------|--------|----------------------------|
| **G−C − G** (subtraction) | −0.0923 | [−0.2264, +0.0218] | **Discouraging** |
| **G+C − G** (addition) | +0.0055 | [−0.0260, +0.0315] | **Inconclusive** |

On **acquired-evidence** nDCG@5, G+C − G was also **inconclusive** (mean ≈ +0.030; CI includes 0 / below \(\Delta_{\min}\)). Qualitatively, addition tends to reinforce already-acquired material rather than recover missing evidence—consistent with not promoting populated C.

---

## 4. Decision this cycle

**Do not implement populated production C** (no change to live C builders, retrieval weights, or GRAG mathematics for this reason) in this cycle.

Rationale: the pre-registered H1 subtraction contrast is **discouraging**; exploratory addition is **inconclusive** and does not rescue the case for C. Further C work would require a new protocol revision and owner decision—not implied by this archive.

---

## 5. Archive layout

| Path | Contents |
|------|----------|
| `RESEARCH_CLOSEOUT_2026-11-28.md` | This document |
| `SHA256SUMS.txt` | Digests for protocol, fixtures, and archived blobs |
| `results/` | Raw pilot JSONL, run meta, corrected stats, explore JSONL |
| `cache/c_direction_embed_cache_v1_nomic.json` | Exact Nomic embed cache used by the pilot / explore |
| `explore/c_direction_ops_explore.cpp` | Exploratory runner **source** (compiled binary excluded) |

Harness / tests / fixtures / protocol remain at their repository paths (see §6). Copies under `logs/` may still exist locally; **`logs/` is gitignored** — this tree is the tracked archival location.

**Excluded from archive:** `*.bin` / ELF objects (e.g. `c_direction_ops_explore.bin`), EV-1 materials, unrelated WIP.

---

## 6. Reproducibility notes (without repeating the experiment)

- **Fixture check / harness unit tests:** build `thoth-c-direction-pilot-tests` / `run_c_direction_ablation` (integrity mode). Does not require live embed.  
- **Full re-score:** would need the archived cache or a live External Nomic backend matching the run meta; **not** performed in this closeout.  
- **Integrity:** verify files against [`SHA256SUMS.txt`](SHA256SUMS.txt) and fixture `manifest.json`.

---

## 7. Companion code (to commit with this archive)

| Component | Path |
|-----------|------|
| Pilot helpers | `external/basic_agent/include/c_direction_pilot.h`, `…/c_direction_pilot_execute.h`, `src/c_direction_pilot.cpp`, `src/c_direction_pilot_execute.cpp` |
| CLI | `external/basic_agent/src/run_c_direction_ablation.cpp` |
| Engine CMake | `src/c_direction_pilot*.cpp` in `BASIC_AGENT_SOURCES` + `run_c_direction_ablation` target |
| Unit tests | `tests/c_direction_pilot_tests.cpp` + parent CMake `thoth-c-direction-pilot-tests` |

---

## 8. Closeout record

- **Closed:** 2026-11-28  
- **Pilot label:** discouraging (H1 subtraction)  
- **Explore addition:** inconclusive  
- **Production C this cycle:** **no**  
- **Next:** none authorized by this document  
