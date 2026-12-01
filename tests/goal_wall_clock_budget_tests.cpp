/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — goal wall-clock scheduling budget regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "../external/basic_agent/include/config.h"
#include "../external/basic_agent/include/controller_event.h"
#include "../external/basic_agent/include/executive_controller.h"
#include "../external/basic_agent/include/iplanner.h"
#include "../external/basic_agent/include/itool.h"
#include "../external/basic_agent/include/memory.h"
#include "../external/basic_agent/include/plan.h"
#include "../external/basic_agent/include/plan_reuse_config.h"
#include "../external/basic_agent/include/tools.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

std::filesystem::path makeDir(const std::string& label) {
    auto dir = std::filesystem::temp_directory_path() / "thoth_goal_budget" / label;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::filesystem::create_directories(dir / "logs");
    return dir;
}

std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

PlanStep pendingRetrieval(const std::string& id) {
    PlanStep step;
    step.step_id = id;
    step.description = "retrieve";
    step.type = StepType::RETRIEVAL;
    step.status = StepStatus::PENDING;
    step.payload = {{"query", "budget-query"}, {"top_k", 1}};
    step.failure_policy.max_retries = 0;
    return step;
}

PlanStep pendingLlm(const std::string& id, const std::string& dep) {
    PlanStep step;
    step.step_id = id;
    step.description = "synthesize";
    step.type = StepType::LLM;
    step.status = StepStatus::PENDING;
    step.depends_on = {dep};
    step.payload = nlohmann::json::object();
    step.failure_policy.max_retries = 0;
    return step;
}

PlanStep pendingTool(const std::string& id,
                     const std::string& tool,
                     const std::string& dep = {}) {
    PlanStep step;
    step.step_id = id;
    step.description = id;
    step.type = StepType::TOOL;
    step.status = StepStatus::PENDING;
    step.payload = {{"tool", tool}};
    step.failure_policy.max_retries = 0;
    if (!dep.empty()) {
        step.depends_on = {dep};
    }
    return step;
}

class DelayTool : public ITool {
public:
    DelayTool(std::string name, int delay_ms, bool ok)
        : name_(std::move(name)), delay_ms_(delay_ms), ok_(ok) {}
    std::string name() const override { return name_; }
    std::string description() const override { return "budget delay probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (delay_ms_ > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms_));
        }
        if (ok_) {
            return {{"status", "success"}, {"data", {{"probe", true}}}};
        }
        return {{"status", "error"}, {"error_message", "budget delay fail"}};
    }

private:
    std::string name_;
    int delay_ms_;
    bool ok_;
};

class StaticPlanner : public IPlanner {
public:
    Plan template_plan;
    int create_delay_ms = 0;
    int revise_delay_ms = 0;
    std::atomic<int> create_calls{0};
    std::atomic<int> revise_calls{0};
    Plan create_plan(const std::string& goal) override {
        ++create_calls;
        if (create_delay_ms > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(create_delay_ms));
        }
        Plan plan = template_plan;
        plan.goal = goal;
        if (plan.plan_id.empty()) {
            plan.plan_id = "budget-plan";
        }
        plan.status = PlanStatus::ACTIVE;
        return plan;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        ++revise_calls;
        if (revise_delay_ms > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(revise_delay_ms));
        }
        if (template_plan.steps.empty()) {
            return existing;
        }
        Plan revised = template_plan;
        if (revised.plan_id.empty() || revised.plan_id == existing.plan_id) {
            revised.plan_id = existing.plan_id + "-revised";
        }
        revised.goal = existing.goal;
        revised.status = PlanStatus::ACTIVE;
        revised.goal_metrics = GoalMetricsCheckpoint{};
        return revised;
    }
};

/**
 * Event taps (and other objects captured by set_event_callback) must outlive
 * ExecutiveController. ~ExecutiveController joins the loop worker; destroying a
 * callback-captured EventTap first races late emits (e.g. PLAN_COMPLETED) and
 * causes heap-use-after-free. Declare EventTap before the controller in every
 * case below so destruction order is always: join worker, then destroy tap.
 */
