# EGAR Stage 3.1 / 3.2 extraction research — CLOSED

**Closed:** 2026-12-26  
**Disposition:** series closed. Further extraction development is **deferred, not abandoned**.  
**Production:** unchanged. Stage 3.2 remains default-off. Historical skeletons and trajectory capture remain readable. Research records are preserved.

This closeout records the December 2026 B22 extraction series. It does not authorize new experiments, implementation, production enablement, promotion, injection, transfer testing, Gate 1, or commits.

## Scope of the series

The series asked whether retrospective Stage 3.1 skeleton extraction, Stage 3.2 methodology extraction, and later identification variants could preserve performed reasoning from the frozen B22 trajectory `traj-plan-1798142779840-1`.

Shared experimental settings, used by Gate 0 and by the later Stage 3.2 and identification work:

| Item | Value |
|------|-------|
| Trajectory | `traj-plan-1798142779840-1` sha256 `f13868d9d0c698ad1503e30bceb8bc4de665a0bd887c38da226cb4e4f9a9ccce` |
| Snapshot | sha256 `80e7f7bbb34f74d0c7bc07235c2b7edd6815e9739baf8cbd5174277abf9acfc4` |
| Chat | `:8088` Qwen3-30B-A3B-Q3_K_S, non-thinking |
| Context budget | 16,384 characters |
| Temperature | 0.7 |
| Shared production ceiling | `Config::max_tokens=512` |

Version-specific provenance:

| Series stage | Engine / artifact pins |
|--------------|------------------------|
| Gate 0 512 and Gate 0 1024 | Engine `9848756` / `thoth-engine` sha256 `55541809a854c4283cc1b689a3715524233eb08da740d5725d75e2fa65bdec31`. Library `/home/steve/thoth_builds/engine_9848756_20261224/build/external/basic_agent/libbasic_agent.so`. `experience_skeleton.h` sha256 `f1d1553588d49e4e0ef632fadb6fc72121e58dc301e0ab64aa15d72a66a74f4a`. Gate 0 prompt sha256 `cfdab7b5a87c78e28b145c3e0c9210007771581d1ed1d1543cc3a5f2ae1b8e4b`. Gate 0 512 used production `generateCall(..., -1)` resolving to 512. Gate 0 1024 kept the same engine and prompt, and raised the ceiling process-locally with `GenerationBudget::setForTests(1024)`. |
| Stage 3.2 extraction, prompt revision, prompt assembly, whole-episode identification, and step-local identification | Engine `725bcc9ada91a199de35465e558a4f4c07e129dc`. Parent `5b30470cff236167b8c895ff68fa4d31342abd33`. Isolated `generateCall(..., 1024)` where generation ran. `GenerationBudget::setForTests` was not used. |

Gate 1 transfer testing was never authorized.

## Mechanical correctness versus semantic effectiveness

These are distinct.

**Mechanical implementation correctness** is established for the shipped capture and extraction machinery:

- Stage 1 records included evidence, model-generated conclusions, declared plan dependencies, and observed intermediate-result delivery, including partial delivery.
- Stage 3.1 writes additive `capture.reasoning_skeletons`. The sanitizer checks Canonical refs, forces `verified=false`, and keeps historical skeletons readable.
- Stage 3.2 writes additive `capture.methodologies` when enabled. It remains default-off (`Config::enable_methodology_extraction=false`). Mechanical sanitizer, persistence, idempotency, and flag-off isolation were covered by `thoth-egar-stage32-methodology-tests`.
- Research harnesses reused the published sanitizer and did not modify production source.

**Semantic extraction effectiveness** is not established. A complete JSON object, a retained skeleton, or a resolved evidence ref is not identification or methodology fidelity. On this frozen episode, retrospective extraction did not preserve the performed operations, intermediate-result relationships, and reusable checks required by the frozen criteria.

## Completed experiments

| Record | What ran | Result |
|--------|----------|--------|
| `~/egar_research_sealed/iegr_b22_s31_gate0_20261225` | Production Stage 3.1 re-extraction, 512-token ceiling | STOP. Prompt truncated. `finish_reason=length`. Sanitizer retained nothing. |
| `~/egar_research_sealed/iegr_b22_s31_gate0_1024_20261225` | Same Gate 0 prompt, isolated 1,024-token ceiling | STOP. Finish `stop` at 521 tokens; one skeleton retained. 0/15 M/E/D items preserved. Leakage of asset identity and return-to-service conclusion. |
| `build/research/iegr_b22_s32_method_extract_20261225` | First Stage 3.2 methodology extraction, 1,024-token ceiling | STOP. Finish `stop`. One method retained. Minimum acceptance failed: M3 distorted; M1/M2 absent; `B22` / `blower` leakage. |
| `build/research/iegr_b22_s32_prompt_revision_20261226` | Instruction revision only | STOP before generation. Revised instructions truncated unique evidence under the unchanged 16,384-character budget. |
| `build/research/iegr_b22_s32_prompt_assembly_20261226` | Unique-once evidence assembly plus concise revised instructions | STOP. Preparation passed: 16,239/16,384, all reasoning and evidence present. Extraction `finish_reason=length`. Sanitizer retained nothing. |
| `build/research/iegr_b22_s31_identification_20261226` | Whole-episode Stage 3.1 identification, isolated 1,024 | STOP. Prompt fit at 16,361/16,384. Extraction `finish_reason=length`. Sanitizer retained nothing. |
| `build/research/iegr_b22_s31_steplocal_analyze_20261226` | Step-local identification of `analyze-findings`, isolated 1,024 | STOP. Preparation passed: 9,935/16,384, full local reasoning and 10/10 evidence. Extraction `finish_reason=length`. Sanitizer retained nothing. Mechanical assembly did not run. |

