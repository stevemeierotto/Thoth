/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 3 Increment 1 reasoning skeleton extraction regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "executive_controller.h"
#include "experience_evaluation.h"
#include "experience_skeleton.h"
#include "itool.h"
#include "llm_interface.h"
#include "memory.h"
#include "plan.h"
#include "robustness_mock_responses.h"
#include "tools.h"
#include "trajectory.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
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
        root = "/tmp/thoth-egar-s3-" + name;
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
    std::string description() const override { return "egar stage3 probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "egar stage3 fail"}};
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

bool waitFor(const std::function<bool()>& ready, int seconds = 8) {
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

const nlohmann::json* skelOf(const Thoth::Trajectory& t) {
    if (!t.capture_present || !t.capture.contains("reasoning_skeletons")) return nullptr;
    return &t.capture["reasoning_skeletons"];
}

bool runPlan(const std::shared_ptr<Memory>& memory,
             Config& config,
             const std::string& plan_id,
             const std::string& session,
             bool tool_ok,
             LLMInterface* llm) {
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>(tool_ok ? "s3_ok" : "s3_fail", tool_ok));
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "stage3 goal " + plan_id;
    plan.plan_origin = "model";
    plan.steps = {toolStep(tool_ok ? "ok-1" : "fail-1", tool_ok ? "s3_ok" : "s3_fail")};
    auto planner = std::make_shared<ScriptPlanner>();
    planner->plan = plan;
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_session_id(session);
    ctrl.set_max_reflections(0);
    if (llm) ctrl.set_llm_interface(llm);
    memory->setActiveSessionId(session);
    ctrl.execute_goal(plan.goal);
    const std::string traj_id = "traj-" + plan_id;
    // Slice B: Stage 2 precedes terminal disposition; Stage 3.1 runs after.
    // Wait until skeleton extraction attempted (or controller idle) so readers
    // do not race post-disposition enrichment.
    return waitFor([&]() {
        if (ctrl.is_running()) {
            const auto row = memory->loadTrajectory(traj_id);
            if (!row) return false;
            try {
                const auto traj =
                    Thoth::Trajectory::from_json(nlohmann::json::parse(row->trajectory_json));
                if (!traj.capture_present || !traj.capture.contains("reasoning_skeletons")) {
                    return false;
                }
                return Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(
                    traj.capture, traj_id);
            } catch (...) {
                return false;
            }
        }
        return memory->loadTrajectory(traj_id).has_value();
    });
}

void testUnitSanitizeAndEmpty() {
    nlohmann::json traj = {
        {"goal", "g"},
        {"steps",
         nlohmann::json::array({{{"step_id", "s1"},
                                 {"description", "d1"},
                                 {"result", nlohmann::json::object()}}})},
        {"capture", {{"mechanical_completion", {{"score", 0.0}}}}},
    };

    nlohmann::json bad = {
        {"summary", "ungrounded"},
        {"supporting_evidence", nlohmann::json::array({{{"type", "step_id"}, {"id", "missing"}}})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, bad, "skel-0").has_value(),
           "unit: unresolvable refs rejected");

    nlohmann::json good = {
        {"summary", "check tool then stop"},
        {"structure", {{"open", "custom-shape"}, {"nodes", nlohmann::json::array({"a", "b"})}}},
        {"supporting_evidence", nlohmann::json::array({{{"type", "step_id"}, {"id", "s1"}}})},
        {"uncertainty", "high"},
    };
    auto sk = Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, good, "skel-0");
    expect(sk.has_value(), "unit: grounded skeleton accepted");
    if (sk) {
        expect((*sk)["verified"] == false, "unit: never verified");
        expect((*sk)["structure"]["open"] == "custom-shape", "unit: open structure preserved");
        expect((*sk)["assumptions"].is_array() && (*sk)["assumptions"].empty(),
               "unit: omitted dimensions stay empty (not manufactured)");
    }

    nlohmann::json capture = nlohmann::json::object();
    expect(Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture, traj, "traj-u", "{\"reasoning_skeletons\":[]}", 10),
           "unit: honest empty apply");
    expect(capture["reasoning_skeletons"].value("status", "") == "provisional",
           "unit: empty is provisional");
    expect(capture["reasoning_skeletons"]["skeletons"].is_array()
               && capture["reasoning_skeletons"]["skeletons"].empty(),
           "unit: empty skeletons array");
    expect(Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(capture, "traj-u"),
           "unit: extract key recorded");
    expect(!Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture, traj, "traj-u",
               "{\"reasoning_skeletons\":[{\"summary\":\"x\","
               "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"s1\"}],"
               "\"uncertainty\":\"low\"}]}",
               11),
           "unit: idempotent second apply");
}

