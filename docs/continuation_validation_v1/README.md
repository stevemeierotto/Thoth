# Continuation Validation Pilot v1 — operator package

In-repo materials for a controlled Anubis live validation of within-plan LLM continuity vs Slice C cross-plan continuation.

| Path | Contents |
|------|----------|
| `PROTOCOL.md` | Frozen design (arms, cases, scoring, freeze rules) |
| `cases/` | Six goal cards (no sealed answers) |
| `corpus/` | Shared RAG seed for disposable cells |
| `scoring/` | Blind score sheet + process sheet |
| `freeze/FREEZE_RECORD.md` | Pre-execution freeze checklist |
| `scripts/prepare_cell.sh` | Build disposable cell (no run) |
| `scripts/corpus_fingerprint.sh` | Corpus digest for freeze |

**Sealed keys:** `/home/steve/egar_research_sealed/continuation_validation_v1_2026-11-29/` (not in git; not under any `THOTH_WORKSPACE_PATH`).

**Do not** enable Slice C on production DEV. **Do not** execute scored cells until freeze is complete and owner approves execution.

Prompt capture for CV cells: `THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1` (see `INSTRUMENTATION.md`). Default OFF outside prepared cells.