struct EventTap {
    mutable std::mutex mu;
    std::vector<EventType> types;
    std::vector<std::string> step_started;
    std::vector<nlohmann::json> aborted_meta;
    void onEvent(const ControllerEvent& ev) {
        std::lock_guard<std::mutex> lock(mu);
        types.push_back(ev.type);
        if (ev.type == EventType::STEP_STARTED) {
            step_started.push_back(ev.step_id);
        }
        if (ev.type == EventType::PLAN_ABORTED) {
            aborted_meta.push_back(ev.metadata);
        }
    }
    bool saw(EventType type) const {
        std::lock_guard<std::mutex> lock(mu);
        return std::find(types.begin(), types.end(), type) != types.end();
    }
    bool sawStepStarted(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mu);
        return std::find(step_started.begin(), step_started.end(), id) != step_started.end();
    }
    int count(EventType type) const {
        std::lock_guard<std::mutex> lock(mu);
        return static_cast<int>(std::count(types.begin(), types.end(), type));
    }
};

bool waitState(Thoth::ExecutiveController& controller,
               Thoth::ControllerState want,
               int timeout_ms = 3000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (controller.get_state() == want) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return controller.get_state() == want;
}

bool waitEvent(EventTap& tap, EventType type, int timeout_ms = 3000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (tap.saw(type)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return tap.saw(type);
}

bool abortReasonIs(const EventTap& tap, const char* reason) {
    std::lock_guard<std::mutex> lock(tap.mu);
    return !tap.aborted_meta.empty()
        && tap.aborted_meta.back().value("reason", "") == reason;
}

bool noExperienceResidue(Memory& memory, const std::string& plan_id) {
    for (const auto& traj : memory.getAllTrajectories()) {
        if (traj.trajectory_id == ("traj-" + plan_id) || traj.trajectory_id.find(plan_id) != std::string::npos) {
            std::cerr << "unexpected trajectory " << traj.trajectory_id << "\n";
            return false;
        }
    }
    if (memory.loadTrajectory("traj-" + plan_id)) {
        std::cerr << "loadTrajectory found aborted plan traj\n";
        return false;
    }
    if (!memory.getAllStrategies().empty()) {
        std::cerr << "unexpected strategy promotion after resource abort\n";
        return false;
    }
    return true;
}

bool cognitiveMetricsShowAborted(const std::filesystem::path& logs_dir,
                                 const std::string& plan_id,
                                 const char* reason) {
    const auto path = logs_dir / "cognitive_metrics.jsonl";
    std::ifstream in(path);
    if (!in) {
        std::cerr << "missing cognitive_metrics.jsonl at " << path << "\n";
        return false;
    }
    std::string line;
    bool found = false;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        try {
            const auto j = nlohmann::json::parse(line);
            if (j.value("plan_id", "") != plan_id) {
                continue;
            }
            found = true;
            if (j.value("outcome", "") != "aborted") {
                std::cerr << "cognitive metrics outcome=" << j.value("outcome", "")
                          << " want aborted\n";
                return false;
            }
            if (j.value("abort_reason", "") != reason) {
                std::cerr << "cognitive metrics abort_reason="
                          << j.value("abort_reason", "") << "\n";
                return false;
            }
        } catch (...) {
            continue;
        }
    }
    if (!found) {
        std::cerr << "no GOAL_COGNITIVE_METRICS row for " << plan_id << "\n";
        return false;
    }
    return true;
}

bool testDefaultDisabled() {
    Config cfg;
    if (cfg.goal_wall_clock_budget_ms != 0) {
        std::cerr << "default budget must be 0\n";
        return false;
    }
    return true;
}

