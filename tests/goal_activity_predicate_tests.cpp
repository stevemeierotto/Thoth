/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — goal-activity predicates (TC-04 routing repair)
 *
 * Chat routing treats any non-IDLE state, a running loop, or synchronous goal
 * work as goal context. Manual consolidation / rehydrate are blocked only while
 * goal processing is in progress. Each case pins a window in which the
 * controller reports IDLE (or a terminal state) without timing assumptions.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "basic_agent_plugin.h"
#include "command_processor.h"
#include "config.h"
#include "consolidation_api.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "iexecution_mode.h"
#include "index_manager.h"
#include "iplanner.h"
#include "itool.h"
#include "llm_interface.h"
#include "memory.h"
#include "plan.h"
#include "rag.h"
#include "restore_api.h"
#include "standard_execution_mode.h"
#include "tools.h"

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using Thoth::ControllerState;
using Thoth::ExecutiveController;

namespace {

const char* kGoalGuardPrefix = "Goal in progress.";

fs::path g_root;

void fail(const std::string& message) {
    std::cerr << "FAIL: " << message << "\n";
}

class OkTool : public ITool {
public:
    explicit OkTool(std::string name) : name_(std::move(name)) {}
    std::string name() const override { return name_; }
    std::string description() const override { return "goal activity probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        return {{"status", "success"}, {"data", {{"probe", true}}}};
    }

private:
    std::string name_;
};

PlanStep toolStep(const std::string& id, StepStatus status,
                  std::vector<std::string> depends_on = {}) {
    PlanStep step;
    step.step_id = id;
    step.description = id;
    step.type = StepType::TOOL;
    step.payload = {{"tool", "activity_ok"}};
    step.status = status;
    step.depends_on = std::move(depends_on);
    step.failure_policy.max_retries = 0;
    return step;
}

/** Planner whose create_plan runs an optional probe on the calling thread. */
class ProbePlanner : public IPlanner {
public:
    Plan plan;
    std::function<void()> probe;
    bool throw_on_create = false;
    int calls = 0;
    std::mutex mu;

    Plan create_plan(const std::string&) override {
        {
            std::lock_guard<std::mutex> lock(mu);
            ++calls;
        }
        if (probe) probe();
        if (throw_on_create) throw std::runtime_error("goal activity planner failure");
        return plan;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
    int callCount() {
        std::lock_guard<std::mutex> lock(mu);
        return calls;
    }
};

/**
 * Holds the loop thread at the first iteration where step 1 has succeeded and
 * step 2 is still pending (state IDLE, loop running), then delegates to the
 * standard mode. Uses the public execution-mode seam only.
 */
struct GateState {
    std::mutex mu;
    std::condition_variable cv;
    bool paused = false;
    bool released = false;
    bool release_timed_out = false;
};

class BetweenStepsGate : public Thoth::IExecutionMode {
public:
    explicit BetweenStepsGate(std::shared_ptr<GateState> gate) : gate_(std::move(gate)) {}

    void execute_step(ExecutiveController& controller) override {
        if (!fired_ && controller.get_state() == ControllerState::IDLE) {
            const Plan plan = controller.get_current_plan();
            if (plan.steps.size() == 2 && plan.steps[0].status == StepStatus::SUCCESS
                && plan.steps[1].status == StepStatus::PENDING) {
                fired_ = true;
                std::unique_lock<std::mutex> lock(gate_->mu);
                gate_->paused = true;
                gate_->cv.notify_all();
                // Bounded so a regression fails instead of hanging the gate.
                if (!gate_->cv.wait_for(lock, std::chrono::seconds(20),
                                        [&] { return gate_->released; })) {
                    gate_->release_timed_out = true;
                }
            }
        }
        inner_.execute_step(controller);
    }
    std::string name() const override { return "between_steps_gate"; }

private:
    std::shared_ptr<GateState> gate_;
    Thoth::StandardExecutionMode inner_;
    bool fired_ = false;
};

bool waitFor(const std::function<bool()>& ready, std::chrono::seconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        if (ready()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return ready();
}

std::vector<nlohmann::json> routingDecisions() {
    std::vector<nlohmann::json> out;
    std::ifstream in(g_root / "workspace" / "app_log.jsonl");
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            const auto entry = nlohmann::json::parse(line);
            if (entry.value("event_name", "") == "routing_decision") {
                out.push_back(entry.value("metadata", nlohmann::json::object()));
            }
        } catch (...) {
        }
    }
    return out;
}

/** Wiring mirrors BasicAgentPlugin: shared Memory, CommandProcessor, controller. */
struct Harness {
    Config config;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::unique_ptr<RAGPipeline> rag;
    std::unique_ptr<LLMInterface> llm;
    std::shared_ptr<ToolRegistry> tools;
    std::shared_ptr<ProbePlanner> planner;
    std::shared_ptr<ExecutiveController> controller;
    std::unique_ptr<CommandProcessor> processor;
    std::string session;

