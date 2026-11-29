# Continuation Validation Pilot v2 — operator package

**Status:** Experimental harness **FROZEN** 2026-11-29. Full scored matrix not executed under this freeze.

Successor to CV v1. **Same experimental design** (arms, cases, scoring, frozen sampler intent) with one documented harness correction:

> Bind the experimental corpus to each cell’s goal `session_id` via the existing session-authorized ingest path (`POST /v1/rag/documents` + `session_id`), so chunks classify as `session_attachment` under Agent Context Boundary scope. Every cell must pass `preflight_corpus_auth.sh` before goal submission. Gold retrieval is **not** a scored-run precondition.

CV v1 artifacts and protocol remain unchanged under `docs/continuation_validation_v1/` and sealed research storage.

| Path | Contents |
|------|----------|
| `PROTOCOL.md` | v2 protocol (inherits v1; documents authorization delta) |
| `AUTH_CORRECTION.md` | Forensic rationale + delta vs v1 prep |
| `ARTIFACTS.md` | Isolation + harvest completeness |
| `cases/` | Same six goal cards as v1 (byte-identical) |
| `corpus/` | Same shared seed as v1 (fingerprint match) |
| `scoring/` | Same blind/process sheets as v1 |
| `freeze/FREEZE_RECORD.md` | Freeze manifest |
| `scripts/prepare_cell.sh` | Disposable cell (no unbound corpus index) |
| `scripts/bind_corpus.sh` | Session-authorized ingest of corpus into cell session |
| `scripts/preflight_corpus_auth.sh` | **Mandatory** per-cell authorization gate (no gold requirement) |
| `scripts/verify_admission.sh` | Package-level admission / gold / isolation (freeze confidence) |
| `scripts/run_cell.sh` | prepare → serve → bind → preflight → goal → harvest |
| `scripts/harvest_cell.sh` | WAL-aware DB + prompts + run/bind/preflight records |

**Do not** modify Engine retrieval defaults. **Do not** enable Slice C on production DEV. **Do not** execute the full scored matrix until separate owner approval after this freeze.
