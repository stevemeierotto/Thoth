/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 2 Slice B information-flow regressions
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */
#include "config.h"
#include "controller_event.h"
#include "episode_events.h"
#include "executive_controller.h"
#include "experience_evaluation.h"
#include "generation_call_log.h"
#include "iplanner.h"
#include "itool.h"
#include "llm_interface.h"
#include "memory.h"
#include "memory_repository.h"
#include "plan.h"
#include "robustness_mock_responses.h"
#include <mutex>
#include "tools.h"
#include "trajectory.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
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
        root = "/tmp/thoth-egar-s2b-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        Thoth::RobustnessMockResponses::reset();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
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
    std::string description() const override { return "egar stage2 sliceb probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "sliceb fail"}};
    }
private:
    std::string name_;
    bool ok_;
};

class ScriptPlanner : public IPlanner {
public:
    Plan plan;
    Plan create_plan(const std::string& goal) override {
        Plan out = plan;
        out.goal = goal;
        return out;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
};

class CountingEpisodeChannel : public Thoth::IEpisodeEventChannel {
public:
    std::atomic<int> publish_count{0};
    void publish(const Thoth::EpisodeCompleted&) override { publish_count.fetch_add(1); }
    void subscribe(std::shared_ptr<Thoth::IEpisodeEventSubscriber>) override {}
};

bool waitFor(const std::function<bool()>& ready, int seconds = 12) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (ready()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

PlanStep toolStep(const std::string& id, const std::string& tool) {
    PlanStep step;
    step.step_id = id;
    step.description = id;
    step.type = StepType::TOOL;
    step.payload = {{"tool", tool}};
    step.status = StepStatus::PENDING;
    step.failure_policy.max_retries = 0;
    return step;
}

std::optional<Thoth::Trajectory> loadTraj(Memory& memory, const std::string& id) {
    const auto row = memory.loadTrajectory(id);
    if (!row) return std::nullopt;
    try {
        return Thoth::Trajectory::from_json(nlohmann::json::parse(row->trajectory_json));
    } catch (...) {
        return std::nullopt;
    }
}

const nlohmann::json* evalOf(const Thoth::Trajectory& t) {
    if (!t.capture_present || !t.capture.contains("evaluation")) return nullptr;
    return &t.capture["evaluation"];
}

std::vector<nlohmann::json> evalRowsForPlan(const std::string& plan_id) {
    std::vector<nlohmann::json> out;
    std::ifstream in(Thoth::GenerationCallLog::logFilePath());
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            const auto row = nlohmann::json::parse(line);
            if (row.value("call_type", "") == "experience_eval"
                && row.value("plan_id", "") == plan_id) {
                out.push_back(row);
            }
        } catch (...) {
        }
    }
    return out;
}

bool historyHas(const nlohmann::json& ev, const std::string& key) {
    return Thoth::ExperienceEvaluation::historyHasEvidenceKey(ev, key);
}

std::string stage2EvalJson(const std::string& gs_polarity,
                           const std::string& productive = "no") {
    return std::string("{")
        + "\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
          "\"rationale\":\"artifact ok\"},"
        + "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
          "\"rationale\":\"limited\"},"
        + "\"goal_satisfaction\":{\"polarity\":\"" + gs_polarity
        + "\",\"confidence\":\"medium\",\"rationale\":\"sliceb\"},"
        + "\"unresolved_reason\":\""
        + (gs_polarity == "positive" ? "" : "goal unmet") + "\","
        + "\"further_reasoning_productive\":\"" + productive + "\","
        + "\"next_action_or_blocker\":\""
        + (productive == "yes" ? "more work" : "") + "\"}";
}

