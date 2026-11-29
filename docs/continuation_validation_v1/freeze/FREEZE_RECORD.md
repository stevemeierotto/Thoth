# Freeze record — Continuation Validation v1

**Status:** FROZEN 2026-11-29 (this session). Do not modify `PROTOCOL.md` after this freeze.  
**Scored cells:** Not executed under this freeze approval.

| Control | Recorded value | Verified |
|---------|----------------|----------|
| Protocol version | Continuation Validation Pilot Protocol v1.0 (`docs/continuation_validation_v1/PROTOCOL.md`) | Y |
| Protocol.md SHA-256 | `9eed5b2ad0421e94656e89fed50bb8e8272f58a08ab35400a4211293cd62f89e` | Y |
| cases/ tree meta-SHA | `bc9cdd6ef6e69a70650d1b1ce5b5810f04012aa9a43927144dc22ab2f65d7524` | Y |
| SCORE_SHEET.md SHA-256 | `85c6072890043f5c7584a5caf258eebb763d4fbff4dda062b0feea21ab1725fc` | Y |
| Corpus fingerprint | `5fbd2147a3d7152b70fc14b88506f8daa601f2e25a63b3c0b5cf695af7042f28` | Y |
| Parent SHA | `dc10d5266d839bc84f319e80e1c88616c3f19675` | Y |
| Engine SHA (submodule) | `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` | Y |
| Experimental runtime | Host-native `build/debug/external/basic_agent/thoth-engine` + `libbasic_agent.so` (mtime 2026-11-29 11:09 local); symbols include `commitContinuationHandoff`, `THOTH_ASSESSMENT_GUIDED_CONTINUATION` | Y |
| Engine Docker image id | **Not recorded** — operator lacks `docker` group on this host; experiment uses host-native binary above, not Compose `thoth-engine:local` | N/A |
| Chat endpoint | `http://127.0.0.1:8082` → container `llama-server -m /models/chat.gguf -c 8192` | Y |
| Chat model path (live) | `/models/chat.gguf` (alias from `/props`; ftype Q4_K Medium) | Y |
| Chat model SHA-256 | `65b8fcd92af6b4fefa935c625d1ac27ea29dcb6ee14589c55a8f115ceaaa1423` (host mirror `/home/steve/thoth-model-transfer/chat.gguf`; matches MTCP Anubis chat identity) | Y |
| Embed endpoint | `http://127.0.0.1:8081` health ok; `llama-server -m /models/nomic-embed-text.gguf --embeddings -c 512` | Y |
| Embed model path (live) | `/models/nomic-embed-text.gguf` | Y |
| Embed model SHA-256 | Host mirror `/home/steve/thoth-model-transfer/nomic-embed-text.gguf` = `d4e388894e09cf3816e8b0896d81d265b55e7a9fff9ab03fe8bf4ef5e11295ac`. **Volume bytes not re-hashed** (docker.sock requires `docker` group). Differs from historical MTCP embed SHA `f7af6f66802f4df86eda10fe9bbcfc75c39562bed48ef6ace719a251cf1c2fdb`. | Partial |
| Chat n_ctx | 8192 (`/props` default_generation_settings.n_ctx; `/slots` all slots n_ctx=8192) | Y |
| THOTH_INFERENCE_SEED (experiment) | **17001** via cell `env.sh` → `GenerationBudget` / `applyConfiguredSeed` | Y (config path) |
| Request temperature | **0.7** (`Config` default; observed live slot params.temperature≈0.7) | Y |
| Request top_p | **1.0** (`Config` default; observed live slot params.top_p=1.0) | Y |
| Idle `/props` server defaults (not effective request) | temperature≈0.8, top_p≈0.95, seed=4294967295 | Y |
| Unsent `/props` fields (identity) | top_k=40, min_p=0.05, repeat_penalty=1.0, presence_penalty=0, frequency_penalty=0, mirostat=0 | Y |
| Retrieval config (cell seed) | `docker/experiment/retrieval_config.json` SHA-256 `b4eab95e104f84de05ee7c1ac26e1117447104c983ce924942e987db073df396` (G1e weights; copied by prepare_cell) | Y |
| Production retrieval_config.json | SHA-256 `06b0323e54273f6af6b735c97ccbb27be8d86022e3d2dc39e9b6d0a375461bc1` — **not used** by cells | Y (isolated) |
| Arm A env | Slice C unset; `THOTH_MAX_REFLECTIONS=2` | Y |
| Arm B env | `THOTH_ASSESSMENT_GUIDED_CONTINUATION=1`; `THOTH_MAX_REFLECTIONS=2` | Y |
| allow_shell_exec | false (Config default; pilot does not enable) | Y |
| Fixed-plan used? | **No** | Y |
| Production workspace touched? | **No** | Y |
| Sealed keys home | `/home/steve/egar_research_sealed/continuation_validation_v1_2026-11-29/` (`SEALED_KEYS.md` SHA-256 `bce3e62afa92dd15e17f949665bf9b0d856f2a7235fdb323cbba1611d2c87f1e`) | Y |
| Sealed keys archive backup | `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/continuation_validation_v1_2026-11-29/` (checksums match home) | Y |
| Sealed keys inaccessible to agent | `SEALED_KEYS.md` / adjudication prose absent from prepared cell workspace; prepare scripts do not reference sealed path | Y |
| Artifact harvest | `scripts/harvest_cell.sh` + `ARTIFACTS.md` | Y |
| Full planner/synthesis prompt text durable? | Baseline freeze: **No** in `generation_calls` / live step payloads. **Amendment below** adds opt-in logs capture. | See amendment |

## Freeze notes (baseline 2026-11-29)

1. Git subject at baseline freeze: parent `dc10d52` / engine `dd5d6b5`.
2. Experimental execution path is the **host-native** debug binary — not an unverified Docker engine image.
3. Before scored cells, operator with docker access should run `./docker/record-gguf-sha256.sh` and attach volume embed SHA if it must supersede the host-mirror embed candidate.
4. PROTOCOL.md must not be edited after freeze (SHA above).

## Amendment — experimental prompt capture (2026-11-29)

**Instrumentation-only.** Does not change PROTOCOL.md, sampler, retrieval, models, or arm definitions.

| Control | Recorded value | Verified |
|---------|----------------|----------|
| Instrumented engine SHA | `8f9fe5ad626471a64d92f65e13d9e9ed7b83b4e1` (parent of Slice C `dd5d6b5` + prompt capture only) | Y |
| Baseline engine (protocol subject) | `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` | Y |
| Diff vs baseline | Opt-in `THOTH_EXPERIMENTAL_PROMPT_CAPTURE` → `$THOTH_LOGS_PATH/experimental_prompts.jsonl` at `generateCall`; no request/response/decision changes | Y |
| Runtime for scored cells | Rebuild host-native `thoth-engine` / `libbasic_agent.so` from `8f9fe5a`; cell `env.sh` sets capture=1 | Y |
| Prompt artifact | `experimental_prompts.jsonl` harvested by `harvest_cell.sh` | Y |

See `docs/continuation_validation_v1/INSTRUMENTATION.md`.

Operator sign-off: Cursor agent freeze session 2026-11-29 (+ capture amendment)  
Date: 2026-11-29
