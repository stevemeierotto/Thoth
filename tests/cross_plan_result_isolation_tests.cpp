/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — step result isolation between plans.
 *
 * Results are matched to plan steps by step_id, and generated plans share their
 * step ids. A running step cannot be cancelled, so its result can arrive after a new
 * goal, or a resume of a different plan, has replaced its plan. That result must be
 * discarded. A resume of the plan already held keeps its running work.
 *
 * Gates hold steps open, so each case fixes the order it needs.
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
#include "llm_interface.h"
#include "memory.h"
#include "mock_inference_client.h"
#include "rag.h"
#include "tools.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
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

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

void pauseMs(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

bool waitUntil(const std::function<bool()>& ready) {
    for (int i = 0; i < 1500; ++i) {
        if (ready()) {
            return true;
        }
        pauseMs(10);
    }
    return false;
}

/** Holds a step open until released. Gives up after 20 s so a failure cannot hang. */
class Gate {
  public:
    void arm() {
        std::lock_guard<std::mutex> lock(mu_);
        armed_ = true;
        entered_ = false;
    }
    void pass() {
        std::unique_lock<std::mutex> lock(mu_);
        if (!armed_) {
            return;
        }
        entered_ = true;
        cv_.notify_all();
        cv_.wait_for(lock, std::chrono::seconds(20), [this] { return !armed_; });
    }
    bool waitEntered() {
        std::unique_lock<std::mutex> lock(mu_);
        return cv_.wait_for(lock, std::chrono::seconds(10), [this] { return entered_; });
    }
    void release() {
        std::lock_guard<std::mutex> lock(mu_);
        armed_ = false;
        cv_.notify_all();
    }

  private:
    std::mutex mu_;
    std::condition_variable cv_;
    bool armed_ = false;
    bool entered_ = false;
};

Gate g_tool_a;
Gate g_tool_b;
Gate g_embed_a;
Gate g_llm_a;
std::atomic<int> g_tool_a_runs{0};
std::atomic<int> g_tool_b_runs{0};
std::atomic<int> g_tool_a_finished{0};

void releaseAll() {
    g_tool_a.release();
    g_tool_b.release();
    g_embed_a.release();
    g_llm_a.release();
}

/** Returns the owner named in the step payload. The registry runs one tool at a time. */
class OwnerTool : public ITool {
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
        const std::string text = input.dump();
        const bool owner_a = contains(text, "owner_A");
        ++(owner_a ? g_tool_a_runs : g_tool_b_runs);
        (owner_a ? g_tool_a : g_tool_b).pass();
        if (owner_a) {
            ++g_tool_a_finished;
        }
        if (contains(text, "then_fail")) {
            throw std::runtime_error("probe tool failure");
        }
        return {{"status", "success"}, {"owner", owner_a ? "RESULT_A" : "RESULT_B"}};
    }
};

const std::string kGoalA = "Catalogue museum paintings by century";
const std::string kGoalB = "Investigate cache relay failure and recover the queue";
// Each query is also the text of the only document that answers it.
const std::string kQueryA = "relay notes RESULT_A on cache failure";
const std::string kQueryB = "catering menu RESULT_B for the winter party";
constexpr int kTokensA = 100000;

PlanStep baseStep(const std::string& id, StepType type, const std::string& after) {
    PlanStep step;
    step.step_id = id;
    step.description = "probe " + id;
    step.type = type;
    if (!after.empty()) {
        step.depends_on = {after};
    }
    step.failure_policy.max_retries = 0;
    return step;
}

PlanStep toolStep(const std::string& id, const std::string& owner, const std::string& after = "") {
    PlanStep step = baseStep(id, StepType::TOOL, after);
    step.payload = {{"tool", "web_scrape"}, {"note", owner}};
    return step;
}

PlanStep retrievalStep(const std::string& id, const std::string& query,
                       const std::string& after = "") {
    PlanStep step = baseStep(id, StepType::RETRIEVAL, after);
    step.payload = {{"query", query}, {"top_k", 1}};
    return step;
}

