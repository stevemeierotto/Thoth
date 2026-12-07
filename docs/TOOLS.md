TOOLS.md
Thoth Tool System Specification

Version 1.0
Status: Authoritative

1. Purpose

The Tool System enables deterministic, structured capability execution within Thoth agents.

Tools provide controlled access to external systems (APIs, email, financial services, etc.) through a standardized interface governed by the ToolRegistry.

SQLite-backed memory is authoritative and must never be accessed directly by tools.

This document defines the mandatory contract for all tool implementations.

2. Architectural Principles

Tools are deterministic units of work.

Tools do not mutate agent memory.

Tools do not call other tools.

Tools do not maintain internal persistent state.

Tools operate only on validated JSON input.

Tools return structured JSON output only.

Tool execution must be observable and auditable.

Tool availability is globally registered but restricted per agent via allowlists.

3. Tool Lifecycle

Tool class is implemented.

Tool self-registers with ToolRegistry.

AgentDefinition specifies allowed tools (allowlist).

Runtime validates:

Tool exists

Tool is allowed for the current agent

Runtime executes tool.

Runtime logs invocation.

Structured result returned to agent.

Tools must never bypass this lifecycle.

4. Global Registry & Agent Allowlists
4.1 Global Tool Registry

All tools are globally registered at application startup.

Tool names must be unique and immutable once published.

Naming rules:

snake_case only

lowercase

no spaces

descriptive but concise

Example:

gmail_read

stock_quote

http_request

Duplicate registration must throw a fatal startup error.

4.2 Agent Allowlist

Each AgentDefinition must define:

{
  "allowed_tools": [
    "gmail_read",
    "stock_quote"
  ]
}

If a tool is not in the agent’s allowlist, execution must fail with:

{
  "status": "error",
  "error_message": "Tool not permitted for this agent."
}

No override mechanisms exist in v1.0.

5. Tool Interface Contract

All tools must implement:

class ITool {
public:
    virtual std::string name() const = 0;
    virtual std::string description() const = 0;
    virtual nlohmann::json input_schema() const = 0;
    virtual nlohmann::json execute(const nlohmann::json& input) = 0;
    virtual ~ITool() = default;
};

No additional required methods in v1.0.

6. Input Schema Requirements

The input_schema() must:

Follow JSON Schema structure.

Define type: "object".

Define all properties explicitly.

Define required fields.

Disallow undeclared fields when appropriate.

Avoid wildcard or arbitrary object types.

Example:

{
  "type": "object",
  "properties": {
    "ticker": { "type": "string" },
    "quantity": { "type": "integer" }
  },
  "required": ["ticker"],
  "additionalProperties": false
}

Runtime must validate input against schema before execution.

Invalid input must prevent execution.

7. Output Contract (Mandatory)

All tools must return the following structure:

{
  "status": "success" | "error",
  "data": {},
  "error_message": null | "string"
}

Rules:

No exceptions may propagate to runtime.

All failures must return "status": "error".

"data" must always exist (empty object allowed).

"error_message" must be null on success.

Example success:

{
  "status": "success",
  "data": {
    "price": 189.42
  },
  "error_message": null
}

Example error:

{
  "status": "error",
  "data": {},
  "error_message": "Ticker not found."
}
8. Credential Handling

Tools must never store or embed secrets.

If credentials are required:

Input schema must include a credential_id field.

Runtime resolves credentials before execution.

Tools receive resolved credentials via input payload.

Tools must not log credential values.

Tools must not cache credentials internally.

Example schema snippet:

{
  "credential_id": { "type": "string" }
}

Credential storage and encryption are handled by the CredentialStore system (separate specification).

9. Execution Constraints

Inside execute() the following are forbidden:

Infinite loops

Thread spawning

Background workers

Static global state mutation

Direct SQLite access

Direct memory repository access

Tool-to-tool calls

Allowed:

Network calls (if declared in schema)

Pure computation

Stateless API interaction

All execution must be synchronous in v1.0.