bool testExhaustedOnResumeIsAbortedNotFailed() {
    const auto dir = makeDir("exhausted");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 1000;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->template_plan.steps = {
        pendingRetrieval("retrieve-context"),
        pendingLlm("synthesize", "retrieve-context")};
    auto registry = std::make_shared<ToolRegistry>();
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    Plan plan;
    plan.plan_id = "budget-exhausted-plan";
    plan.goal = "budget exhausted goal";
    plan.status = PlanStatus::ACTIVE;
    plan.steps = planner->template_plan.steps;
    plan.goal_metrics.present = true;
    plan.goal_metrics.goal_started_at_ms = nowMs() - 5000;

    controller.resume_from_plan(plan);
    if (!waitState(controller, Thoth::ControllerState::ABORTED)) {
        std::cerr << "exhausted: expected ABORTED, got "
                  << static_cast<int>(controller.get_state()) << "\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "exhausted: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!tap.saw(EventType::PLAN_ABORTED)) {
        std::cerr << "exhausted: missing PLAN_ABORTED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "exhausted: wrong abort reason\n";
        return false;
    }
    const Plan stored = controller.get_current_plan();
    if (stored.status != PlanStatus::ABORTED) {
        std::cerr << "exhausted: plan status not ABORTED\n";
        return false;
    }
    if (!noExperienceResidue(*memory, plan.plan_id)) {
        return false;
    }
    if (!cognitiveMetricsShowAborted(
            dir / "logs", plan.plan_id, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        return false;
    }
    return true;
}

bool testTimingUnavailableOnLegacyResume() {
    const auto dir = makeDir("legacy");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 60'000;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    auto registry = std::make_shared<ToolRegistry>();
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    Plan plan;
    plan.plan_id = "budget-legacy-plan";
    plan.goal = "legacy timing missing";
    plan.status = PlanStatus::ACTIVE;
    plan.steps = {
        pendingRetrieval("retrieve-context"),
        pendingLlm("synthesize", "retrieve-context")};
    // goal_metrics.present stays false → timing unavailable under an enabled budget.

    controller.resume_from_plan(plan);
    if (!waitState(controller, Thoth::ControllerState::ABORTED)) {
        std::cerr << "legacy: expected ABORTED\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "legacy: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonTimingUnavailable)) {
        std::cerr << "legacy: wrong abort reason\n";
        return false;
    }
    if (!noExperienceResidue(*memory, plan.plan_id)) {
        return false;
    }
    return true;
}

bool testDisabledBudgetAllowsResume() {
    const auto dir = makeDir("disabled");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 0;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    auto registry = std::make_shared<ToolRegistry>();
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    Plan plan;
    plan.plan_id = "budget-disabled-plan";
    plan.goal = "disabled budget runs";
    plan.status = PlanStatus::ACTIVE;
    plan.steps = {
        pendingRetrieval("retrieve-context"),
        pendingLlm("synthesize", "retrieve-context")};
    plan.goal_metrics.present = true;
    plan.goal_metrics.goal_started_at_ms = nowMs() - 60'000;

    controller.resume_from_plan(plan);
    if (waitState(controller, Thoth::ControllerState::ABORTED, 500)) {
        std::cerr << "disabled: must not abort\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_ABORTED)) {
        std::cerr << "disabled: must not emit PLAN_ABORTED\n";
        return false;
    }
    // Without a RAG pipeline the plan may fail or complete; only budget abort is forbidden.
    if (controller.get_state() == Thoth::ControllerState::ABORTED) {
        std::cerr << "disabled: unexpected ABORTED\n";
        return false;
    }
    if (controller.get_state() != Thoth::ControllerState::COMPLETED
        && controller.get_state() != Thoth::ControllerState::FAILED) {
        controller.abort();
    }
    return true;
}