Thoth::MemoryRepository::ActivePlanRecord activeRec(const Plan& plan,
                                                    const std::string& session) {
    Thoth::MemoryRepository::ActivePlanRecord rec;
    rec.plan_id = plan.plan_id;
    rec.session_id = session;
    rec.goal = plan.goal;
    rec.steps_json = plan.to_json().dump();
    rec.current_index = static_cast<int>(plan.current_index);
    rec.controller_state = "COMPLETED";
    rec.created_at_ms = plan.created_at_ms;
    rec.updated_at_ms = plan.updated_at_ms;
    return rec;
}

}  // namespace

namespace Thoth {

struct ExecutiveControllerSliceBTestAccess {
    static ExecutiveController::Stage2EvalBoundaryResult ensureStage2(ExecutiveController& c) {
        return c.ensure_stage2_evaluation_durable();
    }
    static void reconcile(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.reconcile_trajectory_from_durable_unlocked();
    }
    static void setTrajectory(ExecutiveController& c, const Trajectory& t) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.current_trajectory_ = t;
    }
    static void setPlan(ExecutiveController& c, const Plan& p) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.current_plan_ = p;
    }
    static Plan plan(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.current_plan_;
    }
    static bool publishOnce(ExecutiveController& c, bool goal_ok, float score) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.publish_terminal_episode_once_unlocked(goal_ok, score);
    }
    static Trajectory trajectory(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.current_trajectory_;
    }
};

}  // namespace Thoth

namespace {

using Thoth::ExecutiveControllerSliceBTestAccess;
using Thoth::ControllerState;

void testMechanicalCompletionIgnoresNegativeGoalSatisfaction() {
    EnvGuard env("mech");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));

    Plan plan;
    plan.plan_id = "p-s2b-mech";
    plan.goal = "sliceb mechanical";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2b_ok")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("negative", "yes"));

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-mech");
    ctrl.set_max_reflections(0);
    ctrl.set_llm_interface(&llm);
    memory->setActiveSessionId("s2b-mech");
    ctrl.execute_goal(plan.goal);

    expect(waitFor([&]() {
               return !ctrl.is_running() && ctrl.get_state() == ControllerState::COMPLETED;
           }),
           "mech: reaches COMPLETED");
    expect(ctrl.get_state() == ControllerState::COMPLETED,
           "mech: negative GS does not change COMPLETED");

    auto traj = loadTraj(*memory, "traj-p-s2b-mech");
    expect(traj.has_value(), "mech: traj durable");
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["goal_satisfaction"].value("polarity", "") == "negative",
           "mech: GS negative recorded");
    expect(ev && (*ev)["goal_progress"].value("further_reasoning_productive", "") == "yes",
           "mech: productive yes recorded without continuation");
    expect(ev && historyHas(*ev, "autonomous_infer:traj-p-s2b-mech:0"),
           "mech: durable Stage 2 success key");
}

void testProductiveYesDoesNotTriggerReflection() {
    EnvGuard env("noref");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));

    Plan plan;
    plan.plan_id = "p-s2b-noref";
    plan.goal = "sliceb no reflection";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2b_ok")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "yes"));

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-noref");
    ctrl.set_max_reflections(3);
    ctrl.set_llm_interface(&llm);
    memory->setActiveSessionId("s2b-noref");
    ctrl.execute_goal(plan.goal);

    expect(waitFor([&]() { return !ctrl.is_running(); }), "noref: finished");
    expect(ctrl.get_state() == ControllerState::COMPLETED,
           "noref: completed without reflection successor");
    expect(ctrl.get_reflection_count() == 0, "noref: reflection_count stays 0");
}

