/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — cognitive-state (C) embedding reuse tests.
 *
 * ExecutiveController embeds C with the goal after planning and on resume. After a
 * successful step it embeds C again only when the state text changed or C has no
 * accepted vector. Failed attempts are still retried and reported at each step.
 * Reuse also means a transient failure can no longer discard an accepted vector.
 *
 * The progress fields in the state text are a deferred placeholder. These tests do
 * not assert their content, only how often identical text is embedded.
 *
 * Lines starting with "OBSERVED" are deterministic, so runs against two controller
 * builds can be diffed.
 *
 * Artifacts go to the CTest isolation root (thoth_isolate_test). Run through CTest.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chunkers/code_chunk.h"
#include "config.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "index_manager.h"
#include "iplanner.h"
#include "itool.h"
#include "memory.h"
#include "mock_inference_client.h"
#include "rag.h"
#include "tools.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& name) {
    if (!cond) {
        std::cerr << "FAIL: " << name << "\n";
        ++g_failures;
    } else {
        std::cout << "PASS: " << name << "\n";
    }
}

void expectCount(int actual, int expected, const std::string& name) {
    expect(actual == expected, name + " (expected " + std::to_string(expected) + ", got " +
                                   std::to_string(actual) + ")");
}

/** Isolation root from thoth_isolate_test. Empty when not run under it. */
fs::path isolatedWorkspace() {
    const char* ws = std::getenv("THOTH_WORKSPACE_PATH");
    if (!ws) {
        return {};
    }
    const fs::path path(ws);
    std::error_code ec;
    if (path.parent_path().parent_path().filename() != "test_isolation" ||
        !fs::is_directory(path, ec)) {
        return {};
    }
    return path;
}

/**
 * Hashed bag of words, so shared words mean higher cosine. Splits on punctuation so
 * the goal and state JSON differ in length and their shared words do not cancel in G - C.
 */
std::vector<float> rawVec(const std::string& text, std::size_t dim = 768) {
    std::string spaced = text;
    for (char& ch : spaced) {
        if (!std::isalnum(static_cast<unsigned char>(ch))) {
            ch = ' ';
        }
    }
    std::vector<float> vec(dim, 0.0f);
    std::istringstream words(spaced);
    std::string word;
    while (words >> word) {
        vec[std::hash<std::string>{}(word) % dim] += 1.0f;
    }
    return vec;
}

/** The vector the engine returns for `text`. */
std::vector<float> unitVec(const std::string& text) {
    std::vector<float> vec = rawVec(text);
    float norm = 0.0f;
    for (float v : vec) {
        norm += v * v;
    }
    norm = std::sqrt(norm);
    for (float& v : vec) {
        v /= norm;
    }
    return vec;
}

bool sameVec(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size() || a.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::fabs(a[i] - b[i]) > 1e-6f) {
            return false;
        }
    }
    return true;
}

bool isStateText(const std::string& text) {
    return text.find("completed_steps_summary") != std::string::npos;
}

const std::string kGoal = "Investigate cache relay failure and recover the queue";
const std::string kRevisedGoal = "Investigate cache relay failure after the queue was drained";
const std::string kQuery = "relay notes";

/** Records state embeds and injects faults by 1-based state-embed ordinal. */
struct StateEmbedLog {
    std::mutex mu;
    std::vector<std::string> state_texts;
    std::set<int> fail_calls;
    bool fail_all = false;
    std::size_t first_dim = 0;

    void reset() {
        std::lock_guard<std::mutex> lock(mu);
        state_texts.clear();
        fail_calls.clear();
        fail_all = false;
        first_dim = 0;
    }

    int count() {
        std::lock_guard<std::mutex> lock(mu);
        return static_cast<int>(state_texts.size());
    }

    std::vector<std::string> texts() {
        std::lock_guard<std::mutex> lock(mu);
        return state_texts;
    }

    Thoth::InferenceEmbedResult handle(const Thoth::InferenceEmbedRequest& req) {
        std::lock_guard<std::mutex> lock(mu);
        Thoth::InferenceEmbedResult result;
        std::size_t state_dim = 768;
        for (const auto& text : req.inputs) {
            if (!isStateText(text)) {
                continue;
            }
            state_texts.push_back(text);
            const int ordinal = static_cast<int>(state_texts.size());
            if (fail_all || fail_calls.count(ordinal) > 0) {
                result.ok = false;
                result.error = "mock_state_embed_fail";
                return result;
            }
            if (first_dim != 0 && ordinal == 1) {
                state_dim = first_dim;
            }
        }
        result.ok = true;
        for (const auto& text : req.inputs) {
            result.embeddings.push_back(rawVec(text, isStateText(text) ? state_dim : 768));
        }
        return result;
    }
};