bool testHandoffPreservesGoalStarted() {
    const auto dir = makeDir("handoff");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 0;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->template_plan.plan_id = "successor-plan";
    planner->template_plan.steps = {
        pendingRetrieval("retrieve-context"),
        pendingLlm("synthesize", "retrieve-context")};
    auto registry = std::make_shared<ToolRegistry>();
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(2);
    controller.set_session_id("budget-session");

    const std::int64_t started = nowMs() - 2500;

    Plan plan;
    plan.plan_id = "predecessor-plan";
    plan.goal = "handoff preserve start";
    plan.status = PlanStatus::ACTIVE;
    plan.reflection_pending = true;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.reflection_count = 1;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 0.2f;
    plan.steps = {
        pendingRetrieval("retrieve-context"),
        pendingLlm("synthesize", "retrieve-context")};
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.steps[1].status = StepStatus::SUCCESS;
    plan.goal_metrics.present = true;
    plan.goal_metrics.goal_started_at_ms = started;
    plan.goal_metrics.planning_time_ms = 42;

    controller.resume_from_plan(plan);

    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::optional<Plan> successor;
    while (std::chrono::steady_clock::now() < deadline) {
        auto active = memory->getActivePlan("budget-session");
        if (active && active->plan_id == "successor-plan") {
            try {
                successor = Plan::from_json(nlohmann::json::parse(active->steps_json));
                break;
            } catch (...) {
            }
        }
        const Plan live = controller.get_current_plan();
        if (live.plan_id == "successor-plan" && live.goal_metrics.present) {
            successor = live;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!successor.has_value()) {
        std::cerr << "handoff: successor plan not observed\n";
        controller.abort();
        return false;
    }
    if (!successor->goal_metrics.present
        || successor->goal_metrics.goal_started_at_ms != started) {
        std::cerr << "handoff: goal_started_at_ms not preserved (present="
                  << successor->goal_metrics.present << " got="
                  << successor->goal_metrics.goal_started_at_ms << " want=" << started
                  << ")\n";
        controller.abort();
        return false;
    }
    controller.abort();
    return true;
}

bool testInitialPlanningGateBlocksDispatch() {
    const auto dir = makeDir("initial_plan");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 40;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->create_delay_ms = 80;
    planner->template_plan.plan_id = "budget-initial-plan";
    planner->template_plan.steps = {
        pendingTool("t1", "budget_ok"),
        pendingTool("t2", "budget_ok", "t1")};
    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_ok", 0, true));
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    const std::string result = controller.execute_goal("initial planning gate");
    if (result.find("GOAL ABORTED:") == std::string::npos) {
        std::cerr << "initial: expected GOAL ABORTED return, got " << result << "\n";
        return false;
    }
    if (!waitState(controller, Thoth::ControllerState::ABORTED)) {
        std::cerr << "initial: expected ABORTED\n";
        return false;
    }
    if (!tap.saw(EventType::PLAN_CREATED)) {
        std::cerr << "initial: PLAN_CREATED should still emit before gate\n";
        return false;
    }
    if (tap.saw(EventType::STEP_STARTED)) {
        std::cerr << "initial: must not dispatch steps after budget gate\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "initial: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "initial: wrong abort reason\n";
        return false;
    }
    if (planner->create_calls.load() != 1) {
        std::cerr << "initial: create_calls=" << planner->create_calls.load() << "\n";
        return false;
    }
    if (!noExperienceResidue(*memory, "budget-initial-plan")) {
        return false;
    }
    return true;
}

bool testExhaustedDuringExecutionBlocksNextDispatch() {
    const auto dir = makeDir("exec_dispatch");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 120;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->template_plan.plan_id = "budget-exec-plan";
    planner->template_plan.steps = {
        pendingTool("slow", "budget_slow"),
        pendingTool("next", "budget_ok", "slow")};
    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_slow", 200, true));
    registry->registerTool(std::make_unique<DelayTool>("budget_ok", 0, true));
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    controller.execute_goal("execution dispatch gate");
    if (!waitState(controller, Thoth::ControllerState::ABORTED, 5000)) {
        std::cerr << "exec: expected ABORTED, got "
                  << static_cast<int>(controller.get_state()) << "\n";
        return false;
    }
    if (!tap.sawStepStarted("slow")) {
        std::cerr << "exec: first step should start\n";
        return false;
    }
    if (tap.sawStepStarted("next")) {
        std::cerr << "exec: second step must not start after budget exhaustion\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "exec: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "exec: wrong abort reason\n";
        return false;
    }
    if (!noExperienceResidue(*memory, "budget-exec-plan")) {
        return false;
    }
    if (!cognitiveMetricsShowAborted(
            dir / "logs",
            "budget-exec-plan",
            Thoth::GoalWallClockBudget::kReasonExhausted)) {
        return false;
    }
    return true;
}

bool testExhaustedBlocksRevision() {
    const auto dir = makeDir("rev_block");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 100;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->template_plan.plan_id = "budget-rev-block";
    PlanStep fail = pendingTool("fail_revise", "budget_fail_slow");
    fail.failure_policy.revise_plan_on_failure = true;
    planner->template_plan.steps = {fail};
    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_fail_slow", 180, false));
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(0);
    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });

    controller.execute_goal("revision blocked by budget");
    if (!waitState(controller, Thoth::ControllerState::ABORTED, 5000)) {
        std::cerr << "rev_block: expected ABORTED\n";
        return false;
    }
    if (planner->revise_calls.load() != 0) {
        std::cerr << "rev_block: revise_calls=" << planner->revise_calls.load()
                  << " want 0\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_REVISED)) {
        std::cerr << "rev_block: must not revise\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "rev_block: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "rev_block: wrong abort reason\n";
        return false;
    }
    if (!noExperienceResidue(*memory, "budget-rev-block")) {
        return false;
    }
    return true;
}

