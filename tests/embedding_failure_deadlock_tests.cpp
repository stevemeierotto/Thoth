/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EMBEDDING_FAILED must not deadlock under ExecutiveController::mutex_
 *
 * Each CTest case runs in a fresh process.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "../external/basic_agent/include/config.h"
#include "../external/basic_agent/include/executive_controller.h"
#include "../external/basic_agent/include/index_manager.h"
#include "../external/basic_agent/include/iplanner.h"
#include "../external/basic_agent/include/memory.h"
#include "../external/basic_agent/include/mock_inference_client.h"
#include "../external/basic_agent/include/plan.h"
#include "../external/basic_agent/include/rag.h"
#include "../external/basic_agent/include/tools.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<int> g_create_plan_calls{0};

void fail(const std::string& message) {
    std::cerr << message << "\n";
}

PlanStep toolStep() {
    PlanStep step;
    step.step_id = "tool-1";
    step.description = "noop tool";
    step.type = StepType::TOOL;
    step.payload = {{"tool", "web_scrape"}};
    step.failure_policy.max_retries = 0;
    step.failure_policy.revise_plan_on_failure = false;
    return step;
}

class CountingPlanner : public IPlanner {
public:
    Plan create_plan(const std::string& goal) override {
        g_create_plan_calls.fetch_add(1);
        Plan plan;
        plan.plan_id = "live-plan";
        plan.goal = goal;
        plan.status = PlanStatus::ACTIVE;
        plan.steps.push_back(toolStep());
        return plan;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
};

class ProbeTool : public ITool {
public:
    std::string name() const override { return "web_scrape"; }
    std::string description() const override { return "probe"; }
    nlohmann::json input_schema() const override {
        return {{"type", "object"}, {"additionalProperties", true}};
    }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        return {{"status", "success"}};
    }
};

std::unique_ptr<Thoth::MockInferenceClient> makeFailingEmbedClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [](const Thoth::InferenceEmbedRequest&) {
        Thoth::InferenceEmbedResult r;
        r.ok = false;
        r.error = "mock_embed_fail";
        return r;
    };
    return client;
}

std::unique_ptr<Thoth::MockInferenceClient> makeHealthyEmbedClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
        Thoth::InferenceEmbedResult r;
        r.ok = true;
        r.embeddings.assign(req.inputs.size(), std::vector<float>(768, 0.1f));
        return r;
    };
    return client;
}

struct EventRecord {
    EventType type;
    nlohmann::json metadata;
};

struct Harness {
    std::filesystem::path dir;
    std::unique_ptr<Config> config;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::shared_ptr<ToolRegistry> registry;
    std::shared_ptr<CountingPlanner> planner;
    std::unique_ptr<Thoth::ExecutiveController> controller;
    std::mutex event_mu;
    std::vector<EventRecord> events;

    Harness(const std::string& label, bool failing_embed) {
        unsetenv("THOTH_EMBED_STRICT");
        dir = std::filesystem::temp_directory_path() / "thoth_embed_deadlock" / label;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
        setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);

        config = std::make_unique<Config>();
        config->database_path = (dir / "memory.db").string();
        memory = std::make_shared<Memory>(*config);

