/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 3 Increment 1 reasoning skeleton extraction regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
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
    const char* prev_skel = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        prev_skel = std::getenv("THOTH_SKELETON_EXTRACTION");
        root = "/tmp/thoth-egar-s3-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        unsetenv("THOTH_SKELETON_EXTRACTION");
        Thoth::RobustnessMockResponses::reset();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_MOCK_LLM", prev_mock);
        restore("THOTH_SKELETON_EXTRACTION", prev_skel);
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
             LLMInterface* llm,
             bool wait_for_skeleton = true) {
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
                if (llm) {
                    const auto* ev = evalOf(traj);
                    if (!ev) return false;
                    const bool stage2 =
                        Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                            *ev, "autonomous_infer:" + traj_id + ":0")
                        || Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                            *ev, "autonomous_infer_failed:" + traj_id + ":0");
                    if (!stage2) return false;
                }
                if (!wait_for_skeleton) return true;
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

void testDefaultOffOmitsSkeletonExtraction() {
    EnvGuard env("off");
    Config config;
    expect(!config.enable_skeleton_extraction, "off: default flag OFF");
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push(
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"}}");

    expect(runPlan(memory, config, "p-off", "s3-off", true, &llm, false), "off: traj");
    auto traj = loadTraj(*memory, "traj-p-off");
    expect(traj.has_value(), "off: parse");
    if (!traj) return;
    expect(traj->capture.contains("mechanical_completion"), "off: Stage1 mechanical survives");
    const auto* ev = evalOf(*traj);
    expect(ev && (*ev)["outcome_quality"].value("polarity", "") == "positive",
           "off: Stage2 outcome intact");
    expect(!traj->capture.contains("reasoning_skeletons"), "off: no skeletons key written");
    expect(!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(traj->capture,
                                                                          "traj-p-off"),
           "off: no skeleton success or failure marker");
}

void testEnvEnablesSkeletonExtraction() {
    EnvGuard env("env");
    setenv("THOTH_SKELETON_EXTRACTION", "1", 1);
    Config config;
    expect(config.enable_skeleton_extraction, "env: THOTH_SKELETON_EXTRACTION enables flag");
}

void testStage2AxesPreservedWithSeparateSkeletonCall() {
    EnvGuard env("axes");
    Config config;
    config.enable_skeleton_extraction = true;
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
    config.enable_skeleton_extraction = true;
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

    // Prompt builder remains compatible with Stage-2-only capture (no GS/GP, no evidence).
    const auto built = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        legacy, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget, "legacy: prompt builds within default budget");
    expect(built.prompt.find("outcome_quality") != std::string::npos
               || built.prompt.find("\"status\":\"unevaluated\"") != std::string::npos
               || built.prompt.find("[Prior Stage 2 evaluation") != std::string::npos,
           "legacy: Stage2 evaluation still rendered");
    expect(built.prompt.find("goal_satisfaction") == std::string::npos,
           "legacy: absent goal_satisfaction omitted");
    expect(built.prompt.find("goal_progress") == std::string::npos,
           "legacy: absent goal_progress omitted");
    expect(built.prompt.find("[Model-generated conclusions / responses]") != std::string::npos,
           "legacy: conclusions header present even without responses");
}

nlohmann::json fidelityFixtureTraj() {
    const std::string c1 = "Held-out ledger paragraph alpha.";
    const std::string c2 = "Held-out handbook paragraph beta.";
    const std::string sha1 = Thoth::sha256Hex(c1);
    const std::string sha2 = Thoth::sha256Hex(c2);
    return {
        {"trajectory_id", "traj-s3-fidelity"},
        {"goal", "fidelity goal"},
        {"steps",
         nlohmann::json::array(
             {{{"step_id", "retrieve-1"},
               {"description", "retrieve"},
               {"result",
                {{"data",
                  {{"chunks",
                    nlohmann::json::array({{{"file", "ledger.txt"},
                                           {"content", c1},
                                           {"content_sha256", sha1}},
                                          {{"file", "handbook.txt"},
                                           {"content", c2},
                                           {"content_sha256", sha2}}})}}}}}},
              {{"step_id", "llm-1"},
               {"description", "synthesize"},
               {"result",
                {{"data", {{"response", "Model closing answer about the relay."}}},
                 {"included_evidence",
                  nlohmann::json::array(
                      {{{"source_step_id", "retrieve-1"},
                        {"content_sha256", sha1},
                        {"chunk_index", 0},
                        {"file", "ledger.txt"}},
                       {{"source_step_id", "retrieve-1"},
                        {"content_sha256", sha2},
                        {"chunk_index", 1},
                        {"file", "handbook.txt"}}})}}}}})},
        {"capture",
         {{"mechanical_completion", {{"kind", "mechanical"}, {"score", 1.0}}},
          {"evaluation",
           {{"schema_version", 1},
            {"outcome_quality",
             {{"status", "assessed"}, {"polarity", "positive"}, {"confidence", "medium"}}},
            {"learning_value",
             {{"status", "assessed"}, {"polarity", "mixed"}, {"confidence", "low"}}},
            {"goal_satisfaction",
             {{"status", "assessed"}, {"polarity", "partial"}, {"confidence", "medium"}}},
            {"goal_progress",
             {{"status", "assessed"}, {"polarity", "advanced"}, {"confidence", "low"}}},
            {"history", nlohmann::json::array()}}}}},
    };
}