    explicit Harness(const std::string& name) : session("activity-" + name) {
        const fs::path dir = g_root / name;
        fs::create_directories(dir);
        config.database_path = (dir / "memory.db").string();
        config.allow_shell_exec = false;
        memory = std::make_shared<Memory>(config);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &config);
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_unique<RAGPipeline>(std::move(engine), index.get(), &config, memory.get());
        llm = std::make_unique<LLMInterface>(LLMBackend::Ollama, &config);
        memory->configureConsolidation(nullptr, rag->engine.get());
        memory->setActiveSessionId(session);

        tools = std::make_shared<ToolRegistry>();
        tools->registerTool(std::make_unique<OkTool>("activity_ok"));
        planner = std::make_shared<ProbePlanner>();
        controller = std::make_shared<ExecutiveController>(planner, tools, nullptr, memory);
        controller->set_config(&config);
        controller->set_session_id(session);
        controller->set_max_reflections(0);

        ExecutiveController* ctrl = controller.get();
        memory->setGoalActiveChecker([ctrl]() { return ctrl->is_goal_processing(); });

        processor = std::make_unique<CommandProcessor>(*memory, *rag, *llm, &config, controller);
        processor->setInitialized(true);
        processor->set_session_id(session);
    }

    ~Harness() {
        processor.reset();
        memory->setGoalActiveChecker(nullptr);
        controller.reset();
    }

    /** Exactly one routing_decision for this turn; returns it in out. */
    bool chatTurn(const std::string& input, nlohmann::json& out, std::string& response) {
        const std::size_t before = routingDecisions().size();
        response = processor->processQuery(input);
        const auto after = routingDecisions();
        if (after.size() != before + 1) {
            fail("expected one routing_decision for \"" + input + "\", got "
                 + std::to_string(after.size() - before));
            return false;
        }
        out = after[before];
        return true;
    }

    bool consolidationGoalBlocked() {
        Thoth::ConsolidationRequest request;
        request.source = Thoth::ConsolidationSource::MANUAL;
        request.single_batch = true;
        request.requested_by = "TEST";
        const auto result = memory->runConsolidation(session, request);
        return result.blocked && result.block_reason.rfind(kGoalGuardPrefix, 0) == 0;
    }

    bool rehydrateGoalBlocked() {
        Thoth::RestoreRequest request;
        request.mode = Thoth::RestoreMode::REHYDRATE;
        request.requested_by = "TEST";
        const auto result = memory->runRestore(session, request);
        return result.blocked && result.block_reason.rfind(kGoalGuardPrefix, 0) == 0;
    }

    bool statusGoalActive() { return memory->getConsolidationStatus(session).goal_active; }
};

bool isPlanAware(const nlohmann::json& decision) {
    return decision.value("routing_mode", "") == "PLAN_AWARE"
        && decision.value("goal_active", false) == true;
}

bool isConversational(const nlohmann::json& decision) {
    return decision.value("routing_mode", "") == "CONVERSATIONAL"
        && decision.value("goal_active", true) == false;
}

/** Memory guard available: status, consolidation and rehydrate not goal-blocked. */
bool memoryOperationsAvailable(Harness& h, const std::string& label) {
    if (h.statusGoalActive()) {
        fail(label + ": consolidation status reports goal_active");
        return false;
    }
    if (h.consolidationGoalBlocked()) {
        fail(label + ": manual consolidation goal-blocked");
        return false;
    }
    if (h.rehydrateGoalBlocked()) {
        fail(label + ": rehydrate goal-blocked");
        return false;
    }
    return true;
}

bool memoryOperationsBlocked(Harness& h, const std::string& label) {
    if (!h.statusGoalActive()) {
        fail(label + ": consolidation status does not report goal_active");
        return false;
    }
    if (!h.consolidationGoalBlocked()) {
        fail(label + ": manual consolidation not goal-blocked");
        return false;
    }
    if (!h.rehydrateGoalBlocked()) {
        fail(label + ": rehydrate not goal-blocked");
        return false;
    }
    return true;
}