        auto engine = std::make_unique<EmbeddingEngine>(
            EmbeddingEngine::Method::External, config.get());
        if (failing_embed) {
            engine->setInferenceClientForTests(makeFailingEmbedClient());
        } else {
            engine->setInferenceClientForTests(makeHealthyEmbedClient());
        }
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), config.get(), memory.get());

        registry = std::make_shared<ToolRegistry>();
        registry->registerTool(std::make_unique<ProbeTool>());
        planner = std::make_shared<CountingPlanner>();
        controller = std::make_unique<Thoth::ExecutiveController>(
            planner, registry, rag, memory);
        controller->set_max_reflections(0);
        controller->set_event_callback([this](const ControllerEvent& event) {
            std::lock_guard<std::mutex> lock(event_mu);
            events.push_back({event.type, event.metadata});
        });
    }

    ~Harness() {
        controller.reset();
        rag.reset();
        index.reset();
        memory.reset();
        std::filesystem::remove_all(dir);
    }

    std::vector<EventRecord> snapshot() {
        std::lock_guard<std::mutex> lock(event_mu);
        return events;
    }

    void clearEvents() {
        std::lock_guard<std::mutex> lock(event_mu);
        events.clear();
    }

    bool waitFor(EventType type, std::chrono::milliseconds budget) {
        const auto deadline = std::chrono::steady_clock::now() + budget;
        while (std::chrono::steady_clock::now() < deadline) {
            for (const auto& ev : snapshot()) {
                if (ev.type == type) {
                    return true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        for (const auto& ev : snapshot()) {
            if (ev.type == type) {
                return true;
            }
        }
        return false;
    }

    int countType(EventType type) {
        int n = 0;
        for (const auto& ev : snapshot()) {
            if (ev.type == type) {
                ++n;
            }
        }
        return n;
    }

    bool embeddingFailedHasType(const std::string& kind) {
        for (const auto& ev : snapshot()) {
            if (ev.type == EventType::EMBEDDING_FAILED
                && ev.metadata.value("type", "") == kind
                && ev.metadata.contains("input")) {
                return true;
            }
        }
        return false;
    }

    bool embeddingFailedBeforePlanCreated() {
        int fail_idx = -1;
        int plan_idx = -1;
        const auto snap = snapshot();
        for (int i = 0; i < static_cast<int>(snap.size()); ++i) {
            if (fail_idx < 0 && snap[static_cast<std::size_t>(i)].type == EventType::EMBEDDING_FAILED) {
                fail_idx = i;
            }
            if (plan_idx < 0 && snap[static_cast<std::size_t>(i)].type == EventType::PLAN_CREATED) {
                plan_idx = i;
            }
        }
        return fail_idx >= 0 && plan_idx >= 0 && fail_idx < plan_idx;
    }

    bool stateEmbeddingFailedAfterStepCompleted() {
        int step_idx = -1;
        int state_fail_idx = -1;
        const auto snap = snapshot();
        for (int i = 0; i < static_cast<int>(snap.size()); ++i) {
            const auto& ev = snap[static_cast<std::size_t>(i)];
            if (step_idx < 0 && ev.type == EventType::STEP_COMPLETED) {
                step_idx = i;
            }
            if (ev.type == EventType::EMBEDDING_FAILED
                && ev.metadata.value("type", "") == "state"
                && ev.metadata.contains("input")) {
                // Prefer a failure after STEP_COMPLETED when both exist.
                if (step_idx >= 0 && i > step_idx) {
                    state_fail_idx = i;
                    break;
                }
                if (state_fail_idx < 0) {
                    state_fail_idx = i;
                }
            }
        }
        return step_idx >= 0 && state_fail_idx >= 0 && state_fail_idx > step_idx;
    }
};

bool waitUntilNotRunning(Thoth::ExecutiveController& controller,
                         std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        if (!controller.is_running()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return !controller.is_running();
}

bool testFailEmbedLivePlanProgress() {
    Harness harness("live_fail", true);
    g_create_plan_calls.store(0);
    const auto start = std::chrono::steady_clock::now();
    const std::string accepted = harness.controller->execute_goal("diagnose bootloader failure");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (accepted.rfind("GOAL ACCEPTED:", 0) != 0) {
        fail("live_fail: execute_goal did not accept: " + accepted);
        return false;
    }
    if (elapsed > std::chrono::seconds(2)) {
        fail("live_fail: planning blocked too long (possible deadlock)");
        return false;
    }
    if (!harness.waitFor(EventType::PLAN_CREATED, std::chrono::seconds(2))) {
        fail("live_fail: PLAN_CREATED not observed");
        return false;
    }
    if (harness.countType(EventType::EMBEDDING_FAILED) < 1
        || !harness.embeddingFailedHasType("goal")) {
        fail("live_fail: EMBEDDING_FAILED observability missing");
        return false;
    }
    if (!harness.embeddingFailedBeforePlanCreated()) {
        fail("live_fail: EMBEDDING_FAILED should precede PLAN_CREATED");
        return false;
    }
    if (g_create_plan_calls.load() != 1) {
        fail("live_fail: expected one live create_plan");
        return false;
    }
    (void)waitUntilNotRunning(*harness.controller, std::chrono::seconds(5));
    return true;
}

bool testHealthyEmbedNoFailureEvent() {
    Harness harness("healthy", false);
    g_create_plan_calls.store(0);
    const std::string accepted = harness.controller->execute_goal("healthy embed goal");
    if (accepted.rfind("GOAL ACCEPTED:", 0) != 0) {
        fail("healthy: execute_goal did not accept: " + accepted);
        return false;
    }
    if (!harness.waitFor(EventType::PLAN_CREATED, std::chrono::seconds(2))) {
        fail("healthy: PLAN_CREATED not observed");
        return false;
    }
    if (harness.countType(EventType::EMBEDDING_FAILED) != 0) {
        fail("healthy: unexpected EMBEDDING_FAILED");
        return false;
    }
    (void)waitUntilNotRunning(*harness.controller, std::chrono::seconds(5));
    return true;
}

bool testFailEmbedResumeFromPlan() {
    Harness harness("resume_fail", true);
    Plan plan;
    plan.plan_id = "resume-plan";
    plan.goal = "resume with failed embed";
    plan.status = PlanStatus::ACTIVE;
    plan.steps.push_back(toolStep());
    plan.steps[0].status = StepStatus::PENDING;

    const auto start = std::chrono::steady_clock::now();
    harness.controller->resume_from_plan(plan);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (elapsed > std::chrono::seconds(2)) {
        fail("resume_fail: resume blocked too long (possible deadlock)");
        return false;
    }
    if (!harness.waitFor(EventType::EMBEDDING_FAILED, std::chrono::seconds(2))) {
        fail("resume_fail: EMBEDDING_FAILED not observed");
        return false;
    }
    if (!harness.embeddingFailedHasType("goal") && !harness.embeddingFailedHasType("state")) {
        fail("resume_fail: EMBEDDING_FAILED metadata incomplete");
        return false;
    }
    (void)waitUntilNotRunning(*harness.controller, std::chrono::seconds(5));
    return true;
}

bool testFailEmbedPublicCurrentWrapper() {
    Harness harness("current_fail", true);
    {
        // Seed a goal so state embedding has content to hash.
        Plan plan;
        plan.plan_id = "seed";
        plan.goal = "state embed probe";
        plan.status = PlanStatus::ACTIVE;
        plan.steps.push_back(toolStep());
        harness.controller->resume_from_plan(plan);
        (void)waitUntilNotRunning(*harness.controller, std::chrono::seconds(5));
    }
    harness.clearEvents();
    const auto start = std::chrono::steady_clock::now();
    harness.controller->update_current_embedding();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (elapsed > std::chrono::seconds(2)) {
        fail("current_fail: update_current_embedding blocked too long");
        return false;
    }
    if (!harness.waitFor(EventType::EMBEDDING_FAILED, std::chrono::milliseconds(500))) {
        fail("current_fail: EMBEDDING_FAILED not observed from public wrapper");
        return false;
    }
    if (!harness.embeddingFailedHasType("state")) {
        fail("current_fail: expected state EMBEDDING_FAILED");
        return false;
    }
    return true;
}

bool testFailEmbedPublicGoalWrapper() {
    Harness harness("goal_fail", true);
    harness.clearEvents();
    const auto start = std::chrono::steady_clock::now();
    harness.controller->update_goal_embedding("goal embed probe");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (elapsed > std::chrono::seconds(2)) {
        fail("goal_fail: update_goal_embedding blocked too long");
        return false;
    }
    if (!harness.waitFor(EventType::EMBEDDING_FAILED, std::chrono::milliseconds(500))) {
        fail("goal_fail: EMBEDDING_FAILED not observed from public wrapper");
        return false;
    }
    if (!harness.embeddingFailedHasType("goal")) {
        fail("goal_fail: expected goal EMBEDDING_FAILED");
        return false;
    }
    // Soft failure: empty goal embedding, no abort.
    if (!harness.controller->get_goal_embedding().empty()) {
        fail("goal_fail: failed embed should leave goal embedding empty");
        return false;
    }
    return true;
}

bool testFailEmbedHandleStepCompletion() {
    Harness harness("step_fail", true);
    g_create_plan_calls.store(0);
    const auto start = std::chrono::steady_clock::now();
    const std::string accepted = harness.controller->execute_goal("step completion embed fail");
    if (accepted.rfind("GOAL ACCEPTED:", 0) != 0) {
        fail("step_fail: execute_goal did not accept: " + accepted);
        return false;
    }
    if (!harness.waitFor(EventType::STEP_COMPLETED, std::chrono::seconds(5))) {
        fail("step_fail: STEP_COMPLETED not observed (possible deadlock before step path)");
        return false;
    }
    // handle_step_completion should emit state EMBEDDING_FAILED after STEP_COMPLETED
    // without nested-locking under mutex_.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < deadline) {
        if (harness.stateEmbeddingFailedAfterStepCompleted()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!harness.stateEmbeddingFailedAfterStepCompleted()) {
        fail("step_fail: state EMBEDDING_FAILED after STEP_COMPLETED missing");
        return false;
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (elapsed > std::chrono::seconds(8)) {
        fail("step_fail: run blocked too long (possible deadlock on step path)");
        return false;
    }
    if (!waitUntilNotRunning(*harness.controller, std::chrono::seconds(5))) {
        fail("step_fail: controller still running");
        return false;
    }
    return true;
}

#if 0  // Deferred to fixed-plan verification — preserve for later enablement.
#include "../external/basic_agent/include/fixed_plan_run.h"

Plan makeTwoStepFixedPlan(const std::string& goal) {
    Plan plan;
    plan.plan_id = "fixed-plan-experimental";
    plan.goal = goal;
    plan.status = PlanStatus::ACTIVE;
    plan.current_index = 0;
    plan.reflection_pending = false;

    PlanStep retrieval;
    retrieval.step_id = "retrieve-context";
    retrieval.description = "Retrieve";
    retrieval.type = StepType::RETRIEVAL;
    retrieval.payload = {{"query", "bootloader failure"}, {"top_k", 5}};
    retrieval.failure_policy.max_retries = 0;
    retrieval.failure_policy.revise_plan_on_failure = false;

    PlanStep llm;
    llm.step_id = "synthesize";
    llm.description = "Summarize findings";
    llm.type = StepType::LLM;
    llm.depends_on = {"retrieve-context"};
    llm.payload = {{"prompt", "Summarize findings"}};
    llm.failure_policy.max_retries = 0;
    llm.failure_policy.revise_plan_on_failure = false;

    plan.steps = {retrieval, llm};
    return plan;
}

bool testFailEmbedFixedPlan() {
    Harness harness("fixed_fail", true);
    g_create_plan_calls.store(0);
    const std::string goal = "diagnose bootloader failure";
    Plan fixed = makeTwoStepFixedPlan(goal);
    std::string validate_error;
    if (!Thoth::validateFixedExperimentalPlan(fixed, goal, validate_error)) {
        fail("fixed_fail: fixture invalid: " + validate_error);
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    const std::string accepted =
        harness.controller->execute_goal(goal, {}, "", {}, &fixed);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    if (accepted.rfind("GOAL ACCEPTED:", 0) != 0) {
        fail("fixed_fail: execute_goal did not accept: " + accepted);
        return false;
    }
    if (elapsed > std::chrono::seconds(2)) {
        fail("fixed_fail: planning blocked too long (possible deadlock)");
        return false;
    }
    if (!harness.waitFor(EventType::PLAN_CREATED, std::chrono::seconds(2))) {
        fail("fixed_fail: PLAN_CREATED not observed");
        return false;
    }
    if (g_create_plan_calls.load() != 0) {
        fail("fixed_fail: live planner was invoked");
        return false;
    }
    bool fixed_meta = false;
    for (const auto& ev : harness.snapshot()) {
        if (ev.type == EventType::PLAN_CREATED && ev.metadata.value("fixed_plan", false)) {
            fixed_meta = true;
            break;
        }
    }
    if (!fixed_meta) {
        fail("fixed_fail: PLAN_CREATED missing fixed_plan metadata");
        return false;
    }
    if (harness.countType(EventType::EMBEDDING_FAILED) < 1) {
        fail("fixed_fail: expected EMBEDDING_FAILED");
        return false;
    }
    if (!harness.embeddingFailedBeforePlanCreated()) {
        fail("fixed_fail: EMBEDDING_FAILED should precede PLAN_CREATED");
        return false;
    }
    (void)waitUntilNotRunning(*harness.controller, std::chrono::seconds(5));
    return true;
}
#endif

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: thoth-embedding-failure-deadlock-tests "
                     "<live_fail|healthy|resume_fail|current_fail|goal_fail|step_fail>\n";
        return 2;
    }
    const std::string id = argv[1];
    bool ok = false;
    if (id == "live_fail") ok = testFailEmbedLivePlanProgress();
    else if (id == "healthy") ok = testHealthyEmbedNoFailureEvent();
    else if (id == "resume_fail") ok = testFailEmbedResumeFromPlan();
    else if (id == "current_fail") ok = testFailEmbedPublicCurrentWrapper();
    else if (id == "goal_fail") ok = testFailEmbedPublicGoalWrapper();
    else if (id == "step_fail") ok = testFailEmbedHandleStepCompletion();
    else if (id == "fixed_fail") {
        std::cerr << "fixed_fail deferred to fixed-plan verification\n";
        return 2;
    } else {
        std::cerr << "unknown case: " << id << "\n";
        return 2;
    }
    return ok ? 0 : 1;
}
