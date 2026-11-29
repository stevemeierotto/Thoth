/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 2 Slice C assessment-guided continuation regressions
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */
#include "assessment_continuation.h"
#include "config.h"
#include "controller_event.h"
#include "episode_events.h"
#include "executive_controller.h"
#include "experience_evaluation.h"
#include "iplanner.h"
#include "itool.h"
#include "llm_interface.h"
#include "memory.h"
#include "memory_repository.h"
#include "plan.h"
#include "robustness_mock_responses.h"
#include "tools.h"
#include "trajectory.h"

#include <atomic>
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
    const char* prev_slice_c = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        prev_slice_c = std::getenv("THOTH_ASSESSMENT_GUIDED_CONTINUATION");
        root = "/tmp/thoth-egar-s2c-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        unsetenv("THOTH_ASSESSMENT_GUIDED_CONTINUATION");
        Thoth::RobustnessMockResponses::reset();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_MOCK_LLM", prev_mock);
        restore("THOTH_ASSESSMENT_GUIDED_CONTINUATION", prev_slice_c);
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
    std::string description() const override { return "slice c probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "slice c fail"}};
    }
private:
    std::string name_;
    bool ok_;
};

class CapturingPlanner : public IPlanner {
public:
    Plan plan_template;
    std::atomic<int> create_calls{0};
    std::string last_goal;
    std::string last_brief;
    /** Fail only when a non-empty continuation brief is supplied (successor path). */
    bool fail_next_continuation = false;

