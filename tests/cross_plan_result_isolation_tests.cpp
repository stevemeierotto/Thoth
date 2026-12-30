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
 * A reflection or assessment successor continues the same goal. It inherits the brief,
 * the stored lineage and T, but not a prefetch made for one of its predecessor's steps.
 *
 * A prefetch is an early attempt at one step. While it runs the step waits for it, up to
 * the step's own timeout. Only a success stands in for the step, and a plan revision
 * drops it because the query behind a step id may have changed.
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

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace Thoth {

/** Plants prefetch state that no known path leaves behind, to check the safeguard. */
struct ExecutiveControllerP0TestAccess {
    static void plantFinishedPrefetch(ExecutiveController& c, const StepResult& result) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.prefetch_cache_[result.step_id] = result;
    }
    static void plantRunningPrefetch(ExecutiveController& c, const std::string& step_id,
                                     std::future<StepResult> result) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.prefetch_futures_.push_back(std::move(result));
        c.prefetch_step_ids_.push_back(step_id);
        c.prefetch_deadlines_.push_back(std::chrono::steady_clock::now() +
                                        std::chrono::seconds(30));
    }
};

} // namespace Thoth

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
        only_first_ = false;
    }
    /** Holds the first caller and lets later ones through. */
    void armFirst() {
        arm();
        std::lock_guard<std::mutex> lock(mu_);
        only_first_ = true;
    }
    void pass() {
        std::unique_lock<std::mutex> lock(mu_);
        if (!armed_ || (only_first_ && entered_)) {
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
    bool only_first_ = false;
};

Gate g_tool_a;
Gate g_tool_b;
Gate g_last_a;
Gate g_embed_a;
Gate g_llm_a;
std::atomic<int> g_tool_a_runs{0};
std::atomic<int> g_tool_b_runs{0};
std::atomic<int> g_tool_a_finished{0};
std::atomic<int> g_embed_a_calls{0};
std::atomic<int> g_embed_a_failures{0}; // Query A embeds still to fail.

void releaseAll() {
    g_tool_a.release();
    g_tool_b.release();
    g_last_a.release();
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
        if (contains(text, "held_last")) {
            g_last_a.pass();
        }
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

PlanStep llmStep(const std::string& id, const std::string& task) {
    PlanStep step = baseStep(id, StepType::LLM, "");
    step.description = task;
    step.payload = {{"prompt", task}};
    return step;
}

class ScriptPlanner : public IPlanner {
  public:
    std::string id;
    std::vector<PlanStep> steps;
    /** Runs while a successor is being planned. */
    std::function<void()> on_successor;
    std::string brief;
    std::string lineage;
    int successors = 0;
    std::function<Plan(const Plan&)> on_revise;
    int revisions = 0;

    Plan create_plan(const std::string& goal) override {
        return makePlan(id, goal, steps);
    }
    Plan create_plan(const std::string& goal, const std::string& continuation_brief,
                     const std::string& predecessor_lineage) override {
        if (!predecessor_lineage.empty()) {
            ++successors;
            brief = continuation_brief;
            lineage = predecessor_lineage;
            if (on_successor) {
                on_successor();
            }
        }
        return create_plan(goal);
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        ++revisions;
        return on_revise ? on_revise(existing) : existing;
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

/** Stage 2 evaluation that asks for more retrieval, or accepts the answer. */
std::string evaluationJson(bool satisfied) {
    const auto rated = [](const std::string& polarity) {
        return nlohmann::json{
            {"polarity", polarity}, {"confidence", "medium"}, {"rationale", "probe"}};
    };
    return nlohmann::json{{"outcome_quality", rated("positive")},
                          {"learning_value", rated("mixed")},
                          {"goal_satisfaction", rated(satisfied ? "positive" : "negative")},
                          {"unresolved_reason", satisfied ? "" : "unmet"},
                          {"further_reasoning_productive", satisfied ? "no" : "yes"},
                          {"next_action_or_blocker", satisfied ? "" : "retrieve the missing notes"},
                          {"next_capability", satisfied ? "none" : "retrieval"},
                          {"next_tool", ""}}
        .dump();
}

struct Rig {
    Config cfg;
    std::atomic<int> evaluations{0};
    std::string answer_prompt_b;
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
        g_embed_a_calls = 0;
        g_embed_a_failures = 0;
        cfg.database_path = (ws / ("rig" + std::to_string(++serial) + ".db")).string();
        cfg.llm_model = "mock";
        memory = std::make_shared<Memory>(cfg);

        auto embed_client = std::make_unique<Thoth::MockInferenceClient>();
        embed_client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
            Thoth::InferenceEmbedResult result;
            result.ok = true;
            for (const auto& text : req.inputs) {
                if (text == kQueryA) {
                    ++g_embed_a_calls;
                    if (g_embed_a_failures > 0) {
                        --g_embed_a_failures;
                        throw std::runtime_error("probe embedding failure");
                    }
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
        llm_client->on_generate = [this](const Thoth::InferenceGenerateRequest& req) {
            const bool owner_a = contains(req.prompt, "answer owner_A");
            if (owner_a) {
                g_llm_a.pass();
            }
            Thoth::InferenceGenerateResult result;
            result.ok = true;
            result.finish_reason = "stop";
            result.text = owner_a ? "RESULT_A" : "RESULT_B";
            if (contains(req.prompt, "reasoning_skeletons")) {
                result.text = "{\"reasoning_skeletons\":[]}";
            } else if (contains(req.prompt, "further_reasoning_productive")) {
                result.text = evaluationJson(++evaluations > 1);
            } else if (contains(req.prompt, "answer owner_B")) {
                std::lock_guard<std::mutex> lock(mu);
                answer_prompt_b = req.prompt;
            }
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

enum class Successor { Reflection, Assessment, ReflectionAfterFailedHandoff };
/** When the predecessor's overdue prefetch finishes. */
enum class Leftover { BeforePlanning, WhilePlanning, AfterInstall };

/**
 * Plan A stops waiting for the prefetch of r2 and runs r2 itself, so that prefetch
 * finishes with no step left to use it. The successor has its own r2 with a new query.
 */
void testSuccessor(const fs::path& ws, Successor kind, Leftover when) {
    const std::string name =
        std::string(kind == Successor::Reflection   ? "reflection"
                    : kind == Successor::Assessment ? "assessment"
                                                    : "reflection after failed handoff") +
        " successor, overdue prefetch finishes " +
        (when == Leftover::BeforePlanning  ? "before planning"
         : when == Leftover::WhilePlanning ? "while planning"
                                           : "after install");
    const bool assessment = kind == Successor::Assessment;
    Rig rig(ws);
    rig.cfg.enable_assessment_guided_continuation = assessment;
    rig.controller->set_max_reflections(1);
    if (kind == Successor::ReflectionAfterFailedHandoff) {
        rig.memory->failNextContinuationHandoffBeforeStoreForTests();
    }
    rig.planner->on_successor = [&] {
        rig.planner->id = "plan-B";
        rig.planner->steps = {toolStep("t1", "owner_B"), retrievalStep("r2", kQueryB, "t1"),
                              defaultPlan(kQueryB, "answer owner_B")[1]};
        rig.planner->steps[2].depends_on = {"r2"};
        if (when == Leftover::WhilePlanning) {
            g_embed_a.release();
            expect(rig.waitRetrievals(2), name + ": late prefetch finished");
        }
    };

    g_tool_a.arm();
    g_tool_b.arm();
    g_last_a.arm();
    g_embed_a.armFirst();
    PlanStep overdue = retrievalStep("r2", kQueryA, "t1");
    overdue.failure_policy.timeout_ms = 1000;
    rig.start(
        "plan-A", kGoalA,
        {toolStep("t1", "owner_A"), overdue,
         toolStep("a3", assessment ? "owner_A held_last" : "owner_A held_last then_fail", "r2")});
    expect(g_tool_a.waitEntered() && g_embed_a.waitEntered(), name + ": prefetch is running");
    g_tool_a.release();
    expect(g_last_a.waitEntered(), name + ": plan A ran the retrieval itself");
    if (when == Leftover::BeforePlanning) {
        g_embed_a.release();
        expect(rig.waitRetrievals(2), name + ": late prefetch finished");
        pauseMs(200); // The loop collects it on its next pass.
    }
    g_last_a.release();

    if (kind == Successor::ReflectionAfterFailedHandoff) {
        expect(waitUntil([&] {
                   return !rig.controller->is_running() &&
                          rig.controller->get_current_plan().reflection_pending;
               }),
               name + ": failed handoff keeps plan A pending");
        rig.controller->resume_from_plan(rig.controller->get_current_plan());
    }

    expect(g_tool_b.waitEntered(), name + ": successor is installed");
    if (when == Leftover::AfterInstall) {
        g_embed_a.release();
    }
    // Plan A's two retrievals and the successor's own prefetch.
    expect(rig.waitRetrievals(3), name + ": successor runs its own retrieval");
    pauseMs(200);
    g_tool_b.release();
    rig.finish(name);

    expect(contains(rig.resultOf("r2"), "RESULT_B") && !contains(rig.resultOf("r2"), "RESULT_A"),
           name + ": step has its own result");
    const auto stored = rig.memory->loadTrajectory("traj-plan-B");
    const auto trajectory =
        stored ? nlohmann::json::parse(stored->trajectory_json) : nlohmann::json::object();
    const std::string steps = trajectory.value("steps", nlohmann::json::array()).dump();
    expect(contains(steps, "RESULT_B") && !contains(steps, "RESULT_A"),
           name + ": stored steps have only their own results");
    {
        std::lock_guard<std::mutex> lock(rig.mu);
        expect(rig.retrievals == 3, name + ": no retrieval is repeated");
    }

    // What a successor is meant to inherit.
    expect(rig.controller->get_reflection_count() == 1, name + ": one reflection is counted");
    expect(contains(trajectory.dump(), "traj-plan-A"), name + ": linked to its predecessor");
    expect(contains(rig.planner->lineage, "traj-plan-A"), name + ": planner gets the lineage");
    expect(contains(rig.answer_prompt_b, "traj-plan-A"), name + ": answer step gets the lineage");
    expect(contains(rig.planner->brief, "retrieve the missing notes") == assessment,
           name + ": brief is delivered to an assessment successor");
    const auto predecessor = rig.memory->loadTrajectory("traj-plan-A");
    expect(predecessor && contains(predecessor->trajectory_json, "RESULT_A") &&
               !contains(predecessor->trajectory_json, "RESULT_B"),
           name + ": predecessor keeps its own evidence");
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

/** Whatever prefetch state a predecessor leaves, its successor starts without it. */
void testSuccessorSafeguard(const fs::path& ws, bool running) {
    const std::string name = std::string("successor safeguard, ") +
                             (running ? "running" : "finished") + " predecessor prefetch";
    Rig rig(ws);
    rig.controller->set_max_reflections(1);
    Thoth::StepResult leftover;
    leftover.step_id = "r2";
    leftover.success = true;
    leftover.data = {{"status", "success"}, {"owner", "RESULT_A"}};
    std::promise<Thoth::StepResult> late;
    rig.planner->on_successor = [&] {
        rig.planner->id = "plan-B";
        rig.planner->steps = {toolStep("t1", "owner_B"), retrievalStep("r2", kQueryB, "t1")};
        if (running) {
            Thoth::ExecutiveControllerP0TestAccess::plantRunningPrefetch(*rig.controller, "r2",
                                                                         late.get_future());
        } else {
            Thoth::ExecutiveControllerP0TestAccess::plantFinishedPrefetch(*rig.controller,
                                                                          leftover);
        }
    };
    g_tool_b.arm();
    rig.start("plan-A", kGoalA, {toolStep("t1", "owner_A then_fail")});
    expect(g_tool_b.waitEntered(), name + ": successor is installed");
    if (running) {
        late.set_value(leftover);
    }
    pauseMs(200);
    g_tool_b.release();
    rig.finish(name);
    expect(contains(rig.resultOf("r2"), "RESULT_B") && !contains(rig.resultOf("r2"), "RESULT_A"),
           name + ": step has its own result");
}

/** The dependency finishes first. The step waits for its prefetch and uses it. */
void testSlowPrefetch(const fs::path& ws) {
    const std::string name = "slow prefetch";
    Rig rig(ws);
    g_tool_a.arm();
    g_embed_a.arm();
    rig.start("plan-A", kGoalA, {toolStep("t1", "owner_A"), retrievalStep("r2", kQueryA, "t1")});
    expect(g_tool_a.waitEntered() && g_embed_a.waitEntered(), name + ": prefetch is running");
    g_tool_a.release();
    pauseMs(400);
    expect(rig.eventsOf("plan-A") == std::vector<std::string>{"t1:start", "t1:done"},
           name + ": step waits for its own prefetch");
    g_embed_a.release();
    rig.finish(name);
    expect(contains(rig.resultOf("r2"), "RESULT_A"), name + ": step uses the prefetch");
    expect(g_embed_a_calls == 1, name + ": retrieval runs once");
    expect(rig.eventsOf("plan-A") ==
               std::vector<std::string>{"t1:start", "t1:done", "r2:start", "r2:done"},
           name + ": step starts and completes once");
}

enum class FailedPrefetch { Error, Timeout, Hang };

/** A failed prefetch neither fails its step nor is repeated. The step runs once. */
void testFailedPrefetch(const fs::path& ws, FailedPrefetch how) {
    const std::string name = std::string("failed prefetch, ") +
                             (how == FailedPrefetch::Error     ? "error"
                              : how == FailedPrefetch::Timeout ? "finishes after its timeout"
                                                               : "never finishes");
    Rig rig(ws);
    g_tool_a.arm();
    if (how == FailedPrefetch::Error) {
        g_embed_a_failures = 1;
    } else {
        g_embed_a.armFirst();
    }
    PlanStep retrieval = retrievalStep("r2", kQueryA, "t1");
    retrieval.failure_policy.timeout_ms = 1000;
    rig.start("plan-A", kGoalA, {toolStep("t1", "owner_A"), retrieval});
    expect(g_tool_a.waitEntered() && waitUntil([] { return g_embed_a_calls == 1; }),
           name + ": prefetch started");
    pauseMs(1300);
    if (how == FailedPrefetch::Timeout) {
        g_embed_a.release();
        pauseMs(300);
    }
    expect(g_embed_a_calls == 1, name + ": not prefetched again while the dependency runs");
    g_tool_a.release();
    // A prefetch that never finishes is still held here.
    rig.finish(name);
    expect(contains(rig.resultOf("r2"), "RESULT_A"), name + ": step has its result");
    expect(g_embed_a_calls == 2, name + ": step gets one normal attempt");
}

/** The normal attempt decides the outcome, and nothing retries after it. */
void testPrefetchAndStepFail(const fs::path& ws) {
    const std::string name = "prefetch and step both fail";
    Rig rig(ws);
    g_tool_a.arm();
    g_embed_a_failures = 100;
    rig.start("plan-A", kGoalA, {toolStep("t1", "owner_A"), retrievalStep("r2", kQueryA, "t1")});
    expect(g_tool_a.waitEntered() && waitUntil([] { return g_embed_a_calls == 1; }),
           name + ": prefetch started");
    pauseMs(300);
    g_tool_a.release();
    rig.finish(name, PlanStatus::FAILED);
    pauseMs(200);
    expect(g_embed_a_calls == 2, name + ": one prefetch and one normal attempt");
}

/** One dependency has failed and another still runs. A prefetch could never be used. */
void testNoPrefetchAfterFailedDependency(const fs::path& ws) {
    const std::string name = "failed and running dependencies";
    Rig rig(ws);
    g_tool_b.arm();
    PlanStep retrieval = retrievalStep("r2", kQueryA);
    retrieval.depends_on = {"t1", "t2"};
    rig.start("plan-A", kGoalA,
              {toolStep("t1", "owner_A then_fail"), toolStep("t2", "owner_B", "t1"), retrieval});
    expect(g_tool_b.waitEntered(), name + ": one failed, one running");
    pauseMs(800);
    expect(g_embed_a_calls == 0, name + ": no prefetch is started");
    g_tool_b.release();
    rig.finish(name, PlanStatus::FAILED);
    expect(g_embed_a_calls == 1 && contains(rig.resultOf("r2"), "RESULT_A"),
           name + ": step runs once");
}

/** A retrieval step that names a tool runs it, so it must wait for its dependency. */
void testToolRetrieval(const fs::path& ws, bool dependency_fails) {
    const std::string name = std::string("retrieval naming a tool, dependency ") +
                             (dependency_fails ? "fails" : "succeeds");
    Rig rig(ws);
    g_llm_a.arm();
    g_tool_a.arm();
    PlanStep named = retrievalStep("r2", kQueryB, "t1");
    named.payload["tool"] = "web_scrape";
    named.payload["note"] = "owner_B";
    PlanStep first = llmStep("t1", "answer owner_A");
    if (dependency_fails) {
        first = toolStep("t1", "owner_A then_fail");
        first.failure_policy.abort_on_failure = true;
    }
    rig.start("plan-A", kGoalA, {first, named});
    expect(dependency_fails ? g_tool_a.waitEntered() : g_llm_a.waitEntered(),
           name + ": dependency is running");
    pauseMs(300);
    expect(g_tool_b_runs == 0, name + ": tool does not run early");
    g_llm_a.release();
    g_tool_a.release();
    rig.finish(name, dependency_fails ? PlanStatus::FAILED : PlanStatus::COMPLETED);
    pauseMs(300);
    expect(g_tool_b_runs == (dependency_fails ? 0 : 1), name + ": tool runs only when due, once");
}

/** r2 in the revised plan holds only what its own query found. */
void expectRevised(Rig& rig, const std::string& name) {
    expect(rig.planner->revisions == 1, name + ": plan was revised once");
    expect(contains(rig.resultOf("r2"), "RESULT_B") && !contains(rig.resultOf("r2"), "RESULT_A"),
           name + ": revised step has its own result");
}

/** The failed dependency triggers a revision while the prefetch is still running. */
void testRevisionAfterFailedDependency(const fs::path& ws) {
    const std::string name = "revision after failed dependency, running prefetch";
    Rig rig(ws);
    g_tool_a.arm();
    g_tool_b.arm();
    g_embed_a.arm();
    rig.planner->on_revise = [](const Plan& existing) {
        Plan plan = existing;
        plan.steps = {toolStep("b1", "owner_B"), retrievalStep("r2", kQueryB, "b1")};
        return plan;
    };
    PlanStep first = toolStep("t1", "owner_A then_fail");
    first.failure_policy.revise_plan_on_failure = true;
    rig.start("plan-A", kGoalA, {first, retrievalStep("r2", kQueryA, "t1")});
    expect(g_tool_a.waitEntered() && g_embed_a.waitEntered(), name + ": prefetch is running");
    g_tool_a.release();
    expect(g_tool_b.waitEntered(), name + ": revised plan is running");
    g_embed_a.release();
    pauseMs(300);
    g_tool_b.release();
    rig.finish(name);
    expectRevised(rig, name);
}

/** r2 waited for its slow prefetch, then a later step failed and r2 was revised. */
void testRevisionAfterSlowPrefetch(const fs::path& ws) {
    const std::string name = "revision after slow prefetch";
    Rig rig(ws);
    g_tool_a.arm();
    g_embed_a.arm();
    rig.planner->on_revise = [](const Plan& existing) {
        Plan plan = existing;
        plan.steps = {toolStep("b1", "owner_B"), retrievalStep("r2", kQueryB, "b1")};
        return plan;
    };
    PlanStep last = toolStep("f3", "owner_A then_fail", "r2");
    last.failure_policy.revise_plan_on_failure = true;
    rig.start("plan-A", kGoalA,
              {toolStep("t1", "owner_A"), retrievalStep("r2", kQueryA, "t1"), last});
    expect(g_tool_a.waitEntered() && g_embed_a.waitEntered(), name + ": prefetch is running");
    g_tool_a.release();
    pauseMs(300);
    g_embed_a.release();
    rig.finish(name);
    expectRevised(rig, name);
    expect(g_embed_a_calls == 1, name + ": first query ran once");
}

/**
 * A parallel step fails while r2's prefetch is finished and its dependency still runs.
 * The prefetch is dropped even when r2 is unchanged. The running dependency is kept.
 */
void testRevisionWithFinishedPrefetch(const fs::path& ws, bool changed) {
    const std::string name =
        std::string("revision with finished prefetch, step ") + (changed ? "changed" : "unchanged");
    Rig rig(ws);
    g_llm_a.arm();
    g_tool_a.arm();
    rig.planner->on_revise = [changed](const Plan& existing) {
        Plan plan = existing;
        for (PlanStep& step : plan.steps) {
            if (step.step_id == "p") {
                step = toolStep("p2", "owner_B");
            } else if (step.step_id == "r2" && changed) {
                step = retrievalStep("r2", kQueryB, "l1");
            }
        }
        return plan;
    };
    PlanStep failing = toolStep("p", "owner_A then_fail");
    failing.failure_policy.revise_plan_on_failure = true;
    rig.start("plan-A", kGoalA,
              {llmStep("l1", "answer owner_A"), retrievalStep("r2", kQueryA, "l1"), failing});
    expect(g_llm_a.waitEntered() && g_tool_a.waitEntered() && rig.waitRetrievals(1),
           name + ": prefetch finished");
    pauseMs(200);
    // The revision waits for the LLM lock, so l1 is still in flight when p fails.
    g_tool_a.release();
    expect(waitUntil([] { return g_tool_a_finished == 1; }), name + ": parallel step failed");
    pauseMs(300);
    g_llm_a.release();
    rig.finish(name);
    if (changed) {
        expectRevised(rig, name);
    } else {
        expect(rig.planner->revisions == 1 && contains(rig.resultOf("r2"), "RESULT_A"),
               name + ": step has its own result");
        expect(g_embed_a_calls == 2, name + ": retrieval is repeated once");
    }
    const auto events = rig.eventsOf("plan-A");
    expect(std::count(events.begin(), events.end(), "l1:start") == 1 &&
               contains(rig.resultOf("l1"), "RESULT_A"),
           name + ": running step delivers its result without a second run");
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
    for (const Successor kind :
         {Successor::Reflection, Successor::Assessment, Successor::ReflectionAfterFailedHandoff}) {
        for (const Leftover when :
             {Leftover::BeforePlanning, Leftover::WhilePlanning, Leftover::AfterInstall}) {
            testSuccessor(ws, kind, when);
        }
    }
    testSuccessorSafeguard(ws, false);
    testSuccessorSafeguard(ws, true);
    testSlowPrefetch(ws);
    for (const FailedPrefetch how :
         {FailedPrefetch::Error, FailedPrefetch::Timeout, FailedPrefetch::Hang}) {
        testFailedPrefetch(ws, how);
    }
    testPrefetchAndStepFail(ws);
    testNoPrefetchAfterFailedDependency(ws);
    testToolRetrieval(ws, false);
    testToolRetrieval(ws, true);
    testRevisionAfterFailedDependency(ws);
    testRevisionAfterSlowPrefetch(ws);
    testRevisionWithFinishedPrefetch(ws, true);
    testRevisionWithFinishedPrefetch(ws, false);
    testShutdown(ws);
    if (g_failures > 0) {
        std::cerr << g_failures << " cross-plan isolation assertion(s) failed\n";
        return 1;
    }
    std::cout << "All cross-plan result isolation tests passed\n";
    return 0;
}
