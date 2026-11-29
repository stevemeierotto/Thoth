# CV v2 authorization correction

## Problem (CV v1 forensic)

CV v1 `prepare_cell.sh` copied corpus files into `$WS/rag/` and `run_cell.sh` ran `thoth-engine --index-directory …/rag` **without** session bind. Chunks classified as `legacy_orphan`. Live `POST /v1/goals` correctly used `default_agent_context` (`allowed_tiers=["session_attachment"]`), so every RETRIEVAL returned zero chunks.

This matched TCB design (`docs/THOTH_AGENT_CONTEXT_BOUNDARY_PROTOCOL.md`, `docs/architectural_facts.md` §4): indexed bytes are not automatically Agent Context.

## Correction (CV v2 harness only)

1. Do **not** treat unbound `--index-directory` of seed copies as authorization.
2. After the cell engine is serving, ingest each corpus file with  
   `POST /v1/rag/documents` `{ "name", "content", "session_id": <cell goal session> }`.
3. That path calls `createCorpusDocument` → `registerAttachmentOwner` → index, yielding `corpus_tier=session_attachment` for that session.
4. **`preflight_corpus_auth.sh` must pass before every goal submission** (indexed seed coverage + attachment owners == cell session).
5. Goal submission continues to use the **same** `session_id`.
6. Preflight does **not** require successful gold retrieval; retrieval quality remains an experimental outcome.

## Explicitly unchanged

- Production Engine retrieval permissions / `resolveAgentContextRetrievalScope` defaults  
- Planner, GRAG scoring, Stage 2 / Slice C logic  
- Case cards, corpus bytes, arms, scoring rubric, inference/sampler freeze intent  
- CV v1 tree and sealed run artifacts  

## Optional future (not this change)

Fixed-evidence scope for research cells would require a protocol amendment; CV v2 does **not** use it.