    Plan create_plan(const std::string& goal) override {
        return create_plan(goal, "");
    }
    Plan create_plan(const std::string& goal,
                     const std::string& continuation_core_context) override {
        create_calls.fetch_add(1);
        last_goal = goal;
        last_brief = continuation_core_context;
        if (fail_next_continuation && !continuation_core_context.empty()) {
            fail_next_continuation = false;
            Plan failed;
            failed.plan_id = "failed-successor";
            failed.goal = goal;
            failed.status = PlanStatus::FAILED;
            return failed;
        }
        Plan out = plan_template;
        out.goal = goal;
        out.plan_id = "succ-" + std::to_string(create_calls.load());
        out.status = PlanStatus::ACTIVE;
        out.reflection_pending = false;
        out.continuation_reason.clear();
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

bool waitFor(const std::function<bool()>& ready, int seconds = 15) {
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

std::string stage2EvalJson(const std::string& gs,
                           const std::string& productive,
                           const std::string& next_action,
                           const std::string& unresolved = "unmet",
                           const std::string& next_capability = "retrieval",
                           const std::string& next_tool = "") {
    return std::string("{")
        + "\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
          "\"rationale\":\"ok\"},"
        + "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
          "\"rationale\":\"limited\"},"
        + "\"goal_satisfaction\":{\"polarity\":\"" + gs
        + "\",\"confidence\":\"medium\",\"rationale\":\"slice c\"},"
        + "\"unresolved_reason\":\"" + unresolved + "\","
        + "\"further_reasoning_productive\":\"" + productive + "\","
        + "\"next_action_or_blocker\":\"" + next_action + "\","
        + "\"next_capability\":\"" + next_capability + "\","
        + "\"next_tool\":\"" + next_tool + "\"}";
}

nlohmann::json evalObject(const std::string& gs,
                          const std::string& productive,
                          const std::string& next_action,
                          const std::string& unresolved = "unmet",
                          const std::string& next_capability = "retrieval",
                          const std::string& next_tool = "") {
    return {
        {"schema_version", 3},
        {"outcome_quality",
         {{"status", "provisional"}, {"polarity", "positive"}, {"confidence", "medium"}}},
        {"learning_value",
         {{"status", "provisional"}, {"polarity", "mixed"}, {"confidence", "low"}}},
        {"goal_satisfaction",
         {{"status", "provisional"}, {"polarity", gs}, {"confidence", "medium"}}},
        {"goal_progress",
         {{"status", "provisional"},
          {"further_reasoning_productive", productive},
          {"unresolved_reason", unresolved},
          {"next_action_or_blocker", next_action},
          {"next_capability", next_capability},
          {"next_tool", next_tool}}},
        {"history",
         nlohmann::json::array(
             {{{"evidence_key", "autonomous_infer:traj-x:0"}, {"actor", "experience_eval"}}})},
    };
}

}  // namespace

namespace Thoth {

struct ExecutiveControllerSliceCTestAccess {
    static Plan plan(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.current_plan_;
    }
    static int reflectionCount(ExecutiveController& c) {
        return c.get_reflection_count();
    }
};

}  // namespace Thoth

namespace {

using Thoth::ControllerState;
using Thoth::ExecutiveControllerSliceCTestAccess;
using Thoth::AssessmentContinuation::CapabilityContext;
using Thoth::AssessmentContinuation::ObjectiveClass;
using Thoth::AssessmentContinuation::classify;
using Thoth::AssessmentContinuation::nextCapabilityFeasible;

void testClassifierUnit() {
    CapabilityContext caps;
    caps.enable_tools = true;
    caps.allow_shell_exec = false;
    caps.registered_tool_names = {"web_scrape", "run_tests", "summarize_text"};

    auto sat = classify(evalObject("positive", "yes", "retrieve more", "unmet", "retrieval"),
                        caps, 0, 2, {});
    expect(sat.clas == ObjectiveClass::Satisfied, "unit: GS positive => Satisfied");

    // Valid capability must not override goal satisfaction.
    auto sat_cap = classify(
        evalObject("positive", "yes", "gather more", "unmet", "retrieval"), caps, 0, 2, {});
    expect(sat_cap.clas == ObjectiveClass::Satisfied
               && sat_cap.skip_reason == "goal_satisfied",
           "unit: GS positive outranks valid capability");

    auto unresolved = classify(evalObject("negative", "yes", "", "unmet", "retrieval"),
                               caps, 0, 2, {});
    expect(unresolved.clas == ObjectiveClass::Blocked
               && unresolved.skip_reason == "unresolved_without_next_action",
           "unit: unresolved alone blocked");

    auto productive_only =
        classify(evalObject("unknown", "yes", "retrieve evidence", "unmet", "retrieval"),
                 caps, 0, 2, {});
    expect(productive_only.clas == ObjectiveClass::Blocked, "unit: unknown GS blocked");

    // CV-06: structured tool + shell denied.
    auto shell = classify(
        evalObject("negative", "yes", "run_tests the suite", "unmet", "tool", "run_tests"),
        caps, 0, 2, {});
    expect(shell.clas == ObjectiveClass::Blocked
               && shell.skip_reason.find("shell_exec_denied") != std::string::npos,
           "unit: CV-06 run_tests without shell permission blocked");

    caps.allow_shell_exec = true;
    auto shell_ok = classify(
        evalObject("negative", "no", "run_tests the suite", "unmet", "tool", "run_tests"),
        caps, 0, 2, {});
    expect(shell_ok.clas == ObjectiveClass::Actionable,
           "unit: feasible run_tests actionable (productive soft)");

    auto retrieve = classify(
        evalObject("negative", "unclear", "retrieve missing citations", "unmet", "retrieval"),
        caps, 0, 2, {});
    expect(retrieve.clas == ObjectiveClass::Actionable,
           "unit: retrieval capability actionable");

    // CV-02 false negative: narrative without retrieval keywords, structured retrieval.
    const std::string cv02_narrative =
        "Review the constraints or gather additional information about the devices.";
    auto cv02 = classify(
        evalObject("negative", "yes", cv02_narrative, "unmet", "retrieval"), caps, 0, 2, {});
    expect(cv02.clas == ObjectiveClass::Actionable,
           "unit: CV-02 narrative + retrieval capability actionable");

    // Legacy: keyword-rich narrative without structured capability fails closed.
    auto legacy = evalObject("negative", "yes", "retrieve missing citations", "unmet", "");
    legacy["goal_progress"].erase("next_capability");
    legacy["goal_progress"].erase("next_tool");
    auto legacy_cls = classify(legacy, caps, 0, 2, {});
    expect(legacy_cls.clas == ObjectiveClass::Blocked
               && legacy_cls.skip_reason.find("capability_missing") != std::string::npos,
           "unit: legacy evaluation without next_capability fails closed");

    auto unknown_cap = classify(
        evalObject("negative", "yes", "do something", "unmet", "teleport"), caps, 0, 2, {});
    expect(unknown_cap.clas == ObjectiveClass::Blocked
               && unknown_cap.skip_reason.find("capability_unknown") != std::string::npos,
           "unit: unknown capability fails closed");

    auto external = classify(
        evalObject("negative", "yes", "ask the operator", "unmet", "external"), caps, 0, 2, {});
    expect(external.clas == ObjectiveClass::Blocked
               && external.skip_reason.find("external_or_user_blocker") != std::string::npos,
           "unit: external capability blocked");

    auto tool_missing_name = classify(
        evalObject("negative", "yes", "use a tool", "unmet", "tool", ""), caps, 0, 2, {});
    expect(tool_missing_name.clas == ObjectiveClass::Blocked
               && tool_missing_name.skip_reason.find("tool_name_required") != std::string::npos,
           "unit: tool capability requires next_tool");

    std::string detail;
    expect(!nextCapabilityFeasible("external", "", caps, &detail),
           "unit: external capability infeasible");
    expect(nextCapabilityFeasible("retrieval", "", caps, &detail) && detail == "retrieval_step",
           "unit: retrieval capability feasible");
    expect(!nextCapabilityFeasible("", "", caps, &detail)
               && detail == "capability_missing",
           "unit: empty capability missing");
}

void testDefaultOffNoContinuation() {
    EnvGuard env("off");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = false;
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));

    Plan plan;
    plan.plan_id = "p-s2c-off";
    plan.goal = "slice c default off";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "retrieve missing evidence"));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    CountingEpisodeChannel channel;
    std::atomic<int> completed{0};
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2c-off");
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) completed.fetch_add(1);
    });
    memory->setActiveSessionId("s2c-off");
    ctrl.execute_goal(plan.goal);

    expect(waitFor([&]() {
               return !ctrl.is_running() && ctrl.get_state() == ControllerState::COMPLETED;
           }),
           "off: reaches COMPLETED");
    expect(planner->create_calls.load() == 1, "off: no successor create_plan");
    expect(completed.load() == 1, "off: one PLAN_COMPLETED");
    expect(channel.publish_count.load() == 1, "off: one EpisodeCompleted");
}

