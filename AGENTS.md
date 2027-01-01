# AGENTS.md — AI Coding Agent Guide

**Read this document before making any changes to Thoth.**

This document describes the architecture, conventions, and critical rules for this project. Following these guidelines ensures changes integrate cleanly and preserve the system's design integrity.

**Last Updated**: 2027-01-01 (M0 initial security baseline closed; engine `fc2115f`)

**Status**: Current parent HEAD `2d09c3a` on `main`; engine `aacb037` on `fix/g1e-trajectory-default`. Last publication checkpoint 2026-12-31 parent `07ede68` / engine `aacb037`. Historical certified product baseline `e5d5e24`. Architectural responsibilities A–L and development sequence M0–M9: `docs/master_roadmap.md`. Architectural M0–M9 is distinct from memory consolidation M1–M4. Section A initial pass is complete. F lifecycle measurement is complete with the F.1 read-only projection, F.2 evaluation telemetry, F.3 embedding-request telemetry, F.4.1 measurement integrity, F.4.2 remaining generation telemetry, F.4.3 read-only lifecycle assembly, F.5.1 objective-satisfaction projection, F.5.2 information-delivery projection, F.5.3 correction-and-recovery projection, and F.5.4 intermediate-reasoning projection. Incremental scoring has not started; the scoring contract remains undecided. Architectural M0 is closed as the initial security baseline, with documented deferred limitations; the register is in `docs/improvements.md`. Next active development milestone: architectural M1 cognitive lifecycle scoring. Extraction research remains closed. E2 Phases A–E, memory M1–M4, G1e production weight, C6 Phase 3 machinery, **C6.4 v1.0 locked 2026-09-27 (Phase 1 done; Phases 3–7 machinery on `main`; Phase 8 not approved; no official window)**, ALP-A–F, **ALP1 CERTIFIED — 2026-09-27**, G2b superseded/closed, R6 closed, CSG-B, and the shipped Decision Tape are in the status section below. Lock-time protocol text stays historical.

---

## Planning / Implementation Gate (Mandatory)

This repository follows a strict human approval workflow. This gate applies to
**all** work in this repo — features, checkpoints (E2 Phase A–E, C, D, ...),
refactors, bug fixes, protocol steps, and documentation changes that affect
protocol files (`E2_PROTOCOL.md`, `C_PHASE_PROTOCOL.md`, `D_PHASE_PROTOCOL.md`, etc.).

### Phase 1 — Planning Mode

When asked to implement a feature, checkpoint, refactor, bug fix, or protocol step:

- Analyze the request.
- Inspect the repository as needed.
- Produce a complete implementation plan.
- Identify assumptions, risks, edge cases, and affected files.
- Suggest improvements if appropriate.
- **STOP.**

Do not modify any source files. Do not generate patches. Do not run write
operations. Do not begin implementation.

End your response with: STATUS: WAITING FOR IMPLEMENTATION APPROVAL

Wait until the human explicitly responds with one of the following (or equivalent):

- "Implement"
- "Proceed with implementation"
- "Go ahead"
- "Approved"

No other wording should be interpreted as implementation approval.

### Phase 2 — Implementation Mode

Only after explicit approval:

- Implement exactly the approved plan.
- If new architectural issues are discovered mid-implementation, **pause and
  explain them** instead of silently changing the design.
- Do not expand scope beyond the approved plan without approval.
- Keep changes consistent with repository protocols and existing architecture.

### Protocol Lock Rule

Once a protocol (Phase B, Phase C, Phase D, an E2 checkpoint, etc.) has been
**approved and locked**, do not silently revise the protocol during
implementation. If implementation reveals that the protocol itself should
change, stop and request approval before modifying either the protocol
documents (e.g. `E2_PROTOCOL.md`, `C_PHASE_PROTOCOL.md`) or the code that
depends on it. This preserves the same discipline used throughout the E2
checkpoint history: **Plan → Review → Refine → Lock → Implement → Verify.**
A locked protocol is not a draft — treat protocol-document edits post-lock as
implementation work requiring the same approval gate as code.

### Build / Test Failure Rule

If a build, test suite, benchmark, regression, or validation step fails:

1. Stop immediately.
2. Do not begin fixing the failure automatically.
3. Diagnose the failure.
4. Explain:
   - probable root cause,
   - files likely involved,
   - proposed repair,
   - expected risks.
5. **STOP.**

End with: STATUS: BUILD FAILURE — WAITING FOR REPAIR APPROVAL

Do not modify code until explicit approval is given.

### Scope Control

Never treat "analyze", "review", "refine", "critique", "investigate", or
"explain" as permission to edit code. Planning and implementation are separate
phases. If there is any ambiguity about whether implementation is authorized,
**assume it is not.**

### Repository Principle

Human approval is the implementation gate. Planning is free. Implementation
always requires explicit authorization.

---
## Project Overview

**Thoth** is a C++ GUI application that provides an interface to an AI agent powered by a hybrid memory system and **GRAG (Goal-Relative Adaptive Graph Retrieval)** pipeline. The system implements a full cognitive architecture with dynamic planning, execution control, experience-guided reasoning, and self-correction capabilities.

- **Language**: C++
- **Build System**: CMake with presets (see `CMakeLists.txt`, `CMakePresets.json`)
- **License**: MIT — preserve license headers in all source files
- **Current Status**: Fully operational autonomous cognitive orchestrator with empirically validated retrieval, crash-resilient execution, and dynamic self-correction

---

## Architecture

