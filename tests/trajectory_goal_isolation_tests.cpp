/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — trajectory embedding (T) isolation between goals.
 *
 * T summarizes the recent steps of one goal and is used only by explicit
 * goal_directed retrieval. A new goal, or a resume of a different plan, must start
 * without the T of the goal before it. Revision, reflection successors and a resume
 * of the plan already held continue the same goal and keep it.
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

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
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

/** Hashed bag of words, so shared words mean higher cosine. */
std::vector<float> rawVec(const std::string& text) {
    constexpr std::size_t dim = 768;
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

bool nonzero(const std::vector<float>& vec) {
    for (float v : vec) {
        if (v != 0.0f) {
            return true;
        }
    }
    return false;
}

// Unrelated goals, so plan reuse does not link them.
const std::string kGoalA = "Catalogue museum paintings by century";
const std::string kGoalB = "Investigate cache relay failure and recover the queue";

/** Fails when the step says so. Slow enough that a dependent retrieval is prefetched. */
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
    nlohmann::json execute(const nlohmann::json& input) const override {
        if (input.dump().find("fail_probe") != std::string::npos) {
            throw std::runtime_error("probe tool failure");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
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
    return step;
}

PlanStep failingStep(const std::string& id, const std::string& after, bool revise) {
    PlanStep step = toolStep(id, after);
    step.payload["note"] = "fail_probe";
    step.failure_policy.revise_plan_on_failure = revise;
    return step;
}

/** An empty mode leaves the default (dense) ranking in place. */
PlanStep retrievalStep(const std::string& id, const std::string& after, const std::string& mode) {
    PlanStep step;
    step.step_id = id;
    step.description = "retrieve " + id;
    step.type = StepType::RETRIEVAL;
    step.payload = {{"query", "relay notes"}, {"top_k", 4}};
    if (!mode.empty()) {
        step.payload["retrieval_mode"] = mode;
    }
    if (!after.empty()) {
        step.depends_on = {after};
    }
    step.failure_policy.max_retries = 0;
    return step;
}

/** Four successful steps are the fewest that leave a non-zero T. */
std::vector<PlanStep> fourTools() {
    return {toolStep("t1"), toolStep("t2", "t1"), toolStep("t3", "t2"), toolStep("t4", "t3")};
}

std::vector<PlanStep> fourToolsThen(PlanStep last) {
    std::vector<PlanStep> steps = fourTools();
    steps.push_back(std::move(last));
    return steps;
}

const std::vector<PlanStep> kGragFirst = {retrievalStep("g1", "", "goal_directed"),
                                          toolStep("g2", "g1")};
const std::vector<PlanStep> kGragPrefetched = {toolStep("p1"),
                                               retrievalStep("p2", "p1", "goal_directed")};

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
    /** Used for every plan after the first of a goal: a revision or a successor. */
    std::vector<PlanStep> next_steps;
    std::function<void()> on_create;
    int created = 0;
    int revised = 0;

    Plan create_plan(const std::string& goal) override {
        if (on_create) {
            on_create();
        }
        const auto chosen = steps.empty() ? next_steps : steps;
        steps.clear();
        return makePlan("plan-" + std::to_string(++created), goal, chosen);
    }
    // LLMPlanner keeps the plan id when it revises.
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        ++revised;
        return makePlan(existing.plan_id, existing.goal, next_steps);
    }
};

struct Rig {
    Config cfg;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::shared_ptr<ScriptPlanner> planner = std::make_shared<ScriptPlanner>();
    std::unique_ptr<Thoth::ExecutiveController> controller;
    std::mutex mu;
    std::vector<nlohmann::json> diagnostics;
    std::vector<std::string> trajectory_texts;

    Rig(const fs::path& ws, const std::string& name, bool prefetch = true) {
        cfg.database_path = (ws / (name + ".db")).string();
        cfg.enable_retrieval_prefetch = prefetch;
        memory = std::make_shared<Memory>(cfg);
        auto client = std::make_unique<Thoth::MockInferenceClient>();
        client->on_embed = [this](const Thoth::InferenceEmbedRequest& req) {
            Thoth::InferenceEmbedResult result;
            result.ok = true;
            for (const auto& text : req.inputs) {
                if (text.find("recent_actions") != std::string::npos) {
                    std::lock_guard<std::mutex> lock(mu);
                    trajectory_texts.push_back(text);
                }
                result.embeddings.push_back(rawVec(text));
            }
            return result;
        };
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
        engine->setInferenceClientForTests(std::move(client));
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, memory.get());
        auto registry = std::make_shared<ToolRegistry>();
        registry->registerTool(std::make_unique<ProbeTool>());
        controller = std::make_unique<Thoth::ExecutiveController>(planner, registry, rag, memory);
        controller->set_config(&cfg);
        controller->set_max_reflections(0);
        rag->setEventCallback([this](const ControllerEvent& event) {
            if (event.type == EventType::RETRIEVAL_DIAGNOSTICS) {
                std::lock_guard<std::mutex> lock(mu);
                diagnostics.push_back(event.metadata);
            }
        });