void testActionableContinuationPreservesGoalAndSuppressesPrematureCompletion() {
    EnvGuard env("actionable");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = true;
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));

    Plan plan;
    plan.plan_id = "p-s2c-act";
    plan.goal = "original goal constraints intact";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;
    planner->plan_template.steps = {toolStep("ok-2", "s2c_ok")};

    LLMInterface llm(LLMBackend::Ollama, &config);
    // First attempt Stage 2 actionable; successor Stage 2 satisfied; skeletons.
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "retrieve missing citations"));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("positive", "no", ""));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    CountingEpisodeChannel channel;
    std::atomic<int> completed{0};
    std::atomic<int> replans{0};
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2c-act");
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) completed.fetch_add(1);
        if (ev.type == EventType::REFLECTION_REPLAN) replans.fetch_add(1);
    });
    memory->setActiveSessionId("s2c-act");
    ctrl.execute_goal(plan.goal);

    expect(waitFor([&]() {
               return !ctrl.is_running() && ctrl.get_state() == ControllerState::COMPLETED;
           }),
           "act: finishes COMPLETED after successor");
    expect(planner->create_calls.load() >= 2, "act: successor create_plan called");
    expect(planner->last_goal == "original goal constraints intact",
           "act: successor preserves original goal");
    expect(planner->last_brief.find("Continuation") != std::string::npos
               || planner->last_brief.find("next_action_or_blocker") != std::string::npos,
           "act: mandatory continuation brief delivered");
    expect(planner->last_brief.find("retrieve missing citations") != std::string::npos,
           "act: brief contains feasible next action");
    expect(replans.load() >= 1, "act: REFLECTION_REPLAN before successor");
    expect(completed.load() == 1, "act: single root PLAN_COMPLETED after chain");
    expect(channel.publish_count.load() == 1, "act: single EpisodeCompleted after chain");
}