**CRITICAL**: Before modifying the user interface, read **[docs/architectural_facts.md](docs/architectural_facts.md) §8** for the mandatory UI Sidebar Architecture standards.

### System Overview Diagram

```
┌─────────────────────────────────────────────────────────────────────────┐
│                           USER INTERFACE                                 │
│                    (wxWidgets GUI - MainFrame.cpp)                       │
└───────────────────────────────┬─────────────────────────────────────────┘
                                │
                                │ AgentInterface (Bridge)
                                │
┌───────────────────────────────▼─────────────────────────────────────────┐
│                      COMMAND PROCESSOR                                  │
│              (Security + Request Routing + Tool Dispatch)               │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │  ConstraintChecker  │  ToolRegistry  │  PromptFactory            │   │
│  └──────────────────────────────────────────────────────────────────┘   │
└───────────────────────────────┬─────────────────────────────────────────┘
                                │
                ┌───────────────┴───────────────┐
                │                               │
┌───────────────▼───────────────┐  ┌───────────▼──────────────┐
│     EXECUTIVE CONTROLLER      │  │   STANDARD INTERACTION   │
│   (Cognitive Spine / State    │  │   (Direct LLM Response)  │
│        Machine)               │  │                          │
│                               │  │                          │
│  ┌─────────────────────────┐  │  │                          │
│  │  IPlanner (LLMPlanner)  │  │  │                          │
│  │  - Dynamic Planning     │  │  │                          │
│  │  - Plan Revision        │  │  │                          │
│  └───────────┬─────────────┘  │  │                          │
│              │                │  │                          │
│  ┌───────────▼─────────────┐  │  │                          │
│  │  Execution Modes        │  │  │                          │
│  │  - Standard             │  │  │                          │
│  │  - Scientific           │  │  │                          │
│  └───────────┬─────────────┘  │  │                          │
│              │                │  │                          │
│  ┌───────────▼─────────────┐  │  │                          │
│  │  WorkflowEngine         │  │  │                          │
│  │  - Step Dispatch        │  │  │                          │
│  │  - Tool Execution       │  │  │                          │
│  └───────────┬─────────────┘  │  │                          │
└──────────────┼────────────────┘  └──────────────────────────┘
               │
               │
    ┌──────────┴──────────┐
    │                     │
┌───▼──────────┐  ┌───────▼────────┐
│  ToolRegistry│  │  GRAG Pipeline │
│  (9 Tools)   │  │  (Retrieval)   │
└───┬──────────┘  └───────┬────────┘
    │                     │
    │                     │
┌───▼─────────────────────▼──────────────┐
│         HYBRID MEMORY SYSTEM            │
│                                         │
│  ┌───────────────────────────────────┐ │
│  │  SQLiteMemoryRepository           │ │
│  │  - Episodic Memory (trajectories) │ │
│  │  - Plan History                  │ │
│  │  - Step Metrics                  │ │
│  │  - Graph Memory (nodes/edges)    │ │
│  └───────────────────────────────────┘ │
│                                         │
│  ┌───────────────────────────────────┐ │
│  │  FactStore                         │ │
│  │  - Structured World Knowledge     │ │
│  └───────────────────────────────────┘ │
│                                         │
│  ┌───────────────────────────────────┐ │
│  │  IVectorStore (FlatVectorStore)   │ │
│  │  - Vector Embeddings (rag_index)  │ │
│  └───────────────────────────────────┘ │
└─────────────────────────────────────────┘
           │
           │
┌──────────▼──────────┐
│   External Services  │
│  - llama.cpp server │
│    (chat + embed)   │
│  - (Optional) Ollama│
│  - (Optional) OpenAI│
└─────────────────────┘
```

### Data Flow

**Goal Execution Flow:**

```
User Input
  ↓
CommandProcessor (security check)
  ↓
ExecutiveController::execute_goal()
  ↓
IPlanner::createInitialPlan() → Plan
  ↓
ExecutiveController::run_loop()
  ├─→ GRAG Retrieval (for context)
  ├─→ WorkflowEngine::dispatch_step()
  │   └─→ ToolRegistry::executeTool()
  ├─→ Memory Update (episodic, graph)
  └─→ StrategyEngine (pattern detection)
  ↓
Plan Completion → Memory Persistence
```

**Retrieval Flow (GRAG):**

```
Query/Goal
  ↓
RAGPipeline::retrieveRelevant()
  ├─→ EmbeddingEngine (generate Q, G, C embeddings)
  ├─→ GragScorer::rescore() (directional scoring)
  │   ├─→ IVectorStore (semantic search)
  │   ├─→ TF-IDF (keyword search)
  │   └─→ Graph Memory (relational context)
  └─→ Top-K Results → PromptFactory
```

### High-Level Structure

