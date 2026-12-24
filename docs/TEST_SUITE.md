# TEST_SUITE.md
# Thoth Basic Agent — Repeatable Pipeline Test Suite
# Run this suite before merging any change to the basic_agent subsystem.

---

## How to Use This Document

**GUI quick pass:** see **[TEST_SUITE_GUI_CHECKLIST.md](TEST_SUITE_GUI_CHECKLIST.md)** (~30 min, Observability-focused).

Each test case is self-contained. You run the agent, perform the described
action, then check the specified log signals. A test passes only when ALL
signals for that test are confirmed.

**Log files to have open:**
- `decision_trace.jsonl` — agent behavioral flow
- `grag_benchmark.jsonl` — retrieval math
- Look for `routing_decision` entries inside decision_trace

**Tip:** Run `tail -f decision_trace.jsonl | python3 -m json.tool` in a
terminal while testing for live readable output.

---

## TC-01: Plain Chat, No Goal Active

**Purpose:** Confirm the agent responds naturally when no goal is set,
uses standard retrieval, and does not call any tools.

**Steps:**
1. Start the agent fresh (no prior goal in session).
2. Type: `What is GRAG?`
3. Wait for response.

**Pass Signals:**

In `routing_decision` log entry:
```json
{
  "goal_active": false,
  "routing_mode": "CONVERSATIONAL"
}
```

In agent response:
- Natural language answer. No JSON tool_call block present.
- No `gmail_read_labels` or other tool invocation in logs.

In `grag_benchmark.jsonl` (if a retrieval entry appears):
```json
{
  "scoring_type": "cosine",
  "alpha": 0.0
}
```

**Fail Conditions:**
- `goal_active: true` when no goal was set → processQuery sync bug
- JSON tool_call present in response → prompt guardrail not working
- `routing_mode: PLAN_AWARE` → false positive goal detection

---

## TC-02: Set Goal — Verify Plan Structure

**Purpose:** Confirm that setting a goal produces a plan with a RETRIEVAL
step as the first step, not just an LLM stub.

**Steps:**
1. Start fresh session.
2. Set goal: `/goal "Analyze the ExecutiveController and summarize its state machine"`
3. Wait for plan to execute (watch for PLAN_COMPLETED in trace).

**Pass Signals:**

In `decision_trace.jsonl`, find the PLAN_CREATED entry and confirm
the plan contains at minimum 2 steps. Then confirm:

```json
{ "name": "STEP_STARTED", "metadata": { "step_type": "RETRIEVAL" } }
```
appears BEFORE:
```json
{ "name": "STEP_STARTED", "metadata": { "step_type": "LLM" } }
```

Full required event sequence:
```
PLAN_CREATED
STEP_STARTED (RETRIEVAL)
STEP_COMPLETED
STEP_STARTED (LLM)
STEP_COMPLETED
PLAN_COMPLETED
```

**Fail Conditions:**
- Only LLM steps in plan → DefaultPlanner fix did not land
- PLAN_CREATED followed immediately by PLAN_COMPLETED with no steps
- RETRIEVAL step appears after LLM step

---

## TC-03: Goal Retrieval Ranking Mode

**Purpose:** Confirm that the executed plan's RETRIEVAL step ranks in the
mode its payload selects. Since the dense retrieval default (engine
`3dfb6eb`, 2026-12-18; `GRAG.md` §8.10), a RETRIEVAL step without
`retrieval_mode` ranks by dense query cosine only. GRAG is an explicit
opt-in (`retrieval_mode: "goal_directed"`).

**Steps:**
Same as TC-02. After PLAN_COMPLETED, check `decision_trace.jsonl` and
`grag_benchmark.jsonl`.

**Locating the row:**

1. Take `plan_id` from the PLAN_COMPLETED event that ended the goal run.
2. Take the first RETRIEVAL `STEP_STARTED` for that `plan_id` (its `step_id`).
3. Read that step's `payload.retrieval_mode` from the latest PLAN_CREATED or
   PLAN_REVISED snapshot for the same `plan_id`.
4. Use the latest `grag_benchmark.jsonl` row whose diagnostics `plan_id`
   **and** `step_id` both match. Never match by `step_id` alone: every
   mock-planner plan uses `retrieve-context`.

**Pass Signals by mode:**

The runtime pipeline mode is AUTO (the plugin does not load a config
mode), so an omitted `retrieval_mode` resolves to dense. Explicit payload
modes override config. Config-GRAG precedence for omitted modes is covered
by `testDenseQueryBaseline` in `thoth-core-tests`.

| `retrieval_mode` | Required diagnostics |
|------------------|----------------------|
| omitted or `dense_query` | `scoring_type: "dense_query"`; `suppress_directional: true`; `directional_scoring_active: false`; `directional_status: "inactive"`; `alpha: 0`; `direction_magnitude: 0`; `effective_weights` query 1.0 and direction, keyword, graph, trajectory 0; `trajectory_scoring_active: false` |
| `goal_directed` | `alpha >= 0.01`; `direction_magnitude > 0`; `scoring_type` equals the label for that alpha (`grag_hybrid` above 0.99, else `grag_blended_hybrid`); `suppress_directional: false`; `directional_scoring_active: true` |
| `requirement_directed` | `scoring_type: "rag_hybrid"`; `suppress_directional: true`; `directional_scoring_active: false`; `trajectory_scoring_active: false`; `alpha: 0`; `direction_magnitude: 0` |
| anything else | Failure (unknown mode) |

All modes also require `goal_present: true`.

**Reading `goal_present` and `goal_source`:** on plan RETRIEVAL rows,
`goal_present` is true when the call has plan context (`plan_id`) or a goal
embedding. It does not prove that a goal embedding reached ranking.
`goal_source` is stamped only on the chat path (`executive` / `session` /
`none`), so plan-step rows show `goal_source: "none"` by design.