bool testRevisionPreservesGoalStarted() {
    const auto dir = makeDir("rev_clock");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 60'000;
    auto memory = std::make_shared<Memory>(cfg);

    class DualPlanner : public IPlanner {
    public:
        Plan create_template;
        Plan revise_template;
        std::atomic<int> create_calls{0};
        std::atomic<int> revise_calls{0};
        Plan create_plan(const std::string& goal) override {
            ++create_calls;
            Plan plan = create_template;
            plan.goal = goal;
            plan.status = PlanStatus::ACTIVE;
            return plan;
        }
        Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
            ++revise_calls;
            Plan revised = revise_template;
            revised.goal = existing.goal;
            revised.status = PlanStatus::ACTIVE;
            revised.goal_metrics = GoalMetricsCheckpoint{};
            return revised;
        }
    };

    auto dual = std::make_shared<DualPlanner>();
    dual->create_template.plan_id = "budget-rev-clock";
    PlanStep fail_step = pendingTool("fail_once", "budget_fail");
    fail_step.failure_policy.revise_plan_on_failure = true;
    dual->create_template.steps = {fail_step};
    dual->revise_template.plan_id = "budget-rev-clock-revised";
    dual->revise_template.steps = {pendingTool("after_revise", "budget_ok")};

    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_fail", 0, false));
    registry->registerTool(std::make_unique<DelayTool>("budget_ok", 0, true));
    EventTap tap;
    std::int64_t started_at_fail = 0;
    {
        // Nested scope: ~controller joins the worker while tap / started_at_fail live.
        Thoth::ExecutiveController controller(dual, registry, nullptr, memory);
        controller.set_config(&cfg);
        controller.set_max_reflections(0);
        controller.set_event_callback([&](const ControllerEvent& ev) {
            tap.onEvent(ev);
            if (ev.type == EventType::STEP_FAILED && started_at_fail == 0) {
                const Plan live = controller.get_current_plan();
                if (live.goal_metrics.present) {
                    started_at_fail = live.goal_metrics.goal_started_at_ms;
                }
            }
        });

        controller.execute_goal("revision preserves clock");
        if (!waitEvent(tap, EventType::PLAN_REVISED, 5000)) {
            std::cerr << "rev_clock: missing PLAN_REVISED\n";
            controller.abort();
            return false;
        }
        if (dual->revise_calls.load() != 1) {
            std::cerr << "rev_clock: revise_calls=" << dual->revise_calls.load() << "\n";
            controller.abort();
            return false;
        }
        if (started_at_fail <= 0) {
            std::cerr << "rev_clock: failed to capture goal_started before revise\n";
            controller.abort();
            return false;
        }
        const Plan after = controller.get_current_plan();
        if (!after.goal_metrics.present
            || after.goal_metrics.goal_started_at_ms != started_at_fail) {
            std::cerr << "rev_clock: goal_started not preserved after revise (got "
                      << after.goal_metrics.goal_started_at_ms << " want " << started_at_fail
                      << ")\n";
            controller.abort();
            return false;
        }
        // Allow completion or keep aborting cleanly for teardown.
        waitState(controller, Thoth::ControllerState::COMPLETED, 3000);
        if (controller.get_state() != Thoth::ControllerState::COMPLETED
            && controller.get_state() != Thoth::ControllerState::FAILED
            && controller.get_state() != Thoth::ControllerState::ABORTED) {
            controller.abort();
        }
    }
    return true;
}

bool testContinuationAbortedBeforeCreate() {
    const auto dir = makeDir("cont_before");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 1000;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->template_plan.plan_id = "would-be-successor";
    planner->template_plan.steps = {pendingTool("t1", "budget_ok")};
    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_ok", 0, true));
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(2);
    controller.set_session_id("budget-cont-before");

    Plan plan;
    plan.plan_id = "cont-pred-before";
    plan.goal = "continuation blocked before create";
    plan.status = PlanStatus::ACTIVE;
    plan.reflection_pending = true;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.reflection_count = 1;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 0.2f;
    plan.steps = {pendingTool("done", "budget_ok")};
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.goal_metrics.present = true;
    plan.goal_metrics.goal_started_at_ms = nowMs() - 5000;

    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });
    controller.resume_from_plan(plan);

    if (!waitState(controller, Thoth::ControllerState::ABORTED, 5000)) {
        std::cerr << "cont_before: expected ABORTED\n";
        return false;
    }
    if (planner->create_calls.load() != 0) {
        std::cerr << "cont_before: create_calls=" << planner->create_calls.load()
                  << " want 0\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "cont_before: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "cont_before: wrong abort reason\n";
        return false;
    }
    auto active = memory->getActivePlan("budget-cont-before");
    if (active && active->plan_id == "would-be-successor") {
        std::cerr << "cont_before: successor must not be handed off\n";
        return false;
    }
    return true;
}