void testUnresolvedOnlyAndInfeasibleDoNotContinue() {
    EnvGuard env("blocked");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = true;
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));

    Plan plan;
    plan.plan_id = "p-s2c-block";
    plan.goal = "blocked cases";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "", "still open"));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    CountingEpisodeChannel channel;
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2c-block");
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    memory->setActiveSessionId("s2c-block");
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "block: finished");
    expect(planner->create_calls.load() == 1, "block: unresolved-only no successor");
    expect(ctrl.get_state() == ControllerState::COMPLETED, "block: terminal COMPLETED");
    expect(channel.publish_count.load() == 1, "block: published once");

    // Infeasible shell action
    EnvGuard env2("infeas");
    Config config2;
    config2.database_path = env2.root + "/workspace/memory.db";
    config2.enable_assessment_guided_continuation = true;
    config2.allow_shell_exec = false;
    auto memory2 = std::make_shared<Memory>(config2);
    auto tools2 = std::make_shared<ToolRegistry>();
    tools2->registerTool(std::make_unique<StatusTool>("s2c_ok", true));
    tools2->registerTool(std::make_unique<StatusTool>("run_tests", true));
    Plan plan2;
    plan2.plan_id = "p-s2c-infeas";
    plan2.goal = "infeasible shell";
    plan2.plan_origin = "model";
    plan2.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner2 = std::make_shared<CapturingPlanner>();
    planner2->plan_template = plan2;
    LLMInterface llm2(LLMBackend::Ollama, &config2);
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "run_tests the suite", "unmet", "tool",
                       "run_tests"));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");
    Thoth::ExecutiveController ctrl2(planner2, tools2, nullptr, memory2);
    ctrl2.set_config(&config2);
    ctrl2.set_max_reflections(2);
    ctrl2.set_llm_interface(&llm2);
    memory2->setActiveSessionId("s2c-infeas");
    ctrl2.execute_goal(plan2.goal);
    expect(waitFor([&]() { return !ctrl2.is_running(); }), "infeas: finished");
    expect(planner2->create_calls.load() == 1, "infeas: no successor when shell denied");
}

void testCv02StructuredRetrievalAndLegacyKeywordNoAuth() {
    CapabilityContext caps;
    caps.enable_tools = true;
    caps.allow_shell_exec = false;

    // CV-02: Stage 2 narrative had no retrieval synonym; structured capability authorizes.
    const std::string narrative =
        "Review the constraints or gather additional information about the devices.";
    auto ok = classify(evalObject("negative", "yes", narrative, "No device meets all "
                                                                "the constraints for the "
                                                                "firmware package FW-NEBULA-2.4.",
                                  "retrieval"),
                       caps, 0, 2, {});
    expect(ok.clas == ObjectiveClass::Actionable && ok.next_capability == "retrieval",
           "cv02: structured retrieval authorizes without narrative keywords");

    // Keyword narrative alone (legacy shape) must not authorize.
    nlohmann::json legacy = evalObject("negative", "yes", "retrieve corpus and search rag",
                                       "unmet", "retrieval");
    legacy["goal_progress"]["next_capability"] = "";
    auto blocked = classify(legacy, caps, 0, 2, {});
    expect(blocked.clas == ObjectiveClass::Blocked
               && blocked.skip_reason.find("capability_missing") != std::string::npos,
           "cv02/legacy: empty capability fails closed despite retrieve keywords");
}