void testPersistFailureLeavesRetryableUnsavedAssessment() {
    EnvGuard env("savefail");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));

    Plan plan;
    plan.plan_id = "p-s2b-savefail";
    plan.goal = "sliceb save fail";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2b_ok")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-savefail");
    ctrl.set_max_reflections(0);
    memory->setActiveSessionId("s2b-savefail");
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() {
               return memory->loadTrajectory("traj-p-s2b-savefail").has_value()
                   && !ctrl.is_running();
           }),
           "savefail: mechanical traj present");

    LLMInterface llm(LLMBackend::Ollama, &config);
    ctrl.set_llm_interface(&llm);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("negative", "no"));
    memory->failNextTrajectorySaveForTests();

    auto first = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
    expect(first.trajectory_found, "savefail: traj found");
    expect(first.inference_attempted, "savefail: inference attempted (unsaved retry path)");
    expect(!first.already_durable, "savefail: not already durable");
    expect(!first.durable_save_ok, "savefail: save failed");
    expect(!first.assessment_available, "savefail: assessment not available");

    auto traj = loadTraj(*memory, "traj-p-s2b-savefail");
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && !historyHas(*ev, "autonomous_infer:traj-p-s2b-savefail:0"),
           "savefail: no durable success key after failed save");
    expect(ev && !historyHas(*ev, "autonomous_infer_failed:traj-p-s2b-savefail:0"),
           "savefail: no durable failed key after failed save");
    {
        const auto rows = evalRowsForPlan("p-s2b-savefail");
        expect(rows.size() == 1, "savefail: generation call logged despite failed save");
        if (!rows.empty()) {
            expect(rows[0].value("validation_ok", false) == true,
                   "savefail: in-memory merge recorded on the generation row");
        }
    }

    Thoth::RobustnessMockResponses::push(stage2EvalJson("negative", "no"));
    auto second = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
    expect(second.inference_attempted, "savefail: retry infers again");
    expect(second.durable_save_ok && second.assessment_available,
           "savefail: retry becomes durable");
    traj = loadTraj(*memory, "traj-p-s2b-savefail");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && historyHas(*ev, "autonomous_infer:traj-p-s2b-savefail:0"),
           "savefail: durable success key after retry");
    {
        const auto rows = evalRowsForPlan("p-s2b-savefail");
        expect(rows.size() == 2, "savefail: retry is a second generation call");
        if (rows.size() == 2) {
            expect(rows[0].value("generation_id", "") != rows[1].value("generation_id", "x"),
                   "savefail: retry uses a new generation_id");
        }
    }

    auto third = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
    expect(third.already_durable && !third.inference_attempted,
           "savefail: subsequent call repeats durable eval without infer");
}

void testStaleCheckpointDoesNotOverwriteDurableStage2() {
    EnvGuard env("stale");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);

    const std::string traj_id = "traj-p-s2b-stale";
    nlohmann::json durable = {
        {"trajectory_id", traj_id},
        {"goal", "stale check"},
        {"capture_present", true},
        {"capture",
         {{"evaluation",
           {{"schema_version", 2},
            {"outcome_quality",
             {{"status", "provisional"}, {"polarity", "positive"}, {"confidence", "high"}}},
            {"learning_value",
             {{"status", "provisional"}, {"polarity", "mixed"}, {"confidence", "low"}}},
            {"goal_satisfaction",
             {{"status", "provisional"}, {"polarity", "negative"}, {"confidence", "medium"}}},
            {"goal_progress",
             {{"status", "provisional"},
              {"further_reasoning_productive", "no"},
              {"unresolved_reason", "unmet"},
              {"next_action_or_blocker", ""}}},
            {"history",
             nlohmann::json::array(
                 {{{"evidence_key", "autonomous_infer:traj-p-s2b-stale:0"},
                   {"actor", "experience_eval"}}})}}}}},
    };
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = traj_id;
    row.goal = "stale check";
    row.trajectory_json = durable.dump();
    row.success_score = 1.0f;
    row.plan_origin = "model";
    expect(memory->saveTrajectory(row), "stale: seed durable traj");

    Plan plan;
    plan.plan_id = "p-s2b-stale";
    plan.goal = "stale check";
    plan.status = PlanStatus::COMPLETED;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.working_trajectory_present = true;
    plan.working_trajectory = {
        {"trajectory_id", traj_id},
        {"goal", "stale check"},
        {"capture_present", true},
        {"capture",
         {{"evaluation",
           {{"schema_version", 2},
            {"outcome_quality", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"learning_value", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"goal_satisfaction", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"goal_progress", {{"status", "unevaluated"}}},
            {"history", nlohmann::json::array()}}}}},
    };

    auto tools = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<ScriptPlanner>();
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ExecutiveControllerSliceBTestAccess::setPlan(ctrl, plan);
    ExecutiveControllerSliceBTestAccess::setTrajectory(
        ctrl, Thoth::Trajectory::from_json(plan.working_trajectory));
    ExecutiveControllerSliceBTestAccess::reconcile(ctrl);

    LLMInterface llm(LLMBackend::Ollama, &config);
    ctrl.set_llm_interface(&llm);
    auto boundary = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
    expect(boundary.already_durable && !boundary.inference_attempted,
           "stale: durable Stage 2 reused without re-infer");

    auto traj = loadTraj(*memory, traj_id);
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["goal_satisfaction"].value("polarity", "") == "negative",
           "stale: durable GS polarity preserved");
}