```
Thoth/
├── src/                          # GUI layer (wxWidgets-based)
│   ├── MainFrame.cpp
│   ├── AgentInterface.cpp        # Bridge between GUI and core
│   └── VisualizationFrame.cpp
├── external/basic_agent/         # Core agent library
│   ├── src/                      # Agent logic implementation
│   ├── include/                  # Public headers
│   └── CMakeLists.txt
├── agent_workspace/              # Runtime state and memory files
│   ├── memory.db                 # DO NOT EDIT MANUALLY — SQLite episodic/semantic memory
│   ├── chat_sessions.json        # DO NOT EDIT MANUALLY — Conversation history
│   ├── rag/                      # Sandboxed RAG corpus (bootstrap source)
│   ├── rag_index.bin             # DO NOT EDIT MANUALLY — Vector embeddings index
│   ├── retrieval_config.json     # GRAG weight configuration (locked)
│   └── decision_trace.jsonl      # Pipeline execution trace (managed by DecisionTraceLogger)
├── logs/                         # Runtime logs
│   ├── decision_trace.jsonl      # Agent behavior & state transition log
│   └── grag_benchmark.jsonl     # Retrieval math performance log
├── tests/                        # Unit tests
│   ├── unit_tests.cpp
│   └── CMakeLists.txt
└── docs/                         # Documentation and improvement tracking
    ├── master_roadmap.md         # Responsibilities A–L and sequence M0–M9
    ├── improvements.md           # Detailed open-work register
    └── completed_improvements_log.md
```

### Component Relationship

- **GUI Layer** (`src/`): User-facing interface. Links against `libbasic_agent.so`.
- **Core Agent Library** (`external/basic_agent/`): All agent logic. Compiles to `libbasic_agent.so`.
- **AgentInterface**: Bridge between GUI and core. Changes to the public interface require coordinated updates.

**⚠️ Do not modify GUI files without understanding the AgentInterface bridge.**

The right Observability notebook includes the Cognitive State **Decision Tape**. The shipped tape shows events the Engine actually emits (`controller_event.h`). It does not use the uncommitted September 12 `COGNITION_STAGE` / `STRATEGY_INJECTION` / `TRAJECTORY_INJECTION` event-type draft.

---

## Key Components

### Memory System

**Type**: Hybrid episodic/semantic/working memory  
**Location**: `agent_workspace/`

- `memory.db` — SQLite database storing:
  - Episodic memory (full execution trajectories: goal → plan → step → result → revision → outcome)
  - Semantic memory (structured facts via `FactStore`)
  - Graph memory (prototype SQLite-backed knowledge graph for relational context)
  - Plan history (for experience reuse)
  - Step metrics (for strategy learning)
- `chat_sessions.json` — Tracks conversation history
- `rag_index.bin` — Vector embeddings for retrieval (managed via `IVectorStore` abstraction)

**⚠️ NEVER manually edit memory files. They are managed by the memory system.**

**Key Features**:

- **Crash Recovery & Resumability**: Full execution state persisted in real-time. Agent can resume any goal after crash via `resume_from_plan()`
- **FactStore**: Persistent store for structured world knowledge (separate from episodic memory)
- **Plan History Reuse**: `MemoryRepository` retrieves past successful plans by directional similarity

### GRAG (Goal-Relative Adaptive Graph Retrieval)

**Status**: ✅ Fully operational — Core scoring, multi-index routing, graph memory prototype  
**Empirical Validation (archived)**: Historical 2026-03-14 hardened 100-case / 311-chunk suite reported +0.041 mean nDCG@5 and +0.202 on the goal-disambiguation bucket (harness-conditioned; see `docs/GRAG.md` §5.0). Early 100-chunk sandbox showed +0.200 mean (2026-03-09) — not representative. Tables: `docs/benchmark_results.md`

**Operational default (2026-12-18, deployed to Docker Engine)**: dense query-only ranking with verified 2048-token production embedding capacity (`1c0c1ee`). GRAG is an explicit opt-in (`retrieval_mode=goal_directed`). Sealed Panel F validation recorded P1 and P2 **FAIL (harm)** against pure dense A0; GRAG research is paused. Live Stage 0 / Stage E results are accepted as sanitized-evidence baselines. UTF-8 evidence preservation (`75cc951` / `d5d48d2`) is published and present on DEV candidate image `thoth-engine:m06-candidate`. The DEV corpus was empty; no reindex was required. Host workspace reindexing was not performed. See `docs/GRAG.md` §8.10.

**Core Files**:

- `rag.cpp` / `rag.h` — Orchestrates GRAG retrieval pipeline
- `grag_scorer.cpp` — Implements directional scoring (`D = G - C`)
- `vector_store.cpp` / `i_vector_store.h` — Vector store abstraction (enables future migration to production databases)
- `index_manager.cpp` — Handles index lifecycle with selective re-indexing
- `embedding_engine.cpp` — Generates embeddings via InferenceClient (`llama_cpp` default; Ollama adapter retained)

**Key Features**:

- **Directional Retrieval**: Scores documents by alignment with `D = G - C` (Goal minus Current State)
- **Adaptive Blending**: Dynamically adjusts balance between semantic similarity and goal-directed retrieval
- **Multi-Index Routing**: Three modes (`PLAN_AWARE`, `GOAL_ONLY`, `CONVERSATIONAL`) with automated fallback
- **Graph Memory**: Prototype SQLite-backed knowledge graph augments vector scores with relational context
- **Explainable Retrieval**: Every chunk carries `ScoreBreakdown` (Query, Goal, Trajectory, Keyword, Graph signals)
- **Config Locking**: Optimized weights live in workspace `retrieval_config.json` when present ($w_q=0.4, w_d=0.4, w_k=0.3$; G1e $w_t=-0.05$). Compiled defaults and `docker/experiment/retrieval_config.json` are authoritative seeds; gitignored host files may retain historical values until operator-aligned. Workspace root: `THOTH_WORKSPACE_PATH` else `<project_root>/agent_workspace`. Full intent-vs-implemented consolidation: `docs/GRAG.md` §8.

**⚠️ Changes here affect retrieval quality. Tread carefully and verify with tests.**

**Deferred upgrades** (not an active workstream):