Assessments after the identification failures, without generation:

- Execution-time capture currently stores LLM prose, not structured operations.
- Step-local retrospective identification preserved the live synthesis contract and reduced prompt cost, then still length-failed.

## Confirmed limitations

1. Production Stage 3.1 extraction of this episode length-failed at 512 and produced a truncated prompt.
2. Raising the isolated ceiling to 1,024 repaired Gate 0 completeness and still preserved 0/15 reusable checks. Completeness is not fidelity.
3. Stage 3.2 can emit a mechanically grounded method and still fail preservation and leakage.
4. Richer identification or methodology instructions can overflow the unchanged context budget unless evidence presentation is compacted.
5. After unique-once assembly restored a complete prompt, both methodology extraction and whole-episode identification length-failed at 1,024.
6. Narrowing identification to one LLM step restored complete local delivery and still length-failed at 1,024. The truncated raw text recovered some local comparisons and still omitted the nameplate-to-frequency conversion, inferred reasoning relationships, and Canonical evidence-to-operation links.
7. Current LLM synthesis stores prose. Stage 1 capture records delivery and evidence membership. It does not record performed operations inside that prose.
8. Declared plan dependencies, observed intermediate-result delivery, and inferred reasoning dependencies are not equivalent. Copying the first two is not identification of the third.
9. The runtime sanitizer does not score semantic fidelity. Empty `extract_failed` envelopes and complete JSON objects both fail to establish extraction quality.

## Partial improvements

These improved inputs, completeness, or diagnosis. None produced an accepted identification or methodology record.

- Isolated 1,024-token Gate 0 diagnostic finished and retained a skeleton, showing that 512 was insufficient for completion on that prompt.
- Unique-once evidence presentation restored all unique documents and resolvable Canonical refs inside 16,384 characters.
- Mechanical inventories derived from stored trajectory fields correctly listed declared dependencies and observed delivery, including partial OEM delivery.
- Step-local prompt assembly delivered the full `analyze-findings` response and all ten included-evidence documents, with later-step conclusions omitted, at 9,935 characters and 2,795 tokens.
- Truncated step-local raw text retained three local threshold comparisons that the whole-episode identification raw text had not identified as operations.

## Unresolved hypotheses

These remain open. They were not tested to acceptance, and they are not authorized by this closeout.

- An additive structured sidecar on the live synthesis call could capture operations at their source. That would change the current prose-only synthesis contract.
- Successful step-local identification records, if later obtained, could be assembled mechanically with Stage 1 lineage into the existing skeleton envelope.
- A complete 1,024-token identification output might still fail fidelity; length failure left that untested.
- Authorized `evaluate` / `included_computations` might capture some numeric operations. The flags default off, B22 did not use them, and qualitative judgments would remain uncaptured.
- Stage 3.2 could consume a faithful identification record. Consumption stayed blocked because identification never passed.

## Deferred, not abandoned

Further extraction development stops here. The work is deferred pending a later owner decision. It is not abandoned, and it is not production-ready.

Until that decision:

- Stage 1 trajectory capture stays in force.
- Historical `capture.reasoning_skeletons` remain readable.
- Stage 3.1 production extraction behavior stays unchanged.
- Stage 3.2 stays default-off and is not a reuse or injection path.
- Shared `Config::max_tokens` stays 512.
- The live synthesis contract stays prose-only.
- All sealed and workspace research records listed above stay preserved.

## Remaining EGAR objectives independent of methodology extraction

These documented priorities do not require Stage 3.2 methodology extraction or a successful skeleton-identification result:

| Objective | Why it can proceed independently |
|-----------|----------------------------------|
| **E3 SCR / strategy-impact harness** | StrategyEngine promotion and planner injection already exist. E3 measures whether that existing loop has impact. It is specified and not built. |
| **B1 freeze** | Publication-suite freeze is a candidate awaiting an owner decision. It does not consume methodology records. |
| **C6.4 prospective longitudinal observation** | Observes the existing production loop. No official window is open. Methodology extraction is not a C6.4 prerequisite. |
| **Stage 1 capture and Stage 2 evaluation** | Already implemented observe-only machinery. They remain the durable episode record. |
| **Existing StrategyEngine promotion and planner reuse** | Mechanical loop closure was verified 2026-09-29. That path uses step-pattern strategies, not methodology extraction. |

Recommended return point: **E3 SCR / strategy-impact harness**, because EGAR’s documented learning claim is strategy promotion and reuse, and that claim can be measured without further extraction development.

B1 freeze remains the publication objective. Neither E3 nor B1 is started by this closeout.

## Not authorized

No further extraction experiment, prompt revision, budget change, synthesis-contract change, Stage 3.2 enablement, Gate 1, promotion, injection, transfer testing, production change, or commit.

## Addendum (2026-12-30)

Default Stage 3.1 extraction is now off (`Config::enable_skeleton_extraction=false`; env `THOTH_SKELETON_EXTRACTION=1`). This is an operational default change. It does not reopen extraction research, alter the sanitizer, or delete historical `capture.reasoning_skeletons`. Disabled runs omit the generateCall and do not record extraction success or failure. Stage 3.2 remains independently default-off.
