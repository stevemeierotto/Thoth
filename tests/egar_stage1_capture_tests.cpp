/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 1 experience capture regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "executive_controller.h"
#include "experience_capture.h"
#include "goal_text_utils.h"
#include "itool.h"
#include "memory.h"
#include "plan.h"
#include "planner_injection_config.h"
#include "tools.h"
#include "trajectory.h"
#include "workflow_engine.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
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

struct EnvGuard {
    const char* prev_workspace = nullptr;
    const char* prev_logs = nullptr;
    const char* prev_mock = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        root = "/tmp/thoth-egar-s1-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
    }
    ~EnvGuard() {
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_MOCK_LLM", prev_mock);
    }
    static void restore(const char* key, const char* value) {
        if (value) setenv(key, value, 1);
        else unsetenv(key);
    }
};

class StatusTool : public ITool {
public:
    StatusTool(std::string name, bool ok) : name_(std::move(name)), ok_(ok) {}
    std::string name() const override { return name_; }
    std::string description() const override { return "egar stage1 probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "egar stage1 fail"}};
    }
private:
    std::string name_;
    bool ok_;
};

class ScriptPlanner : public IPlanner {
public:
    Plan plan;
    int calls = 0;
    std::string seen_goal;
    std::mutex mu;
    Plan create_plan(const std::string& goal) override {
        std::lock_guard<std::mutex> lock(mu);
        ++calls;
        seen_goal = goal;
        Plan out = plan;
        if (calls > 1) {
            out.plan_id = plan.plan_id.empty() ? "successor-plan" : plan.plan_id;
            // Successor create_plan may carry planner capture from a real planner;
            // ScriptPlanner returns a clean plan so predecessor links are the signal.
        }
        return out;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
};

bool waitFor(const std::function<bool()>& ready, int seconds = 8) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (ready()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

PlanStep toolStep(const std::string& id, const std::string& tool, StepStatus status) {
    PlanStep step;
    step.step_id = id;
    step.description = id;
    step.type = StepType::TOOL;
    step.payload = {{"tool", tool}};
    step.status = status;
    step.failure_policy.max_retries = 0;
    return step;
}

std::optional<Plan> loadActive(Memory& memory, const std::string& session) {
    const auto row = memory.getActivePlan(session);
    if (!row) return std::nullopt;
    return Plan::from_json(nlohmann::json::parse(row->steps_json));
}

void testLegacyTrajectoryLoad() {
    const nlohmann::json legacy = {
        {"trajectory_id", "traj-legacy"},
        {"goal", "legacy goal"},
        {"plan_initial", {{"plan_id", "p-legacy"}, {"goal", "legacy goal"}, {"steps", nlohmann::json::array()}}},
        {"steps", nlohmann::json::array()},
        {"results", nlohmann::json::object()},
        {"revisions", nlohmann::json::array()},
        {"final_status", 1},
        {"success_score", 1.0},
        {"created_at", 1},
        {"embedding", nlohmann::json::array()},
    };
    const Thoth::Trajectory t = Thoth::Trajectory::from_json(legacy);
    expect(!t.capture_present, "legacy trajectory loads without capture");
    expect(t.trajectory_id == "traj-legacy", "legacy trajectory id preserved");
    expect(!t.plan_initial.experience_capture_present, "legacy plan_initial has no experience_capture");
}

void testEpistemicLabels() {
    const auto mechanical =
        Thoth::ExperienceCapture::buildMechanicalCompletion(PlanStatus::COMPLETED, 0.9f);
    expect(mechanical.value("kind", "") == "mechanical", "mechanical kind labeled");
    expect(!mechanical.contains("verified_outcome"), "verified_outcome omitted");

    Thoth::ExperienceCapture::PlannerSelectionSnapshot selected;
    selected.strategy_selected = true;
    selected.strategy_id = "strat-1";
    Thoth::PlannerPromptMetrics metrics;
    metrics.experience_dropped = false;
    metrics.strategy_bytes = 12;
    const nlohmann::json ctx =
        Thoth::ExperienceCapture::buildObservedPlannerContext(selected, metrics, "model");
    expect(ctx["inference_delivery"].value("model_inference_succeeded", false) == true,
           "model inference delivery true for plan_origin=model");
    expect(ctx["inference_delivery"].value("experience_assembled_into_prompt", false) == true,
           "assembled experience distinct flag true when delivered");

    const nlohmann::json fallback =
        Thoth::ExperienceCapture::buildObservedPlannerContext(selected, metrics, "fallback");
    expect(fallback["inference_delivery"].value("model_inference_succeeded", true) == false,
           "fallback plan_origin is not successful model inference");
    expect(fallback["inference_delivery"].value("experience_assembled_into_prompt", false) == true,
           "assembled experience can be true even when inference used fallback");
}

void testSelectedVsDelivered() {
    Thoth::ExperienceCapture::PlannerSelectionSnapshot selected;
    selected.strategy_selected = true;
    selected.strategy_id = "s-drop";
    selected.strategy_similarity = 0.9f;
    selected.trajectory_selected = true;
    selected.trajectory_id = "traj-drop";
    selected.include_prior_synthesis = true;
    selected.plan_reuse_selected = true;

    Thoth::PlannerPromptMetrics dropped;
    dropped.experience_dropped = true;
    dropped.strategy_bytes = 100;
    dropped.trajectory_bytes = 200;
    dropped.plan_reuse_bytes = 50;
    dropped.total_bytes = 1000;
    const auto ctx = Thoth::ExperienceCapture::buildObservedPlannerContext(selected, dropped, "fallback");
    expect(ctx["selected"].value("strategy_id", "") == "s-drop", "selected strategy retained when dropped");
    expect(ctx["selected"].value("trajectory_id", "") == "traj-drop", "selected trajectory retained when dropped");
    expect(ctx["selected"].value("plan_reuse_selected", false) == true, "selected plan reuse retained");
    expect(ctx["delivered"].value("experience_dropped", false) == true, "delivered marks experience_dropped");
    expect(ctx["delivered"].value("strategy_delivered", true) == false, "strategy not delivered when dropped");
    expect(ctx["delivered"].value("trajectory_delivered", true) == false, "trajectory not delivered when dropped");
    expect(ctx["delivered"].value("plan_reuse_delivered", true) == false, "plan reuse not delivered when dropped");
    expect(ctx["inference_delivery"].value("experience_assembled_into_prompt", true) == false,
           "assembled false when experience dropped");
    expect(ctx["inference_delivery"].value("model_inference_succeeded", true) == false,
           "inference delivery false for fallback");

    Thoth::PlannerPromptMetrics kept;
    kept.experience_dropped = false;
    kept.strategy_bytes = 100;
    kept.trajectory_bytes = 200;
    kept.plan_reuse_bytes = 50;
    kept.total_bytes = 4096;
    const auto ok = Thoth::ExperienceCapture::buildObservedPlannerContext(selected, kept, "model");
    expect(ok["delivered"].value("strategy_delivered", false) == true, "strategy delivered when kept");
    expect(ok["delivered"].value("trajectory_delivered", false) == true, "trajectory delivered when kept");
    expect(ok["delivered"].value("plan_reuse_delivered", false) == true, "plan reuse delivered when kept");
    expect(ok["delivered"].value("strategy_bytes", 0) == 100, "delivered byte metrics match PlannerPromptMetrics");
    expect(ok["delivered"].value("trajectory_bytes", 0) == 200, "trajectory_bytes match metrics");
    expect(ok["inference_delivery"].value("experience_assembled_into_prompt", false) == true,
           "assembled true on delivered path");
    expect(ok["inference_delivery"].value("model_inference_succeeded", false) == true,
           "model inference succeeded on delivered path");
}

void testUnverifiedWordingPreserved() {
    nlohmann::json traj_for_excerpt = {
        {"trajectory_id", "t1"},
        {"steps", nlohmann::json::array()},
    };
    traj_for_excerpt["steps"].push_back({
        {"step_id", "llm-1"},
        {"type", static_cast<int>(StepType::LLM)},
        {"result", {{"data", {{"response", "Prior answer body for excerpt."}}}}},
    });
    const std::string injection = Thoth::formatTrajectoryInjection(
        "prior goal",
        1.0f,
        traj_for_excerpt.dump(),
        true,
        200);
    expect(injection.find("Prior synthesis (unverified experience, excerpt):") != std::string::npos,
           "prior-synthesis excerpt still says unverified experience");
}

void testPromptDeliveredEvidenceAndResolvableRefs() {
    EnvGuard env("evidence");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    // Force truncation after the first chunk block.
    const std::string chunk_a(40, 'A');
    const std::string chunk_b(40, 'B');
    const std::string chunk_c(40, 'C');
    // Each block is "--- f ---\n" + content + "\n\n". Cap so only first fits.
    const std::string first_block = "--- a.md ---\n" + chunk_a + "\n\n";
    config.synthesis_max_context_chars = static_cast<int>(first_block.size());

    auto memory = std::make_shared<Memory>(config);
    Thoth::WorkflowEngine engine(nullptr, nullptr, memory, nullptr, nullptr);
    engine.setConfig(&config);

    PlanStep step;
    step.step_id = "synthesize";
    step.type = StepType::LLM;
    step.description = "Synthesize";

    Thoth::StepExecutionContext ctx;
    ctx.goal = "stage1 evidence goal";
    Thoth::PriorStepContext prior;
    prior.step_id = "retrieve-1";
    prior.step_type = static_cast<int>(StepType::RETRIEVAL);
    prior.description = "Retrieve";
    prior.result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array({
               {{"file", "a.md"}, {"content", chunk_a}},
               {{"file", "b.md"}, {"content", chunk_b}},
               {{"file", "c.md"}, {"content", chunk_c}},
           })}}}};
    ctx.prior_steps.push_back(prior);

    const Thoth::StepResult result = engine.executeStep(step, "s1-evidence", ctx);
    expect(result.success, "mock LLM synthesis succeeds");
    expect(result.data.value("conclusion_kind", "") == "model_generated",
           "LLM conclusion tagged model_generated");
    expect(!result.data.contains("verified_outcome"), "verified_outcome absent on LLM result");
    expect(result.data.value("synthesis_context_truncated", false) == true,
           "synthesis context truncated");

    const auto& evidence = result.data["included_evidence"];
    expect(evidence.is_array() && evidence.size() == 1,
           "included_evidence length matches prompt-delivered chunks only");
    expect(evidence[0].value("source_step_id", "") == "retrieve-1", "evidence source_step_id");
    expect(evidence[0].value("chunk_index", -1) == 0, "evidence chunk_index is first chunk");
    const std::string sha_a = Thoth::sha256Hex(chunk_a);
    expect(evidence[0].value("content_sha256", "") == sha_a, "evidence sha matches included chunk");

    const std::string prompt = result.data["data"].value("synthesis_prompt", "");
    expect(prompt.find(chunk_a) != std::string::npos, "assembled prompt contains included chunk");
    expect(prompt.find(chunk_b) == std::string::npos, "omitted truncated chunk absent from prompt");
    expect(prompt.find(chunk_c) == std::string::npos, "second omitted chunk absent from prompt");

    // Resolvable from trajectory_json alone (no RAG / Decision Trace).
    Thoth::Trajectory traj;
    traj.trajectory_id = "traj-evidence";
    traj.goal = ctx.goal;
    Thoth::RecordedStep retrieval;
    retrieval.step_id = "retrieve-1";
    retrieval.type = StepType::RETRIEVAL;
    retrieval.result = prior.result;
    traj.steps.push_back(retrieval);
    Thoth::RecordedStep llm;
    llm.step_id = "synthesize";
    llm.type = StepType::LLM;
    llm.result = result.data;
    traj.steps.push_back(llm);

    const nlohmann::json traj_json = traj.to_json();
    const auto resolved =
        Thoth::ExperienceCapture::resolveIncludedEvidenceContent(traj_json, evidence[0]);
    expect(resolved.has_value() && *resolved == chunk_a,
           "included_evidence resolves from trajectory_json alone");
    expect(!result.data["data"].contains("chunks"),
           "LLM result does not duplicate full retrieval chunk bodies");
}