- Hierarchical Subgoal Trees (active subgoal embedding per subgoal)

**Completed Upgrades**:

- Trajectory-aware retrieval: infrastructure retained; production `w_t = -0.05` after G1e **KEEP** (2026-07-19); executive zeroes weight when trajectory embedding is empty; magnitude tuning paused open
- Dynamic Graph Edge Learning: Edge weights are now dynamically adjusted via `GraphRefiner` based on execution success/failure. Graph density metrics are logged in retrieval diagnostics.

### Tool System

**Architecture**: Registry-based pattern  
**Status**: ✅ Fully operational — 9 tools registered, confirmation system enforced  
**Specification**: See `docs/TOOLS.md v1.0` for complete contract

**Key Files**:

- `tools.cpp` / `tools.h` — `ToolRegistry` implementation
- `itool.h` — Base interface (`ITool`) with `requires_confirmation()` support
- Individual tool implementations in `*_tool.h` / `*_tool.cpp`

**Registered Tools** (9 total):

1. `summarize_text` — Text summarization
2. `gmail_read_labels` — Gmail label reading (`allow_network`)
3. `gmail_read_messages` — Gmail message reading (`allow_network`)
4. `project_analyze` — Project structure analysis (`allow_file_io`; resolved-path sandbox)
5. `run_tests` — Unit test execution
6. `code_modify` — Code reading and diff application (⚠️ `apply_diff` is stub; file operations require `allow_file_io`; build requires `allow_shell_exec`; resolved-path sandbox)
7. `web_scrape` — Web scraping with M0.4 destination policy (HTTP/HTTPS, public addresses, bounded redirects)
8. `store_fact` — Structured fact storage (requires `FactStore` initialization and `allow_file_io`)
9. `self_correct` — In-step self-correction reasoning (requires `LLMInterface` initialization)

**Critical Rules**:

- All tools must be registered through `ToolRegistry`
- **Never** add hardcoded virtual methods to a base class
- Tools use JSON in, JSON out interfaces
- **Security**: All risky operations must implement `requires_confirmation()` and enforce user approval. M0.3 made confirmation an in-process operator grant. Model JSON `confirmed` is not authorization.
- Tools must never access memory/database directly — all access goes through runtime

**Adding a New Tool**:

1. Implement `ITool` interface (see `itool.h`)
2. Create tool class inheriting from `ITool`
3. Register in `ToolRegistry::ToolRegistry()` constructor or `initialize()` method
4. Tool descriptions from `ToolRegistry::getAvailableTools()` are injected into prompts via `prompt_factory.cpp`
5. Follow `docs/TOOLS.md v1.0` specification

### ExecutiveController — The Cognitive Spine

**Status**: ✅ Fully operational — Thread-safe, resumable, observable state machine

**Core Files**:

- `executive_controller.cpp` / `executive_controller.h` — Main orchestration engine
- `plan.h` / `plan.cpp` — Plan data structures with JSON serialization
- `iplanner.h` — Planner interface (implemented by `LLMPlanner`)
- `iexecution_mode.h` — Execution mode strategy pattern
- `standard_execution_mode.cpp` — Standard sequential execution
- `scientific_execution_mode.cpp` — Scientific hypothesis testing mode

**Key Features**:

- **Full Lifecycle Management**: `PLANNING → EXECUTING_STEP → OBSERVING_RESULT → REVISING_PLAN → COMPLETED`
- **Thread-Safe**: Protected via `std::mutex` with `std::lock_guard` across all shared state
- **Structured Event Emission**: All events logged to `decision_trace.jsonl` via `DecisionTraceLogger` with schema versioning
- **Dynamic Planning**: LLM-driven variable-length plans (no hardcoded scaffolds)
- **Dynamic Plan Revision**: Automatic plan repair after step failures using trajectory data
- **Crash Recovery**: Full state persistence enables resuming from any point via `resume_from_plan()`
- **Strategy Pattern**: Pluggable execution modes (Standard, Scientific) without nested state machines
- **GRAG Integration**: Updates goal/current/trajectory embeddings for directional retrieval

**State Machine**:

```
IDLE → PLANNING → EXECUTING_STEP → OBSERVING_RESULT → [REVISING_PLAN] → COMPLETED
                                                      ↓
                                                   ABORTED/FAILED
```

### Request Pipeline

**Orchestration**: `command_processor.cpp` manages the full request lifecycle  
**Security**: sandbox, confirmation, and policy gates must be deterministic. Effective execution gates are `ToolRegistry` (`enable_tools`, confirmation, containment) and the tools themselves (`allow_network`, `allow_web`, `allow_file_io`, `allow_shell_exec`, path sandbox). `ConstraintChecker` remains a placeholder prefix/substring denylist and unused tool-call cap; it is not an effective security control. See `docs/improvements.md` § M0 security register.

**Pipeline Stages** (see `logs/decision_trace.jsonl`):

1. Input processing
2. Memory retrieval (GRAG with directional scoring)
3. Prompt assembly (includes available tools if enabled)
4. LLM invocation
5. Response parsing
6. Tool execution (if needed, with confirmation gates)
7. Memory update (episodic, semantic, graph)
8. Trajectory recording (for strategy learning)

### Prompt Building

**File**: `prompt_factory.cpp`

Assembles the final prompt sent to the model, including:

- System instructions
- Retrieved context from GRAG (with explainable `ScoreBreakdown`)
- Available tools (from `ToolRegistry::getAvailableTools()` when `Config::enable_tools` is true)
- User input
- Plan history hints (from `StrategyEngine` for experience reuse)