std::atomic<int> g_tool_calls{0};
std::atomic<int> g_fail_tool_call{0};

class ProbeTool : public ITool {
  public:
    std::string name() const override {
        return "web_scrape";
    }
    std::string description() const override {
        return "probe";
    }
    nlohmann::json input_schema() const override {
        return {{"type", "object"}, {"additionalProperties", true}};
    }
    bool requires_confirmation() const override {
        return false;
    }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (++g_tool_calls == g_fail_tool_call.load()) {
            throw std::runtime_error("probe tool failure");
        }
        return {{"status", "success"}};
    }
};

PlanStep toolStep(const std::string& id, const std::string& after = "") {
    PlanStep step;
    step.step_id = id;
    step.description = "probe " + id;
    step.type = StepType::TOOL;
    step.payload = {{"tool", "web_scrape"}};
    if (!after.empty()) {
        step.depends_on = {after};
    }
    step.failure_policy.max_retries = 0;
    step.failure_policy.revise_plan_on_failure = true;
    return step;
}

Plan makePlan(const std::string& id, const std::string& goal, std::vector<PlanStep> steps) {
    Plan plan;
    plan.plan_id = id;
    plan.goal = goal;
    plan.status = PlanStatus::ACTIVE;
    plan.steps = std::move(steps);
    return plan;
}

class ScriptPlanner : public IPlanner {
  public:
    std::vector<PlanStep> steps;
    std::string revised_goal;
    int created = 0;

    Plan create_plan(const std::string& goal) override {
        return makePlan("plan-" + std::to_string(++created), goal, steps);
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        return makePlan(existing.plan_id + "-revised",
                        revised_goal.empty() ? existing.goal : revised_goal,
                        {toolStep("fresh-1"), toolStep("fresh-2", "fresh-1")});
    }
};

struct Rig {
    Config cfg;
    StateEmbedLog log;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::shared_ptr<ScriptPlanner> planner = std::make_shared<ScriptPlanner>();
    std::unique_ptr<Thoth::ExecutiveController> controller;
    std::mutex event_mu;
    int state_failures = 0;
    std::vector<nlohmann::json> diagnostics;

    explicit Rig(const fs::path& db) {
        cfg.database_path = db.string();
        memory = std::make_shared<Memory>(cfg);
        auto client = std::make_unique<Thoth::MockInferenceClient>();
        client->on_embed = [this](const Thoth::InferenceEmbedRequest& req) {
            return log.handle(req);
        };
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
        engine->setInferenceClientForTests(std::move(client));
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, memory.get());
        auto registry = std::make_shared<ToolRegistry>();
        registry->registerTool(std::make_unique<ProbeTool>());
        controller = std::make_unique<Thoth::ExecutiveController>(planner, registry, rag, memory);
        controller->set_max_reflections(0);
        controller->set_config(&cfg);
        controller->set_event_callback([this](const ControllerEvent& event) {
            std::lock_guard<std::mutex> lock(event_mu);
            if (event.type == EventType::EMBEDDING_FAILED &&
                event.metadata.value("type", "") == "state") {
                ++state_failures;
            }
        });
        rag->setEventCallback([this](const ControllerEvent& event) {
            if (event.type == EventType::RETRIEVAL_DIAGNOSTICS) {
                std::lock_guard<std::mutex> lock(event_mu);
                diagnostics.push_back(event.metadata);
            }
        });
    }

    ~Rig() {
        controller.reset();
    }

    void begin() {
        log.reset();
        g_tool_calls = 0;
        g_fail_tool_call = 0;
        std::lock_guard<std::mutex> lock(event_mu);
        state_failures = 0;
        diagnostics.clear();
    }

    int stateFailures() {
        std::lock_guard<std::mutex> lock(event_mu);
        return state_failures;
    }

    void finish(const std::string& name) {
        for (int i = 0; i < 1500; ++i) {
            if (controller->get_current_plan().status == PlanStatus::COMPLETED &&
                !controller->is_running()) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        expect(controller->get_current_plan().status == PlanStatus::COMPLETED,
               name + ": plan completed");
    }
};

std::vector<PlanStep> threeSteps() {
    return {toolStep("s1"), toolStep("s2", "s1"), toolStep("s3", "s2")};
}