/** Running goal held between steps while the controller reports IDLE. */
bool testBetweenStepsIdleIsActiveGoal() {
    Harness h("between-steps");
    auto gate = std::make_shared<GateState>();
    h.controller->set_execution_mode(std::make_unique<BetweenStepsGate>(gate));

    Plan plan;
    plan.plan_id = "activity-between-plan";
    plan.goal = "goal activity between steps";
    plan.plan_origin = "model";
    plan.steps = {toolStep("first", StepStatus::PENDING),
                  toolStep("second", StepStatus::PENDING, {"first"})};
    h.planner->plan = plan;

    nlohmann::json idleTurn;
    std::string response;
    if (!h.chatTurn("What indexes does GRAG use?", idleTurn, response)) return false;
    if (!isConversational(idleTurn)) {
        fail("between-steps: pre-goal turn not CONVERSATIONAL");
        return false;
    }

    h.controller->execute_goal(plan.goal);
    {
        std::unique_lock<std::mutex> lock(gate->mu);
        if (!gate->cv.wait_for(lock, std::chrono::seconds(20), [&] { return gate->paused; })) {
            fail("between-steps: loop never reached the inter-step gap");
            return false;
        }
    }

    bool ok = true;
    if (h.controller->get_state() != ControllerState::IDLE || !h.controller->is_running()) {
        fail("between-steps: expected state IDLE with the loop running");
        ok = false;
    }
    if (!h.controller->has_active_goal() || !h.controller->is_goal_processing()) {
        fail("between-steps: predicates report no active goal");
        ok = false;
    }

    nlohmann::json gapTurn;
    if (!h.chatTurn("What indexes does GRAG use?", gapTurn, response) || !isPlanAware(gapTurn)) {
        fail("between-steps: chat turn in the gap not PLAN_AWARE");
        ok = false;
    }
    ok = memoryOperationsBlocked(h, "between-steps") && ok;

    // Chat goal detection must not pre-empt the running goal.
    nlohmann::json goalTurn;
    if (!h.chatTurn("Goal: start a different goal", goalTurn, response)) {
        ok = false;
    } else if (response.rfind("[Goal Started]", 0) == 0 || h.planner->callCount() != 1) {
        fail("between-steps: chat goal detection started a goal during the gap");
        ok = false;
    }

    {
        std::lock_guard<std::mutex> lock(gate->mu);
        gate->released = true;
    }
    gate->cv.notify_all();

    if (!waitFor([&] { return !h.controller->is_running(); }, std::chrono::seconds(20))) {
        fail("between-steps: goal did not finish after release");
        return false;
    }
    if (gate->release_timed_out) {
        fail("between-steps: gate released by timeout");
        ok = false;
    }
    if (h.controller->get_state() != ControllerState::COMPLETED) {
        fail("between-steps: goal did not complete");
        return false;
    }

    // TC-07: a completed goal keeps chat context; memory operations reopen.
    if (!h.controller->has_active_goal() || h.controller->is_goal_processing()) {
        fail("between-steps: completed-goal predicates wrong");
        ok = false;
    }
    nlohmann::json doneTurn;
    if (!h.chatTurn("What did you find?", doneTurn, response) || !isPlanAware(doneTurn)) {
        fail("between-steps: post-completion turn not PLAN_AWARE");
        ok = false;
    }
    ok = memoryOperationsAvailable(h, "between-steps completed") && ok;
    return ok;
}

/** Resumed plan with a pending reflection: successor planning runs synchronously. */
Plan pendingReflectionPlan(const std::string& id) {
    Plan plan;
    plan.plan_id = id;
    plan.goal = "goal activity resume";
    plan.plan_origin = "model";
    plan.status = PlanStatus::ACTIVE;
    plan.graph_reinforced = true;
    plan.reflection_pending = true;
    plan.history_aging_done = true;
    plan.steps = {toolStep("done", StepStatus::SUCCESS)};
    return plan;
}

