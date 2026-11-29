# Freeze record — Continuation Validation v2

**Status:** FROZEN 2026-11-29 (experimental harness). Do not modify `PROTOCOL.md` after this freeze without a new protocol version.  
**Scope of this freeze:** CV v2 package under `docs/continuation_validation_v2/` only.  
**Full scored matrix:** **Not authorized** by this freeze. Separate owner approval required before execution.  
**CV v1:** Preserved unchanged (`docs/continuation_validation_v1/`, sealed `continuation_validation_v1_2026-11-29/`). Not included in the v2 commit.  
**Engine code:** **No** production engine / retrieval / planner / GRAG / assessment changes in this freeze.

| Control | Recorded value | Verified |
|---------|----------------|----------|
| Protocol version | Continuation Validation Pilot Protocol v2.0 | Y |
| Protocol.md SHA-256 | `6c1704b4c0597e9b95ef0f10dae5348beefb9385b874f2890233340b848cf162` | Y |
| AUTH_CORRECTION.md SHA-256 | `d5d433beeb76652760ca1eab33593f65fd3e75f29be0549117128a6a127d0d26` | Y |
| ARTIFACTS.md SHA-256 | `7af645daa1bdd83bc7747d5c4d196e57660f6bfabc5fc8f73dcd9f45f0b6ad4b` | Y |
| cases/ tree meta-SHA | `bc9cdd6ef6e69a70650d1b1ce5b5810f04012aa9a43927144dc22ab2f65d7524` | Y (identical to v1) |
| SCORE_SHEET.md SHA-256 | `85c6072890043f5c7584a5caf258eebb763d4fbff4dda062b0feea21ab1725fc` | Y (identical to v1) |
| PROCESS_SHEET.md SHA-256 | `c9bedf9bd73c91645703deef4bde415032bc797bb5ab8353a2e1784fe464bc14` | Y (identical to v1) |
| Corpus fingerprint | `5fbd2147a3d7152b70fc14b88506f8daa601f2e25a63b3c0b5cf695af7042f28` | Y (identical to v1) |
| scripts/ tree meta-SHA | `99c0a142cc55ce59bd213f9402add2ed1b89c98905b5b07968846e14d489386c` | Y |
| Parent SHA (repo at freeze) | `30033ad1f38321a2ea83195703334bbe5399f9ee` | Y |
| Engine SHA (submodule / runtime subject) | `8f9fe5ad626471a64d92f65e13d9e9ed7b83b4e1` (prompt-capture amendment; same as CV v1 scored runtime) | Y |
| Baseline Slice C engine | `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` | Y (unchanged subject spine) |
| Auth correction | Session-bound `POST /v1/rag/documents` + cell `session_id`; mandatory `preflight_corpus_auth.sh` | Y |
| Gold retrieval as scored-run gate | **No** — retrieval quality is experimental; package `verify_admission.sh` may still probe gold for harness confidence | Y |
| Chat endpoint | `http://127.0.0.1:8082` (Anubis llama-server chat.gguf) | Y (same as v1) |
| Chat model SHA-256 | `65b8fcd92af6b4fefa935c625d1ac27ea29dcb6ee14589c55a8f115ceaaa1423` (Docker volume; from v1 freeze) | Y (inherited) |
| Embed endpoint | `http://127.0.0.1:8081` | Y (same as v1) |
| Embed model SHA-256 | `d4e388894e09cf3816e8b0896d81d265b55e7a9fff9ab03fe8bf4ef5e11295ac` (Docker volume; from v1 freeze) | Y (inherited) |
| Chat n_ctx | 8192 | Y (inherited) |
| THOTH_INFERENCE_SEED | **17001** via cell `env.sh` | Y |
| Request temperature / top_p | **0.7** / **1.0** (Config defaults; same as v1) | Y (inherited) |
| Retrieval config (cell seed) | `docker/experiment/retrieval_config.json` SHA-256 `b4eab95e104f84de05ee7c1ac26e1117447104c983ce924942e987db073df396` | Y (identical path/bytes to v1) |
| Arm A env | Slice C unset; `THOTH_MAX_REFLECTIONS=2` | Y |
| Arm B env | `THOTH_ASSESSMENT_GUIDED_CONTINUATION=1`; `THOTH_MAX_REFLECTIONS=2` | Y |
| allow_shell_exec | false | Y |
| Fixed-plan used? | **No** | Y |
| Production workspace touched? | **No** | Y |
| Per-cell auth preflight | Required before every `/v1/goals` | Y |
| Artifact harvest | `scripts/harvest_cell.sh` + `ARTIFACTS.md` (WAL-complete DB, prompts, run/bind/preflight) | Y |
| Engine / retrieval / planner / GRAG / assessment code changed? | **No** | Y |

## Design parity vs CV v1 (except authorization)

| Surface | Result |
|---------|--------|
| `cases/` | `diff -rq` empty; meta-SHA match |
| `corpus/` | fingerprint match |
| `scoring/` | SCORE_SHEET + PROCESS_SHEET SHA match |
| Arms / seed / reflections / capture | Same `prepare_cell` env contract |
| Inference endpoints / sampler intent | Inherited from v1 freeze |

## Harness verification (pre-freeze)

| Check | Result |
|-------|--------|
| Disposable admission + gold-bearing retrieval (bound) + cross-session isolation | PASS (`verify_admission.sh`, 2026-11-29) |
| TCB scope smoke (`verify_tcb_scope_smoke`) | PASS |
| Fixed-evidence retrieval-scope regression (9 cases) | PASS |
| Per-cell `preflight_corpus_auth.sh` (authorization only; no gold requirement) | Required in `run_cell.sh`; verified against disposable bound workspace |

## Freeze notes

1. This freeze locks the **harness and protocol package**, not a scored execution.
2. Do not edit `PROTOCOL.md` after freeze without bumping protocol version.
3. Commit contains **only** `docs/continuation_validation_v2/`.
4. CV v1 dirty/untracked worktree files (if any) are intentionally **excluded** from this commit.

Operator sign-off: Cursor agent freeze session 2026-11-29  
Date: 2026-11-29