void testStage2AxesPreservedWithSeparateSkeletonCall() {
    EnvGuard env("axes");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push(
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"}}");
    Thoth::RobustnessMockResponses::push(
        "{\"reasoning_skeletons\":[{\"summary\":\"tool-then-observe\","
        "\"structure\":{\"kind\":\"open-method-v1\"},"
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"assumptions\":[\"tool available\"],"
        "\"uncertainty\":\"medium\"}]}");

    expect(runPlan(memory, config, "p-axes", "s3-axes", true, &llm), "axes: traj");
    auto traj = loadTraj(*memory, "traj-p-axes");
    expect(traj.has_value(), "axes: parse");
    if (!traj) return;
    const auto* ev = evalOf(*traj);
    const auto* rs = skelOf(*traj);
    expect(ev && (*ev)["outcome_quality"].value("polarity", "") == "positive",
           "axes: Stage2 outcome intact");
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "mixed",
           "axes: Stage2 learning intact");
    expect(ev && (*ev)["outcome_quality"].value("verified", true) == false,
           "axes: Stage2 still unverified");
    expect(rs && (*rs).value("status", "") == "provisional", "axes: skeleton provisional");
    expect(rs && (*rs)["skeletons"].is_array() && (*rs)["skeletons"].size() == 1,
           "axes: one skeleton");
    expect(rs && (*rs)["skeletons"][0]["structure"]["kind"] == "open-method-v1",
           "axes: open structure");
    expect(traj->capture.contains("mechanical_completion"), "axes: Stage1 mechanical survives");
}

void testUnsuccessfulEpisodeEligible() {
    EnvGuard env("fail");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push(
        "{\"outcome_quality\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"failed\"},"
        "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"failure teaches\"}}");
    Thoth::RobustnessMockResponses::push(
        "{\"reasoning_skeletons\":[{\"summary\":\"attempt-then-error\","
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"fail-1\"}],"
        "\"weaknesses\":[\"tool error\"],\"uncertainty\":\"high\"}]}");

    expect(runPlan(memory, config, "p-fail", "s3-fail", false, &llm), "fail: traj");
    auto traj = loadTraj(*memory, "traj-p-fail");
    expect(traj.has_value(), "fail: parse");
    if (!traj) return;
    expect(traj->success_score < 1.0f, "fail: unsuccessful mechanical score");
    const auto* rs = skelOf(*traj);
    expect(rs && (*rs)["skeletons"].is_array() && !(*rs)["skeletons"].empty(),
           "fail: unsuccessful episode still extracted");
}