void testHealthyAndRetries(const fs::path& ws) {
    Rig rig(ws / "retries.db");
    rig.planner->steps = threeSteps();

    rig.begin();
    rig.controller->execute_goal(kGoal);
    rig.finish("healthy");
    expectCount(rig.log.count(), 1, "healthy: state embedded once for three steps");
    expectCount(rig.stateFailures(), 0, "healthy: no state failure events");
    const std::string text = rig.log.texts().front();
    expect(sameVec(rig.controller->get_current_embedding(), unitVec(text)),
           "healthy: C is the vector of the state text");

    // Chat can clear or replace the pipeline slot. The next update puts C back.
    rig.rag->setCurrentEmbedding({});
    rig.controller->update_current_embedding();
    expectCount(rig.log.count(), 1, "cleared pipeline slot: no extra embed");
    expect(sameVec(rig.rag->currentEmbedding, unitVec(text)),
           "cleared pipeline slot: C restored from the kept vector");

    rig.begin();
    rig.log.fail_calls = {1};
    rig.controller->execute_goal(kGoal);
    rig.finish("initial failure");
    expectCount(rig.log.count(), 2, "initial failure: next step embeds again, later steps reuse");
    expectCount(rig.stateFailures(), 1, "initial failure: reported once");
    expect(sameVec(rig.controller->get_current_embedding(), unitVec(text)),
           "initial failure: C recovered");

    rig.begin();
    rig.log.fail_calls = {1, 2};
    rig.controller->execute_goal(kGoal);
    rig.finish("repeated failure");
    expectCount(rig.log.count(), 3, "repeated failure: retried until accepted");
    expectCount(rig.stateFailures(), 2, "repeated failure: each failure reported");
    expect(sameVec(rig.controller->get_current_embedding(), unitVec(text)),
           "repeated failure: C recovered");

    rig.begin();
    rig.log.first_dim = 64;
    rig.controller->execute_goal(kGoal);
    rig.finish("wrong dimension");
    expectCount(rig.log.count(), 2, "wrong dimension: rejected vector is not reused");
    expectCount(rig.stateFailures(), 1, "wrong dimension: rejection reported");

    rig.begin();
    rig.log.fail_all = true;
    rig.controller->execute_goal(kGoal);
    rig.finish("total failure");
    expectCount(rig.log.count(), 4, "total failure: attempted at start and after every step");
    expectCount(rig.stateFailures(), 4, "total failure: every attempt reported");
    expect(rig.controller->get_current_embedding().empty(), "total failure: C stays empty");

    // Intended difference: there is no later call left to fail.
    rig.begin();
    rig.log.fail_calls = {2};
    rig.controller->execute_goal(kGoal);
    rig.finish("transient later failure");
    expect(sameVec(rig.controller->get_current_embedding(), unitVec(text)),
           "transient later failure: accepted C is kept");
    expectCount(rig.stateFailures(), 0, "transient later failure: nothing to report");
}

void testChangedText(const fs::path& ws) {
    Rig rig(ws / "changed.db");
    rig.planner->steps = threeSteps();

    rig.begin();
    rig.planner->revised_goal = kRevisedGoal;
    g_fail_tool_call = 2;
    rig.controller->execute_goal(kGoal);
    rig.finish("changed goal text");
    const auto texts = rig.log.texts();
    expectCount(static_cast<int>(texts.size()), 2, "changed goal text: one refresh, then reuse");
    expect(texts.size() == 2 && texts[0].find(kGoal) != std::string::npos &&
               texts[1].find(kRevisedGoal) != std::string::npos,
           "changed goal text: refresh uses the new text");
    expect(texts.size() == 2 && sameVec(rig.controller->get_current_embedding(), unitVec(texts[1])),
           "changed goal text: C follows the new text");

    // A failed refresh must not leave the old goal's vector in place.
    rig.begin();
    g_fail_tool_call = 2;
    rig.log.fail_calls = {2, 3};
    rig.controller->execute_goal(kGoal);
    rig.finish("changed text, failed refresh");
    expectCount(rig.log.count(), 3, "changed text, failed refresh: retried at the next step");
    expectCount(rig.stateFailures(), 2, "changed text, failed refresh: both failures reported");
    expect(rig.controller->get_current_embedding().empty(),
           "changed text, failed refresh: stale vector dropped");

    rig.begin();
    rig.planner->revised_goal.clear();
    g_fail_tool_call = 2;
    rig.controller->execute_goal(kGoal);
    rig.finish("revision with the same goal");
    expectCount(rig.log.count(), 1, "revision with the same goal: C reused");
}