10. Observability & Logging

Tool logging is handled by runtime, not by the tool.

For every invocation, runtime must log:

tool_name

agent_id

invocation_id

input_hash (not raw input if sensitive)

execution_time_ms

status

error_message (if any)

Credentials must never be logged.

Logs must not be stored in memory.db.

11. Determinism & Idempotency

Tools should be idempotent when possible.

If not idempotent (e.g., order placement), documentation must clearly state side effects in description().

Non-idempotent tools must not auto-retry in v1.0.

12. Tool Categories (Organizational Only)

Categories are descriptive and do not change behavior.

Retrieval Tools

vector_lookup

grag_lookup

Communication Tools

gmail_read

gmail_send

Financial Tools

stock_quote

place_order

Utility Tools

http_request

datetime_now

math_eval

13. Security Model

Tools are capability boundaries.

Security is enforced through:

Agent allowlists

Input schema validation

Credential indirection

No direct memory/database access

Structured error handling

Centralized runtime logging

No tool may bypass runtime validation.

14. Versioning Policy

This document is versioned.

Future versions may introduce:

Retry policies

Timeout policies

Permission tiers

Async execution

Tool chaining

Sandboxed execution

v1.0 does not include these features.

15. Compliance Requirement

Any tool not conforming to this specification must not be merged into the codebase.

All new tools must reference:

“Implemented according to TOOLS.md v1.0”

in their pull request description.

---

## Appendix A — `evaluate` (Stage 1–4b.1, 2026-12-06)

**Status**: Implemented and registered in `ToolRegistry`. **Not** advertised in chat tool lists (`PromptFactory::getToolList` / `getPromptAdvertisedTools`) or Slice C / mid-episode capability tool names. When `allow_evaluate_tool_in_plans` is ON, planner generation/revision/retry may emit `evaluate` with goal-literal operands (Stage 4a). With `allow_evaluate_operand_binding` also ON, operands may additionally reference prior authorized evaluate results (`framework_op`, Stage 4b.1). Both flags default OFF. Flag OFF for evaluate-in-plans preserves RETRIEVAL/LLM-only planner templates.

**Stage 2 authorization (default OFF):** `Config::allow_evaluate_tool_in_plans` / `THOTH_ALLOW_EVALUATE_TOOL_IN_PLANS=1`.

**Stage 4b.1 operand binding (default OFF):** `Config::allow_evaluate_operand_binding` / `THOTH_ALLOW_EVALUATE_OPERAND_BINDING=1`. Requires evaluate-in-plans for planner advertising; dispatch still denies `evaluate` when evaluate-in-plans is OFF even if binding is ON.

**Stage 2 computational intent scaffold (default OFF, operator-selected):** `Config::allow_evaluate_intent_scaffold` / `THOTH_ALLOW_EVALUATE_INTENT_SCAFFOLD=1`. Requires `allow_evaluate_tool_in_plans`. When ON, plan generation asks only for a Bid envelope (`abstain` / `operations`); the framework builds RETRIEVAL→evaluate→LLM (or abstain RETRIEVAL→LLM) with fixed step ids and runs existing `validateAndRepair` / dispatch / authorization / synthesis. Ops are copied verbatim (no silent repair). Durable `intent_scaffold` provenance records `disposition` (`compute` | `abstain` | `invalid_fallback`), `structure_source=framework`, and `operations_source` (`model` | `none`). When OFF, full-plan EvaluateOnly / unrestricted RETRIEVAL–LLM investigative planning is unchanged. Revision remains full-plan EvaluateOnly. `batch_op` still requires operand binding.