bool testSynchronousResumeContinuationIsActive() {
    Harness h("resume-continuation");
    Plan successor;
    successor.plan_id = "activity-resume-successor";
    successor.plan_origin = "model";
    successor.steps = {toolStep("next", StepStatus::PENDING)};
    h.planner->plan = successor;

    const auto caller = std::this_thread::get_id();
    bool probed = false;
    bool sameThread = false;
    bool idleNotRunning = false;
    bool predicates = false;
    bool routed = false;
    bool blocked = false;
    h.planner->probe = [&]() {
        probed = true;
        sameThread = std::this_thread::get_id() == caller;
        idleNotRunning = h.controller->get_state() == ControllerState::IDLE
            && !h.controller->is_running();
        predicates = h.controller->has_active_goal() && h.controller->is_goal_processing();
        nlohmann::json turn;
        std::string response;
        routed = h.chatTurn("What did the reflection find?", turn, response) && isPlanAware(turn);
        blocked = memoryOperationsBlocked(h, "resume-continuation");
    };

    h.controller->resume_from_plan(pendingReflectionPlan("activity-resume-plan"));

    bool ok = true;
    if (!probed || !sameThread) {
        fail("resume-continuation: successor planning did not run synchronously on the caller");
        return false;
    }
    if (!idleNotRunning) {
        fail("resume-continuation: expected IDLE with no loop during successor planning");
        ok = false;
    }
    if (!predicates) {
        fail("resume-continuation: predicates report no active goal during successor planning");
        ok = false;
    }
    if (!routed) {
        fail("resume-continuation: chat turn during successor planning not PLAN_AWARE");
        ok = false;
    }
    ok = blocked && ok;
    // The successor loop owns activity from here; nothing may drop it before
    // running_ was set.
    if (!h.controller->has_active_goal()) {
        fail("resume-continuation: activity gap at loop handoff");
        ok = false;
    }
    if (!waitFor([&] { return !h.controller->is_running(); }, std::chrono::seconds(20))) {
        fail("resume-continuation: successor did not finish");
        return false;
    }
    if (h.controller->is_goal_processing()) {
        fail("resume-continuation: processing still reported after successor finished");
        ok = false;
    }
    return ok;
}

/** An exception from synchronous continuation work must release activity. */
bool testExceptionReleasesActivity() {
    Harness h("resume-exception");
    h.planner->throw_on_create = true;
    bool activeDuring = false;
    h.planner->probe = [&]() { activeDuring = h.controller->is_goal_processing(); };

    bool threw = false;
    try {
        h.controller->resume_from_plan(pendingReflectionPlan("activity-exception-plan"));
    } catch (const std::runtime_error&) {
        threw = true;
    }
    bool ok = true;
    if (!threw || !activeDuring) {
        fail("resume-exception: planner failure not observed while active");
        ok = false;
    }
    if (h.controller->is_running() || h.controller->is_goal_processing()
        || h.controller->has_active_goal()) {
        fail("resume-exception: activity not released after exception");
        ok = false;
    }
    return memoryOperationsAvailable(h, "resume-exception") && ok;
}

/** Stopped with the durable latch still set: early return before successor planning. */
bool testStoppedReflectionPendingIsNotProcessing() {
    Harness h("stopped-pending");
    Plan plan = pendingReflectionPlan("activity-stopped-plan");
    plan.graph_reinforced = false;
    h.controller->resume_from_plan(plan);

    bool ok = true;
    if (h.planner->callCount() != 0) {
        fail("stopped-pending: successor planning ran");
        ok = false;
    }
    if (!h.controller->get_current_plan().reflection_pending) {
        fail("stopped-pending: reflection_pending latch not preserved");
        ok = false;
    }
    if (h.controller->get_state() != ControllerState::IDLE || h.controller->is_running()) {
        fail("stopped-pending: expected IDLE with no loop");
        ok = false;
    }
    if (h.controller->is_goal_processing() || h.controller->has_active_goal()) {
        fail("stopped-pending: latch alone reported as goal activity");
        ok = false;
    }
    nlohmann::json turn;
    std::string response;
    if (!h.chatTurn("Anything pending?", turn, response) || !isConversational(turn)) {
        fail("stopped-pending: routing changed by the latch");
        ok = false;
    }
    return memoryOperationsAvailable(h, "stopped-pending") && ok;
}