### LLM Interface

**File**: `llm_interface.cpp`

Abstracts the model backend via Plan H `InferenceClient` (`llama_cpp` default, optional `ollama`).

**Default backend**: `llama_cpp` (llama-server) when `THOTH_INFERENCE_BACKEND` is unset  
**Embedding Model**: `nomic-embed-text` (768 dimensions) via embed server / InferenceClient  
**Ollama**: retained adapter; set `THOTH_INFERENCE_BACKEND=ollama`  
**Future**: Hardware upgrade and model upgrade planned

**⚠️ Do not hardcode model-specific behavior. The interface is designed to support model upgrades without changing agent logic.**

### Strategy Engine & Trajectory Learning

**Status**: ✅ Implemented — Analyzes execution trajectories to surface reusable patterns

**Core Files**:

- `strategy_engine.cpp` / `strategy_engine.h` — Pattern detection and strategy promotion
- `trajectory_builder.cpp` / `trajectory_builder.h` — Builds semantic trajectory embeddings
- `step_metrics_repository.cpp` — Tracks tool success rates and latency

**Key Features**:

- **TrajectoryBuilder**: Summarizes last N execution steps into semantic vector `T` (currently stubbed in scoring)
- **StrategyEngine**: Analyzes trajectories to surface repeating successful patterns (e.g., `search → parse → summarize`)
- **Strategy Hints**: Informs planner to prefer high-success tools when multiple options exist

### Security & Constraints

**Status**: ✅ Implemented — Confirmation, containment, config flags, and path sandboxing are enforced at execution. `ConstraintChecker` is not an effective control.

**Core Files**:

- `tools.cpp` / `tools.h` — Registry execution choke point for containment, `enable_tools`, and confirmation
- `project_path_sandbox.h` — Resolved-path sandbox used by `code_modify` and `project_analyze`
- `constraint_checker.cpp` / `constraint_checker.h` — Placeholder prefix/substring denylist. Chat maps some tools to file/network actions; executive `TOOL` steps are labeled `tool_call`. The tool-call cap never fires because `current_call_count` is unset. Direct registry execution skips this checker.

**Key Features**:

- **Tool Confirmation System**: `requires_confirmation()` enforced across all risky operations. Model JSON `confirmed` is not authorization.
- **Registry `enable_tools`**: `ToolRegistry::executeTool` denies execution when config is unbound or `enable_tools` is false. Operator grant does not override this gate. Containment still runs first.
- **Filesystem sandbox**: `code_modify` and `project_analyze` resolve paths with `weakly_canonical` and require the result to stay inside the project root. Absolute paths, `..` components, and symbolic-link escapes are rejected.
- **Sandbox Boundaries**: `IndexManager` hard-rejects requests outside `agent_workspace/`
- **ConstraintChecker limitations**: Placeholder path prefixes and domain substrings. Not a substitute for the registry and tool gates above.
- **Shell execution**: `run_tests` and `code_modify build` require `allow_shell_exec=true` in config (default deny; enforced P1.5)
- **File I/O**: `code_modify` file operations, `project_analyze`, and `store_fact` require `allow_file_io`. File-I/O and shell permissions are independent.
- **Network**: Gmail tools require `allow_network`. `web_scrape` remains under the M0.4 destination policy.

### JSON Library

**Library**: nlohmann/json  
**Location**: `external/basic_agent/include/json.hpp`

**⚠️ Always use this library. Do not introduce a second JSON library.**

---

## Coding Conventions

### File Organization

- All new source files: `external/basic_agent/src/`
- All new headers: `external/basic_agent/include/`
- Tests: `tests/unit_tests.cpp`

### Naming Conventions

- **Files**: `snake_case` (e.g., `command_processor.cpp`)
- **Classes**: `PascalCase` (e.g., `ToolRegistry`, `EmbeddingEngine`)
- **Functions/Variables**: Follow existing patterns in the codebase

### Tool Implementations

- Must go through `ToolRegistry` — never bypass it
- JSON in, JSON out for all tool interfaces
- Register tools with descriptive names and schemas

### Dependencies

- Do not introduce new external dependencies without updating `DEPENDENCIES.md`
- Check if functionality can be implemented with existing dependencies first

### Build Verification

- Build with CMake before considering any change complete
- Run tests to verify functionality
- Check that `libbasic_agent.so` builds without errors

---

## Critical Rules — What AI Agents Should NOT Do

### 🚫 DO NOT skip the Planning / Implementation Gate

See **"Planning / Implementation Gate (Mandatory)"** above. Every change —
including checkpoint work on E2 Phase A–E, C, D, etc — requires an approved plan
and explicit go-ahead before any file is touched.

### 🚫 DO NOT modify `agent_workspace/` files directly

The memory system manages these files. Manual edits will corrupt the agent's state.

### 🚫 DO NOT add virtual methods to the Tools base class

The tool system uses a registry pattern. Adding virtual methods bypasses the registry and breaks extensibility.

### 🚫 DO NOT introduce a second JSON library

Use `nlohmann/json` at `external/basic_agent/include/json.hpp`. Multiple JSON libraries cause linking conflicts and bloat.

### 🚫 DO NOT change the `libbasic_agent.so` public interface without updating `AgentInterface.h`

The GUI depends on this interface. Breaking changes require coordinated updates to `src/AgentInterface.cpp`.

