# Per-cell isolation and durable artifacts (CV v2 freeze companion)

**Does not modify PROTOCOL.md design sections beyond the documented authorization delta.**

## Isolation

| Rule | Mechanism |
|------|-----------|
| Disposable cell | `scripts/prepare_cell.sh` → `$CV_ROOT/cells/<case>/<arm>/{workspace,logs}` |
| Never production | `THOTH_WORKSPACE_PATH` points at cell workspace only; never `agent_workspace/` |
| Fresh DB/index | prepare removes `memory.db`, `rag_index.bin`, `chat_sessions.json` |
| Corpus seed | copies in-repo `corpus/` to `corpus_seed/` only (not sealed keys; not unbound Agent Context) |
| Session bind | `bind_corpus.sh` → `POST /v1/rag/documents` + cell `session_id` |
| Auth preflight | `preflight_corpus_auth.sh` before every `/v1/goals` (indexed + owners match session) |
| Gold retrieval gate | **Not required** for scored execution |
| Arm env | A unsets Slice C; B sets `THOTH_ASSESSMENT_GUIDED_CONTINUATION=1`; both `THOTH_MAX_REFLECTIONS=2`, `THOTH_INFERENCE_SEED=17001` |
| Fixed-plan | Forbidden for this pilot |

## Sealed keys

Reuse CV v1 sealed materials (operator-held):

| Location | Role |
|----------|------|
| `/home/steve/egar_research_sealed/continuation_validation_v1_2026-11-29/` | Home sealed mirror |
| `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/continuation_validation_v1_2026-11-29/` | Persistent archive backup |

`SEALED_KEYS.md` is **not** copied into cell workspaces.

## Harvest completeness

`scripts/harvest_cell.sh` after each cell must preserve:

| Class | Artifacts |
|-------|-----------|
| Databases | `memory.db` via `wal_checkpoint(FULL)` + `VACUUM INTO` (self-contained) |
| Execution | `decision_trace.jsonl`, `run/` (identity, goals accept, terminal, timing, engine logs) |
| Prompts | `experimental_prompts.jsonl` (capture=1), `generation_calls.jsonl` |
| Authorization | `rag_attachment_registry.json`, `bind/`, `preflight/` |
| Config / session | `retrieval_config.json`, `chat_sessions.json`, `goal.txt`, `session_id.txt`, `env.sh` |
| Index | `rag_index.bin.stat` (size); full binary optional for archive |

See harvest `HARVEST_CAPABILITY.txt` and v1 `INSTRUMENTATION.md` for prompt-capture engine delta (`8f9fe5a`).