void testDuplicateTerminalPublicationPreventedOnResume() {
    EnvGuard env("pub");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;

    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));
    Plan plan;
    plan.plan_id = "p-s2b-pub";
    plan.goal = "sliceb publish once";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2b_ok")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no"));

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-pub");
    ctrl.set_max_reflections(0);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    memory->setActiveSessionId("s2b-pub");
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "pub: finished");
    expect(channel.publish_count.load() == 1, "pub: single EpisodeCompleted on first completion");

    Plan resumed = ExecutiveControllerSliceBTestAccess::plan(ctrl);
    resumed.status = PlanStatus::COMPLETED;
    resumed.graph_reinforced = true;
    resumed.history_aging_done = true;
    resumed.episode_completed_published = true;
    resumed.plan_id = "p-s2b-pub";
    expect(memory->storeActivePlan(activeRec(resumed, "s2b-pub")),
           "pub: re-store active plan for resume");

    Thoth::ExecutiveController ctrl2(planner, tools, nullptr, memory);
    ctrl2.set_config(&config);
    ctrl2.set_episode_event_channel(&channel);
    ctrl2.set_llm_interface(&llm);
    ctrl2.resume_from_plan(resumed);
    expect(channel.publish_count.load() == 1,
           "pub: resume does not republish when marker already set");
}

void testResumeRetriesUnsavedThenDoesNotRepeatDurable() {
    EnvGuard env("resume");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;

    const std::string plan_id = "p-s2b-resume";
    const std::string traj_id = "traj-" + plan_id;
    nlohmann::json traj_json = {
        {"trajectory_id", traj_id},
        {"goal", "resume boundary"},
        {"success_score", 1.0},
        {"capture_present", true},
        {"capture",
         {{"mechanical_completion",
           {{"plan_status", "COMPLETED"}, {"success_score", 1.0}, {"all_steps_success", true}}},
          {"evaluation",
           {{"schema_version", 2},
            {"outcome_quality", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"learning_value", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"goal_satisfaction", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"goal_progress", {{"status", "unevaluated"}}},
            {"history", nlohmann::json::array()}}}}},
    };
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = traj_id;
    row.goal = "resume boundary";
    row.trajectory_json = traj_json.dump();
    row.success_score = 1.0f;
    row.plan_origin = "model";
    expect(memory->saveTrajectory(row), "resume: seed unevaluated traj");

    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "resume boundary";
    plan.status = PlanStatus::COMPLETED;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.episode_completed_published = false;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 1.0f;
    expect(memory->storeActivePlan(activeRec(plan, "s2b-resume")),
           "resume: store active plan");

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("mixed", "unclear"));

    auto tools = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<ScriptPlanner>();
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.resume_from_plan(plan);

    expect(channel.publish_count.load() == 1, "resume: publishes once after Stage 2");
    auto traj = loadTraj(*memory, traj_id);
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && historyHas(*ev, "autonomous_infer:" + traj_id + ":0"),
           "resume: Stage 2 durable after recovery");

    plan.episode_completed_published = true;
    expect(memory->storeActivePlan(activeRec(plan, "s2b-resume")),
           "resume: re-store for second recovery");
    Thoth::ExecutiveController ctrl2(planner, tools, nullptr, memory);
    ctrl2.set_config(&config);
    ctrl2.set_llm_interface(&llm);
    ctrl2.set_episode_event_channel(&channel);
    ctrl2.resume_from_plan(plan);
    expect(channel.publish_count.load() == 1, "resume: no duplicate publication");
}