### 🚫 DO NOT delete or overwrite files in `docs/`

- `docs/master_roadmap.md` — Architectural responsibilities A–L and development sequence M0–M9
- `docs/improvements.md` — Detailed open-work register
- `docs/completed_improvements_log.md` — Historical record

These files track project progress. Append to them; do not overwrite.

### 🚫 DO NOT modify GUI files without understanding the bridge

`src/MainFrame.cpp`, `src/AgentInterface.cpp`, and `src/VisualizationFrame.cpp` interact with the core through `AgentInterface`. Changes require understanding this boundary.

### 🚫 DO NOT bypass the AddCollapsiblePane pattern (left Knowledge Base)

The left Knowledge Base sidebar must remain stable and scrollable. Never add sections there without using the `AddCollapsiblePane` helper. Observability lives in the right **tabbed notebook** (not scrolled collapsible children) — see `docs/architectural_facts.md §8`.

---

## Development Workflow

"This workflow assumes the Planning/Implementation Gate above has already been satisfied for the change in question."

### Before Making Changes

1. Read this document in full
2. Review `docs/completed_improvements_log.md` to understand what's already implemented
3. Review `docs/master_roadmap.md` for architectural sequence, then `docs/improvements.md` for planned work
4. Check `docs/architectural_facts.md` for implementation status and known issues
5. Review relevant architecture docs (`GRAG.md`, `TOOLS.md`, `PLAN.md`) if touching those systems
6. Check `logs/decision_trace.jsonl` to understand the request pipeline
7. Review existing implementations for patterns and conventions

### Making Changes

1. Locate the correct component (see Architecture section)
2. Follow coding conventions
3. If adding a tool:
  - Implement `ITool` interface
  - Register in `ToolRegistry`
  - Follow `docs/TOOLS.md v1.0` specification
  - Add `requires_confirmation()` if operation is risky
4. If modifying GRAG pipeline:
  - Verify retrieval quality with benchmarks
  - Update `retrieval_config.json` if weights change
  - Check `docs/GRAG.md` for scoring formula
5. If modifying ExecutiveController:
  - Maintain thread-safety (use `std::lock_guard`)
  - Emit events via `DecisionTraceLogger`
  - Preserve resumability (ensure state is persisted)
6. Update tests in `tests/unit_tests.cpp` if interfaces change

### After Making Changes

1. Build with CMake: `cmake --build --preset <preset>`
2. Run unit tests: `./tests/unit_tests` (or via CTest)
3. Test the GUI application to verify integration
4. Update `docs/completed_improvements_log.md` if completing a planned improvement
5. If the completed work corresponds to a phase/step in `docs/improvements.md`, update that entry's status marker (✅ / 🔶 / 📋) and add a one-line pointer to the `completed_improvements_log.md` entry or date — e.g. "✅ 2026-07-05 — see `completed_improvements_log.md`". Do not delete the original spec text; the status marker + pointer is enough. `improvements.md` should always reflect current reality, not just plans.
6. Preserve MIT license headers in all modified files

---

## Reference Files

### Architecture & Design

- **GRAG Specification**: `docs/GRAG.md` — Complete GRAG architecture and scoring formula
- **Tool System Spec**: `docs/TOOLS.md` — Tool contract and implementation requirements
- **Planning Architecture**: `docs/PLAN.md` — ExecutiveController design principles
- **Project Overview**: `docs/README.md` — High-level system description
- **Architectural Facts**: `docs/architectural_facts.md` — Implementation status and audit results

### Build & Configuration

- **Build Configuration**: `CMakeLists.txt`, `CMakePresets.json`
- **Dependencies**: `DEPENDENCIES.md`
- **Retrieval Config**: workspace `retrieval_config.json` (see `docs/GRAG.md` §8.5–§8.6) — G1e seed in `docker/experiment/retrieval_config.json`

### Tracking & Logs

- **Architectural Roadmap**: `docs/master_roadmap.md` — Responsibilities A–L and development sequence M0–M9
- **Open-Work Register**: `docs/improvements.md` — Detailed upcoming work, findings, and deferred items
- **Completed Work**: `docs/completed_improvements_log.md` — **Authoritative source of truth for completed features**
- **Benchmark Results**: `docs/benchmark_results.md` — Auto-archived performance metrics
- **Pipeline Trace**: `logs/decision_trace.jsonl` — Agent behavior & state transitions (managed by `DecisionTraceLogger`)
- **GRAG Metrics**: `logs/grag_benchmark.jsonl` — Retrieval math performance monitoring

### Core Implementation

- **Core Agent Library**: `external/basic_agent/src/`, `external/basic_agent/include/`
- **GUI Bridge**: `src/AgentInterface.cpp` — Interface between GUI and core library

---

## Current System Status

### ✅ Fully Implemented