        const std::string session = memory->getActiveSessionId();
        index->setSessionId(session);
        const std::vector<std::string> docs = {
            "relay notes on cache failure and how to recover the queue",
            "relay notes on wiring diagrams for the lobby",
            "recent_actions probe progress steps after the queue drain",
            "unrelated catering menu for the winter party",
        };
        for (std::size_t i = 0; i < docs.size(); ++i) {
            const std::string path = (ws / ("doc" + std::to_string(i) + ".txt")).string();
            index->registerAttachmentOwner(path, session);
            CodeChunk chunk;
            chunk.fileName = path;
            chunk.symbolName = "chunk";
            chunk.startLine = 1;
            chunk.endLine = 1;
            chunk.code = docs[i];
            chunk.embedding = unitVec(docs[i]);
            index->addChunkToIndex(std::move(chunk));
        }
    }

    ~Rig() {
        controller.reset();
    }

    void clearObservations() {
        std::lock_guard<std::mutex> lock(mu);
        diagnostics.clear();
        trajectory_texts.clear();
    }

    void finish(const std::string& name) {
        bool done = false;
        for (int i = 0; i < 1500 && !done; ++i) {
            done = controller->get_current_plan().status == PlanStatus::COMPLETED &&
                   !controller->is_running();
            if (!done) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        expect(done, name + ": plan completed");
    }

    void run(const std::string& goal, std::vector<PlanStep> steps, const std::string& name) {
        clearObservations();
        planner->steps = std::move(steps);
        controller->execute_goal(goal);
        finish(name);
    }

    /** Leaves a non-zero T behind, which is the precondition for every leak check. */
    void runGoalA(const std::string& name) {
        run(kGoalA, fourTools(), name + ", goal A");
        expect(nonzero(controller->get_trajectory_embedding()) && nonzero(rag->trajectoryEmbedding),
               name + ": goal A leaves a T in both places");
        clearObservations();
    }

    nlohmann::json onlyRetrieval(const std::string& name) {
        std::lock_guard<std::mutex> lock(mu);
        expect(diagnostics.size() == 1, name + ": one retrieval ran");
        if (diagnostics.empty()) {
            return nlohmann::json::object();
        }
        // With no candidates, "no T" would hold for any controller.
        expect(diagnostics.front().value("final_scores", nlohmann::json::array()).size() == 4,
               name + ": every document scored");
        return diagnostics.front();
    }

    std::string lastTrajectoryText() {
        std::lock_guard<std::mutex> lock(mu);
        return trajectory_texts.empty() ? std::string() : trajectory_texts.back();
    }

    nlohmann::json chunksOf(const std::string& step_id) {
        nlohmann::json chunks = nlohmann::json::array();
        for (const auto& step : controller->get_current_plan().steps) {
            if (step.step_id == step_id) {
                for (const auto& chunk : step.result["data"]["chunks"]) {
                    chunks.push_back(
                        fs::path(chunk["file"].get<std::string>()).filename().string());
                }
            }
        }
        return chunks;
    }
};

bool sawTrajectory(const nlohmann::json& diag) {
    return diag.value("trajectory_available", false);
}

bool anyTrajectorySim(const nlohmann::json& diag) {
    for (const auto& breakdown : diag.value("breakdowns", nlohmann::json::array())) {
        if (breakdown.value("trajectory_sim", 0.0f) != 0.0f) {
            return true;
        }
    }
    return false;
}

nlohmann::json ranking(const nlohmann::json& diag, const nlohmann::json& order) {
    return {{"type", diag.value("scoring_type", "")},
            {"scores", diag.value("final_scores", nlohmann::json::array())},
            {"breakdowns", diag.value("breakdowns", nlohmann::json::array())},
            {"order", order}};
}

/** Goal B after goal A must rank exactly as goal B does on a fresh controller. */
void testNewGoal(const fs::path& ws, const std::string& name, const std::vector<PlanStep>& steps,
                 const std::string& retrieval_id, bool prefetch) {
    Rig fresh(ws, name + "-fresh", prefetch);
    fresh.run(kGoalB, steps, name + ", fresh");
    const auto expected =
        ranking(fresh.onlyRetrieval(name + ", fresh"), fresh.chunksOf(retrieval_id));

    Rig rig(ws, name + "-after", prefetch);
    rig.runGoalA(name);
    bool clear_at_planning = false;
    rig.planner->on_create = [&]() { clear_at_planning = rig.rag->trajectoryEmbedding.empty(); };
    rig.run(kGoalB, steps, name + ", goal B");
    const auto diag = rig.onlyRetrieval(name + ", goal B");
    const auto actual = ranking(diag, rig.chunksOf(retrieval_id));

    expect(clear_at_planning, name + ": T cleared before planning");
    expect(!sawTrajectory(diag), name + ": goal B retrieval sees no T");
    expect(actual["order"].size() == 4 && actual == expected,
           name + ": order, scores and breakdowns match a fresh controller");
    std::cout << "OBSERVED " << name << " fresh=" << expected << "\n";
}