nlohmann::json seedMechanicalCompletedTraj(const std::string& traj_id,
                                           const std::string& goal,
                                           bool with_stage2) {
    nlohmann::json history = nlohmann::json::array();
    nlohmann::json evaluation = {
        {"schema_version", 2},
        {"outcome_quality", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
        {"learning_value", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
        {"goal_satisfaction", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
        {"goal_progress", {{"status", "unevaluated"}}},
        {"history", history},
    };
    if (with_stage2) {
        evaluation = {
            {"schema_version", 2},
            {"outcome_quality",
             {{"status", "provisional"}, {"polarity", "positive"}, {"confidence", "medium"}}},
            {"learning_value",
             {{"status", "provisional"}, {"polarity", "mixed"}, {"confidence", "low"}}},
            {"goal_satisfaction",
             {{"status", "provisional"}, {"polarity", "negative"}, {"confidence", "medium"}}},
            {"goal_progress",
             {{"status", "provisional"},
              {"further_reasoning_productive", "no"},
              {"unresolved_reason", "unmet"},
              {"next_action_or_blocker", ""}}},
            {"history",
             nlohmann::json::array(
                 {{{"evidence_key", "autonomous_infer:" + traj_id + ":0"},
                   {"actor", "experience_eval"}}})},
        };
    }
    return {
        {"trajectory_id", traj_id},
        {"goal", goal},
        {"success_score", 1.0},
        {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
        {"capture_present", true},
        {"capture",
         {{"mechanical_completion",
           {{"kind", "mechanical"},
            {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
            {"success_score", 1.0}}},
          {"evaluation", evaluation}}},
    };
}

void testAbortDuringStage2PreservesMechanicalHistory() {
    EnvGuard env("abort-s2");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;
    std::atomic<int> plan_completed_events{0};

    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));
    Plan plan;
    plan.plan_id = "p-s2b-abort";
    plan.goal = "sliceb abort during stage2";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2b_ok")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("negative", "yes"));
    // Stage 3.1 should not run after abort disposition; leave no skeleton response.

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-abort");
    ctrl.set_max_reflections(0);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) {
            plan_completed_events.fetch_add(1);
        }
    });
    memory->setActiveSessionId("s2b-abort");

    Thoth::RobustnessMockResponses::setAfterPopHook([&]() {
        // Abort while Stage 2 generateCall holds the popped eval response.
        ctrl.abort();
    });
    ctrl.execute_goal(plan.goal);

    expect(waitFor([&]() {
               return !ctrl.is_running() && ctrl.get_state() == ControllerState::ABORTED;
           }),
           "abort-s2: reaches ABORTED");
    Thoth::RobustnessMockResponses::clearAfterPopHook();

    expect(ctrl.get_state() == ControllerState::ABORTED, "abort-s2: controller ABORTED");
    expect(ctrl.get_current_plan().status == PlanStatus::ABORTED,
           "abort-s2: plan disposition ABORTED");
    expect(channel.publish_count.load() == 0, "abort-s2: zero EpisodeCompleted");
    expect(plan_completed_events.load() == 0, "abort-s2: no PLAN_COMPLETED");

    auto traj = loadTraj(*memory, "traj-p-s2b-abort");
    expect(traj.has_value(), "abort-s2: mechanical traj present");
    if (traj) {
        expect(traj->final_status == PlanStatus::COMPLETED,
               "abort-s2: traj final_status stays mechanical COMPLETED");
        const auto* ev = evalOf(*traj);
        expect(ev != nullptr, "abort-s2: evaluation object present");
        // Stage 2 may have saved after abort raced the generateCall return.
        if (ev && historyHas(*ev, "autonomous_infer:traj-p-s2b-abort:0")) {
            expect((*ev)["goal_satisfaction"].value("polarity", "") == "negative",
                   "abort-s2: durable Stage 2 preserved when save won");
        }
    }
}