- GRAG retrieval with directional scoring and graph memory
- ExecutiveController with thread-safety and crash recovery
- Dynamic planning and plan revision
- Reflection replan loop (verified via `testReflectionLoop`)
- Plan history reuse with observability events
- 9-tool system; M0.3 made confirmation an in-process operator grant. Model JSON `confirmed` is not authorization. HTTP confirmation stays fail-closed. M0.5 enforces `enable_tools` at registry execution, remaining operation flags, and a resolved-path sandbox for `code_modify` and `project_analyze`.
- `allow_shell_exec` config gate on shell-backed tools
- FactStore for structured knowledge
- Strategy Engine and trajectory learning infrastructure
- Scientific execution mode
- Memory pruning (hot-tier auto-archive + GUI session trim)
- Memory consolidation M1–M4 (warm tier, age policy, `/prune` admin API, range restore)
- Sandbox boundaries; M0 must establish deterministic security enforcement independent of model judgment
- E2 evaluation kernel + Phases A–E (Phase E v0.1 certified — see `docs/phases/PHASE_E_COMPLETE.md`)
- C6 Phase 3 longitudinal analyzer, operator guide, and fixtures (`94012a4`). No official C6.3 window was collected
- C6.4 v1.0 prospective protocol locked 2026-09-27 (`docs/C6_phase4_protocol.md`). Phases 1 and 3–7 machinery are on `main`. Phase 8 is not approved. No authoritative stratum has been run. No official window is open. Historical log entries retain their commit-time “not merged” wording.
- TCB mandatory sequence through TCB4 (2026-07-23). TCB5/TCB6 remain optional
- ALP attachment lifecycle A–F (2026-07-26). **ALP1 CERTIFIED — 2026-09-27** against product baseline `e5d5e24` and Engine `a308ef4` (`docs/ATTACHMENT_LIFECYCLE_PROTOCOL.md` § ALP1 Certification Record). ALP-G **G3** remains **VERIFIED**. **G2b — SUPERSEDED/CLOSED** and was not marked PASS. The obsolete manual procedure was not executed.
- CSG-B B.1–B.4, including manual acceptance 2026-09-13
- Container plans A–N as recorded in `docs/docker_roadmap.md` (Plan L3 bind profile stays deferred)
- Decision Tape on committed engine events, including idle and live chat ownership (`de6811b`, 2026-09-25)
- Shared text-generation budget of 900 seconds, deployed to the Docker Engine image 2026-09-16 (`THOTH_LLM_TIMEOUT_SECONDS`)
- **Dense query-only retrieval default (deployed, 2026-12-18).** Retrieval without an explicit `retrieval_mode` ranks by query cosine only. `goal_directed` (GRAG) and `requirement_directed` are explicit opt-ins. Engine `3dfb6eb` / parent `19500d8` deployed to the Docker Engine image; production embedding capacity increased to 2048 tokens (`1c0c1ee`, `-c 2048 -b 2048 -ub 2048`) and verified. Live Stage 0 / Stage E results are accepted as sanitized-evidence baselines. Rank-stage scoring is A0-equivalent; whole retrieval is not (`docs/GRAG.md` §8.10). GRAG research is paused; sealed Panel F results (P1 and P2 FAIL) are preserved.
- **2026-12-18 test & UTF-8 repairs (published).** Seven-runner PR-gate workspace isolation and fail-closed reset (`8e30ec5`), TC-03 dense retrieval contract + docs (`8117043`), fail-closed C5 robustness harness with scripted `experience_eval`/`experience_skeleton` mocks and negative-control proof (engine `7706b21` / parent `17fb07e`), and UTF-8 evidence preservation with malformed-byte replacement (engine `75cc951` / parent `d5d48d2`). Offline PR gate passed **127/127** (including the separately uncommitted `copied_index` test) under read-only host protection and a private network namespace. The `copied_index` implementation is now published as parent `07ede68`; the earlier local 127/127 gate had counted that then-uncommitted test. UTF-8 code is present on DEV candidate image `thoth-engine:m06-candidate`; the empty DEV corpus required no reindex. See `docs/completed_improvements_log.md`.
- Goal banner **Run**: explicit start or restart of an executive plan for the displayed session goal. **Send** stays chat-only
- **Section A initial pass (2026-12-30, published).** Efficiency repairs reduced representative three-step embedding calls from 10 to 4 and representative default 2-step generation calls from 4 to 3. Details: `docs/master_roadmap.md` §A and `docs/completed_improvements_log.md` 2026-12-29/30. F lifecycle measurement is complete with the F.1 read-only projection, F.2 evaluation telemetry, F.3 embedding-request telemetry, F.4.1 measurement integrity, F.4.2 remaining generation telemetry, F.4.3 read-only lifecycle assembly, F.5.1, F.5.2, F.5.3, and F.5.4; incremental scoring has not started and the scoring contract remains undecided.
- GUI restoration **R6 CLOSED** 2026-09-27. R6-04 Plan Execution goal restore was the remaining live check (`docs/GUI_RESTORATION_PROTOCOL.md` § Phase R6 Closeout). Optional R3 and R4 GUI sign-off remain open. The R6 closeout did not itself certify ALP1. ALP1 was certified later on 2026-09-27.
- **Architectural M0 initial security baseline (2027-01-01).** M0.1–M0.7 complete. DEV Engine currently runs repaired candidate `thoth-engine:m06-candidate` (`sha256:280a517a8799eb2d691fa687321db82e7141ebd65ff33fd2508899d89003a352`) with parent `89f8d48` / engine `fc2115f`. Recreating from the old `thoth-engine:local` tag would revert the M0.2–M0.5 repairs. Live loopback containment used six exclusion probes. Offline **163/163** remains the M0.3–M0.5 enforcement evidence. Deferred limitations remain outstanding: live Docker permission enforcement, `/config` observability, firewall/router audit, and backup restoration testing. `ConstraintChecker` remains a placeholder. See `docs/completed_improvements_log.md` and `docs/improvements.md`.

### 🔬 Prototype / Partial