void testResume(const fs::path& ws) {
    Rig rig(ws / "resume.db");
    rig.planner->steps = threeSteps();
    rig.begin();
    rig.controller->execute_goal(kGoal);
    rig.finish("before resume");

    // Resume always embeds, even when this controller already holds the same text.
    rig.begin();
    rig.controller->resume_from_plan(makePlan("resume-1", kGoal, threeSteps()));
    rig.finish("resume");
    expectCount(rig.log.count(), 1, "resume: C embedded once, then reused");
    expect(sameVec(rig.controller->get_current_embedding(), unitVec(rig.log.texts().front())),
           "resume: C is the vector of the state text");

    rig.begin();
    rig.log.fail_calls = {1};
    rig.controller->resume_from_plan(makePlan("resume-2", kGoal, threeSteps()));
    rig.finish("resume with failed embed");
    expectCount(rig.log.count(), 2, "resume with failed embed: next step retries");
    expectCount(rig.stateFailures(), 1, "resume with failed embed: failure reported");
}

/** An explicit GRAG retrieval that runs after a completed step, so it sees the kept C. */
void testGragRanking(const fs::path& ws) {
    Rig rig(ws / "grag.db");
    const std::string session = rig.memory->getActiveSessionId();
    rig.index->setSessionId(session);
    const std::vector<std::string> docs = {
        "relay notes on cache failure and how to recover the queue",
        "relay notes on wiring diagrams for the lobby",
        "Investigate cache relay failure and recover the queue",
        "unrelated catering menu for the winter party",
    };
    for (std::size_t i = 0; i < docs.size(); ++i) {
        const std::string path = (ws / ("doc" + std::to_string(i) + ".txt")).string();
        rig.index->registerAttachmentOwner(path, session);
        CodeChunk chunk;
        chunk.fileName = path;
        chunk.symbolName = "chunk";
        chunk.startLine = 1;
        chunk.endLine = 1;
        chunk.code = docs[i];
        chunk.embedding = unitVec(docs[i]);
        rig.index->addChunkToIndex(std::move(chunk));
    }
    PlanStep retrieval;
    retrieval.step_id = "retrieve";
    retrieval.description = "Retrieve with GRAG";
    retrieval.type = StepType::RETRIEVAL;
    retrieval.depends_on = {"s1"};
    retrieval.payload = {{"query", kQuery}, {"top_k", 4}, {"retrieval_mode", "goal_directed"}};
    retrieval.failure_policy.max_retries = 0;
    rig.planner->steps = {toolStep("s1"), retrieval, toolStep("s3", "retrieve")};

    rig.begin();
    rig.controller->execute_goal(kGoal);
    rig.finish("GRAG");
    expectCount(rig.log.count(), 1, "GRAG: C embedded once");

    std::lock_guard<std::mutex> lock(rig.event_mu);
    expect(rig.diagnostics.size() == 1, "GRAG: one retrieval ran");
    if (rig.diagnostics.empty()) {
        return;
    }
    const nlohmann::json& diag = rig.diagnostics.front();
    const std::vector<float> g = rig.controller->get_goal_embedding();
    const std::vector<float> c = unitVec(rig.log.texts().front());
    float squared = 0.0f;
    for (std::size_t i = 0; i < g.size() && i < c.size(); ++i) {
        squared += (g[i] - c[i]) * (g[i] - c[i]);
    }
    expect(diag.value("directional_scoring_active", false), "GRAG: directional scoring active");
    expect(std::fabs(diag.value("direction_magnitude", 0.0f) - std::sqrt(squared)) < 1e-4f,
           "GRAG: direction is G minus the kept C");
    nlohmann::json chunks = nlohmann::json::array();
    for (const auto& step : rig.controller->get_current_plan().steps) {
        if (step.step_id == "retrieve") {
            for (const auto& chunk : step.result["data"]["chunks"]) {
                chunks.push_back(chunk["content"]);
            }
        }
    }
    expect(chunks.size() == docs.size(), "GRAG: every document ranked");
    std::set<float> distinct;
    for (const auto& score : diag["final_scores"]) {
        distinct.insert(score.get<float>());
    }
    expect(distinct.size() == docs.size(), "GRAG: scores separate every document");
    std::cout << "OBSERVED grag alpha=" << diag["alpha"]
              << " magnitude=" << diag["direction_magnitude"] << " scoring=" << diag["scoring_type"]
              << " scores=" << diag["final_scores"] << " breakdowns=" << diag["breakdowns"]
              << " order=" << chunks << "\n";
}

} // namespace

int main() {
    const fs::path ws = isolatedWorkspace();
    if (ws.empty()) {
        std::cerr << "Refusing to run outside a test_isolation workspace\n";
        return 2;
    }
    unsetenv("THOTH_EMBED_STRICT");
    testHealthyAndRetries(ws);
    testChangedText(ws);
    testResume(ws);
    testGragRanking(ws);
    if (g_failures > 0) {
        std::cerr << g_failures << " cognitive-state embed reuse assertion(s) failed\n";
        return 1;
    }
    std::cout << "All cognitive-state embed reuse tests passed\n";
    return 0;
}