void testExtractionInputFidelityAxesAndEvidenceRefs() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto sha2 = traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"]
                          .get<std::string>();
    const auto c1 =
        traj["steps"][0]["result"]["data"]["chunks"][0]["content"].get<std::string>();
    const auto c2 =
        traj["steps"][0]["result"]["data"]["chunks"][1]["content"].get<std::string>();

    const auto built = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget && !built.truncated, "fidelity: full prompt fits");
    expect(built.prompt.find("\"polarity\":\"partial\"") != std::string::npos,
           "fidelity: goal_satisfaction present");
    expect(built.prompt.find("\"polarity\":\"advanced\"") != std::string::npos,
           "fidelity: goal_progress present");
    expect(built.prompt.find("[Model-generated conclusions / responses]") != std::string::npos,
           "fidelity: conclusions labeled model-generated");
    expect(built.prompt.find("Model closing answer about the relay.") != std::string::npos,
           "fidelity: model conclusion content present");
    expect(built.prompt.find("[Resolved included evidence]") != std::string::npos,
           "fidelity: evidence section distinct");
    expect(built.prompt.find("Both step_id and included-evidence object refs are valid")
               != std::string::npos,
           "fidelity: both ref formats explained without preference");
    expect(built.prompt.find(
               "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"...\"},"
               "{\"source_step_id\":\"...\",\"content_sha256\":\"...\"}]")
               != std::string::npos,
           "fidelity: JSON example demonstrates included-evidence object shape");
    expect(built.prompt.find("Do NOT emit concatenated type or id strings") != std::string::npos,
           "fidelity: concatenated composite ref shapes explicitly forbidden");

    const auto ev_hdr = built.prompt.find("[Resolved included evidence]");
    const auto steps_hdr = built.prompt.find("[Steps]");
    expect(ev_hdr != std::string::npos && steps_hdr != std::string::npos && ev_hdr < steps_hdr,
           "fidelity: evidence precedes steps");
    const std::string evidence_block =
        built.prompt.substr(ev_hdr, steps_hdr - ev_hdr);

    auto entryContainsRefAndContent = [&](const std::string& sha, const std::string& content) {
        const auto ref_pos = evidence_block.find(sha);
        if (ref_pos == std::string::npos) return false;
        const auto content_pos = evidence_block.find("content=" + content, ref_pos);
        if (content_pos == std::string::npos) return false;
        // Same atomic entry: content line immediately after the ref line for this sha.
        const auto line_end = evidence_block.find('\n', ref_pos);
        return line_end != std::string::npos && content_pos > line_end
               && content_pos < line_end + 32 + content.size();
    };
    expect(evidence_block.find("\"source_step_id\":\"retrieve-1\"") != std::string::npos,
           "fidelity: source_step_id rendered with evidence");
    expect(entryContainsRefAndContent(sha1, c1), "fidelity: sha1 paired with content1");
    expect(entryContainsRefAndContent(sha2, c2), "fidelity: sha2 paired with content2");
    expect(evidence_block.find("ref=") != std::string::npos
               && evidence_block.find(sha1) != std::string::npos
               && evidence_block.find(c1) != std::string::npos,
           "fidelity: first evidence entry carries ref and content");

    // Chunk-ref sanitize still accepts included_evidence-shaped supporting refs.
    nlohmann::json chunk_ref_skel = {
        {"summary", "cite held-out ledger"},
        {"supporting_evidence",
         nlohmann::json::array({{{"source_step_id", "retrieve-1"},
                                 {"content_sha256", sha1},
                                 {"chunk_index", 0}}})},
        {"uncertainty", "medium"},
    };
    expect(Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, chunk_ref_skel, "skel-e").has_value(),
           "fidelity: chunk-ref supporting evidence still sanitizes");
}