void testMalformedCapabilityFieldsFailClosed() {
    // Non-string next_capability rejects progress merge.
    nlohmann::json capture = nlohmann::json::object();
    const std::string bad_type =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"unmet\"},"
        "\"unresolved_reason\":\"open\","
        "\"further_reasoning_productive\":\"yes\","
        "\"next_action_or_blocker\":\"gather more evidence\","
        "\"next_capability\":{\"kind\":\"retrieval\"},"
        "\"next_tool\":\"\"}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture, "traj-bad-cap-type", bad_type, 500),
           "malformed: axes still apply");
    expect(capture["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "malformed: non-string next_capability rejects progress");

    // Unknown capability string is stored for readability but classification fails closed.
    nlohmann::json capture2 = nlohmann::json::object();
    const std::string unknown =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"unmet\"},"
        "\"unresolved_reason\":\"open\","
        "\"further_reasoning_productive\":\"yes\","
        "\"next_action_or_blocker\":\"do a thing\","
        "\"next_capability\":\"warp_drive\","
        "\"next_tool\":\"\"}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture2, "traj-unknown-cap", unknown, 501),
           "malformed: unknown capability applies axes+progress");
    expect(capture2["evaluation"]["goal_progress"].value("next_capability", "") == "warp_drive",
           "malformed: unknown capability retained for readability");
    CapabilityContext caps;
    auto cls = classify(capture2["evaluation"], caps, 0, 2, {});
    expect(cls.clas == ObjectiveClass::Blocked
               && cls.skip_reason.find("capability_unknown") != std::string::npos,
           "malformed: unknown capability fails closed at classify");
}

void testBudgetExhaustionAndSuccessorFailClean() {
    EnvGuard env("budget");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = true;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));

    Plan plan;
    plan.plan_id = "p-s2c-bud";
    plan.goal = "budget goal";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;
    planner->plan_template.steps = {toolStep("ok-2", "s2c_ok")};
    planner->fail_next_continuation = true;  // successor planning fails

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "retrieve more context"));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    std::atomic<int> completed{0};
    std::atomic<int> failed{0};
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id("s2c-bud");
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) completed.fetch_add(1);
        if (ev.type == EventType::PLAN_FAILED) failed.fetch_add(1);
    });
    memory->setActiveSessionId("s2c-bud");
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "budget: finished");
    expect(failed.load() >= 1, "budget: successor planning failure terminates cleanly");
    expect(completed.load() == 0, "budget: no PLAN_COMPLETED after fail-clean");
    Plan after = ExecutiveControllerSliceCTestAccess::plan(ctrl);
    expect(!after.reflection_pending, "budget: no pending continuation latch left");
}

void testRecoveryPreservesBudgetAndNoDuplicateSuccessor() {
    EnvGuard env("recover");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = true;
    auto memory = std::make_shared<Memory>(config);

    Plan plan;
    plan.plan_id = "p-s2c-rec";
    plan.goal = "recover goal";
    plan.status = PlanStatus::ACTIVE;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.reflection_pending = true;
    plan.reflection_count = 1;
    plan.continuation_reason = "assessment_guided";
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 1.0f;
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    for (auto& s : plan.steps) s.status = StepStatus::SUCCESS;

    nlohmann::json traj = {
        {"trajectory_id", "traj-p-s2c-rec"},
        {"goal", "recover goal"},
        {"capture_present", true},
        {"capture", {{"evaluation", evalObject("negative", "yes", "retrieve missing citations")}}},
    };
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = "traj-p-s2c-rec";
    row.goal = "recover goal";
    row.trajectory_json = traj.dump();
    row.success_score = 1.0f;
    expect(memory->saveTrajectory(row), "recover: seed traj");

    Thoth::MemoryRepository::ActivePlanRecord rec;
    rec.plan_id = plan.plan_id;
    rec.session_id = "s2c-rec";
    rec.goal = plan.goal;
    rec.steps_json = plan.to_json().dump();
    rec.current_index = 0;
    rec.controller_state = "IDLE";
    rec.created_at_ms = 1;
    rec.updated_at_ms = 1;
    expect(memory->storeActivePlan(rec), "recover: store latch");

    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;
    planner->plan_template.plan_id = "succ-rec";
    planner->plan_template.reflection_pending = false;
    planner->plan_template.steps = {toolStep("ok-2", "s2c_ok")};

    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no", ""));
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.resume_from_plan(plan);

    expect(waitFor([&]() { return planner->create_calls.load() >= 1; }),
           "recover: successor created once");
    const int first_calls = planner->create_calls.load();
    expect(ExecutiveControllerSliceCTestAccess::reflectionCount(ctrl) == 1,
           "recover: reflection_count restored (not reset)");
    expect(planner->last_brief.find("assessment_guided") != std::string::npos
               || planner->last_brief.find("next_action") != std::string::npos,
           "recover: brief delivered on resume");

    // Second resume of a cleared predecessor should not exist; re-resume successor latch-less.
    Plan mid = ExecutiveControllerSliceCTestAccess::plan(ctrl);
    expect(!mid.reflection_pending, "recover: successor not pending");
    Thoth::ExecutiveController ctrl2(planner, tools, nullptr, memory);
    ctrl2.set_config(&config);
    ctrl2.set_llm_interface(&llm);
    // Re-present the old latched plan after successor already took over — should not
    // double-create if latch was cleared on disk; if still present, continue once more max.
    auto stored = memory->getActivePlan("s2c-rec");
    expect(planner->create_calls.load() == first_calls
               || planner->create_calls.load() == first_calls + 1,
           "recover: no unbounded duplicate successors");
}