void testAbortedResumeDoesNotPublishOrInfer() {
    EnvGuard env("abort-resume");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;

    const std::string plan_id = "p-s2b-aborted";
    const std::string traj_id = "traj-" + plan_id;
    const auto traj_json = seedMechanicalCompletedTraj(traj_id, "aborted resume", true);
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = traj_id;
    row.goal = "aborted resume";
    row.trajectory_json = traj_json.dump();
    row.success_score = 1.0f;
    row.plan_origin = "model";
    expect(memory->saveTrajectory(row), "abort-resume: seed durable traj");

    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "aborted resume";
    plan.status = PlanStatus::ABORTED;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.episode_completed_published = false;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 1.0f;
    auto rec = activeRec(plan, "s2b-aborted");
    rec.controller_state = "ABORTED";
    expect(memory->storeActivePlan(rec), "abort-resume: store ABORTED checkpoint");

    // Any Stage 2 / Stage 3.1 mock would mean unexpected inference.
    LLMInterface llm(LLMBackend::Ollama, &config);
    auto tools = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<ScriptPlanner>();
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.resume_from_plan(plan);

    expect(channel.publish_count.load() == 0,
           "abort-resume: no EpisodeCompleted (including FAILED)");
    expect(ctrl.get_state() == ControllerState::ABORTED, "abort-resume: stays ABORTED");
    expect(Thoth::RobustnessMockResponses::size() == 0,
           "abort-resume: no mock LLM responses were consumed");

    auto traj = loadTraj(*memory, traj_id);
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && historyHas(*ev, "autonomous_infer:" + traj_id + ":0"),
           "abort-resume: prior durable Stage 2 preserved");
    expect(ev && (*ev)["goal_satisfaction"].value("polarity", "") == "negative",
           "abort-resume: mechanical/assessment history unchanged");
}