/** The two steps, ids included, that generated plans use by default. */
std::vector<PlanStep> defaultPlan(const std::string& query, const std::string& task) {
    PlanStep synthesis = baseStep("synthesize", StepType::LLM, "retrieve-context");
    synthesis.description = task;
    synthesis.payload = {{"prompt", task}};
    return {retrievalStep("retrieve-context", query), synthesis};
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
    std::string id;
    std::vector<PlanStep> steps;

    Plan create_plan(const std::string& goal) override {
        return makePlan(id, goal, steps);
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        return existing;
    }
};

/** How plan B replaces plan A. */
enum class Switch { NewGoal, AbortThenNewGoal, ResumeOther };

std::string switchName(Switch how) {
    switch (how) {
    case Switch::NewGoal:
        return "new goal";
    case Switch::AbortThenNewGoal:
        return "abort then new goal";
    default:
        return "resume other plan";
    }
}

struct Rig {
    Config cfg;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::unique_ptr<LLMInterface> llm;
    std::shared_ptr<ScriptPlanner> planner = std::make_shared<ScriptPlanner>();
    std::unique_ptr<Thoth::ExecutiveController> controller;
    std::mutex mu;
    std::vector<std::string> events;
    int retrievals = 0;

    explicit Rig(const fs::path& ws) {
        static int serial = 0;
        releaseAll();
        g_tool_a_runs = 0;
        g_tool_b_runs = 0;
        g_tool_a_finished = 0;
        cfg.database_path = (ws / ("rig" + std::to_string(++serial) + ".db")).string();
        cfg.llm_model = "mock";
        memory = std::make_shared<Memory>(cfg);

        auto embed_client = std::make_unique<Thoth::MockInferenceClient>();
        embed_client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
            Thoth::InferenceEmbedResult result;
            result.ok = true;
            for (const auto& text : req.inputs) {
                if (text == kQueryA) {
                    g_embed_a.pass();
                }
                result.embeddings.push_back(rawVec(text));
            }
            return result;
        };
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
        engine->setInferenceClientForTests(std::move(embed_client));
        index = std::make_unique<IndexManager>(engine.get());
        rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, memory.get());

        auto llm_client = std::make_unique<Thoth::MockInferenceClient>();
        llm_client->on_generate = [](const Thoth::InferenceGenerateRequest& req) {
            const bool owner_a = contains(req.prompt, "answer owner_A");
            if (owner_a) {
                g_llm_a.pass();
            }
            Thoth::InferenceGenerateResult result;
            result.ok = true;
            result.finish_reason = "stop";
            result.text = owner_a ? "RESULT_A" : "RESULT_B";
            result.provider_usage_reported = true;
            result.token_usage = {0, owner_a ? kTokensA : 1, owner_a ? kTokensA : 1};
            return result;
        };
        llm = std::make_unique<LLMInterface>(LLMBackend::Ollama, &cfg);
        llm->setInferenceClientForTests(std::move(llm_client));

        auto registry = std::make_shared<ToolRegistry>();
        registry->registerTool(std::make_unique<OwnerTool>());
        controller = std::make_unique<Thoth::ExecutiveController>(planner, registry, rag, memory);
        controller->set_config(&cfg);
        controller->set_llm_interface(llm.get());
        controller->set_max_reflections(0);
        controller->set_event_callback([this](const ControllerEvent& event) {
            if (event.type == EventType::STEP_STARTED || event.type == EventType::STEP_COMPLETED) {
                std::lock_guard<std::mutex> lock(mu);
                events.push_back(event.plan_id + "/" + event.step_id +
                                 (event.type == EventType::STEP_STARTED ? ":start" : ":done"));
            }
        });
        rag->setEventCallback([this](const ControllerEvent& event) {
            if (event.type == EventType::RETRIEVAL_DIAGNOSTICS) {
                std::lock_guard<std::mutex> lock(mu);
                ++retrievals;
            }
        });

        const std::string session = memory->getActiveSessionId();
        index->setSessionId(session);
        for (const std::string& text : {kQueryA, kQueryB}) {
            const std::string path = (ws / (text.substr(0, 5) + ".txt")).string();
            index->registerAttachmentOwner(path, session);
            CodeChunk chunk;
            chunk.fileName = path;
            chunk.symbolName = "chunk";
            chunk.startLine = 1;
            chunk.endLine = 1;
            chunk.code = text;
            chunk.embedding = unitVec(text);
            index->addChunkToIndex(std::move(chunk));
        }
    }

    ~Rig() {
        releaseAll();
        controller.reset();
    }

    void start(const std::string& id, const std::string& goal, std::vector<PlanStep> steps) {
        planner->id = id;
        planner->steps = std::move(steps);
        controller->execute_goal(goal);
    }

    void startB(Switch how, std::vector<PlanStep> steps) {
        if (how == Switch::ResumeOther) {
            controller->resume_from_plan(makePlan("plan-B", kGoalB, std::move(steps)));
            return;
        }
        if (how == Switch::AbortThenNewGoal) {
            controller->abort("test");
        }
        start("plan-B", kGoalB, std::move(steps));
    }

    void finish(const std::string& name, PlanStatus expected = PlanStatus::COMPLETED) {
        const bool done = waitUntil([this] {
            const auto status = controller->get_current_plan().status;
            return (status == PlanStatus::COMPLETED || status == PlanStatus::FAILED) &&
                   !controller->is_running();
        });
        expect(done && controller->get_current_plan().status == expected,
               name + ": reaches the expected terminal status");
    }

    bool waitRetrievals(int count) {
        return waitUntil([&] {
            std::lock_guard<std::mutex> lock(mu);
            return retrievals >= count;
        });
    }

    std::string resultOf(const std::string& step_id) {
        for (const auto& step : controller->get_current_plan().steps) {
            if (step.step_id == step_id) {
                return step.result.dump();
            }
        }
        return {};
    }

    std::vector<std::string> eventsOf(const std::string& plan_id) {
        std::lock_guard<std::mutex> lock(mu);
        std::vector<std::string> own;
        for (const auto& event : events) {
            if (event.rfind(plan_id + "/", 0) == 0) {
                own.push_back(event.substr(plan_id.size() + 1));
            }
        }
        return own;
    }

    /** The step holds B's result, and nothing stored for plan B mentions A's. */
    void expectOwnedByB(const std::string& step_id, const std::string& name) {
        const std::string result = resultOf(step_id);
        expect(contains(result, "RESULT_B") && !contains(result, "RESULT_A"),
               name + ": step has its own result");
        const auto trajectory = memory->loadTrajectory("traj-plan-B");
        expect(trajectory && contains(trajectory->trajectory_json, "RESULT_B") &&
                   !contains(trajectory->trajectory_json, "RESULT_A"),
               name + ": stored trajectory has only its own results");
    }
};