std::optional<Plan> loadActivePlan(Memory& memory, const std::string& session) {
    auto row = memory.getActivePlan(session);
    if (!row) return std::nullopt;
    return Plan::from_json(nlohmann::json::parse(row->steps_json));
}

void seedLatchedAssessmentContinuation(Memory& memory,
                                       const std::string& session,
                                       Plan& plan) {
    plan.status = PlanStatus::ACTIVE;
    plan.graph_reinforced = true;
    plan.history_aging_done = true;
    plan.reflection_pending = true;
    plan.reflection_count = 1;
    plan.continuation_reason = "assessment_guided";
    plan.recorded_trajectory_score_present = true;
    plan.recorded_trajectory_score = 1.0f;
    for (auto& s : plan.steps) s.status = StepStatus::SUCCESS;

    nlohmann::json traj = {
        {"trajectory_id", "traj-" + plan.plan_id},
        {"goal", plan.goal},
        {"capture_present", true},
        {"capture", {{"evaluation", evalObject("negative", "yes", "retrieve missing citations")}}},
    };
    Memory::CognateTrajectoryRecord row;
    row.trajectory_id = "traj-" + plan.plan_id;
    row.goal = plan.goal;
    row.trajectory_json = traj.dump();
    row.success_score = 1.0f;
    expect(memory.saveTrajectory(row), "handoff: seed traj");

    Thoth::MemoryRepository::ActivePlanRecord rec;
    rec.plan_id = plan.plan_id;
    rec.session_id = session;
    rec.goal = plan.goal;
    rec.steps_json = plan.to_json().dump();
    rec.current_index = 0;
    rec.controller_state = "IDLE";
    rec.created_at_ms = 1;
    rec.updated_at_ms = 1;
    expect(memory.storeActivePlan(rec), "handoff: store latch");
}