void testAtomicEvidenceBudgetTruncation() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto sha2 = traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"]
                          .get<std::string>();
    const auto c1 =
        traj["steps"][0]["result"]["data"]["chunks"][0]["content"].get<std::string>();
    const auto c2 =
        traj["steps"][0]["result"]["data"]["chunks"][1]["content"].get<std::string>();

    const auto full = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!full.truncated && !full.core_exceeds_budget, "trunc: baseline fits");

    // Measure first atomic evidence piece size under the same formatting.
    const nlohmann::json ref1 = traj["steps"][1]["result"]["included_evidence"][0];
    const nlohmann::json ref2 = traj["steps"][1]["result"]["included_evidence"][1];
    const std::string piece1 = "- ref=" + ref1.dump() + "\n  content=" + c1 + "\n";
    const std::string piece2 = "- ref=" + ref2.dump() + "\n  content=" + c2 + "\n";
    const std::string conclusions_hdr = "[Model-generated conclusions / responses]\n";
    const std::string evidence_hdr = "[Resolved included evidence]\n";

    // Rebuild conclusions size from the full prompt path: conclusions precede evidence.
    const auto conc_pos = full.prompt.find(conclusions_hdr);
    const auto ev_pos = full.prompt.find(evidence_hdr);
    expect(conc_pos != std::string::npos && ev_pos != std::string::npos && conc_pos < ev_pos,
           "trunc: section order conclusions then evidence");
    const std::size_t conclusions_chars = ev_pos - (full.core_chars);
    // Body starts at core_chars; conclusions occupy from body start to evidence header.
    expect(conclusions_chars > 0, "trunc: conclusions occupy body prefix");

    // Budget admits conclusions + evidence header + first piece only.
    const std::size_t tight_budget =
        full.core_chars + conclusions_chars + evidence_hdr.size() + piece1.size();
    const auto tight =
        Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(traj, tight_budget);
    expect(tight.truncated, "trunc: tight budget marks truncation");
    expect(tight.prompt.find(sha1) != std::string::npos
               && tight.prompt.find(c1) != std::string::npos,
           "trunc: first evidence piece kept intact (ref+content)");
    expect(tight.prompt.find(sha2) == std::string::npos,
           "trunc: second evidence sha omitted entirely");
    expect(tight.prompt.find(c2) == std::string::npos,
           "trunc: second evidence content omitted entirely");
    // No orphan: if sha1 present, its content must also be present (atomic append).
    expect(!(tight.prompt.find(sha1) != std::string::npos
             && tight.prompt.find(c1) == std::string::npos),
           "trunc: no orphaned sha without content");
    expect(!(tight.prompt.find(c1) != std::string::npos
             && tight.prompt.find(sha1) == std::string::npos),
           "trunc: no orphaned content without sha");
}