void testMarkerPersistFailureRetainsWithoutBlocking() {
    EnvGuard env("marker-fail");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;

    const std::string plan_id = "p-s2b-marker";
    const std::string traj_id = "traj-" + plan_id;
    const auto traj_json = seedMechanicalCompletedTraj(traj_id, "marker persist", true);
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = traj_id;
    row.goal = "marker persist";
    row.trajectory_json = traj_json.dump();
    row.success_score = 1.0f;
    row.plan_origin = "model";
    expect(memory->saveTrajectory(row), "marker-fail: seed traj");

    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "marker persist";
    plan.status = PlanStatus::COMPLETED;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.episode_completed_published = false;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 1.0f;
    expect(memory->storeActivePlan(activeRec(plan, "s2b-marker")),
           "marker-fail: store active plan");

    LLMInterface llm(LLMBackend::Ollama, &config);
    // Stage 2 already durable; Stage 3.1 may run after publish.

    auto tools = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<ScriptPlanner>();
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-marker");
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);

    // resume_from_plan persists once before finishHistoryTail; publish persists again.
    memory->failNextActivePlanStoresForTests(2);
    ctrl.resume_from_plan(plan);

    expect(channel.publish_count.load() == 1, "marker-fail: EpisodeCompleted published");
    Plan after = ExecutiveControllerSliceBTestAccess::plan(ctrl);
    expect(after.episode_completed_published, "marker-fail: in-memory marker set");
    expect(memory->getActivePlan("s2b-marker").has_value(),
           "marker-fail: checkpoint retained when marker persist fails");
    const auto retained = memory->getActivePlan("s2b-marker");
    if (retained) {
        try {
            Plan stored = Plan::from_json(nlohmann::json::parse(retained->steps_json));
            expect(!stored.episode_completed_published,
                   "marker-fail: durable marker not written (duplicate window)");
        } catch (...) {
            expect(false, "marker-fail: parse retained plan");
        }
    }

    // Retained terminal checkpoint must not block a subsequent goal.
    tools->registerTool(std::make_unique<StatusTool>("s2b_ok", true));
    Plan next;
    next.plan_id = "p-s2b-marker-next";
    next.goal = "marker next goal";
    next.plan_origin = "model";
    next.steps = {toolStep("ok-1", "s2b_ok")};
    planner->plan = next;
    Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no"));
    ctrl.execute_goal(next.goal);
    expect(waitFor([&]() {
               return !ctrl.is_running()
                   && ctrl.get_state() == ControllerState::COMPLETED;
           }),
           "marker-fail: subsequent goal completes");
    expect(ctrl.get_current_plan().plan_id == "p-s2b-marker-next",
           "marker-fail: subsequent goal is the new plan (no re-exec of retained)");
}

void testBudgetRejectionAndCancelBeforeInferAreNotGenerationCalls() {
    {
        EnvGuard env("budget-skip");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        config.synthesis_max_context_chars = 64;
        auto memory = std::make_shared<Memory>(config);
        const std::string plan_id = "p-s2b-budget";
        const std::string traj_id = "traj-" + plan_id;
        auto traj_json = seedMechanicalCompletedTraj(traj_id, std::string(400, 'g'), false);
        Memory::CognateTrajectoryRecord row;
        row.trajectory_id = traj_id;
        row.goal = std::string(400, 'g');
        row.trajectory_json = traj_json.dump();
        row.success_score = 1.0f;
        row.plan_origin = "model";
        expect(memory->saveTrajectory(row), "budget-skip: seed traj");

        Plan plan;
        plan.plan_id = plan_id;
        plan.goal = row.goal;
        auto tools = std::make_shared<ToolRegistry>();
        auto planner = std::make_shared<ScriptPlanner>();
        Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
        ctrl.set_config(&config);
        ctrl.set_session_id("s2b-budget");
        LLMInterface llm(LLMBackend::Ollama, &config);
        ctrl.set_llm_interface(&llm);
        ExecutiveControllerSliceBTestAccess::setPlan(ctrl, plan);
        Thoth::Trajectory current;
        current.trajectory_id = traj_id;
        ExecutiveControllerSliceBTestAccess::setTrajectory(ctrl, current);
        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no"));
        const auto result = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
        expect(result.inference_attempted, "budget-skip: infer path entered");
        expect(Thoth::RobustnessMockResponses::size() == 1,
               "budget-skip: mock response unused");
        expect(evalRowsForPlan(plan_id).empty(),
               "budget-skip: no generation row for budget rejection");
        auto loaded = loadTraj(*memory, traj_id);
        const auto* ev = loaded ? evalOf(*loaded) : nullptr;
        expect(ev && historyHas(*ev, "autonomous_infer_failed:" + traj_id + ":0"),
               "budget-skip: durable failed infer stamp");
        Thoth::RobustnessMockResponses::reset();
    }

    {
        EnvGuard env("cancel-skip");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        const std::string plan_id = "p-s2b-cancel";
        const std::string traj_id = "traj-" + plan_id;
        auto traj_json = seedMechanicalCompletedTraj(traj_id, "cancel before infer", false);
        Memory::CognateTrajectoryRecord row;
        row.trajectory_id = traj_id;
        row.goal = "cancel before infer";
        row.trajectory_json = traj_json.dump();
        row.success_score = 1.0f;
        row.plan_origin = "model";
        expect(memory->saveTrajectory(row), "cancel-skip: seed traj");

        Plan plan;
        plan.plan_id = plan_id;
        plan.goal = row.goal;
        auto tools = std::make_shared<ToolRegistry>();
        auto planner = std::make_shared<ScriptPlanner>();
        Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
        ctrl.set_config(&config);
        ctrl.set_session_id("s2b-cancel");
        LLMInterface llm(LLMBackend::Ollama, &config);
        ctrl.set_llm_interface(&llm);
        ExecutiveControllerSliceBTestAccess::setPlan(ctrl, plan);
        Thoth::Trajectory current;
        current.trajectory_id = traj_id;
        ExecutiveControllerSliceBTestAccess::setTrajectory(ctrl, current);
        ctrl.abort("cancel before stage2");
        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no"));
        const auto result = ExecutiveControllerSliceBTestAccess::ensureStage2(ctrl);
        expect(result.inference_attempted, "cancel-skip: boundary entered");
        expect(Thoth::RobustnessMockResponses::size() == 1,
               "cancel-skip: mock response unused");
        expect(evalRowsForPlan(plan_id).empty(),
               "cancel-skip: no generation row before inference");
        auto loaded = loadTraj(*memory, traj_id);
        const auto* ev = loaded ? evalOf(*loaded) : nullptr;
        expect(ev && !historyHas(*ev, "autonomous_infer:" + traj_id + ":0")
                   && !historyHas(*ev, "autonomous_infer_failed:" + traj_id + ":0"),
               "cancel-skip: no durable infer stamp");
        Thoth::RobustnessMockResponses::reset();
    }
}