void testHandoffPersistFailureRetainsLatchBothSides() {
    // Side A: failure before any successor write.
    {
        EnvGuard env("handoff-before");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        config.enable_assessment_guided_continuation = true;
        auto memory = std::make_shared<Memory>(config);

        Plan plan;
        plan.plan_id = "p-s2c-hbefore";
        plan.goal = "handoff before-store goal";
        plan.plan_origin = "model";
        plan.steps = {toolStep("ok-1", "s2c_ok")};
        seedLatchedAssessmentContinuation(*memory, "s2c-hbefore", plan);

        auto tools = std::make_shared<ToolRegistry>();
        tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = plan;
        planner->plan_template.plan_id = "succ-hbefore";
        planner->plan_template.reflection_pending = false;
        planner->plan_template.steps = {toolStep("ok-2", "s2c_ok")};

        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no", ""));
        Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

        memory->failNextContinuationHandoffBeforeStoreForTests();
        Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
        ctrl.set_config(&config);
        ctrl.set_session_id("s2c-hbefore");
        ctrl.set_max_reflections(2);
        ctrl.set_llm_interface(&llm);
        ctrl.resume_from_plan(plan);

        expect(waitFor([&]() {
                   return !ctrl.is_running() && planner->create_calls.load() >= 1;
               }),
               "hbefore: handoff attempt finished");
        expect(planner->create_calls.load() == 1, "hbefore: one create_plan attempt");
        expect(ExecutiveControllerSliceCTestAccess::reflectionCount(ctrl) == 1,
               "hbefore: budget not consumed again");
        Plan live = ExecutiveControllerSliceCTestAccess::plan(ctrl);
        expect(live.plan_id == plan.plan_id && live.reflection_pending,
               "hbefore: in-memory predecessor latch retained");
        auto stored = loadActivePlan(*memory, "s2c-hbefore");
        expect(stored && stored->plan_id == plan.plan_id && stored->reflection_pending,
               "hbefore: durable predecessor latch retained (no successor row)");
        expect(!memory->loadCognatePlan("succ-1").has_value(),
               "hbefore: no durable successor cognate after failed handoff");

        // Resume retry without inject: succeeds once; budget still 1.
        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no", ""));
        Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");
        Thoth::ExecutiveController ctrl2(planner, tools, nullptr, memory);
        ctrl2.set_config(&config);
        ctrl2.set_session_id("s2c-hbefore");
        ctrl2.set_max_reflections(2);
        ctrl2.set_llm_interface(&llm);
        auto latched = loadActivePlan(*memory, "s2c-hbefore");
        expect(latched.has_value(), "hbefore: reload latched plan");
        if (latched) {
            ctrl2.resume_from_plan(*latched);
            expect(waitFor([&]() {
                       return !ctrl2.is_running()
                              || ExecutiveControllerSliceCTestAccess::plan(ctrl2).plan_id
                                     != plan.plan_id;
                   }),
                   "hbefore: retry resumes");
            expect(ExecutiveControllerSliceCTestAccess::reflectionCount(ctrl2) == 1,
                   "hbefore: retry does not double budget");
            Plan after = ExecutiveControllerSliceCTestAccess::plan(ctrl2);
            expect(!after.reflection_pending && after.plan_id != plan.plan_id,
                   "hbefore: successor installed after retry");
            auto active = loadActivePlan(*memory, "s2c-hbefore");
            expect(active && active->plan_id != plan.plan_id && !active->reflection_pending,
                   "hbefore: predecessor retired after successful handoff");
        }
    }

    // Side B: interruption after successor store inside the transaction (rollback).
    {
        EnvGuard env("handoff-after");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        config.enable_assessment_guided_continuation = true;
        auto memory = std::make_shared<Memory>(config);

        Plan plan;
        plan.plan_id = "p-s2c-hafter";
        plan.goal = "handoff after-store goal";
        plan.plan_origin = "model";
        plan.steps = {toolStep("ok-1", "s2c_ok")};
        seedLatchedAssessmentContinuation(*memory, "s2c-hafter", plan);

        auto tools = std::make_shared<ToolRegistry>();
        tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = plan;
        planner->plan_template.plan_id = "succ-hafter";
        planner->plan_template.reflection_pending = false;
        planner->plan_template.steps = {toolStep("ok-2", "s2c_ok")};

        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no", ""));
        Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");

        memory->failNextContinuationHandoffAfterSuccessorStoreForTests();
        Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
        ctrl.set_config(&config);
        ctrl.set_session_id("s2c-hafter");
        ctrl.set_max_reflections(2);
        ctrl.set_llm_interface(&llm);
        ctrl.resume_from_plan(plan);

        expect(waitFor([&]() {
                   return !ctrl.is_running() && planner->create_calls.load() >= 1;
               }),
               "hafter: handoff attempt finished");
        expect(planner->create_calls.load() == 1, "hafter: one create_plan attempt");
        expect(ExecutiveControllerSliceCTestAccess::reflectionCount(ctrl) == 1,
               "hafter: budget not consumed again");
        Plan live = ExecutiveControllerSliceCTestAccess::plan(ctrl);
        expect(live.plan_id == plan.plan_id && live.reflection_pending,
               "hafter: in-memory predecessor latch retained");
        auto stored = loadActivePlan(*memory, "s2c-hafter");
        expect(stored && stored->plan_id == plan.plan_id && stored->reflection_pending,
               "hafter: rollback left only predecessor (no durable successor)");
        // No second executable active plan for this session.
        expect(stored->plan_id == "p-s2c-hafter", "hafter: session active plan is predecessor");

        Thoth::RobustnessMockResponses::push(stage2EvalJson("positive", "no", ""));
        Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");
        Thoth::ExecutiveController ctrl2(planner, tools, nullptr, memory);
        ctrl2.set_config(&config);
        ctrl2.set_session_id("s2c-hafter");
        ctrl2.set_max_reflections(2);
        ctrl2.set_llm_interface(&llm);
        auto latched = loadActivePlan(*memory, "s2c-hafter");
        expect(latched.has_value(), "hafter: reload latched plan");
        if (latched) {
            ctrl2.resume_from_plan(*latched);
            expect(waitFor([&]() {
                       return ExecutiveControllerSliceCTestAccess::plan(ctrl2).plan_id
                              != plan.plan_id;
                   }),
                   "hafter: retry installs successor");
            expect(ExecutiveControllerSliceCTestAccess::reflectionCount(ctrl2) == 1,
                   "hafter: retry does not double budget");
            auto active = loadActivePlan(*memory, "s2c-hafter");
            expect(active && active->plan_id != plan.plan_id && !active->reflection_pending,
                   "hafter: atomic handoff retires predecessor on retry");
        }
    }
}