/** A tool of plan A is still running when plan B, with the same step id, takes over. */
void testRunningTool(const fs::path& ws, Switch how, const std::string& owner_a) {
    const std::string name = "running tool, " + switchName(how) + ", " + owner_a;
    Rig rig(ws);
    g_tool_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("s1", owner_a)});
    expect(g_tool_a.waitEntered(), name + ": plan A step is running");
    rig.startB(how, {toolStep("s1", "owner_B")});
    g_tool_a.release();
    rig.finish(name);
    rig.expectOwnedByB("s1", name);
    expect(g_tool_b_runs == 1, name + ": plan B tool ran once");
    expect(rig.eventsOf("plan-B") == std::vector<std::string>{"s1:start", "s1:done"},
           name + ": plan B step started and completed once");
}

/** Plan A is still writing its answer. Both plans have the default generated shape. */
void testRunningSynthesis(const fs::path& ws, Switch how) {
    const std::string name = "running synthesis, " + switchName(how);
    Rig rig(ws);
    g_llm_a.arm();
    rig.start("plan-A", kGoalA, defaultPlan(kQueryA, "answer owner_A"));
    expect(g_llm_a.waitEntered(), name + ": plan A synthesis is running");
    // The switch waits for the LLM lock, so A's answer is ready when plan B starts.
    std::thread releaser([] {
        pauseMs(200);
        g_llm_a.release();
    });
    std::vector<PlanStep> steps = defaultPlan(kQueryB, "answer owner_B");
    if (how == Switch::ResumeOther) {
        Plan plan = makePlan("plan-B", kGoalB, steps);
        plan.goal_metrics.present = true;
        plan.goal_metrics.goal_started_at_ms = 1;
        plan.goal_metrics.total_tokens = 7;
        rig.controller->resume_from_plan(plan);
    } else {
        rig.startB(how, steps);
    }
    releaser.join();
    rig.finish(name);
    rig.expectOwnedByB("retrieve-context", name + ", retrieval");
    rig.expectOwnedByB("synthesize", name + ", answer");
    expect(rig.eventsOf("plan-B") ==
               std::vector<std::string>{"retrieve-context:start", "retrieve-context:done",
                                        "synthesize:start", "synthesize:done"},
           name + ": plan B retrieves before it answers");
    const auto tokens = rig.controller->get_current_plan().goal_metrics.total_tokens;
    expect(tokens > 0 && tokens < kTokensA, name + ": plan A tokens are not counted");
}