void testInterruptedExtractionRecoversIndependently() {
    EnvGuard env("int");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    // Durable Stage 2 first (no LLM during plan). Then interrupt skeleton save only.
    expect(runPlan(memory, config, "p-int", "s3-int", true, nullptr), "int: traj no llm");
    auto traj = loadTraj(*memory, "traj-p-int");
    expect(traj.has_value(), "int: parse");
    if (!traj) return;

    nlohmann::json capture = traj->capture;
    capture = Thoth::ExperienceEvaluation::ensureEvaluationObject(std::move(capture));
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture,
               "traj-p-int",
               "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
               "\"rationale\":\"prior\"},"
               "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
               "\"rationale\":\"prior\"}}"),
           "int: Stage2 applied");
    nlohmann::json traj_json = traj->to_json();
    traj_json["capture"] = capture;
    expect(memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: Stage2 durable");

    Thoth::RobustnessMockResponses::reset();
    Thoth::RobustnessMockResponses::push(
        "{\"reasoning_skeletons\":[{\"summary\":\"recover-me\","
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"medium\"}]}");
    auto loaded = memory->loadTrajectory("traj-p-int");
    expect(loaded.has_value(), "int: reload");
    if (!loaded) return;
    traj_json = nlohmann::json::parse(loaded->trajectory_json);
    capture = traj_json["capture"];
    expect(!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(capture, "traj-p-int"),
           "int: skeleton not yet attempted");
    const auto built = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj_json, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget, "int: budget ok");
    LLMInterface llm2(LLMBackend::Ollama, &config);
    Thoth::GenerationCallContext call;
    call.call_type = "experience_skeleton";
    Thoth::GenerationCallScope scope(call);
    const auto generated = llm2.generateCall(built.prompt, -1, {}, call);
    expect(generated.ok, "int: generate ok");
    expect(Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture, traj_json, "traj-p-int", generated.text),
           "int: apply in memory");
    traj_json["capture"] = capture;
    memory->failNextTrajectorySaveForTests();
    expect(!memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: skeleton save interrupted");

    // Stage 2 still durable; skeleton marker not durable.
    traj = loadTraj(*memory, "traj-p-int");
    expect(traj.has_value(), "int: after interrupt");
    if (!traj) return;
    const auto* ev = evalOf(*traj);
    expect(ev && (*ev)["outcome_quality"].value("polarity", "") == "positive",
           "int: Stage2 preserved after interrupt");
    expect(!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(traj->capture,
                                                                          "traj-p-int"),
           "int: skeleton still recoverable");

    Thoth::RobustnessMockResponses::push(
        "{\"reasoning_skeletons\":[{\"summary\":\"recovered\","
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"low\"}]}");
    capture = traj->capture;
    traj_json = traj->to_json();
    const auto built2 = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj_json, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    const auto gen2 = llm2.generateCall(built2.prompt, -1, {}, call);
    expect(Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture, traj_json, "traj-p-int", gen2.text),
           "int: recovery apply");
    traj_json["capture"] = capture;
    expect(memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: recovery save");
    traj = loadTraj(*memory, "traj-p-int");
    const auto* rs = traj ? skelOf(*traj) : nullptr;
    expect(rs && (*rs).value("status", "") == "provisional", "int: recovered provisional");
    expect(rs && !(*rs)["skeletons"].empty(), "int: recovered skeleton present");
    expect(evalOf(*traj) && (*evalOf(*traj))["outcome_quality"].value("polarity", "") == "positive",
           "int: Stage2 still intact after recovery");
}

void testLegacyWithoutSkeletons() {
    const nlohmann::json legacy = {
        {"trajectory_id", "traj-legacy-s3"},
        {"goal", "legacy"},
        {"plan_initial",
         {{"plan_id", "p-leg"}, {"goal", "legacy"}, {"steps", nlohmann::json::array()}}},
        {"steps", nlohmann::json::array()},
        {"results", nlohmann::json::object()},
        {"revisions", nlohmann::json::array()},
        {"final_status", 1},
        {"success_score", 0.5},
        {"created_at", 1},
        {"embedding", nlohmann::json::array()},
        {"capture",
         {{"mechanical_completion", {{"kind", "mechanical"}}},
          {"evaluation",
           {{"schema_version", 1},
            {"outcome_quality", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"learning_value", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"history", nlohmann::json::array()}}}}},
    };
    const auto t = Thoth::Trajectory::from_json(legacy);
    expect(t.capture_present, "legacy: capture present");
    expect(!t.capture.contains("reasoning_skeletons"), "legacy: no skeletons field");
    expect(t.capture.contains("evaluation"), "legacy: Stage2 evaluation intact");
}

}  // namespace

int main() {
    testUnitSanitizeAndEmpty();
    testStage2AxesPreservedWithSeparateSkeletonCall();
    testUnsuccessfulEpisodeEligible();
    testInterruptedExtractionRecoversIndependently();
    testLegacyWithoutSkeletons();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 3 skeleton assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 3 skeleton regressions passed\n";
    return 0;
}