- Trajectory retrieval: G1d DROP for positive weights (close-out production `w_t=0.0` on 2026-07-18) then **G1e KEEP** 2026-07-19 — current production `w_t=-0.05` (see `plan_reuse_tuning.md`, `G1E_POLARITY_PROTOCOL.md`). Magnitude tuning remains paused.
- E2 episodic learning eval: Phase E v0.1 certified for `n=3_strict_trio` with **no measurable lift** (`mean_episodic_lift = 0.0`); generalization and Zenodo V3 stay paused until B1 (see `docs/phases/PHASE_E_COMPLETE.md`).

### ⏳ Genuinely unfinished (not the same as deferred)

- **Architectural M1 cognitive lifecycle scoring:** Next active development milestone. Incremental scoring has not started; the scoring contract remains undecided. F measurement is complete and is the observation input.
- **Missing implementation:** LLM step cancellation after a soft timeout. The 900-second budget is deployed. `std::async` still joins the timed-out step before `STEP_FAILED` (timeout Phase B, recorded 2026-09-16).
- **Goal wall-clock scheduling budget:** optional `goal_wall_clock_budget_ms` / `THOTH_GOAL_WALL_CLOCK_BUDGET_SECONDS` (default **0** = off). When enabled, `ExecutiveController` gates **new** work after `now - goal_started_at_ms` reaches the budget (dispatch, prefetch, revision, continuation planning, resume) and terminates with `ABORTED` plus durable `abort_reason` (`goal_wall_clock_budget_exhausted` or `goal_wall_clock_budget_timing_unavailable`). This is resource exhaustion, not cognitive `FAILED`. **Active** inference/retrieval may still overshoot because cancellation remains unimplemented (timeout Phase B above).
- **Missing verification:** Optional R3 and R4 GUI sign-off remain open (`docs/GUI_RESTORATION_PROTOCOL.md`). GUI restoration R6 is **CLOSED** (2026-09-27). ALP1 is **CERTIFIED** (2026-09-27). G3 remains **VERIFIED**. G2b remains **SUPERSEDED/CLOSED**.
- **Research awaiting an owner decision:** B1 publication suite is a candidate awaiting freeze (`docs/B1_PROTOCOL.md`). E3 SCR harness is specified and not built. Memory-track M5 vector-store benchmark scaffold is not built. G1e further magnitude probes stay paused. C6.4 Phase 1 is implemented. Phases 3–7 machinery are on `main`. Phase 8 is not approved and no official window is open. Architectural M1 incremental scoring has not started; the scoring contract remains undecided.
- **Small product gap:** File → Export Session shows an unimplemented menu message.
- **UTF-8 engine deployment & deferred retrieval/test items (2026-12-18):** UTF-8 evidence preservation (engine `75cc951` / parent `d5d48d2`) is present on DEV candidate image `thoth-engine:m06-candidate`. The DEV corpus was empty; no reindex was required. Host indexed corpora remain a separate store. Deferred: TC-05 fallback (`chatRetrievalDiagnosticsPresent` GRAG-only filter), scope-filter oversampling in `IndexManager::retrieveChunks` (`docs/GRAG.md` §8.10), remaining text truncation sites and ASCII-only minimum-content filter, unverified timing hypothesis on `thoth-core-tests`/`thoth-egar-stage2-slice-c-tests` network isolation speedup, robustness `/tmp/*.db-{wal,shm}` side-file cleanup, dense plan-step observability gap (`goal_present=true` / `goal_source="none"`), and trajectory `basic_agent_git_sha` `"unknown"` under isolated project root.

### 🔮 Deferred / out of scope (do not treat as active work)

- **CSG-A automatic chat retrieval across restart.** Investigated 2026-09-13. Automatic restoration would require an Engine refactor outside that stage. It is deferred. The supported path is the goal-banner **Run** button (`docs/CHAT_SESSION_GOAL_PROTOCOL.md`).
- Hierarchical subgoal trees (roadmap Step 4.4). Single root goal embedding remains the scorer input.
- F1–F8 until an owner promotion record exists. Prospective evidence is C6.4 v1.0 (`docs/C6_phase4_protocol.md`). The C6.3-04 text remains the historical gate.
- `EngineRuntime::submitGoalAsync()` (F+1) and SSE event replay.
- Plan L3 `compose.dev-rag.yml`.
- GUI integration Phase 12B and Phase 13+ (draft placeholders).
- DWP document-revision editor. ALP revisions on ingest exist. The editor workflow was never locked.
- `code_modify` `apply_diff` and `StepType::NODE` execution. Both are intentional stubs.
- Self-building Phase 5 (build/revert automation) until the owner schedules it.
- Zenodo V3 until B1 freeze and pinned publication runs.

### 🚫 Stub / Not Implemented (intentionally unscheduled)

- `code_modify` tool's `apply_diff` operation (prototype error only; see Deferred above)
- `WorkflowEngine::executeNode` returns "NODE execution not yet implemented" and tests rely on that failure

---

## Questions or Clarifications?

If you're unsure about any architectural decision or coding convention:

1. Refer to `docs/completed_improvements_log.md` for what's actually implemented
2. Check `docs/master_roadmap.md` for architectural sequence and `docs/improvements.md` for open work
3. Check `docs/architectural_facts.md` for implementation status and known issues
4. Review relevant architecture docs (`GRAG.md`, `TOOLS.md`, `PLAN.md`)
5. Refer to existing implementations in `external/basic_agent/src/` for patterns and precedents

The codebase is the source of truth, but `docs/completed_improvements_log.md` is the authoritative record of completed work.

**When in doubt, ask before making breaking changes.**