/** Plan A prefetched r2, finished or not, before plan B with its own r2 takes over. */
void testPrefetch(const fs::path& ws, Switch how, bool finished) {
    const std::string name =
        std::string(finished ? "finished" : "running") + " prefetch, " + switchName(how);
    Rig rig(ws);
    g_tool_a.arm();
    if (!finished) {
        g_embed_a.arm();
    }
    rig.start("plan-A", kGoalA, {toolStep("a1", "owner_A"), retrievalStep("r2", kQueryA, "a1")});
    expect(g_tool_a.waitEntered(), name + ": plan A tool is running");
    if (finished) {
        expect(rig.waitRetrievals(1), name + ": prefetch finished");
        pauseMs(200); // The loop collects it on its next pass.
    } else {
        expect(g_embed_a.waitEntered(), name + ": prefetch is running");
    }

    // B's first tool stays open until A's prefetch could have been collected.
    g_tool_b.arm();
    rig.startB(how, {toolStep("b1", "owner_B"), retrievalStep("r2", kQueryB, "b1")});
    g_tool_a.release();
    expect(g_tool_b.waitEntered(), name + ": plan B tool is running");
    g_embed_a.release();
    expect(rig.waitRetrievals(2), name + ": both retrievals ran");
    pauseMs(200);
    g_tool_b.release();
    rig.finish(name);
    rig.expectOwnedByB("r2", name);
}

/** An interrupted tool step must still fail closed when plan A has a step of that id. */
void testInterruptedStep(const fs::path& ws) {
    const std::string name = "interrupted step";
    Rig rig(ws);
    g_tool_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("s1", "owner_A")});
    expect(g_tool_a.waitEntered(), name + ": plan A step is running");
    Plan plan = makePlan("plan-B", kGoalB, {toolStep("s1", "owner_B")});
    plan.steps[0].status = StepStatus::RUNNING;
    rig.controller->resume_from_plan(plan);
    g_tool_a.release();
    rig.finish(name, PlanStatus::FAILED);
    expect(contains(rig.resultOf("s1"), "interrupted_step_not_replayed"),
           name + ": fails closed instead of taking plan A's result");
    expect(g_tool_b_runs == 0, name + ": the interrupted tool is not replayed");
}

