# Continuation Validation Pilot — Protocol v2.0

**Status:** Harness **FROZEN** 2026-11-29. Full scored matrix execution **not** authorized until separate owner approval.  
**Date:** 2026-11-29  
**Parent design:** Continuation Validation Pilot Protocol **v1.0** (`docs/continuation_validation_v1/PROTOCOL.md`).  
**Delta vs v1:** Corpus authorization only (see `AUTH_CORRECTION.md`). All other experimental design is retained.

**Does not modify:** production Engine source, production `agent_workspace/`, DEV Compose `thoth`, retrieval-scope defaults, planner, GRAG weights, Stage 2 / Slice C logic, or CV v1 artifacts.

---

## 1. Purpose

Identical to Protocol v1.0 §1 (within-plan continuity vs Slice C cross-plan continuation; null/no-lift valid; no production Slice C enablement from this pilot alone).

---

## 2–6. Arms, cases, continuity taxonomy, adaptation, scoring

**Unchanged** from Protocol v1.0 §§2–6. Reuse the same case cards (`cases/`), corpus (`corpus/`), and scoring sheets (`scoring/`). Digests match v1 freeze (see `freeze/FREEZE_RECORD.md`).

---

## 7. Execution environment (isolation) — v2 correction

1. Disposable root: `$CV_ROOT` (suggestion `/tmp/thoth-cv-v2-<date>`), never repo `agent_workspace/`.
2. Per cell: `$CV_ROOT/cells/<case>/<arm>/{workspace,logs}`.
3. **Corpus authorization (v2):**  
   - `scripts/prepare_cell.sh` creates the cell and records `CV_SESSION_ID=cv-<case>-<arm>`.  
   - It does **not** authorize corpus via unbound `--index-directory`.  
   - `scripts/bind_corpus.sh` (after `thoth-engine --serve`) ingests each `corpus/*` file through `POST /v1/rag/documents` with that `session_id`.  
   - **`scripts/preflight_corpus_auth.sh` is mandatory before every goal submission.** It verifies indexed seed coverage and `rag_attachment_registry.json` owners match the cell session.  
   - Preflight does **not** require gold-bearing retrieval. Retrieval quality is an experimental outcome.
4. Inference: Anubis `THOTH_INFERENCE_BASE_URL=http://127.0.0.1:8082`, embed `http://127.0.0.1:8081`, `THOTH_INFERENCE_BACKEND=llama_cpp`, seed `17001`, arms A/B as in v1.
5. Submit goals with **live planner** (`POST /v1/goals`) using the **same** `session_id`, **not** `--fixed-plan` / `--fixed-evidence-goal`.

---

## 8–12. Freeze, sealed materials, cell procedure, decision rule, limitations

Follow Protocol v1.0 §§8–12 with these substitutions:

- Cell procedure: prepare → serve → **bind** → **preflight_corpus_auth** → goal → harvest.  
- Package harness verification (`scripts/verify_admission.sh`) may include gold-bearing retrieval and isolation probes for freeze confidence; those checks are **not** per-cell scored-execution gates.  
- Limitations: add “CV v1 empty retrieval was a harness authorization error; v2 corrects prep only.”

---

## Appendix A — Relationship to v1

| Item | v1 | v2 |
|------|----|----|
| Experimental questions / arms / cases | Locked | Same |
| Corpus file bytes | Fingerprinted | Same files copied into v2 tree |
| Scoring sheets | Locked | Byte-identical to v1 |
| Inference / sampler / retrieval_config seed | Frozen in v1 | Same intent and seed paths |
| Sealed keys | External sealed dir | Reuse same gold keys (operator) |
| Corpus → Agent Context | Unbound index (incorrect for TCB) | Session-bound ingest + per-cell auth preflight |
| Engine defaults | Unchanged | Unchanged |
| Gold retrieval as run gate | N/A (v1 never admitted corpus) | **Not required** for scored cells |