- **Validator** (`ToolPlanPolicy::EvaluateOnly`): TOOL steps allowed **iff** tool name is exactly `evaluate`, after the first RETRIEVAL; all other tools and NODE rejected. Flag off → `ToolPlanPolicy::None` (reject all TOOL; prior behavior). Stage 4a requires literal JSON number/boolean operands and wires each evaluate step into the nearest subsequent LLM `depends_on` when missing. Stage 4b.1 (binding ON) additionally accepts `framework_op` refs `{from_step, kind, op_id, field:"result"}` with `from_step ∈ depends_on`, and named intra-batch `batch_op` refs `{kind, op_id, field:"result"}` naming a **strictly earlier** op in the same `operations` array; unique nonempty operation `id`s; rejects `llm_extract` / unknown kinds / duplicate ids / forward or missing `batch_op` targets. Plan-time also requires `framework_op` `from_step` to be an evaluate TOOL whose payload declares the referenced `op_id` (unique via `findOpById`); LLM/RETRIEVAL/other sources fail closed before dispatch. After all automatic dependency wiring (including empty-LLM preceding repair), unknown `depends_on` and dependency cycles are revalidated and fail closed; non-cyclic forward edges remain allowed.
- **Dispatch** (`WorkflowEngine::executeTool`): Mandatory for resumed/revised/hand-built plans. Flag off → deny `evaluate` only (other tools retain prior goal-path behavior). Flag on → evaluate-only (no blanket external tools). Fixed-evidence containment still denies **all** tools first (including `evaluate`). When binding is ON, `EvaluateStepOperands` resolves cross-step `framework_op` refs to literals against successful authorized prior evaluate results, and **passes through** `batch_op` refs; `EvaluateTool` resolves `batch_op` in the same left-to-right arithmetic pass (single authoritative IEEE-754 implementation; no double execution). Fail-closed on missing/unauthorized/ambiguous/invalid sources. Successful results stamp `operand_resolution` (+ lineage; intra-batch values filled after tool success) and `operand_binding_used` / `inputs_include_model_extracted`.
- **Chat**: `evaluate` tool calls are always rejected (`evaluate is not available for chat tool calls`). Legitimate chat tools unchanged.
- **Planner (Stage 4a / 4b.1):** Evaluate-in-plans ON swaps built-in EvaluateOnly generation/revision rules and schema (and gated retry text). Binding OFF keeps Stage 4a literal-only wording on generation, revision, Length retry, and Schema retry. Binding ON advertises `framework_op`, named `batch_op`, and unique op ids on those same paths (Schema retry must not fall back to literal-only); still no RETRIEVAL numeric bind and no `llm_extract` (Stage 4b.2). Binding templates prefer one evaluate batch with `batch_op` for Goal-literal chains against an independent Goal threshold.

**Name**: `evaluate`  
**Category**: Utility / framework computation (organizational list historically named `math_eval`)  
**Confirmation**: none (`requires_confirmation() == false`)  
**Side effects**: none

### Contract

Input:

```json
{
  "operations": [
    { "op": "add|sub|mul|div|eq|ne|lt|le|gt|ge|and|or|not", "args": [...], "id": "optional" }
  ]
}
```

- Max **32** operations per call.
- Batch is **atomic**: any invalid operation fails the entire call with `status=error` (no partial success payload).
- Arithmetic/compare ops require exactly **2** JSON numbers (finite; NaN/Inf rejected).
- `and` / `or` require exactly **2** JSON booleans; `not` requires exactly **1** JSON boolean. No truthiness coercion from numbers/strings.
- Division by zero → error. Non-finite IEEE-754 results (overflow) → error.
- Floating-point: IEEE-754 **double**; equality (`eq`/`ne`) is exact binary equality, not a tolerance band. Callers must not treat results as domain/provenance verification.

Success `data`:

```json
{
  "kind": "framework_computation",
  "verification_scope": "arithmetic_comparison_boolean_only",
  "disclaimer": "<provenance/domain disclaimer>",
  "ops": [ { "op": "...", "args": [...], "result": ..., "result_rendered": "..." } ]
}
```

`result_rendered` is present for numeric arithmetic results only (stable decimal rendering for trajectory/prompt consumers).

### Non-goals (remaining)