/** Aborted plan that still carries the latch: terminal context, no processing. */
bool testAbortedReflectionPendingIsNotProcessing() {
    Harness h("aborted-pending");
    Plan plan = pendingReflectionPlan("activity-aborted-plan");
    plan.status = PlanStatus::ABORTED;
    plan.graph_reinforced = false;
    h.controller->resume_from_plan(plan);

    bool ok = true;
    if (h.controller->get_state() != ControllerState::ABORTED || h.controller->is_running()) {
        fail("aborted-pending: expected ABORTED with no loop");
        ok = false;
    }
    if (!h.controller->get_current_plan().reflection_pending) {
        fail("aborted-pending: reflection_pending latch not preserved");
        ok = false;
    }
    if (!h.controller->has_active_goal() || h.controller->is_goal_processing()) {
        fail("aborted-pending: terminal predicates wrong");
        ok = false;
    }
    nlohmann::json turn;
    std::string response;
    if (!h.chatTurn("What happened?", turn, response) || !isPlanAware(turn)) {
        fail("aborted-pending: terminal turn not PLAN_AWARE");
        ok = false;
    }
    return memoryOperationsAvailable(h, "aborted-pending") && ok;
}

/** Sets or unsets one variable; restores the prior value on scope exit. */
class ScopedEnv {
public:
    ScopedEnv(const char* name, const char* value) : name_(name) {
        const char* prior = std::getenv(name);
        had_ = prior != nullptr;
        if (had_) prior_ = prior;
        if (value) setenv(name, value, 1);
        else unsetenv(name);
    }
    ~ScopedEnv() {
        if (had_) setenv(name_, prior_.c_str(), 1);
        else unsetenv(name_);
    }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    const char* name_;
    bool had_ = false;
    std::string prior_;
};

bool startsWith(const std::string& text, const std::string& prefix) {
    return text.rfind(prefix, 0) == 0;
}

/** Plugin /prune commands go through the plugin's Memory and its installed checker. */
bool pluginMemoryBlocked(BasicAgentPlugin& plugin, const std::string& label) {
    bool ok = true;
    const std::string status = plugin.processInput("/prune status");
    if (status.find("goal_active=yes") == std::string::npos) {
        fail(label + ": /prune status: " + status);
        ok = false;
    }
    const std::string batch = plugin.processInput("/prune batch");
    if (!startsWith(batch, std::string("[Prune blocked] ") + kGoalGuardPrefix)) {
        fail(label + ": /prune batch: " + batch);
        ok = false;
    }
    const std::string rehydrate = plugin.processInput("/prune restore --rehydrate");
    if (!startsWith(rehydrate, std::string("[Restore blocked] ") + kGoalGuardPrefix)) {
        fail(label + ": /prune restore --rehydrate: " + rehydrate);
        ok = false;
    }
    return ok;
}

bool pluginMemoryAvailable(BasicAgentPlugin& plugin, const std::string& label) {
    bool ok = true;
    const std::string status = plugin.processInput("/prune status");
    if (status.find("goal_active=no") == std::string::npos) {
        fail(label + ": /prune status: " + status);
        ok = false;
    }
    const std::string batch = plugin.processInput("/prune batch");
    if (!startsWith(batch, "[Prune] ")) {
        fail(label + ": /prune batch: " + batch);
        ok = false;
    }
    const std::string rehydrate = plugin.processInput("/prune restore --rehydrate");
    if (!startsWith(rehydrate, "[Restore rehydrate] ")) {
        fail(label + ": /prune restore --rehydrate: " + rehydrate);
        ok = false;
    }
    return ok;
}

/**
 * Production wiring: BasicAgentPlugin's own Memory checker, exercised through
 * /prune, while the plugin's controller is held between steps (IDLE, loop
 * running), and again after processing has stopped.
 */