void testEvidenceRefContractShapes() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto sha2 = traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"]
                          .get<std::string>();

    // Valid included-evidence object shape resolves and sanitizes.
    nlohmann::json valid = {
        {"summary", "grounded"},
        {"supporting_evidence",
         nlohmann::json::array({{{"source_step_id", "retrieve-1"},
                                 {"content_sha256", sha1},
                                 {"chunk_index", 0}}})},
        {"uncertainty", "medium"},
    };
    expect(Thoth::ExperienceSkeleton::evidenceRefResolves(
               traj, valid["supporting_evidence"][0]),
           "ref-contract: valid source_step_id+content_sha256 object resolves");
    expect(Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, valid, "skel-v").has_value(),
           "ref-contract: valid object ref sanitizes");

    // Malformed composite type/id (S31-PRES emission) must NOT resolve and must not sanitize
    // when it is the only supporting ref — no coercion.
    nlohmann::json composite_ref = {
        {"type", "source_step_id+content_sha256"},
        {"id", std::string("retrieve-1+") + sha1},
    };
    expect(!Thoth::ExperienceSkeleton::evidenceRefResolves(traj, composite_ref),
           "ref-contract: composite type/id does not resolve");
    nlohmann::json composite_only = {
        {"summary", "composite-only"},
        {"supporting_evidence", nlohmann::json::array({composite_ref})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, composite_only, "skel-c").has_value(),
           "ref-contract: composite-only skeleton rejected (no coercion)");

    // Wrong hash: correct object keys but sha not in traj.
    const std::string bad_sha(64, 'a');
    nlohmann::json bad_hash_ref = {
        {"source_step_id", "retrieve-1"},
        {"content_sha256", bad_sha},
        {"chunk_index", 0},
    };
    expect(!Thoth::ExperienceSkeleton::evidenceRefResolves(traj, bad_hash_ref),
           "ref-contract: incorrect content_sha256 does not resolve");
    nlohmann::json bad_hash_skel = {
        {"summary", "bad-hash"},
        {"supporting_evidence", nlohmann::json::array({bad_hash_ref})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, bad_hash_skel, "skel-h").has_value(),
           "ref-contract: incorrect hash alone does not sanitize");

    // Mixed: composite dropped, valid kept — still no coercion of composite.
    nlohmann::json mixed = {
        {"summary", "mixed"},
        {"supporting_evidence",
         nlohmann::json::array({composite_ref,
                                {{"source_step_id", "retrieve-1"},
                                 {"content_sha256", sha2},
                                 {"chunk_index", 1}}})},
        {"uncertainty", "low"},
    };
    auto mixed_sk = Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, mixed, "skel-m");
    expect(mixed_sk.has_value(), "ref-contract: mixed refs sanitize via valid object only");
    if (mixed_sk) {
        expect(mixed_sk->at("supporting_evidence").size() == 1,
               "ref-contract: only resolvable object ref retained");
        expect(mixed_sk->at("supporting_evidence")[0].contains("source_step_id"),
               "ref-contract: retained ref keeps object shape (not composite)");
        expect(!mixed_sk->at("supporting_evidence")[0].contains("type")
                   || mixed_sk->at("supporting_evidence")[0].value("type", "") !=
                          "source_step_id+content_sha256",
               "ref-contract: composite not rewritten into supporting_evidence");
    }

    // Prompt contract consistency (object example + anti-concat).
    const auto built = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(built.prompt.find("{\"source_step_id\":\"...\",\"content_sha256\":\"...\"}")
               != std::string::npos,
           "ref-contract: prompt JSON example includes evidence object shape");
    expect(built.prompt.find("Do NOT emit concatenated type or id strings") != std::string::npos,
           "ref-contract: prompt forbids concatenated composite refs");
    expect(built.prompt.find("\"type\":\"source_step_id+content_sha256\"") != std::string::npos,
           "ref-contract: prompt names forbidden concatenated type for clarity");
}