- Operand binding from retrieved evidence or LLM extraction envelopes (Stage 4b.2)
- Provenance or document-identity checks on operands
- Chat execution of `evaluate`
- Slice C / mid-episode capability advertising of `evaluate`
- Advertising or authorizing any TOOL other than `evaluate`

### Stage 3 synthesis delivery

Successful, authorized `evaluate` results are delivered to an LLM step only when
the evaluate step is in that consumer's declared transitive `depends_on` closure.
The section `[Verified computations — deterministic framework]` follows retrieved
evidence and precedes existing provisional intermediate conclusions.

Each delivered record is complete JSON containing `source_step_id`, `kind`,
`verification_scope`, the provenance/domain disclaimer, and every operation with
its operands and result. Records are atomic under
`synthesis_max_context_chars`: each is `full` or `omitted`; an individual
computation is never text-truncated. `included_computations` records source step,
content SHA-256, verification scope, source/delivered characters, and delivery;
`computations_delivery` is `none|full|partial|omitted`.

Failed, unauthorized, unrelated, and non-`evaluate` tool results are excluded.
When no applicable computation exists—or all applicable records are omitted for
budget—the synthesis prompt remains byte-identical to the existing no-computation
path. Retrieved evidence remains first-priority and is never reduced for compute.
This delivery verifies only the stated operation on caller-supplied operands; it
does not verify operand provenance, document identity, or domain interpretation.

### Stage 4a planner selection (goal-literal operands)

When `allow_evaluate_tool_in_plans` is enabled, plan generation, revision, and
retry instructions may emit a single allowed TOOL — `evaluate` — whose
`operations[].args` are JSON numbers or booleans taken from the Goal text.
Corpus Q&A shape is unchanged (leading RETRIEVAL required). The consuming LLM
must list the evaluate `step_id` in `depends_on` (validator repairs a missing
link to the nearest subsequent LLM). Flag OFF keeps prior “Do not emit TOOL”
templates and retries.

### Stage 4b.1 operand binding (prior authorized evaluate results)

When both `allow_evaluate_tool_in_plans` and `allow_evaluate_operand_binding`
are enabled, evaluate operands may be Goal literals, cross-step `framework_op`
refs to a prior evaluate step’s `ops[].result` (unique `op_id`, explicit
`depends_on`, authorized SUCCESS source, strict number/boolean types), **or**
named intra-batch `batch_op` refs to an earlier `op_id` in the same
`operations` array. Plan-time validation requires `framework_op` `from_step` to
be an evaluate TOOL that declares that `op_id` in its payload, and rejects
duplicate ids, missing/forward `batch_op` targets, and unsupported kinds;
runtime still re-checks authorization and SUCCESS for cross-step refs.
`batch_op` values are obtained during `EvaluateTool`’s single evaluation pass
(not by a second arithmetic engine). Direct `ToolRegistry` / `EvaluateTool`
calls cannot use `batch_op` unless `allow_intra_batch_refs=true` is set; only
WorkflowEngine sets that flag when operand binding is ON (default-off policy).
Atomic batch failure returns `status=error` with no `ops` payload and does not
stamp `goal_plan_authorization`. Planner generation, revision, Length
retry, and Schema retry share the binding operand policy. Binding templates
prefer one evaluate batch with `batch_op` for Goal-literal chains against an
independent Goal threshold. Runtime resolution is fail-closed; lineage is
stamped on `operand_resolution` and re-resolved on resume. Binding OFF
preserves Stage 4a literal validator/planner wording. No silent semantic
repair of ops or invented operands.

**Limitations:** Stage 4b.1 does not resolve operands from retrieved documents,
LLM extraction envelopes, or placeholders (`llm_extract` is Stage 4b.2). Chat,
Slice C capability lists, EGAR, and other tools are unchanged. Workspace
`plan_generation.tmpl` / `plan_revision.tmpl` files are bypassed while
EvaluateOnly is active so stale RETRIEVAL/LLM-only files cannot suppress
evaluate advertising.

End of Specification.
