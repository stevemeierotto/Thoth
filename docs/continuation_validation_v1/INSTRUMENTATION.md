# Instrumentation delta vs frozen engine `dd5d6b5`

**Does not modify PROTOCOL.md.** Experimental-only; production default remains OFF.

## Frozen subject vs instrumented binary

| Item | Frozen CV subject | Instrumented runtime |
|------|-------------------|----------------------|
| Engine git | `dd5d6b53214455ea1d3942f5d6d42dc9f037088e` | `8f9fe5ad626471a64d92f65e13d9e9ed7b83b4e1` |
| Delta | — | Opt-in experimental prompt capture only |
| Inference / sampler / retrieval | Unchanged | Unchanged |
| Memory / `generation_calls.jsonl` schema | Unchanged | Unchanged |
| PROTOCOL.md | Frozen SHA `9eed5b2a…` | Unchanged |

## Mechanism

- Env: `THOTH_EXPERIMENTAL_PROMPT_CAPTURE=1` (also `true` / `on`). Unset/other ⇒ no file I/O.
- Hook: `LLMInterface::generateCall` immediately before `queryDetailed` / `queryDetailedChat`, recording the same `prompt` string that becomes the completions body or chat user content. Does not mutate the prompt, response, or branching.
- Allowlisted `call_type`: `plan`, `plan_retry`, `revision`, `revision_retry`, `synthesis`, `experience_eval` (Stage 2 autonomous eval).
- Output: `$THOTH_LOGS_PATH/experimental_prompts.jsonl` (append-only JSONL). Fields include `generation_id`, correlation ids (`task_id` / `plan_id` / `session_id`), `call_type`, `attempt`, `reflection`, `inference_mode`, `prompt_chars`, `prompt_sha256`, `prompt`.
- CV `prepare_cell.sh` sets the env for disposable cells only.

## Operator note

Scored CV cells must use a binary built from engine `8f9fe5a` and cell env from `prepare_cell.sh`. Record both baseline `dd5d6b5` (protocol subject) and instrumented `8f9fe5a` in the run log.