void testShortEvidenceIdRegistryAndSanitize() {
    using Thoth::ExperienceSkeleton::EvidenceCiteMode;
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto sha2 = traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"]
                          .get<std::string>();
    const auto c1 =
        traj["steps"][0]["result"]["data"]["chunks"][0]["content"].get<std::string>();
    const auto c2 =
        traj["steps"][0]["result"]["data"]["chunks"][1]["content"].get<std::string>();

    // Deterministic mapping + B-arm display (eid+content only).
    const auto b1 = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPromptEx(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars,
        EvidenceCiteMode::ShortIdExperimental);
    const auto b2 = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPromptEx(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars,
        EvidenceCiteMode::ShortIdExperimental);
    expect(b1.delivered_evidence.size() == 2, "eid: two delivered evidence items");
    expect(b2.delivered_evidence.size() == 2, "eid: second build same count");
    expect(b1.delivered_evidence[0].eid == "E1" && b1.delivered_evidence[1].eid == "E2",
           "eid: deterministic E1/E2 assignment");
    expect(b1.delivered_evidence[0].eid == b2.delivered_evidence[0].eid
               && b1.delivered_evidence[1].eid == b2.delivered_evidence[1].eid
               && b1.delivered_evidence[0].canonical_ref == b2.delivered_evidence[0].canonical_ref
               && b1.delivered_evidence[1].canonical_ref == b2.delivered_evidence[1].canonical_ref,
           "eid: deterministic mapping across rebuilds");
    expect(b1.delivered_evidence[0].content == c1 && b1.delivered_evidence[1].content == c2,
           "eid: delivered content matches resolved chunks");
    expect(b1.build.prompt.find("eid=E1") != std::string::npos
               && b1.build.prompt.find("eid=E2") != std::string::npos,
           "eid: B prompt lists short ids");
    expect(b1.build.prompt.find("content=" + c1) != std::string::npos
               && b1.build.prompt.find("content=" + c2) != std::string::npos,
           "eid: B prompt includes evidence content");
    expect(b1.build.prompt.find(sha1) == std::string::npos
               && b1.build.prompt.find(sha2) == std::string::npos,
           "eid: B prompt omits content_sha256 from body");
    expect(b1.build.prompt.find("\"type\":\"evidence_id\",\"id\":\"E1\"") != std::string::npos,
           "eid: B prompt JSON example uses evidence_id");
    expect(b1.build.prompt.find("Do NOT invent reasoning") != std::string::npos,
           "eid: shared reasoning instructions present");

    // Production/default Canonical arm still shows full refs; no production enablement of eid.
    const auto a = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(a.prompt.find(sha1) != std::string::npos, "eid: A/default still shows sha");
    expect(a.prompt.find("eid=E1") == std::string::npos,
           "eid: A/default does not advertise short ids");

    const auto* reg = &b1.delivered_evidence;

    // Valid eid expands and persists canonical.
    nlohmann::json valid_eid = {
        {"summary", "grounded-eid"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E1"}}})},
        {"uncertainty", "medium"},
    };
    auto sk_ok = Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, valid_eid, "skel-e1", reg);
    expect(sk_ok.has_value(), "eid: valid E1 sanitizes");
    if (sk_ok) {
        expect(sk_ok->at("supporting_evidence").size() == 1, "eid: one durable ref");
        const auto& dur = sk_ok->at("supporting_evidence")[0];
        expect(dur.contains("source_step_id") && dur.contains("content_sha256"),
               "eid: durable ref is canonical object");
        expect(dur.value("content_sha256", "") == sha1, "eid: durable hash matches E1");
        expect(!dur.contains("type") || dur.value("type", "") != "evidence_id",
               "eid: short id not persisted");
    }

    // Unknown eid rejected.
    nlohmann::json unknown = {
        {"summary", "unknown"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E99"}}})},
        {"uncertainty", "low"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, unknown, "skel-u", reg).has_value(),
           "eid: unknown E99 rejected");

    // Out-of-scope / not-delivered: truncate so only E1 is delivered, then E2 fails.
    const std::string piece1_b =
        std::string("- eid=E1\n  content=") + c1 + "\n";
    const std::string piece2_b =
        std::string("- eid=E2\n  content=") + c2 + "\n";
    const std::string evidence_hdr = "[Resolved included evidence]\n";
    const auto conc_pos = b1.build.prompt.find("[Model-generated conclusions / responses]\n");
    const auto ev_pos = b1.build.prompt.find(evidence_hdr);
    expect(conc_pos != std::string::npos && ev_pos != std::string::npos && conc_pos < ev_pos,
           "eid: conclusions precede evidence");
    const std::size_t conclusions_chars = ev_pos - b1.build.core_chars;
    const std::size_t tight_budget =
        b1.build.core_chars + conclusions_chars + evidence_hdr.size() + piece1_b.size();
    const auto tight = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPromptEx(
        traj, tight_budget, EvidenceCiteMode::ShortIdExperimental);
    expect(tight.build.truncated, "eid: tight budget truncates");
    expect(tight.delivered_evidence.size() == 1, "eid: only first evidence delivered");
    expect(tight.delivered_evidence[0].eid == "E1", "eid: delivered is E1");
    expect(tight.build.prompt.find(piece2_b) == std::string::npos,
           "eid: second evidence piece not delivered");
    nlohmann::json oos = {
        {"summary", "oos"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E2"}}})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(
                traj, oos, "skel-oos", &tight.delivered_evidence)
                .has_value(),
           "eid: out-of-scope E2 (not delivered) rejected");

    // Omitted supporting_evidence → reject.
    nlohmann::json omitted = {{"summary", "no-refs"}, {"uncertainty", "medium"}};
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, omitted, "skel-om", reg).has_value(),
           "eid: omitted supporting_evidence rejected");
    nlohmann::json empty_refs = {
        {"summary", "empty-refs"},
        {"supporting_evidence", nlohmann::json::array()},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, empty_refs, "skel-er", reg)
                .has_value(),
           "eid: empty supporting_evidence rejected");

    // applySkeletonExtractionResult expands via registry and persists canonical.
    nlohmann::json capture = traj["capture"];
    const std::string model =
        "{\"reasoning_skeletons\":[{\"summary\":\"via-eid\",\"structure\":{},"
        "\"supporting_evidence\":[{\"type\":\"evidence_id\",\"id\":\"E2\"}],"
        "\"uncertainty\":\"low\"}]}";
    expect(Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture, traj, "traj-eid-apply", model, 123, false, reg),
           "eid: apply with registry succeeds");
    const auto& skels = capture["reasoning_skeletons"]["skeletons"];
    expect(skels.is_array() && skels.size() == 1, "eid: one applied skeleton");
    if (skels.is_array() && !skels.empty()) {
        const auto& se = skels[0]["supporting_evidence"][0];
        expect(se.value("content_sha256", "") == sha2, "eid: apply persisted E2 canonical");
        expect(se.value("type", "") != "evidence_id", "eid: apply did not persist short id");
    }

    // Empty-evidence episode: no delivered eids; eid cites fail; step_id still works.
    nlohmann::json empty_ev = {
        {"goal", "no retrieval"},
        {"steps",
         nlohmann::json::array(
             {{{"step_id", "llm-only"},
               {"description", "answer"},
               {"result", {{"data", {{"response", "no corpus"}}}}}}})},
        {"capture", {{"mechanical_completion", {{"kind", "mechanical"}, {"score", 0.5}}}}},
    };
    const auto empty_build =
        Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPromptEx(
            empty_ev, Thoth::ExperienceEvaluation::kEvalMinBudgetChars,
            EvidenceCiteMode::ShortIdExperimental);
    expect(empty_build.delivered_evidence.empty(), "eid: empty-evidence registry empty");
    nlohmann::json eid_on_empty = {
        {"summary", "bogus"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E1"}}})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(
                empty_ev, eid_on_empty, "skel-ee", &empty_build.delivered_evidence)
                .has_value(),
           "eid: E1 rejected on empty-evidence episode");
    nlohmann::json step_ok = {
        {"summary", "step"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "step_id"}, {"id", "llm-only"}}})},
        {"uncertainty", "medium"},
    };
    expect(Thoth::ExperienceSkeleton::sanitizeSkeleton(
               empty_ev, step_ok, "skel-st", &empty_build.delivered_evidence)
               .has_value(),
           "eid: step_id still resolves on empty-evidence episode");

    // Without registry, evidence_id never resolves (production path).
    expect(!Thoth::ExperienceSkeleton::evidenceRefResolves(
               traj, nlohmann::json{{"type", "evidence_id"}, {"id", "E1"}}),
           "eid: bare evidence_id does not resolve without expand");
    expect(!Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, valid_eid, "skel-noreg").has_value(),
           "eid: sanitize without registry rejects evidence_id");
}