/** Retired work does not come back when its own plan is resumed later. */
void testReturnToRetiredPlan(const fs::path& ws) {
    const std::string name = "return to plan A";
    Rig rig(ws);
    g_tool_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("s1", "owner_A")});
    expect(g_tool_a.waitEntered(), name + ": plan A step is running");
    const Plan plan_a = rig.controller->get_current_plan();
    rig.controller->resume_from_plan(makePlan("plan-B", kGoalB, {toolStep("s1", "owner_B")}));
    rig.controller->resume_from_plan(plan_a);
    g_tool_a.release();
    rig.finish(name, PlanStatus::FAILED);
    expect(contains(rig.resultOf("s1"), "interrupted_step_not_replayed"),
           name + ": treated as interrupted");
    expect(g_tool_a_runs == 1, name + ": plan A tool is not replayed");
}

void testSamePlanResume(const fs::path& ws) {
    const std::string name = "same plan resume";
    Rig rig(ws);
    g_tool_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("s1", "owner_A"), retrievalStep("r2", kQueryA, "s1")});
    expect(g_tool_a.waitEntered(), name + ": step is running");
    expect(rig.waitRetrievals(1), name + ": prefetch finished");
    pauseMs(200);
    rig.controller->resume_from_plan(rig.controller->get_current_plan());
    g_tool_a.release();
    rig.finish(name);
    expect(contains(rig.resultOf("s1"), "RESULT_A") && g_tool_a_runs == 1,
           name + ": running step delivers its result without a second run");
    std::lock_guard<std::mutex> lock(rig.mu);
    expect(rig.retrievals == 1, name + ": finished prefetch is still used");
}

/** Destroying the controller waits for retired work, which uses its members. */
void testShutdown(const fs::path& ws) {
    const std::string name = "shutdown";
    Rig rig(ws);
    g_tool_a.arm();
    g_embed_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("s1", "owner_A"), retrievalStep("r2", kQueryA, "s1")});
    expect(g_tool_a.waitEntered() && g_embed_a.waitEntered(),
           name + ": plan A has a running step and a running prefetch");
    rig.controller->resume_from_plan(makePlan("plan-B", kGoalB, {retrievalStep("s1", kQueryB)}));
    rig.finish(name + ", plan B");
    expect(contains(rig.resultOf("s1"), "RESULT_B"),
           name + ": plan B completes while plan A work is still running");

    std::atomic<bool> destroyed{false};
    std::thread destroyer([&] {
        rig.controller.reset();
        destroyed = true;
    });
    pauseMs(200);
    expect(!destroyed, name + ": waits for retired work");
    g_embed_a.release();
    pauseMs(200);
    expect(!destroyed, name + ": waits for every retired result");
    g_tool_a.release();
    destroyer.join();
    expect(g_tool_a_finished == 1, name + ": retired work finished before teardown");
}

} // namespace

int main() {
    const fs::path ws = isolatedWorkspace();
    if (ws.empty()) {
        std::cerr << "Refusing to run outside a test_isolation workspace\n";
        return 2;
    }
    unsetenv("THOTH_EMBED_STRICT");
    for (const Switch how : {Switch::NewGoal, Switch::AbortThenNewGoal, Switch::ResumeOther}) {
        testRunningTool(ws, how, "owner_A");
        testRunningTool(ws, how, "owner_A then_fail");
        testRunningSynthesis(ws, how);
    }
    for (const Switch how : {Switch::NewGoal, Switch::ResumeOther}) {
        testPrefetch(ws, how, true);
        testPrefetch(ws, how, false);
    }
    testInterruptedStep(ws);
    testReturnToRetiredPlan(ws);
    testSamePlanResume(ws);
    testShutdown(ws);
    if (g_failures > 0) {
        std::cerr << g_failures << " cross-plan isolation assertion(s) failed\n";
        return 1;
    }
    std::cout << "All cross-plan result isolation tests passed\n";
    return 0;
}