/** T is still built from this goal's own steps and used by its later GRAG retrieval. */
void testWithinGoal(const fs::path& ws) {
    Rig rig(ws, "within", false);
    rig.runGoalA("within goal");
    rig.run(kGoalB, fourToolsThen(retrievalStep("g5", "t4", "goal_directed")), "within goal");
    const auto diag = rig.onlyRetrieval("within goal");
    expect(sawTrajectory(diag), "within goal: T available after four steps");
    expect(diag.value("trajectory_scoring_active", false) && anyTrajectorySim(diag),
           "within goal: T contributes to the score");
    const std::string text = rig.lastTrajectoryText();
    expect(!text.empty() && sameVec(rig.controller->get_trajectory_embedding(), unitVec(text)) &&
               sameVec(rig.rag->trajectoryEmbedding, unitVec(text)),
           "within goal: T is the vector of the latest step summary");
    std::cout << "OBSERVED within-goal " << ranking(diag, rig.chunksOf("g5")) << "\n";
}

void testResume(const fs::path& ws) {
    Rig rig(ws, "resume", false);
    rig.runGoalA("resume other plan");
    rig.controller->resume_from_plan(makePlan("other-plan", kGoalB, kGragFirst));
    rig.finish("resume other plan");
    expect(!sawTrajectory(rig.onlyRetrieval("resume other plan")),
           "resume other plan: retrieval sees no T");

    // The held plan with one step still to run, as after an interruption.
    rig.runGoalA("resume held plan");
    const auto held = rig.controller->get_trajectory_embedding();
    Plan plan = makePlan(rig.controller->get_current_plan().plan_id, kGoalA,
                         fourToolsThen(retrievalStep("g5", "t4", "goal_directed")));
    for (std::size_t i = 0; i < 4; ++i) {
        plan.steps[i].status = StepStatus::SUCCESS;
        plan.steps[i].result = {{"status", "success"}};
    }
    rig.controller->resume_from_plan(plan);
    expect(sameVec(rig.controller->get_trajectory_embedding(), held),
           "resume held plan: T unchanged by resume");
    rig.finish("resume held plan");
    expect(sawTrajectory(rig.onlyRetrieval("resume held plan")),
           "resume held plan: retrieval still sees T");
}

/** A revision and a reflection successor both work on the same goal. */
void testContinuations(const fs::path& ws) {
    {
        Rig rig(ws, "revision", false);
        rig.planner->next_steps = kGragFirst;
        rig.run(kGoalB, fourToolsThen(failingStep("t5", "t4", true)), "revision");
        expect(rig.planner->revised == 1 && rig.planner->created == 1, "revision: plan revised");
        expect(sawTrajectory(rig.onlyRetrieval("revision")), "revision: retrieval still sees T");
    }
    {
        Rig rig(ws, "successor", false);
        rig.controller->set_max_reflections(1);
        rig.planner->next_steps = kGragFirst;
        rig.clearObservations();
        rig.planner->steps = fourToolsThen(failingStep("t5", "t4", false));
        rig.controller->execute_goal(kGoalB);
        rig.finish("reflection successor");
        expect(rig.planner->created == 2 && rig.planner->revised == 0,
               "reflection successor: second plan created");
        expect(sawTrajectory(rig.onlyRetrieval("reflection successor")),
               "reflection successor: retrieval still sees T");
    }
}

} // namespace

int main() {
    const fs::path ws = isolatedWorkspace();
    if (ws.empty()) {
        std::cerr << "Refusing to run outside a test_isolation workspace\n";
        return 2;
    }
    unsetenv("THOTH_EMBED_STRICT");
    testNewGoal(ws, "grag-first", kGragFirst, "g1", false);
    testNewGoal(ws, "grag-prefetched", kGragPrefetched, "p2", true);
    testNewGoal(ws, "dense-first", {retrievalStep("d1", "", ""), toolStep("d2", "d1")}, "d1",
                false);
    testNewGoal(ws, "dense-prefetched", {toolStep("d1"), retrievalStep("d2", "d1", "")}, "d2",
                true);
    testWithinGoal(ws);
    testResume(ws);
    testContinuations(ws);
    if (g_failures > 0) {
        std::cerr << g_failures << " trajectory isolation assertion(s) failed\n";
        return 1;
    }
    std::cout << "All trajectory isolation tests passed\n";
    return 0;
}