void testPublishOnceHonorsPersistFailureReturn() {
    EnvGuard env("pub-once");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    CountingEpisodeChannel channel;

    Plan plan;
    plan.plan_id = "p-s2b-pub-once";
    plan.goal = "publish once persist";
    plan.status = PlanStatus::COMPLETED;
    plan.episode_completed_published = false;
    expect(memory->storeActivePlan(activeRec(plan, "s2b-pub-once")),
           "pub-once: seed checkpoint");

    auto tools = std::make_shared<ToolRegistry>();
    auto planner = std::make_shared<ScriptPlanner>();
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2b-pub-once");
    ctrl.set_episode_event_channel(&channel);
    ExecutiveControllerSliceBTestAccess::setPlan(ctrl, plan);

    memory->failNextActivePlanStoresForTests(1);
    const bool durable =
        ExecutiveControllerSliceBTestAccess::publishOnce(ctrl, true, 1.0f);
    expect(!durable, "pub-once: persist failure returns false");
    expect(channel.publish_count.load() == 1, "pub-once: publish still occurred (at-least-once)");
    expect(ExecutiveControllerSliceBTestAccess::plan(ctrl).episode_completed_published,
           "pub-once: in-memory marker true after failed persist");
}

}  // namespace

int main() {
    testMechanicalCompletionIgnoresNegativeGoalSatisfaction();
    testProductiveYesDoesNotTriggerReflection();
    testPersistFailureLeavesRetryableUnsavedAssessment();
    testBudgetRejectionAndCancelBeforeInferAreNotGenerationCalls();
    testStaleCheckpointDoesNotOverwriteDurableStage2();
    testDuplicateTerminalPublicationPreventedOnResume();
    testResumeRetriesUnsavedThenDoesNotRepeatDurable();
    testAbortDuringStage2PreservesMechanicalHistory();
    testAbortedResumeDoesNotPublishOrInfer();
    testMarkerPersistFailureRetainsWithoutBlocking();
    testPublishOnceHonorsPersistFailureReturn();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 2 Slice B assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 2 Slice B regressions passed\n";
    return 0;
}