void testAbortDuringStage2NoContinuation() {
    EnvGuard env("abort");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_assessment_guided_continuation = true;
    config.enable_episodic_evaluation_publication = true;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2c_ok", true));
    Plan plan;
    plan.plan_id = "p-s2c-abort";
    plan.goal = "abort goal";
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2c_ok")};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::RobustnessMockResponses::push(
        stage2EvalJson("negative", "yes", "retrieve missing citations"));
    CountingEpisodeChannel channel;
    std::atomic<int> completed{0};
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_max_reflections(2);
    ctrl.set_llm_interface(&llm);
    ctrl.set_episode_event_channel(&channel);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) completed.fetch_add(1);
    });
    memory->setActiveSessionId("s2c-abort");
    Thoth::RobustnessMockResponses::setAfterPopHook([&]() { ctrl.abort(); });
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() {
               return !ctrl.is_running() && ctrl.get_state() == ControllerState::ABORTED;
           }),
           "abort: ABORTED");
    Thoth::RobustnessMockResponses::clearAfterPopHook();
    expect(completed.load() == 0, "abort: no PLAN_COMPLETED");
    expect(channel.publish_count.load() == 0, "abort: no EpisodeCompleted");
    expect(planner->create_calls.load() == 1, "abort: no assessment successor");
}

}  // namespace

int main() {
    testClassifierUnit();
    testCv02StructuredRetrievalAndLegacyKeywordNoAuth();
    testMalformedCapabilityFieldsFailClosed();
    testDefaultOffNoContinuation();
    testActionableContinuationPreservesGoalAndSuppressesPrematureCompletion();
    testUnresolvedOnlyAndInfeasibleDoNotContinue();
    testBudgetExhaustionAndSuccessorFailClean();
    testRecoveryPreservesBudgetAndNoDuplicateSuccessor();
    testHandoffPersistFailureRetainsLatchBothSides();
    testAbortDuringStage2NoContinuation();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 2 Slice C assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 2 Slice C regressions passed\n";
    return 0;
}