bool testPluginMemoryGuardWiring() {
    const fs::path workspace = g_root / "plugin-workspace";
    fs::create_directories(workspace);
    // Dev tier: TF-IDF embeddings and the scripted two-step plan
    // (retrieve-context -> synthesize), as in test-suite-dev.
    ScopedEnv envWorkspace("THOTH_WORKSPACE_PATH", workspace.c_str());
    ScopedEnv envDev("THOTH_TEST_SUITE_DEV", "1");
    ScopedEnv envMock("THOTH_MOCK_LLM", "true");
    ScopedEnv envIndex("THOTH_TEST_SUITE_INDEX", (workspace / "plugin.rag_index.bin").c_str());
    ScopedEnv envUnavailable("THOTH_MOCK_LLM_UNAVAILABLE", nullptr);

    const std::string session = "activity-plugin";
    BasicAgentPlugin plugin;
    plugin.setSessionId(session);

    // Retrieval fails closed on an empty index; index one owned document.
    const auto accepted = plugin.createCorpusDocument(
        "goal_activity_fixture.md",
        "# Goal activity fixture\n\nThe executive controller runs plan steps in order. "
        "Retrieval gathers context before synthesis summarizes it.\n",
        session);
    if (!accepted.contains("document") || !accepted["document"].contains("id")) {
        fail("plugin: corpus document not accepted: " + accepted.dump());
        return false;
    }
    const std::string documentId = accepted["document"]["id"].get<std::string>();
    bool indexed = false;
    waitFor([&] {
        const auto corpus = plugin.listCorpusDocuments();
        for (const auto& document : corpus.at("documents")) {
            if (document.value("id", "") != documentId) continue;
            const std::string status = document.value("status", "");
            indexed = status == "indexed";
            return indexed || status == "failed";
        }
        return false;
    }, std::chrono::seconds(30));
    if (!indexed) {
        fail("plugin: fixture document not indexed");
        return false;
    }
    plugin.setRagFiles({});

    std::atomic<bool> completed{false};
    std::atomic<bool> failed{false};
    plugin.onEvent = [&](const ControllerEvent& event) {
        if (event.type == EventType::PLAN_COMPLETED) completed.store(true);
        if (event.type == EventType::PLAN_FAILED || event.type == EventType::PLAN_ABORTED) {
            failed.store(true);
        }
    };
    auto gate = std::make_shared<GateState>();
    plugin.setExecutionModeForTests(std::make_unique<BetweenStepsGate>(gate));

    bool ok = pluginMemoryAvailable(plugin, "plugin pre-goal");

    plugin.executeGoal("Summarize the goal activity fixture");
    {
        std::unique_lock<std::mutex> lock(gate->mu);
        if (!gate->cv.wait_for(lock, std::chrono::seconds(30), [&] { return gate->paused; })) {
            fail("plugin: loop never reached the inter-step gap");
            return false;
        }
    }
    ok = pluginMemoryBlocked(plugin, "plugin between steps") && ok;

    {
        std::lock_guard<std::mutex> lock(gate->mu);
        gate->released = true;
    }
    gate->cv.notify_all();

    if (!waitFor([&] { return completed.load() || failed.load(); }, std::chrono::seconds(30))
        || !completed.load()) {
        fail("plugin: goal did not complete after release");
        return false;
    }
    if (gate->release_timed_out) {
        fail("plugin: gate released by timeout");
        ok = false;
    }
    // PLAN_COMPLETED precedes loop exit; processing ends when the loop leaves.
    if (!waitFor([&] {
            return plugin.processInput("/prune status").find("goal_active=no")
                != std::string::npos;
        }, std::chrono::seconds(30))) {
        fail("plugin: goal processing still reported after completion");
        ok = false;
    }
    ok = pluginMemoryAvailable(plugin, "plugin completed") && ok;
    return ok;
}

} // namespace

int main() {
    g_root = fs::temp_directory_path()
        / ("thoth-goal-activity-" + std::to_string(static_cast<long long>(::getpid())));
    fs::remove_all(g_root);
    fs::create_directories(g_root / "workspace");
    fs::create_directories(g_root / "logs");
    // Before any logger or file handler use: app_log.jsonl lands in this workspace.
    setenv("THOTH_WORKSPACE_PATH", (g_root / "workspace").c_str(), 1);
    setenv("THOTH_LOGS_PATH", (g_root / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM_UNAVAILABLE", "1", 1);
    setenv("THOTH_MOCK_EPISODIC", "1", 1);
    unsetenv("THOTH_MOCK_LLM");
    unsetenv("THOTH_TEST_SUITE_DEV");

    struct Case {
        const char* name;
        bool (*run)();
    };
    const Case cases[] = {
        {"between_steps_idle_is_active_goal", testBetweenStepsIdleIsActiveGoal},
        {"synchronous_resume_continuation_is_active", testSynchronousResumeContinuationIsActive},
        {"exception_releases_activity", testExceptionReleasesActivity},
        {"stopped_reflection_pending_is_not_processing", testStoppedReflectionPendingIsNotProcessing},
        {"aborted_reflection_pending_is_not_processing", testAbortedReflectionPendingIsNotProcessing},
        {"plugin_memory_guard_wiring", testPluginMemoryGuardWiring},
    };

    int failures = 0;
    for (const auto& c : cases) {
        const bool ok = c.run();
        std::cout << (ok ? "PASS " : "FAIL ") << c.name << "\n";
        if (!ok) ++failures;
    }
    fs::remove_all(g_root);
    if (failures != 0) {
        std::cerr << failures << " goal activity case(s) failed\n";
        return 1;
    }
    std::cout << "goal activity predicate tests passed\n";
    return 0;
}