void testStructureEvidenceIdPersistenceBoundary() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto sha2 = traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"]
                          .get<std::string>();
    const auto built = Thoth::ExperienceSkeleton::buildBudgetedSkeletonExtractionPromptEx(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars,
        Thoth::ExperienceSkeleton::EvidenceCiteMode::ShortIdExperimental);
    const auto* reg = &built.delivered_evidence;
    expect(reg->size() == 2, "persist: registry has E1/E2");

    // Nested arrays + map-valued fields: valid eids expand; invalid dropped; empty
    // grounding slots removed so relationships cannot look grounded without refs.
    nlohmann::json raw = {
        {"summary", "persist-boundary"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E1"}}})},
        {"structure",
         {{"steps",
           nlohmann::json::array({{{"type", "step_id"}, {"id", "retrieve-1"}}})},
          {"included_evidence",
           nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E1"}},
                                  {{"type", "evidence_id"}, {"id", "E2"}},
                                  {{"type", "evidence_id"}, {"id", "E99"}}})},
          {"constraint_application", {{"type", "evidence_id"}, {"id", "E1"}}},
          {"device_identification", {{"type", "evidence_id"}, {"id", "E99"}}},
          {"only_invalid_list",
           nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E99"}}})},
          {"note", "keep-me"},
          {"count", 3}}},
        {"uncertainty", "low"},
    };

    auto sk = Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, raw, "skel-persist", reg);
    expect(sk.has_value(), "persist: sanitizes with mixed structure eids");
    if (!sk) return;

    expect(!Thoth::ExperienceSkeleton::jsonContainsEvidenceIdRef(*sk),
           "persist: no durable evidence_id anywhere in skeleton");
    expect(!Thoth::ExperienceSkeleton::jsonContainsEvidenceIdRef(sk->at("structure")),
           "persist: structure has no evidence_id");

    const auto& st = sk->at("structure");
    expect(st.contains("included_evidence") && st["included_evidence"].is_array()
               && st["included_evidence"].size() == 2,
           "persist: nested array keeps two expanded refs");
    expect(st["included_evidence"][0].value("content_sha256", "") == sha1
               && st["included_evidence"][1].value("content_sha256", "") == sha2,
           "persist: nested array retains original evidence identity");
    expect(st.contains("constraint_application")
               && st["constraint_application"].value("content_sha256", "") == sha1,
           "persist: map-valued field expanded to canonical");
    expect(!st.contains("device_identification"),
           "persist: invalid sole-ref relationship key removed (not empty stub)");
    expect(!st.contains("only_invalid_list"),
           "persist: array that lost all invalid eids removed (no empty grounded list)");
    expect(st.value("note", "") == "keep-me" && st.value("count", 0) == 3,
           "persist: ordinary non-reference content preserved");
    expect(st.contains("steps") && st["steps"].is_array()
               && st["steps"][0].value("id", "") == "retrieve-1",
           "persist: unrelated step_id structure content preserved");

    // supporting_evidence remains canonical with same identity.
    expect(sk->at("supporting_evidence").size() == 1
               && sk->at("supporting_evidence")[0].value("content_sha256", "") == sha1,
           "persist: supporting_evidence canonical identity stable");

    // Null registry: structure eids stripped; valid non-eid supporting keeps skeleton.
    nlohmann::json raw_null_reg = {
        {"summary", "null-reg"},
        {"supporting_evidence",
         nlohmann::json::array({{{"type", "step_id"}, {"id", "retrieve-1"}}})},
        {"structure",
         {{"included_evidence",
           nlohmann::json::array({{{"type", "evidence_id"}, {"id", "E1"}}})},
          {"label", "plain"}}},
        {"uncertainty", "medium"},
    };
    auto sk_null =
        Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, raw_null_reg, "skel-null", nullptr);
    expect(sk_null.has_value(), "persist: null registry still sanitizes step_id supporting");
    if (sk_null) {
        expect(!Thoth::ExperienceSkeleton::jsonContainsEvidenceIdRef(*sk_null),
               "persist: null registry leaves no durable evidence_id");
        expect(!sk_null->at("structure").contains("included_evidence"),
               "persist: null registry drops structure eid list entirely");
        expect(sk_null->at("structure").value("label", "") == "plain",
               "persist: null registry preserves ordinary content");
    }

    // Canonical object already in structure stays stable (no rewrite of non-eid refs).
    nlohmann::json canon = {{"source_step_id", "retrieve-1"},
                            {"content_sha256", sha2},
                            {"chunk_index", 1}};
    nlohmann::json raw_canon = {
        {"summary", "canon-stable"},
        {"supporting_evidence", nlohmann::json::array({canon})},
        {"structure", {{"evidence", nlohmann::json::array({canon})}, {"tag", "x"}}},
        {"uncertainty", "medium"},
    };
    auto sk_canon =
        Thoth::ExperienceSkeleton::sanitizeSkeleton(traj, raw_canon, "skel-canon", reg);
    expect(sk_canon.has_value(), "persist: canonical structure sanitizes");
    if (sk_canon) {
        expect(sk_canon->at("structure")["evidence"][0] == canon,
               "persist: pre-canonical structure refs remain identical");
        expect(sk_canon->at("supporting_evidence")[0].value("content_sha256", "") == sha2,
               "persist: supporting canonical identity unchanged");
    }
}

}  // namespace

int main() {
    testUnitSanitizeAndEmpty();
    testDefaultOffOmitsSkeletonExtraction();
    testEnvEnablesSkeletonExtraction();
    testStage2AxesPreservedWithSeparateSkeletonCall();
    testUnsuccessfulEpisodeEligible();
    testInterruptedExtractionRecoversIndependently();
    testLegacyWithoutSkeletons();
    testExtractionInputFidelityAxesAndEvidenceRefs();
    testAtomicEvidenceBudgetTruncation();
    testEvidenceRefContractShapes();
    testShortEvidenceIdRegistryAndSanitize();
    testStructureEvidenceIdPersistenceBoundary();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 3 skeleton assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 3 skeleton regressions passed\n";
    return 0;
}