**Fail Conditions:**
- No PLAN_COMPLETED / RETRIEVAL `STEP_STARTED` → goal run did not execute a retrieval
- No row for the executed `plan_id` + `step_id` → RETRIEVAL step never logged diagnostics
- Default step shows a GRAG or hybrid `scoring_type` → dense default regressed
- Explicit `goal_directed` with `alpha < 0.01` or `direction_magnitude: 0` → direction collapsed or goal not reaching RAGPipeline

---

## TC-04: Chat Turn During Active Goal

**Purpose:** Confirm that a user question asked while a goal is still
active uses PLAN_AWARE mode with GRAG scoring, not plain CONVERSATIONAL.

**Steps:**
1. Set a goal: `/goal "Review the GRAG retrieval implementation"`
2. Wait for plan execution to begin (STATE_CHANGED → EXECUTING_STEP).
3. Immediately type a chat question: `What indexes does GRAG use?`
4. Wait for response.

**Pass Signals:**

In `routing_decision` log for that chat turn:
```json
{
  "goal_active": true,
  "routing_mode": "PLAN_AWARE",
  "indexes_selected": ["codebase_index"]
}
```

In `grag_benchmark.jsonl` for that chat turn:
```json
{
  "scoring_type": "grag",
  "alpha": "> 0.0"
}
```

**Fail Conditions:**
- `goal_active: false` despite active goal → goal embedding sync bug
- `routing_mode: "CONVERSATIONAL"` → processQuery fix not working
- `alpha: 0.0` in benchmark → embedding not reaching RAG for chat call

**Goal activity between steps (2026-12-24):** The controller reports `IDLE`
between steps, after planning or revision, and during finalization while the
plan loop is still running. Routing previously treated `state != IDLE` as "goal
active", so a chat turn landing in that window was routed `CONVERSATIONAL`.
Under ASan timing this made TC-04 fail intermittently. Routing now uses
`ExecutiveController::has_active_goal()`, which also counts the running loop
and in-progress synchronous goal work. The automated `test-suite-dev` TC-04 now
requires exactly one new `routing_decision` for its own chat turn and checks
that entry, rather than the latest line in the log. Deterministic coverage of
the between-step window lives in `thoth-goal-activity-predicate-tests`
(PR gate).

---

## TC-05: UI Scores Panel Updates

**Purpose:** Confirm the UI retrieval diagnostics panel receives and
displays scores from a GRAG retrieval during chat.

**Steps:**
Same as TC-04. After the chat response appears:

**Pass Signals:**
- The RAG scores panel in the UI shows updated chunk scores.
- Scores are non-zero.
- Panel does not show stale data from a previous session.

In logs, confirm a `RETRIEVAL_DIAGNOSTICS` event was emitted
(search decision_trace for this event type).

**Fail Conditions:**
- Scores panel empty or unchanged → UI callback not receiving events
- `RETRIEVAL_DIAGNOSTICS` absent from trace → event not emitted

---

## TC-06: No Tool Hallucination

**Purpose:** Confirm the agent never calls tools for questions that
do not require tool use.

**Steps:**
With a goal active, ask each of these questions one at a time:
1. `Will the scientific reasoning mode work?`
2. `What is the current state of the controller?`
3. `How does GRAG calculate alpha?`

**Pass Signals for each:**
- Response is natural language prose.
- No JSON block with `tool_call` key appears in the response.
- No tool invocation appears in `decision_trace.jsonl` for these requests.
- Specifically: `gmail_read_labels`, `stock_quote`, or any other tool
  name must NOT appear in logs for these queries.

**Fail Conditions:**
- Any tool invocation triggered by a general question → prompt
  guardrail insufficient, add heuristic tool detection in processToolCall

---

## TC-07: Goal Persistence After Plan Completes

**Purpose:** Confirm the goal context persists for chat after the
background plan finishes executing (PLAN_COMPLETED).

**Steps:**
1. Set a goal and wait for PLAN_COMPLETED in trace.
2. After completion, ask: `What did you find?`

**Pass Signals:**
In `routing_decision` for the post-completion chat turn:
```json
{
  "goal_active": true,
  "routing_mode": "PLAN_AWARE"
}
```

The goal should remain active until explicitly cleared or a new
session starts.

**Fail Conditions:**
- `goal_active: false` after PLAN_COMPLETED → goal cleared too early

Conversational goal context (`has_active_goal()`) deliberately includes the
terminal states `COMPLETED`, `FAILED` and `ABORTED`. Manual memory operations
use a different predicate and become available once processing has stopped
(see `memory_architecture.md` § Goal activity predicates).

---

## Quick Reference: Pass/Fail Summary Table

Use this after running all tests. All must pass before merging changes.

| Test | Description | Pass? | Notes |
|------|-------------|-------|-------|
| TC-01 | Plain chat, no goal, conversational mode | | |
| TC-02 | Goal sets plan with RETRIEVAL step first | | |
| TC-03 | Goal RETRIEVAL ranks per payload mode (default: dense_query) | | |
| TC-04 | Chat during active goal uses PLAN_AWARE | | |
| TC-05 | UI scores panel updates from GRAG retrieval | | |
| TC-06 | No tool hallucination on general questions | | |
| TC-07 | Goal persists after PLAN_COMPLETED | | |

**All 7 must pass. If any fail, do not proceed to next feature work.**

---

## How to Hand This to Gemini

When starting a new development session, include this file and say:

> "Before making any changes, confirm the test suite in TEST_SUITE.md
> still passes. After making changes, run it again. Do not merge
> anything that introduces a regression against these tests."

This keeps Gemini anchored to verified behavior as it builds new features.

---

End of Test Suite
