# Plan — Named intra-batch evaluate ops + deterministic plan scaffolding

**Status:** Stage 1 (named `batch_op` validate+resolve+single-pass tool) **implemented and locally committed** (not pushed). Intent scaffolding and Stage 4b.2 remain unauthorized.

### Stage 1 execution model (resolved before coding)

Cross-step `framework_op` continues to resolve to literals in `EvaluateStepOperands` before `EvaluateTool`. Named intra-batch `batch_op` refs are **passed through** to `EvaluateTool` and bound from earlier op results in the **same** left-to-right evaluation loop that performs IEEE-754 arithmetic. That keeps a single authoritative arithmetic implementation and avoids evaluating each op twice.  
**Evidence:** EIR v1.0 (Bid preferred over cross-step A on usable multistep); Supp-1 review — Bid usable **2/3**, Bpos **0/3**, Cp **1/3**. **Named ordered refs are the preferred direction.** Positional refs are out of scope.  
**Stage:** Not Stage 4b.2 (`llm_extract` / retrieval numeric bind remain deferred).

---

## 1. Goal

Integrate **named intra-batch** prior-op refs (`batch_op` + unique `op_id`) on the existing evaluate path, and optionally **deterministically scaffold** RETRIEVAL → evaluate → synthesize from model-emitted **computational intent** so the 7B model need not author full plan scaffolding.

Preserve:

| Constraint | How this plan honors it |
|------------|-------------------------|
| One authoritative arithmetic implementation | `EvaluateTool::execute` remains the only op evaluator (literal args only) |
| Atomic failure + authorization | Batch still atomic inside EvaluateTool; evaluate-only + binding flags stay default OFF; fail-closed resolve |
| Default-off | New capability behind existing and/or one new flag (default OFF) |
| Cross-step binding + provenance | Keep Stage 4b.1 `framework_op`; stamp `operand_resolution` / lineage for intra-batch too |
| Existing float semantics | No change to IEEE-754 double / exact `eq`/`ne` / div-by-zero rules |
| No silent semantic repair / no invented operands | Scaffold copies model ops verbatim; validator rejects illegal refs/ids; does not rewrite `gt`→`ge` or fill missing leaves |

---

## 2. Current architecture (relevant)

```
Planner (LLM) → Plan {RETRIEVAL, evaluate TOOL*, LLM}
                    ↓
PlanValidator (EvaluateOnly + optional framework_op plan-time checks)
                    ↓
ExecutiveController / WorkflowEngine
                    ↓
EvaluateStepOperands::resolveEffectiveOperations  → literals only
                    ↓
EvaluateTool::execute(operations[])  → atomic batch, optional ids echoed
                    ↓
LLM synthesis (computations_delivery via depends_on closure)
```

**Gap:** Resolver accepts only Goal literals and **cross-step** `framework_op`. Intra-batch `{"kind":"batch_op","op_id","field":"result"}` is **not** implemented. Multistep Goal-literal chains today force either multiple evaluate steps + `framework_op` or model-invented intermediate literals.

**Offline Bid shape** already matches a single `operations[]` with named earlier-op refs — the missing runtime piece.

---

## 3. Smallest integration path (recommended)

### 3.1 Intra-batch resolution inside existing resolver (Path A)

Extend `EvaluateStepOperands` only:

1. **Plan-time validate** (binding ON): within each evaluate step’s `operations[]`,
   - require unique nonempty string `id` on every op that is a `batch_op` target (prefer: unique ids on all ops when any `batch_op` present);
   - each `batch_op` arg: `kind==batch_op`, nonempty `op_id`, `field==result`;
   - `op_id` must name an **earlier** op in the **same** array (lower index); reject self/forward/unknown/dup targets;
   - forbid mixing unknown kinds; keep rejecting `llm_extract`;
   - do **not** invent ids or rewrite ops.
2. **Runtime resolve** (same function that already linearizes ops): walk ops in order; maintain map `op_id → resolved literal result` after each op is prepared for EvaluateTool; replace `batch_op` args with those literals; fail closed if missing.
3. **EvaluateTool:** unchanged (still sees only literals). Atomicity unchanged.
4. **Provenance:** extend `operand_resolution` / lineage with `source_kind` distinguishing intra-batch framework-verified values (e.g. `framework_verified_intra_batch` or selector `kind:batch_op` + `op_id`) without claiming Goal-literal provenance.
5. **Cross-step `framework_op`:** unchanged; may still chain across evaluate steps when needed.

**Why smallest:** One header/validator surface; WorkflowEngine already calls `resolveEffectiveOperations`; ExecutiveController untouched; synthesis delivery unchanged (still depends on authorized evaluate SUCCESS in `depends_on`).

**Explicitly not chosen now:** Expanding each Bid op into N separate evaluate steps solely to reuse `framework_op` (Path B) — more plan noise, redundant with Bid emission, higher scaffolding complexity for the same arithmetic.

**Positional `op_index`:** do not implement (Supp-1 preference).

### 3.2 Deterministic plan scaffolding from computational intent

Separate, additive module (e.g. `EvaluateIntentScaffold`) used when a new intent-mode flag is ON:

| Model emits | Scaffold builds |
|-------------|-----------------|
| `{"abstain":true}` | Existing programmatic shape: RETRIEVAL → LLM only (`createFallbackPlan`-like) |
| `{"abstain":false,"operations":[...]}` | RETRIEVAL (`query=goal`) → **one** evaluate TOOL (`payload.operations` = model array verbatim) → LLM synthesize with `depends_on` = {retrieve, evaluate} |
| Malformed / illegal refs / dup ids | **Reject** plan (fail closed) — no repair, no operand invention |

Fixed step_ids (e.g. `retrieve-context`, `evaluate-intent`, `synthesize`) for stable provenance.

**Planner interaction (choose at implement time; prefer A):**

- **A (smaller):** Intent-mode planner prompt asks only for the Bid JSON envelope (not a full plan). Parser extracts envelope → scaffold → existing `validateAndRepair(..., binding=true)`. Schema/Length retry still envelope-only; still no silent op repair.
- **B (larger):** Keep full-plan planner; scaffolder unused except tests — does **not** meet the “7B shouldn’t build the whole computation plan” goal.

Scaffolding does **not** replace EvaluateTool math; it only wraps validated intent in corpus-Q&A structure so synthesis delivery and authorization stamps keep working.

---

## 4. Flags / default-off

| Flag | Role |
|------|------|
| `allow_evaluate_tool_in_plans` | Unchanged — required for any evaluate in goals |
| `allow_evaluate_operand_binding` | Unchanged — gates `framework_op` **and** proposed `batch_op` (recommended: one binding umbrella) |
| Optional `allow_evaluate_intent_scaffold` | Default OFF — enables envelope→Plan path; if omitted initially, ship **resolver-only** first |

**Recommended slice order:** (1) named `batch_op` validate+resolve under existing binding flag; (2) intent scaffold behind its own default-OFF flag.

---

## 5. Affected functionality

| Area | Change |
|------|--------|
| `evaluate_step_operands.h` | Validate + resolve `batch_op`; provenance selectors |
| `plan_validator.cpp` | Wire plan-time batch_op checks when binding ON |
| `workflow_engine.cpp` | Likely **no** API change (already resolves then executes) |
| `evaluate_tool.cpp` / `.h` | **None** (literal-only authority) |
| `prompt_factory.cpp` / `llm_planner.cpp` | Binding templates: advertise Bid-style intra-batch; intent-mode prompts if scaffold ships |
| `config.h` + env | Document binding covers `batch_op`; optional scaffold flag |
| `ExecutiveController` | None for resolver-only; scaffold feeds `execute_goal` a normal `Plan` |
| Synthesis / computations_delivery | None if single evaluate step remains in `depends_on` |
| `docs/TOOLS.md` | Contract for `batch_op`; non-goals still exclude 4b.2 extract |

---

## 6. Redundant mechanisms (after Path A + optional scaffold)

| Mechanism | Status |
|-----------|--------|
| Multi-evaluate + `framework_op` for pure Goal-literal chains | Still valid; become **optional** when one Bid batch suffices |
| Arm A–style model-authored plan scaffolding for arithmetic | **Largely redundant** under intent scaffold |
| Positional intra-batch refs | **Do not add** |
| Expression parser / Arm C′ production path | **Out of scope** |
| Silent Schema-repair of wrong ops / invented leaves | Remains **forbidden** |

---

## 7. Required regression tests

**Extend `thoth-evaluate-operand-binding-tests`:**

- `batch_op` earlier named id → resolve literals; EvaluateTool success  
- Reject: self-ref, forward-ref, unknown id, dup ids, missing id on target, wrong `field`, binding OFF  
- Mixed literal + `batch_op` in one batch  
- Provenance: intra-batch hops recorded; not labeled pure `goal_literal`  
- Cross-step `framework_op` still passes (non-regression)  
- P0: plan-time reject `framework_op` from non-evaluate source (existing)

**Extend `thoth-evaluate-tool-tests`:** unchanged semantics smoke (atomic fail, div/0, bool arity) — prove tool not altered.

**Planner / validator:**

- Binding templates parse; envelope with `batch_op` validates  
- Intent scaffold: abstain → no evaluate step; compute → retrieve+evaluate+synthesize depends_on closure  
- Malformed envelope → no scaffold repair  

**Workflow / synthesis (focused):**

- Authorized evaluate SUCCESS with intra-batch ops appears in `computations_delivery` for synthesize  
- Flag OFF: `batch_op` fail-closed at validate or resolve  

**Do not** require live Cognate inference for merge; unit/harness only.

---

## 8. Non-goals

- Production enablement / default ON  
- Stage 4b.2 `llm_extract` / retrieval operand bind  
- Expression parser; positional refs; Engine commit/push/deploy in this plan  
- Rewriting model ops for “semantic helpfulness”  
- Second arithmetic engine  

---

## 9. Implementation slices (for later approval)

1. **Resolver + validator `batch_op`** + tests + TOOLS.md note (smallest useful ship).  
2. **Planner advertising** of named intra-batch under binding ON (still full-plan or envelope — owner pick).  
3. **Intent scaffold** module + flag + tests (removes 7B plan-scaffolding burden).  

Stop after each slice for verification approval per repo gate.

---

## 10. Stop

No implementation, inference, Stage 4b.2, commits, push, or deployment is authorized by this document.