bool testContinuationAbortedAfterCreate() {
    const auto dir = makeDir("cont_after");
    setenv("THOTH_WORKSPACE_PATH", dir.c_str(), 1);
    setenv("THOTH_LOGS_PATH", (dir / "logs").c_str(), 1);
    setenv("THOTH_MOCK_LLM", "1", 1);

    Config cfg;
    cfg.database_path = (dir / "memory.db").string();
    cfg.goal_wall_clock_budget_ms = 80;
    auto memory = std::make_shared<Memory>(cfg);
    auto planner = std::make_shared<StaticPlanner>();
    planner->create_delay_ms = 120;
    planner->template_plan.plan_id = "cont-successor-blocked";
    planner->template_plan.steps = {pendingTool("t1", "budget_ok")};
    auto registry = std::make_shared<ToolRegistry>();
    registry->registerTool(std::make_unique<DelayTool>("budget_ok", 0, true));
    EventTap tap;
    Thoth::ExecutiveController controller(planner, registry, nullptr, memory);
    controller.set_config(&cfg);
    controller.set_max_reflections(2);
    controller.set_session_id("budget-cont-after");

    Plan plan;
    plan.plan_id = "cont-pred-after";
    plan.goal = "continuation blocked after create";
    plan.status = PlanStatus::ACTIVE;
    plan.reflection_pending = true;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.reflection_count = 1;
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 0.2f;
    plan.steps = {pendingTool("done", "budget_ok")};
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.goal_metrics.present = true;
    // Under budget at entry; create_plan sleep pushes past the deadline.
    plan.goal_metrics.goal_started_at_ms = nowMs() - 20;

    controller.set_event_callback([&](const ControllerEvent& ev) { tap.onEvent(ev); });
    controller.resume_from_plan(plan);

    if (!waitState(controller, Thoth::ControllerState::ABORTED, 5000)) {
        std::cerr << "cont_after: expected ABORTED\n";
        return false;
    }
    if (planner->create_calls.load() != 1) {
        std::cerr << "cont_after: create_calls=" << planner->create_calls.load()
                  << " want 1\n";
        return false;
    }
    if (tap.saw(EventType::PLAN_FAILED)) {
        std::cerr << "cont_after: must not emit PLAN_FAILED\n";
        return false;
    }
    if (!abortReasonIs(tap, Thoth::GoalWallClockBudget::kReasonExhausted)) {
        std::cerr << "cont_after: wrong abort reason\n";
        return false;
    }
    auto active = memory->getActivePlan("budget-cont-after");
    if (active && active->plan_id == "cont-successor-blocked") {
        // Handoff-then-abort is allowed only if successor is ABORTED; active
        // unfinished successor would be a bug.
        try {
            const Plan stored =
                Plan::from_json(nlohmann::json::parse(active->steps_json));
            if (stored.status != PlanStatus::ABORTED
                && controller.get_current_plan().status != PlanStatus::ABORTED) {
                std::cerr << "cont_after: successor left runnable after budget abort\n";
                return false;
            }
        } catch (...) {
            std::cerr << "cont_after: could not parse active successor\n";
            return false;
        }
    }
    if (!noExperienceResidue(*memory, "cont-successor-blocked")) {
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    const std::string which = (argc > 1) ? argv[1] : "all";
    int failures = 0;
    auto run = [&](const char* name, bool (*fn)()) {
        if (which != "all" && which != name) {
            return;
        }
        if (!fn()) {
            std::cerr << "FAIL " << name << "\n";
            ++failures;
        } else {
            std::cout << "PASS " << name << "\n";
        }
    };
    run("default_disabled", testDefaultDisabled);
    run("exhausted_resume", testExhaustedOnResumeIsAbortedNotFailed);
    run("timing_unavailable", testTimingUnavailableOnLegacyResume);
    run("disabled_allows_resume", testDisabledBudgetAllowsResume);
    run("handoff_preserves_start", testHandoffPreservesGoalStarted);
    run("initial_planning_gate", testInitialPlanningGateBlocksDispatch);
    run("exec_dispatch_gate", testExhaustedDuringExecutionBlocksNextDispatch);
    run("revision_blocked", testExhaustedBlocksRevision);
    run("revision_preserves_clock", testRevisionPreservesGoalStarted);
    run("continuation_before_create", testContinuationAbortedBeforeCreate);
    run("continuation_after_create", testContinuationAbortedAfterCreate);
    return failures == 0 ? 0 : 1;
}