void testReflectionForwardLinkAndResume() {
    EnvGuard env("reflect");
    unsetenv("THOTH_MOCK_LLM");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("reflect_fail", false));
    tools->registerTool(std::make_unique<StatusTool>("reflect_ok", true));

    Plan first;
    first.plan_id = "p0-plan";
    first.goal = "stage1 reflection";
    first.plan_origin = "model";
    first.steps = {toolStep("fail-1", "reflect_fail", StepStatus::PENDING)};

    Plan successor;
    successor.plan_id = "p1-plan";
    successor.goal = "ignored";
    successor.plan_origin = "model";
    successor.experience_capture_present = true;
    successor.experience_capture = {
        {"observed_planner_context",
         {{"selected", {{"strategy_selected", false}}},
          {"delivered", {{"experience_dropped", false}}},
          {"inference_delivery",
           {{"experience_assembled_into_prompt", false},
            {"model_inference_succeeded", true},
            {"plan_origin", "model"}}}}}};
    // P1 also fails; max_reflections=1 prevents a second handoff so P1 terminates.
    successor.steps = {toolStep("next-1", "reflect_fail", StepStatus::PENDING)};

    memory->setActiveSessionId("s1-reflect");

    // First call returns P0; second call (continue_pending_reflection) returns P1.
    struct SwitchingPlanner : public IPlanner {
        Plan first_plan;
        Plan second_plan;
        int calls = 0;
        std::mutex mu;
        Plan create_plan(const std::string& goal) override {
            std::lock_guard<std::mutex> lock(mu);
            ++calls;
            if (calls == 1) {
                Plan out = first_plan;
                out.goal = goal;
                return out;
            }
            Plan out = second_plan;
            out.goal = goal;
            return out;
        }
        Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
    };

    auto switching = std::make_shared<SwitchingPlanner>();
    switching->first_plan = first;
    switching->second_plan = successor;
    Thoth::ExecutiveController live(switching, tools, nullptr, memory);
    live.set_config(&config);
    live.set_session_id("s1-reflect");
    live.set_max_reflections(1);
    live.execute_goal(first.goal);

    const bool p0_durable = waitFor([&]() {
        const auto traj = memory->loadTrajectory("traj-p0-plan");
        if (!traj) return false;
        const Thoth::Trajectory parsed =
            Thoth::Trajectory::from_json(nlohmann::json::parse(traj->trajectory_json));
        return parsed.capture_present
            && parsed.capture.contains("reflection_observed")
            && parsed.capture["reflection_observed"].value("triggered", false);
    });
    expect(p0_durable, "P0 trajectory stamped reflection_observed before successor");

    if (p0_durable) {
        const auto traj0 = memory->loadTrajectory("traj-p0-plan");
        const Thoth::Trajectory parsed0 =
            Thoth::Trajectory::from_json(nlohmann::json::parse(traj0->trajectory_json));
        expect(parsed0.capture["reflection_observed"].value("predecessor_plan_id", "") == "p0-plan",
               "reflection_observed.predecessor_plan_id is P0");
        expect(!parsed0.capture["reflection_observed"].contains("successor_plan_id"),
               "reflection_observed has no successor_plan_id (forward-only)");
        expect(parsed0.capture.contains("mechanical_completion"), "mechanical_completion present");
        expect(!parsed0.capture["mechanical_completion"].contains("verified_outcome"),
               "verified_outcome absent on mechanical completion");
    }

    // Successor linkage may appear first on the active row, then on traj-p1 after terminal store.
    const bool p1_linked = waitFor([&]() {
        const auto active = loadActive(*memory, "s1-reflect");
        if (active && active->plan_id == "p1-plan"
            && active->experience_capture_present
            && active->experience_capture.value("predecessor_plan_id", "") == "p0-plan") {
            return true;
        }
        const auto traj1 = memory->loadTrajectory("traj-p1-plan");
        if (!traj1) return false;
        const Thoth::Trajectory parsed1 =
            Thoth::Trajectory::from_json(nlohmann::json::parse(traj1->trajectory_json));
        return parsed1.capture_present
            && parsed1.capture.value("predecessor_plan_id", "") == "p0-plan"
            && parsed1.plan_initial.experience_capture_present
            && parsed1.plan_initial.experience_capture.value("predecessor_plan_id", "") ==
                   "p0-plan";
    });
    expect(p1_linked, "successor carries predecessor_plan_id (active or traj-p1)");

    if (p1_linked) {
        std::optional<Plan> linked_plan = loadActive(*memory, "s1-reflect");
        if (!linked_plan || linked_plan->plan_id != "p1-plan") {
            const auto traj1 = memory->loadTrajectory("traj-p1-plan");
            expect(traj1.has_value(), "traj-p1 loadable when active row already cleared");
            if (traj1) {
                const Thoth::Trajectory parsed1 =
                    Thoth::Trajectory::from_json(nlohmann::json::parse(traj1->trajectory_json));
                linked_plan = parsed1.plan_initial;
                expect(parsed1.capture.value("predecessor_trajectory_id", "") == "traj-p0-plan",
                       "traj-p1 capture.predecessor_trajectory_id points at P0");
            }
        }
        if (linked_plan) {
            expect(linked_plan->experience_capture.value("predecessor_trajectory_id", "") ==
                       "traj-p0-plan",
                   "successor predecessor_trajectory_id points at P0 traj");
            expect(linked_plan->experience_capture.contains("observed_planner_context"),
                   "successor retains planner capture alongside predecessor links");
        }

        // Simulated crash after P1 persist: rehydrate active_plans from successor plan JSON.
        Plan resumed = linked_plan.value_or(successor);
        resumed.plan_id = "p1-plan";
        resumed.status = PlanStatus::ACTIVE;
        resumed.steps = {toolStep("next-1", "reflect_ok", StepStatus::PENDING)};
        resumed.experience_capture_present = true;
        resumed.experience_capture["predecessor_plan_id"] = "p0-plan";
        resumed.experience_capture["predecessor_trajectory_id"] = "traj-p0-plan";

        auto tools2 = std::make_shared<ToolRegistry>();
        tools2->registerTool(std::make_unique<StatusTool>("reflect_ok", true));
        auto idlePlanner = std::make_shared<ScriptPlanner>();
        idlePlanner->plan = resumed;
        Thoth::ExecutiveController resume_ctrl(idlePlanner, tools2, nullptr, memory);
        resume_ctrl.set_config(&config);
        resume_ctrl.set_session_id("s1-reflect-resume");
        memory->setActiveSessionId("s1-reflect-resume");
        resume_ctrl.set_max_reflections(0);
        resume_ctrl.resume_from_plan(resumed);

        const bool resumed_ok = waitFor([&]() {
            const auto after = loadActive(*memory, "s1-reflect-resume");
            return after && after->plan_id == "p1-plan"
                && after->experience_capture.value("predecessor_plan_id", "") == "p0-plan";
        });
        expect(resumed_ok, "resume preserves successor predecessor_* links via active_plans");

        // No obligation to rewrite P0 after P1 exists.
        const auto traj0_again = memory->loadTrajectory("traj-p0-plan");
        expect(traj0_again.has_value(), "P0 trajectory remains loadable without rewrite");
        const Thoth::Trajectory parsed0b =
            Thoth::Trajectory::from_json(nlohmann::json::parse(traj0_again->trajectory_json));
        expect(!parsed0b.capture["reflection_observed"].contains("successor_plan_id"),
               "P0 still has no successor_plan_id after P1");
    }
}

}  // namespace

int main() {
    testLegacyTrajectoryLoad();
    testEpistemicLabels();
    testSelectedVsDelivered();
    testUnverifiedWordingPreserved();
    testPromptDeliveredEvidenceAndResolvableRefs();
    testReflectionForwardLinkAndResume();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 1 capture assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 1 capture regressions passed\n";
    return 0;
}
