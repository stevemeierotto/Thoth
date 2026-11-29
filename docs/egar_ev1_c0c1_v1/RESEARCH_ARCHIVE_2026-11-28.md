# EGAR EV-1 C0/C1 — research archive (2026-11-28)

**Status:** Archive prepared for durable storage. Exploratory experiment remains **closed** (no formal EGAR A/B admission).  
**Production:** No production EGAR / retrieval / scoring changes authorized by this archive.  
**Experiment re-run:** **Not** performed during archive prep.

This document records what was preserved, where sealed materials live, verification performed, and a **provenance gap** for the ephemeral formal run tree.

---

## 1. Research conclusion (unchanged)

From the exploratory final report (2026-11-21):

- **Delivery:** C1 trajectory injection succeeded **8/8**; C0 `NO_INJECT` **8/8**; matrix **16/16** terminal.
- **Diagnostic lift:** **Not demonstrated.** ChatGPT and Claude Combined aggregates flat C1−C0 (0); Cursor informal +2 Combined points (non-confirmatory).
- **Decision:** Documentation closeout only; no production change from EV-1.

Aggregates: ChatGPT 32/64 (C0 16 / C1 16); Claude 22/64 (C0 11 / C1 11); Cursor informal 28/64 (C0 13 / C1 15).

---

## 2. Archive layout (ordinary experimental)

| Path | Contents |
|------|----------|
| `RESEARCH_ARCHIVE_2026-11-28.md` | This file |
| `SHA256SUMS.txt` | Digests for archived ordinary blobs + pointers |
| `reports/` | Copies of exploratory final report + independent scores |
| `responses/EV1_BLIND_RESPONSES.md` | Blind goals, visible evidence, verbatim model responses (R01–R16) |
| `responses/lx10_subset_packet/` | Optional LX-10 subset packet (visible + responses only) |
| `reviewer_export/README.md` | Pointer: sealed/mixed zip lives **outside git** (durable sealed trees) |
| `external_pointers/EXTERNAL_DURABLE_LOCATIONS.txt` | Off-repo paths (frozen DB, missing `/tmp` tree) |

**In-repo companions (not duplicated here as large trees):**

| Component | Path |
|-----------|------|
| Harness | `tests/egar_ev1_pilot.cpp` |
| Fixtures | `tests/fixtures/egar_ev1/` (manifests, acquisition_lib, fixed plan, oracles) |
| CMake (WIP) | `thoth-egar-ev1-pilot` target in `tests/CMakeLists.txt` |
| Canonical report paths | `docs/EGAR_EV1_C0C1_*.md` (byte-identical to `reports/` copies at archive time) |

---

## 3. Sealed materials (OUTSIDE the repository)

**Do not mix with `tests/fixtures/egar_ev1/`. Do not commit sealed keys or hidden-answer reviewer packs.**

| Material | Storage |
|----------|---------|
| R3 sealed keys + EV-1 sealed reviewer materials | `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/ev1_c0c1_2026-11-28/` (primary) |
| Home mirror | `/home/steve/egar_research_sealed/ev1_c0c1_2026-11-28/` |
| Pointer index (no payload) | [`docs/egar_sealed/README.md`](../egar_sealed/README.md) |
| Formal EV-1 `BLINDING_MAP.json` | **Missing** with `/tmp` tree (see §4) |

---

## 4. Formal run tree provenance gap

Original formal workspace `/tmp/ev1_c0c1_formal_20261121/` is **not present** on this host as of 2026-11-28 archive preparation (cleared with `/tmp`; not found under home or `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24`).

**Lost with that tree (not reconstructed):** `FORMAL_RUN_RECORD.json`, `EXECUTION_SUMMARY.json`, `delivery_audits.json`, per-run workspaces/traces, redacted reviewer packets under that root, `operator_only_DO_NOT_SHARE/BLINDING_MAP.json`, `LX10_C1_R1_MIDRUN_AUDIT.json`, itemized ChatGPT/Claude sheets (already noted missing at 2026-11-21 closeout).

**Reproducibility limitation:** full byte-level re-audit of the 16 formal run workspaces is not possible without the missing tree.

**Preserved substitutes:** narrative §3 of the final report; blind response export; independent score aggregates; harness + frozen fixtures; verified frozen acquisition DB SHA `50f5d897…` still matching on disk.

Historical report text that cites `/tmp/ev1_c0c1_formal_20261121/` is **lock-time / run-time path documentation**, not a claim that the ephemeral directory still exists.

---

## 5. Documentation accuracy notes

- Original reports are preserved without retroactive score edits.
- Delivery nomenclature (`harness_delivery_status=UNAVAILABLE` vs `c1_experience_delivered`) remains as documented in the final report.
- Cursor informal itemization includes condition labels (post-hoc); it is not a sealed blinding map and is not consensus adjudication.
- Frozen acquisition library `source_frozen_sha256` in `tests/fixtures/egar_ev1/acquisition_lib/index.json` matches the on-disk frozen `memory.db`.

---

## 6. Verification performed (no experiment re-run)

1. SHA-256 of R3 sealed/visible workbooks vs `EGAR_R3_SHA256SUMS_v1.2.1.txt`
2. Frozen acquisition DB SHA vs documented `50f5d897…`
3. Archive / sealed vault digests in `SHA256SUMS.txt` files
4. `thoth-egar-ev1-pilot --self-test` (regressions only)

---

## 7. Out of scope

- Re-running the 16-cell formal matrix  
- Inventing missing formal JSON or ChatGPT/Claude itemized sheets  
- Committing / pushing (separate approval)  
- Production code changes  
