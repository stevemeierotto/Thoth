# Per-cell isolation and durable artifacts (freeze companion)

**Does not modify PROTOCOL.md.**

## Isolation

| Rule | Mechanism |
|------|-----------|
| Disposable cell | `scripts/prepare_cell.sh` → `$CV_ROOT/cells/<case>/<arm>/{workspace,logs}` |
| Never production | `THOTH_WORKSPACE_PATH` points at cell workspace only; never `agent_workspace/` |
| Fresh DB/index | prepare removes `memory.db`, `rag_index.bin`, `chat_sessions.json` |
| Corpus seed | copies in-repo `corpus/` only (not sealed keys) |
| Arm env | A unsets Slice C; B sets `THOTH_ASSESSMENT_GUIDED_CONTINUATION=1`; both `THOTH_MAX_REFLECTIONS=2`, `THOTH_INFERENCE_SEED=17001` |
| Fixed-plan | Forbidden for this pilot |

## Sealed keys

| Location | Role |
|----------|------|
| `/home/steve/egar_research_sealed/continuation_validation_v1_2026-11-29/` | Home sealed mirror |
| `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/continuation_validation_v1_2026-11-29/` | Persistent archive backup |

`SEALED_KEYS.md` is **not** copied into cell workspaces. Corpus facts are intentionally agent-visible; adjudication prose is not.

## Harvest

Use `scripts/harvest_cell.sh` after each cell. With `THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1` (set by `prepare_cell.sh`), harvest also copies `experimental_prompts.jsonl`. See `INSTRUMENTATION.md` for the delta vs frozen engine `dd5d6b5`.
