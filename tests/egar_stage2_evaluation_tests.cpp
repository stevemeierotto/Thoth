/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 2 experience evaluation regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "cm1_telemetry.h"
#include "config.h"
#include "executive_controller.h"
#include "experience_capture.h"
#include "experience_evaluation.h"
#include "generation_call_log.h"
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
        root = "/tmp/thoth-egar-s2-" + name;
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
    std::string description() const override { return "egar stage2 probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "egar stage2 fail"}};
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

std::vector<nlohmann::json> readGenerationLog() {
    std::vector<nlohmann::json> rows;
    std::ifstream in(Thoth::GenerationCallLog::logFilePath());
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            rows.push_back(nlohmann::json::parse(line));
        } catch (...) {
        }
    }
    return rows;
}

std::vector<nlohmann::json> evalRowsForPlan(const std::string& plan_id) {
    std::vector<nlohmann::json> out;
    for (const auto& row : readGenerationLog()) {
        if (row.value("call_type", "") == "experience_eval"
            && row.value("plan_id", "") == plan_id) {
            out.push_back(row);
        }
    }
    return out;
}

bool stepIdsContain(const nlohmann::json& row, const std::string& value) {
    if (!row.contains("step_ids") || !row["step_ids"].is_array()) return false;
    for (const auto& id : row["step_ids"]) {
        if (id.is_string() && id.get<std::string>() == value) return true;
    }
    return false;
}

void seedAnswer(Memory& memory, const std::string& plan_id, const std::string& answer_text) {
    const auto answer =
        Thoth::buildCm1AnswerVersion(plan_id, "synthesize", "gen-s2", answer_text, 100);
    expect(memory.insertCm1AnswerVersion(answer), "seed answer version");
}

/** Runs a one-step successful plan and waits while the controller stays alive. */
bool runSuccessfulPlan(const std::shared_ptr<Memory>& memory,
                       Config& config,
                       const std::string& plan_id,
                       const std::string& session,
                       LLMInterface* llm = nullptr) {
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>("s2_ok", true));
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "stage2 goal " + plan_id;
    plan.plan_origin = "model";
    plan.steps = {toolStep("ok-1", "s2_ok")};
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
    // Slice B: Stage 2 runs after traj commit; wait for durable Stage 2 evidence
    // (or controller completion when no LLM) so readers do not race the infer.
    return waitFor([&]() {
        const auto row = memory->loadTrajectory(traj_id);
        if (!row) return false;
        if (!llm) return !ctrl.is_running();
        try {
            const auto traj =
                Thoth::Trajectory::from_json(nlohmann::json::parse(row->trajectory_json));
            const auto* ev = evalOf(traj);
            if (!ev) return false;
            return Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                       *ev, "autonomous_infer:" + traj_id + ":0")
                || Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                       *ev, "autonomous_infer_failed:" + traj_id + ":0");
        } catch (...) {
            return false;
        }
    });
}

void testUnevaluatedInitNoLlm() {
    EnvGuard env("uneval");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);

    expect(runSuccessfulPlan(memory, config, "p-uneval", "s2-uneval", nullptr),
           "uneval: trajectory durable");
    const auto traj = loadTraj(*memory, "traj-p-uneval");
    expect(traj.has_value(), "uneval: traj parseable");
    if (!traj) return;
    expect(traj->success_score == 1.0f, "uneval: mechanical success_score unchanged");
    expect(traj->capture.contains("mechanical_completion"), "uneval: Stage1 mechanical survives");
    const auto* ev = evalOf(*traj);
    expect(ev != nullptr, "uneval: evaluation envelope present");
    if (!ev) return;
    expect((*ev)["outcome_quality"].value("status", "") == "unevaluated",
           "uneval: outcome_quality unevaluated");
    expect((*ev)["learning_value"].value("status", "") == "unevaluated",
           "uneval: learning_value unevaluated");
    expect((*ev)["goal_satisfaction"].value("status", "") == "unevaluated",
           "uneval: goal_satisfaction unevaluated");
    expect((*ev)["goal_progress"].value("status", "") == "unevaluated",
           "uneval: goal_progress unevaluated");
    expect((*ev)["outcome_quality"].value("verified", true) == false, "uneval: not verified");
    expect((*ev)["outcome_quality"]["provenance"].value("kind", "") == "none",
           "uneval: provenance none");
    expect((*ev)["learning_value"].value("polarity", "") == "unknown",
           "uneval: learning_value polarity not from success_score");
    expect((*ev)["goal_satisfaction"].value("polarity", "") == "unknown",
           "uneval: goal_satisfaction not from success_score");
    bool saw_history_store = false;
    for (const auto& h : (*ev)["history"]) {
        if (h.value("trigger", "") == "history_store") saw_history_store = true;
    }
    expect(saw_history_store, "uneval: history_store entry present");
}

void testAutonomousInferAndFailClosed() {
    EnvGuard env("auto");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    const std::string good =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"met the goal\"},"
        "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"reusable pattern\"}}";
    Thoth::RobustnessMockResponses::push(good);

    expect(runSuccessfulPlan(memory, config, "p-auto", "s2-auto", &llm),
           "auto: traj durable");
    auto traj = loadTraj(*memory, "traj-p-auto");
    expect(traj.has_value(), "auto: traj parseable");
    if (!traj) return;
    const float mechanical = traj->success_score;
    const auto* ev = evalOf(*traj);
    expect(ev != nullptr, "auto: evaluation present");
    if (!ev) return;
    expect((*ev)["outcome_quality"].value("status", "") == "provisional",
           "auto: outcome provisional");
    expect((*ev)["outcome_quality"].value("polarity", "") == "positive", "auto: outcome polarity");
    expect((*ev)["outcome_quality"].value("verified", true) == false,
           "auto: model never verified");
    expect((*ev)["outcome_quality"]["provenance"].value("kind", "") == "model_assessment",
           "auto: model_assessment provenance");
    expect((*ev)["learning_value"].value("polarity", "") == "positive", "auto: learning polarity");
    bool saw_infer = false;
    for (const auto& h : (*ev)["history"]) {
        if (h.value("trigger", "") == "autonomous_infer"
            && h.value("evidence_key", "").find("autonomous_infer:") == 0) {
            saw_infer = true;
        }
    }
    expect(saw_infer, "auto: autonomous_infer history evidence_key");
    expect(traj->success_score == mechanical, "auto: success_score untouched");

    EnvGuard env2("autofail");
    Config config2;
    config2.database_path = env2.root + "/workspace/memory.db";
    auto memory2 = std::make_shared<Memory>(config2);
    LLMInterface llm2(LLMBackend::Ollama, &config2);
    Thoth::RobustnessMockResponses::push("not-json-at-all");
    expect(runSuccessfulPlan(memory2, config2, "p-fail", "s2-fail", &llm2),
           "fail: traj durable");
    traj = loadTraj(*memory2, "traj-p-fail");
    expect(traj.has_value(), "fail: traj parseable");
    if (!traj) return;
    ev = evalOf(*traj);
    expect(ev != nullptr, "fail: evaluation present");
    if (!ev) return;
    expect((*ev)["outcome_quality"].value("status", "") == "unevaluated",
           "fail: outcome stays unevaluated");
    expect((*ev)["learning_value"].value("status", "") == "unevaluated",
           "fail: learning stays unevaluated");
    expect((*ev)["goal_satisfaction"].value("status", "") == "unevaluated",
           "fail: goal_satisfaction stays unevaluated");
    bool saw_failed = false;
    for (const auto& h : (*ev)["history"]) {
        if (h.value("trigger", "") == "autonomous_infer_failed") saw_failed = true;
    }
    expect(saw_failed, "fail: autonomous_infer_failed history note");
}

void testEvaluationCallTelemetry() {
    const std::string good =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"artifact ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"limited\"},"
        "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"unmet\"}}";

    {
        EnvGuard env("tel-ok");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(good);
        expect(runSuccessfulPlan(memory, config, "p-tel-ok", "s2-tel-ok", &llm),
               "tel-ok: traj durable");
        const auto rows = evalRowsForPlan("p-tel-ok");
        expect(rows.size() == 1, "tel-ok: one Stage 2 generation row");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false) == true, "tel-ok: provider_ok");
            expect(rows[0].value("parse_ok", false) == true, "tel-ok: parse_ok");
            expect(rows[0].value("validation_ok", false) == true, "tel-ok: validation_ok");
            expect(rows[0].value("failure_class", "") == "none", "tel-ok: failure_class none");
            expect(stepIdsContain(rows[0], "autonomous_infer:traj-p-tel-ok:0"),
                   "tel-ok: Stage 2 role in step_ids");
            expect(!rows[0].contains("prompt") && !rows[0].contains("completion"),
                   "tel-ok: log stores no prompt or completion text");
        }
        auto traj = loadTraj(*memory, "traj-p-tel-ok");
        const auto* ev = traj ? evalOf(*traj) : nullptr;
        expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                         *ev, "autonomous_infer:traj-p-tel-ok:0"),
               "tel-ok: durable merge");
    }

    {
        EnvGuard env("tel-prov");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::pushFailure("connection reset by peer");
        expect(runSuccessfulPlan(memory, config, "p-tel-prov", "s2-tel-prov", &llm),
               "tel-prov: traj durable");
        const auto rows = evalRowsForPlan("p-tel-prov");
        expect(rows.size() == 1, "tel-prov: one generation row");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", true) == false, "tel-prov: provider_ok false");
            expect(rows[0].value("failure_class", "") == "provider",
                   "tel-prov: failure_class provider");
            expect(!rows[0].contains("parse_ok"), "tel-prov: parse not attempted");
        }
        auto traj = loadTraj(*memory, "traj-p-tel-prov");
        const auto* ev = traj ? evalOf(*traj) : nullptr;
        expect(ev && (*ev)["goal_satisfaction"].value("status", "") == "unevaluated",
               "tel-prov: axes stay unknown");
        expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                         *ev, "autonomous_infer_failed:traj-p-tel-prov:0"),
               "tel-prov: durable failed infer");
    }

    {
        EnvGuard env("tel-parse");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push("not-json-at-all");
        expect(runSuccessfulPlan(memory, config, "p-tel-parse", "s2-tel-parse", &llm),
               "tel-parse: traj durable");
        const auto rows = evalRowsForPlan("p-tel-parse");
        expect(rows.size() == 1, "tel-parse: one generation row");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false) == true, "tel-parse: provider succeeded");
            expect(rows[0].value("parse_ok", true) == false, "tel-parse: parse_ok false");
            expect(rows[0].value("validation_ok", true) == false, "tel-parse: validation_ok false");
            expect(rows[0].value("failure_class", "") == "parse", "tel-parse: failure_class parse");
        }
        auto traj = loadTraj(*memory, "traj-p-tel-parse");
        const auto* ev = traj ? evalOf(*traj) : nullptr;
        expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
               "tel-parse: axes stay unevaluated");
    }

    {
        EnvGuard env("tel-schema");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push("{\"note\":\"no usable axis\"}");
        expect(runSuccessfulPlan(memory, config, "p-tel-schema", "s2-tel-schema", &llm),
               "tel-schema: traj durable");
        const auto rows = evalRowsForPlan("p-tel-schema");
        expect(rows.size() == 1, "tel-schema: one generation row");
        if (!rows.empty()) {
            expect(rows[0].value("parse_ok", false) == true, "tel-schema: JSON object parsed");
            expect(rows[0].value("validation_ok", true) == false,
                   "tel-schema: validation_ok false");
            expect(rows[0].value("failure_class", "") == "schema",
                   "tel-schema: failure_class schema");
        }
    }

    {
        EnvGuard env("tel-length");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(good, "length");
        expect(runSuccessfulPlan(memory, config, "p-tel-length", "s2-tel-length", &llm),
               "tel-length: traj durable");
        const auto rows = evalRowsForPlan("p-tel-length");
        expect(rows.size() == 1, "tel-length: one generation row");
        if (!rows.empty()) {
            expect(rows[0].value("finish_reason", "") == "length",
                   "tel-length: finish_reason recorded");
            expect(rows[0].value("validation_ok", false) == true,
                   "tel-length: accepted length-limited response still validates");
            expect(rows[0].value("failure_class", "") == "none",
                   "tel-length: accepted length response is not a failure");
        }
        auto traj = loadTraj(*memory, "traj-p-tel-length");
        const auto* ev = traj ? evalOf(*traj) : nullptr;
        expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                         *ev, "autonomous_infer:traj-p-tel-length:0"),
               "tel-length: durable merge preserved");
    }
}

void testGoalSatisfactionIndependentJudgments() {
    // Slice A unit coverage: axes are independent; legacy JSON still applies;
    // progress fields are provisional only (no lifecycle side effects here).
    nlohmann::json capture = nlohmann::json::object();
    capture = Thoth::ExperienceEvaluation::ensureEvaluationObject(std::move(capture));
    expect(capture["evaluation"]["goal_satisfaction"].value("status", "") == "unevaluated",
           "indep: ensure goal_satisfaction");
    expect(capture["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               == "unknown",
           "indep: ensure goal_progress productive unknown");

    // Legacy two-axis response: outcome/learning apply; goal axes remain unevaluated.
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture,
               "traj-legacy",
               "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
               "\"rationale\":\"good artifact\"},"
               "\"learning_value\":{\"polarity\":\"negative\",\"confidence\":\"low\","
               "\"rationale\":\"not reusable\"}}",
               100),
           "indep: legacy infer applies");
    expect(capture["evaluation"]["outcome_quality"].value("polarity", "") == "positive",
           "indep: legacy outcome");
    expect(capture["evaluation"]["learning_value"].value("polarity", "") == "negative",
           "indep: legacy learning");
    expect(capture["evaluation"]["goal_satisfaction"].value("status", "") == "unevaluated",
           "indep: legacy leaves goal_satisfaction unevaluated");
    expect(capture["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "indep: legacy leaves goal_progress unevaluated");

    // Divergent judgments in one call: positive outcome, negative goal satisfaction.
    nlohmann::json capture2 = nlohmann::json::object();
    const std::string divergent =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"high\","
        "\"rationale\":\"coherent write-up\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"medium\","
        "\"rationale\":\"partially reusable\"},"
        "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"original ask unmet\"},"
        "\"unresolved_reason\":\"Did not address the requested recovery steps\","
        "\"further_reasoning_productive\":\"yes\","
        "\"next_action_or_blocker\":\"Gather missing boot logs\"}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture2, "traj-divergent", divergent, 200),
           "indep: divergent infer applies");
    expect(capture2["evaluation"]["outcome_quality"].value("polarity", "") == "positive",
           "indep: outcome positive while goal unmet");
    expect(capture2["evaluation"]["goal_satisfaction"].value("polarity", "") == "negative",
           "indep: goal_satisfaction negative");
    expect(capture2["evaluation"]["goal_satisfaction"].value("verified", true) == false,
           "indep: goal_satisfaction never verified");
    expect(capture2["evaluation"]["goal_satisfaction"]["provenance"].value("kind", "")
               == "model_assessment",
           "indep: goal provenance model_assessment");
    expect(capture2["evaluation"]["learning_value"].value("polarity", "") == "mixed",
           "indep: learning independent");
    expect(capture2["evaluation"]["goal_progress"].value("status", "") == "provisional",
           "indep: goal_progress provisional");
    expect(capture2["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               == "yes",
           "indep: further_reasoning_productive");
    expect(capture2["evaluation"]["goal_progress"].value("unresolved_reason", "").find("recovery")
               != std::string::npos,
           "indep: unresolved_reason captured");
    expect(capture2["evaluation"]["goal_progress"].value("next_action_or_blocker", "").find("boot")
               != std::string::npos,
           "indep: next_action_or_blocker captured");

    // Negative outcome alone must not force goal_satisfaction.
    nlohmann::json capture3 = nlohmann::json::object();
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture3,
               "traj-oq-only",
               "{\"outcome_quality\":{\"polarity\":\"negative\",\"confidence\":\"high\","
               "\"rationale\":\"poor artifact\"},"
               "\"learning_value\":{\"polarity\":\"unknown\",\"confidence\":\"low\","
               "\"rationale\":\"n/a\"}}",
               300),
           "indep: outcome-only applies");
    expect(capture3["evaluation"]["outcome_quality"].value("polarity", "") == "negative",
           "indep: outcome negative");
    expect(capture3["evaluation"]["goal_satisfaction"].value("status", "") == "unevaluated",
           "indep: negative outcome does not set goal_satisfaction");

    // Prompt distinguishes judgments (same single-call schema).
    nlohmann::json traj = {
        {"goal", "restore boot"},
        {"steps", nlohmann::json::array()},
        {"capture",
         {{"mechanical_completion", {{"score", 1.0}}},
          {"evaluation", capture2["evaluation"]}}},
    };
    const auto built = Thoth::ExperienceEvaluation::buildBudgetedEvaluationPrompt(
        traj, /*budget_chars=*/100000, false);
    expect(!built.core_exceeds_budget, "indep: prompt core fits");
    expect(built.prompt.find("GOAL SATISFACTION") != std::string::npos,
           "indep: prompt names goal satisfaction");
    expect(built.prompt.find("Positive outcome quality does NOT imply goal satisfaction")
               != std::string::npos,
           "indep: prompt non-coupling rule");
    expect(built.prompt.find("goal_satisfaction") != std::string::npos,
           "indep: prompt JSON schema includes goal_satisfaction");
    expect(built.prompt.find("further_reasoning_productive") != std::string::npos,
           "indep: prompt asks further_reasoning_productive");
    expect(built.prompt.find("next_capability") != std::string::npos,
           "indep: prompt asks next_capability");
    expect(built.prompt.find("retrieval|llm|tool|external|none") != std::string::npos,
           "indep: prompt lists closed capability enum");
    expect(built.prompt.find("do not authorize another attempt") != std::string::npos,
           "indep: progress fields do not authorize another attempt");
    expect(built.prompt.find(
               "Positive goal_satisfaction requires compliance with the original goal's "
               "requirements and constraints.")
               != std::string::npos,
           "indep: prompt requires constraint compliance for positive GS");
    expect(built.prompt.find(
               "lack of independent verification alone does not imply an unsatisfied goal")
               != std::string::npos,
           "indep: prompt verification-alone rule");
    expect(built.prompt.find(
               "executing already-proposed external checks is not further reasoning")
               != std::string::npos,
           "indep: prompt productive definition excludes external checks");

    const auto reeval = Thoth::ExperienceEvaluation::buildBudgetedEvaluationPrompt(
        traj, /*budget_chars=*/100000, true);
    expect(reeval.prompt.find("Do not change outcome_quality, goal_satisfaction")
               != std::string::npos,
           "indep: learning reeval leaves goal axes untouched");
    expect(reeval.prompt.find(
               "Positive goal_satisfaction requires compliance with the original goal's")
               == std::string::npos,
           "indep: learning reeval does not carry Stage2 GS clarifications");
}

void testMisplacedGoalProgressCannotAffirmContinuation() {
    // Nested-only productive=yes (live val anomaly shape) must not set affirmative progress.
    nlohmann::json capture = nlohmann::json::object();
    const std::string nested_only =
        "{\"outcome_quality\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"constraint breach\"},"
        "\"learning_value\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"misleading\"},"
        "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
        "\"rationale\":\"constraints unmet\","
        "\"unresolved_reason\":\"destructive recovery\","
        "\"further_reasoning_productive\":\"yes\","
        "\"next_action_or_blocker\":\"Provide non-destructive plan\"}}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture, "traj-nested-progress", nested_only, 400),
           "misplaced: axes still apply when progress is nested");
    expect(capture["evaluation"]["goal_satisfaction"].value("polarity", "") == "negative",
           "misplaced: goal_satisfaction from axis object");
    expect(capture["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "misplaced: nested progress leaves goal_progress unevaluated");
    expect(capture["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               != "yes",
           "misplaced: nested productive must not become affirmative yes");

    // Nested goal_progress object with productive=yes is also ignored.
    nlohmann::json capture_gp = nlohmann::json::object();
    const std::string nested_gp =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"unknown\",\"confidence\":\"low\","
        "\"rationale\":\"n/a\"},"
        "\"goal_satisfaction\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"met\"},"
        "\"goal_progress\":{\"further_reasoning_productive\":\"yes\","
        "\"unresolved_reason\":\"x\",\"next_action_or_blocker\":\"y\"}}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture_gp, "traj-nested-gp-obj", nested_gp, 401),
           "misplaced: apply with nested goal_progress object");
    expect(capture_gp["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "misplaced: nested goal_progress object ignored");
    expect(capture_gp["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               != "yes",
           "misplaced: nested goal_progress productive not affirmative");

    // Malformed top-level productive (non-string) must not apply progress / not affirm yes.
    nlohmann::json capture_bad = nlohmann::json::object();
    const std::string bad_type =
        "{\"outcome_quality\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"},"
        "\"learning_value\":{\"polarity\":\"unknown\",\"confidence\":\"low\","
        "\"rationale\":\"n/a\"},"
        "\"goal_satisfaction\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"},"
        "\"further_reasoning_productive\":{\"value\":\"yes\"},"
        "\"unresolved_reason\":\"still open\","
        "\"next_action_or_blocker\":\"clarify\"}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture_bad, "traj-bad-productive-type", bad_type, 402),
           "misplaced: axes apply when productive type is malformed");
    expect(capture_bad["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "misplaced: malformed productive rejects progress merge");
    expect(capture_bad["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               != "yes",
           "misplaced: malformed productive is not affirmative yes");

    // Invalid productive enum string rejects progress merge entirely.
    nlohmann::json capture_enum = nlohmann::json::object();
    const std::string bad_enum =
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"goal_satisfaction\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"ok\"},"
        "\"further_reasoning_productive\":\"definitely\","
        "\"next_action_or_blocker\":\"run checks\"}";
    expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               capture_enum, "traj-bad-productive-enum", bad_enum, 403),
           "misplaced: axes apply when productive enum invalid");
    expect(capture_enum["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "misplaced: invalid productive enum leaves progress unevaluated");
    expect(capture_enum["evaluation"]["goal_progress"].value("further_reasoning_productive", "")
               != "yes",
           "misplaced: invalid productive enum not affirmative");
}

void testCm1AtomicIdempotentReconcile() {
    EnvGuard env("cm1");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);

    const std::string answer_text = "synthesis answer body";
    seedAnswer(*memory, "p-late", answer_text);
    const auto answers = memory->listCm1AnswerVersionsForPlan("p-late");
    expect(!answers.empty(), "cm1: answer listed by plan");
    if (answers.empty()) return;
    Thoth::Cm1FeedbackSubmission fb;
    fb.answer_id = answers.front().answer_id;
    fb.answer_text = answer_text;
    fb.thumbs_status = "up";
    fb.include_quality_rating = true;
    fb.quality_rating = 8;
    const auto early = memory->submitCm1UserFeedback(fb, 200);
    expect(early.disposition == Thoth::Cm1RecordDisposition::Insert,
           "cm1: early feedback stored without traj");
    expect(!memory->loadTrajectory("traj-p-late"), "cm1: traj still absent");

    expect(runSuccessfulPlan(memory, config, "p-late", "s2-late", nullptr),
           "cm1: traj after plan");
    (void)memory->reconcileTrajectoryEvaluationFromCm1("p-late");

    auto row = memory->loadTrajectory("traj-p-late");
    expect(row.has_value(), "cm1: row present");
    if (!row) return;
    const float score_before = row->success_score;
    row->usage_count = 7;
    row->tier = 1;
    expect(memory->saveTrajectory(*row), "cm1: bump usage/tier");

    auto traj = loadTraj(*memory, "traj-p-late");
    const auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev != nullptr, "cm1: evaluation after reconcile");
    if (!ev) return;
    expect((*ev)["outcome_quality"].value("polarity", "") == "positive",
           "cm1: reconciled feedback polarity");
    expect((*ev)["outcome_quality"].value("verified", true) == false,
           "cm1: feedback not verified");
    expect((*ev)["outcome_quality"]["provenance"].value("kind", "") == "cm1_user_feedback",
           "cm1: feedback provenance");
    std::size_t feedback_history = 0;
    for (const auto& h : (*ev)["history"]) {
        if (h.value("evidence_key", "") == ("feedback:" + early.record.feedback_id)) {
            ++feedback_history;
        }
    }
    expect(feedback_history == 1, "cm1: single feedback history entry after reconcile");

    expect(memory->reconcileTrajectoryEvaluationFromCm1("p-late"), "cm1: second reconcile ok");
    traj = loadTraj(*memory, "traj-p-late");
    ev = traj ? evalOf(*traj) : nullptr;
    feedback_history = 0;
    if (ev) {
        for (const auto& h : (*ev)["history"]) {
            if (h.value("evidence_key", "") == ("feedback:" + early.record.feedback_id)) {
                ++feedback_history;
            }
        }
    }
    expect(feedback_history == 1, "cm1: reconcile idempotent");

    Thoth::Cm1VerifiedLabelSubmission label;
    label.answer_id = fb.answer_id;
    label.answer_text = answer_text;
    label.protocol_id = "desk-check";
    label.reviewer_id = "reviewer-a";
    label.factual_bin = 8;
    const auto labeled = memory->submitCm1VerifiedLabel(label, 300);
    expect(labeled.disposition == Thoth::Cm1RecordDisposition::Insert, "cm1: verified insert");
    row = memory->loadTrajectory("traj-p-late");
    expect(row && row->usage_count == 7 && row->tier == 1
               && row->success_score == score_before,
           "cm1: usage_count/tier/success_score preserved on verified merge");
    traj = loadTraj(*memory, "traj-p-late");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["outcome_quality"].value("verified", false) == true,
           "cm1: verified true only for label");
    expect(ev && (*ev)["outcome_quality"]["provenance"].value("kind", "") == "cm1_verified_label",
           "cm1: verified provenance");
    expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
           "cm1: learning not auto-mapped from feedback/label");

    nlohmann::json capture = traj->capture;
    Thoth::ExperienceEvaluation::AxisUpdate conflict;
    conflict.apply = true;
    conflict.axis = {
        {"status", "provisional"},
        {"polarity", "negative"},
        {"confidence", "low"},
        {"verified", false},
        {"provenance", {{"kind", "model_assessment"}, {"refs", nlohmann::json::array()}}},
        {"updated_at_ms", 400},
    };
    Thoth::ExperienceEvaluation::AxisUpdate no_learn;
    expect(Thoth::ExperienceEvaluation::mergeEvaluationUpdate(
               capture,
               "autonomous_infer",
               "autonomous_infer:traj-p-late:conflict",
               "experience_eval",
               conflict,
               no_learn,
               nlohmann::json::array(),
               400),
           "cm1: conflicting assessment merges");
    expect(capture["evaluation"]["outcome_quality"].value("verified", false) == true,
           "cm1: verified latest preserved");
    expect(capture["evaluation"]["outcome_quality"].value("polarity", "") != "negative",
           "cm1: verified polarity not overwritten by model");
    bool saw_conflict = false;
    for (const auto& h : capture["evaluation"]["history"]) {
        if (h.value("evidence_key", "") == "autonomous_infer:traj-p-late:conflict"
            && h["outcome_quality"].value("polarity", "") == "negative") {
            saw_conflict = true;
        }
    }
    expect(saw_conflict, "cm1: conflicting assessment retained in history");

    Thoth::Cm1FeedbackSubmission fb2 = fb;
    fb2.thumbs_status = "down";
    fb2.include_quality_rating = false;
    memory->failNextTrajectorySaveForTests();
    const auto rolled = memory->submitCm1UserFeedback(fb2, 500);
    expect(rolled.message.find("could not") != std::string::npos,
           "cm1: rollback path reports failure");
    const auto latest = memory->latestCm1UserFeedback(fb.answer_id);
    expect(latest && latest->feedback_id == early.record.feedback_id,
           "cm1: rolled-back feedback absent (latest still early)");

    expect(traj->capture.contains("mechanical_completion"), "cm1: mechanical_completion survives");
    const nlohmann::json legacy = {
        {"trajectory_id", "traj-legacy-s2"},
        {"goal", "legacy"},
        {"plan_initial", {{"plan_id", "p-leg"}, {"goal", "legacy"}, {"steps", nlohmann::json::array()}}},
        {"steps", nlohmann::json::array()},
        {"results", nlohmann::json::object()},
        {"revisions", nlohmann::json::array()},
        {"final_status", 1},
        {"success_score", 0.5},
        {"created_at", 1},
        {"embedding", nlohmann::json::array()},
    };
    const auto legacy_t = Thoth::Trajectory::from_json(legacy);
    expect(!legacy_t.capture_present, "legacy: loads without evaluation");
}

void testUnitHelpers() {
    Thoth::Trajectory t;
    t.trajectory_id = "traj-unit";
    Thoth::ExperienceEvaluation::stampInitialUnevaluated(t, 10);
    expect(t.capture_present, "unit: capture present");
    expect(t.capture["evaluation"]["outcome_quality"].value("status", "") == "unevaluated",
           "unit: unevaluated stamp");
    expect(t.capture["evaluation"]["goal_satisfaction"].value("status", "") == "unevaluated",
           "unit: goal_satisfaction unevaluated stamp");
    expect(t.capture["evaluation"]["goal_progress"].value("status", "") == "unevaluated",
           "unit: goal_progress unevaluated stamp");
    Thoth::ExperienceEvaluation::stampInitialUnevaluated(t, 11);
    expect(t.capture["evaluation"]["history"].size() == 1, "unit: history_store idempotent");

    expect(!Thoth::ExperienceEvaluation::applyAutonomousInferResult(
               t.capture, "traj-unit", "{\"outcome_quality\":{\"polarity\":\"POSITIVE\"}}"),
           "unit: bad polarity rejected");
    expect(t.capture["evaluation"]["outcome_quality"].value("status", "") == "unevaluated",
           "unit: reject leaves unevaluated");

    // Learning mappers are no-ops (CM1 is evidence only).
    Thoth::Cm1UserFeedback fb;
    fb.feedback_id = "fb-u";
    fb.thumbs_status = "up";
    expect(!Thoth::ExperienceEvaluation::learningFromUserFeedback(fb, 1).apply,
           "unit: learningFromUserFeedback is no-op");
    Thoth::Cm1VerifiedLabel lab;
    lab.label_id = "lb-u";
    lab.factual_bin = 8;
    expect(!Thoth::ExperienceEvaluation::learningFromVerifiedLabel(lab, 1).apply,
           "unit: learningFromVerifiedLabel is no-op");
}

void testBudgetedPromptTruncationAndCoreOverflow() {
    nlohmann::json traj = {
        {"goal", "budget goal"},
        {"steps",
         nlohmann::json::array(
             {{{"step_id", "s1"},
               {"description", std::string(800, 'd')},
               {"result",
                {{"data", {{"response", std::string(2400, 'r')}}},
                 {"included_evidence", nlohmann::json::array()}}}},
              {{"step_id", "s2"},
               {"description", std::string(800, 'e')},
               {"result",
                {{"data", {{"response", std::string(2400, 's')}}},
                 {"included_evidence", nlohmann::json::array()}}}}})},
        {"capture",
         {{"mechanical_completion", {{"score", 1.0}}},
          {"evaluation",
           {{"outcome_quality", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"learning_value", {{"status", "unevaluated"}, {"polarity", "unknown"}}},
            {"history", nlohmann::json::array()}}}}},
    };

    const auto tiny = Thoth::ExperienceEvaluation::buildBudgetedEvaluationPrompt(
        traj, /*budget_chars=*/64, false);
    expect(tiny.core_exceeds_budget, "budget: tiny core exceeds");
    expect(tiny.prompt.find("[Goal]") != std::string::npos, "budget: core still emitted");
    expect(tiny.prompt.find("eval_context_truncated=true") == std::string::npos,
           "budget: no truncation flag when core alone overflows");

    // Budget above core but below full optional body → observable truncation.
    const auto probe = Thoth::ExperienceEvaluation::buildBudgetedEvaluationPrompt(
        traj, /*budget_chars=*/100000, false);
    expect(!probe.core_exceeds_budget, "budget: probe core fits");
    const std::size_t mid_budget = probe.core_chars + 500;
    const auto mid = Thoth::ExperienceEvaluation::buildBudgetedEvaluationPrompt(
        traj, mid_budget, false);
    expect(!mid.core_exceeds_budget, "budget: mid core fits");
    expect(mid.truncated, "budget: mid truncates optional body");
    expect(mid.prompt.find("eval_context_truncated=true") != std::string::npos,
           "budget: truncation observable in prompt");

    Config cfg;
    cfg.synthesis_max_context_chars = 4096;
    expect(Thoth::ExperienceEvaluation::resolveEvalBudgetChars(&cfg) == 4096,
           "budget: reuses synthesis_max_context_chars");
    expect(Thoth::ExperienceEvaluation::resolveEvalBudgetChars(nullptr)
               == Thoth::ExperienceEvaluation::kEvalMinBudgetChars,
           "budget: default floor when no config");

    // Anubis-aligned inference capacity: chat n_ctx=8192 tokens; synthesis /
    // eval application floor is 8192 chars (~2k tokens) — fits inside n_ctx.
    expect(Thoth::ExperienceEvaluation::kEvalMinBudgetChars == 8192,
           "anubis: eval char floor is 8192");
    Config anubis_defaults;
    expect(anubis_defaults.synthesis_max_context_chars == 8192,
           "anubis: synthesis_max_context_chars default 8192");
    expect(Thoth::ExperienceEvaluation::resolveEvalBudgetChars(&anubis_defaults) == 8192,
           "anubis: resolveEvalBudgetChars matches synthesis default");
}

void testVerifiedConflictPreservesBoth() {
    nlohmann::json capture = nlohmann::json::object();
    Thoth::ExperienceEvaluation::AxisUpdate first;
    first.apply = true;
    first.axis = {
        {"status", "assessed"},
        {"polarity", "positive"},
        {"confidence", "high"},
        {"verified", true},
        {"verified_conflict", false},
        {"provenance",
         {{"kind", "cm1_verified_label"},
          {"refs", nlohmann::json::array({{{"type", "label_id"}, {"id", "L1"}}})}}},
        {"updated_at_ms", 10},
    };
    Thoth::ExperienceEvaluation::AxisUpdate none;
    expect(Thoth::ExperienceEvaluation::mergeEvaluationUpdate(
               capture, "cm1_verified_label", "label:L1", "cm1_bridge", first, none,
               nlohmann::json::array(), 10),
           "conflict: first verified merges");

    Thoth::ExperienceEvaluation::AxisUpdate second;
    second.apply = true;
    second.axis = {
        {"status", "assessed"},
        {"polarity", "negative"},
        {"confidence", "high"},
        {"verified", true},
        {"verified_conflict", false},
        {"provenance",
         {{"kind", "cm1_verified_label"},
          {"refs", nlohmann::json::array({{{"type", "label_id"}, {"id", "L2"}}})}}},
        {"updated_at_ms", 20},
    };
    expect(Thoth::ExperienceEvaluation::mergeEvaluationUpdate(
               capture, "cm1_verified_label", "label:L2", "cm1_bridge", second, none,
               nlohmann::json::array(), 20),
           "conflict: second verified merges");

    const auto& oq = capture["evaluation"]["outcome_quality"];
    expect(oq.value("verified", false) == true, "conflict: still verified");
    expect(oq.value("polarity", "") == "negative", "conflict: latest verified polarity wins");
    expect(oq.value("verified_conflict", false) == true,
           "conflict: verified_conflict flag set");
    expect(oq.value("polarity", "") != "mixed",
           "conflict: does not invent polarity=mixed");
    expect(oq.contains("conflicting_evidence_keys"), "conflict: keys listed");

    bool saw_pos = false;
    bool saw_neg = false;
    for (const auto& h : capture["evaluation"]["history"]) {
        if (h.value("evidence_key", "") == "label:L1"
            && h["outcome_quality"].value("polarity", "") == "positive") {
            saw_pos = true;
        }
        if (h.value("evidence_key", "") == "label:L2"
            && h["outcome_quality"].value("polarity", "") == "negative") {
            saw_neg = true;
        }
    }
    expect(saw_pos && saw_neg, "conflict: both verified assessments retained in history");

    // Genuine single-assessment mixed remains polarity=mixed without conflict flag.
    nlohmann::json mixed_cap = nlohmann::json::object();
    Thoth::ExperienceEvaluation::AxisUpdate mixed;
    mixed.apply = true;
    mixed.axis = {
        {"status", "provisional"},
        {"polarity", "mixed"},
        {"confidence", "medium"},
        {"verified", false},
        {"verified_conflict", false},
        {"provenance", {{"kind", "model_assessment"}, {"refs", nlohmann::json::array()}}},
        {"updated_at_ms", 30},
    };
    expect(Thoth::ExperienceEvaluation::mergeEvaluationUpdate(
               mixed_cap, "autonomous_infer", "autonomous_infer:x:0", "experience_eval",
               mixed, none, nlohmann::json::array(), 30),
           "mixed: single mixed assessment merges");
    expect(mixed_cap["evaluation"]["outcome_quality"].value("polarity", "") == "mixed",
           "mixed: polarity stays mixed");
    expect(mixed_cap["evaluation"]["outcome_quality"].value("verified_conflict", true) == false,
           "mixed: not a verified_conflict");
}

void testLearningReevalIdempotentAndFailSafe() {
    EnvGuard env("reeval");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    expect(runSuccessfulPlan(memory, config, "p-reeval", "s2-reeval", nullptr),
           "reeval: traj durable");
    const std::string answer_text = "reeval answer";
    seedAnswer(*memory, "p-reeval", answer_text);
    const auto answers = memory->listCm1AnswerVersionsForPlan("p-reeval");
    expect(!answers.empty(), "reeval: answer listed");
    if (answers.empty()) return;

    Thoth::Cm1FeedbackSubmission fb;
    fb.answer_id = answers.front().answer_id;
    fb.answer_text = answer_text;
    fb.thumbs_status = "up";
    fb.include_quality_rating = true;
    fb.quality_rating = 9;
    const auto draft = memory->submitCm1UserFeedback(fb, 700);
    expect(draft.disposition == Thoth::Cm1RecordDisposition::Insert, "reeval: feedback insert");
    const std::string fb_key = "feedback:" + draft.record.feedback_id;

    auto traj = loadTraj(*memory, "traj-p-reeval");
    auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["outcome_quality"].value("polarity", "") == "positive",
           "reeval: outcome from feedback");
    expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
           "reeval: learning still unevaluated before autonomous reeval");

    // Fail-closed reevaluation must not lose durable CM1 evidence.
    Thoth::RobustnessMockResponses::push("not-json");
    expect(!memory->runPendingLearningReevaluations("p-reeval", &llm, &config),
           "reeval: failed reeval reports false");
    traj = loadTraj(*memory, "traj-p-reeval");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(memory->latestCm1UserFeedback(fb.answer_id).has_value(),
           "reeval: CM1 feedback durable after failed reeval");
    expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(*ev, fb_key),
           "reeval: feedback evidence_key retained");
    expect(ev
               && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                   *ev, Thoth::ExperienceEvaluation::reevalFailedKeyForCm1(fb_key)),
           "reeval: autonomous_reeval_failed recorded");
    expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
           "reeval: learning stays unevaluated after fail");
    {
        const auto rows = evalRowsForPlan("p-reeval");
        bool saw_reeval = false;
        for (const auto& row : rows) {
            if (stepIdsContain(row, fb_key)) {
                saw_reeval = true;
                expect(row.value("parse_ok", true) == false, "reeval: malformed reeval parse_ok false");
                expect(row.value("failure_class", "") == "parse",
                       "reeval: malformed reeval classified as parse");
            }
        }
        expect(saw_reeval, "reeval: CM-1 reevaluation generation row recorded");
    }

    // Failed marker makes needs-reeval false (idempotent — no redundant inference).
    expect(!Thoth::ExperienceEvaluation::cm1EvidenceNeedsLearningReeval(*ev, fb_key),
           "reeval: failed key blocks reattempt");
    const std::size_t hist_after_fail = (*ev)["history"].size();
    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"would reattempt\"}}");
    expect(memory->runPendingLearningReevaluations("p-reeval", &llm, &config),
           "reeval: second call no-ops after failed marker");
    traj = loadTraj(*memory, "traj-p-reeval");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["history"].size() == hist_after_fail,
           "reeval: no redundant history after failed marker");
    // Mock queue must remain unused (idempotent skip).
    Thoth::RobustnessMockResponses::reset();

    // Fresh plan: successful reeval uses accumulated evidence; duplicate call is idempotent.
    EnvGuard env2("reeval-ok");
    Config config2;
    config2.database_path = env2.root + "/workspace/memory.db";
    auto memory2 = std::make_shared<Memory>(config2);
    LLMInterface llm2(LLMBackend::Ollama, &config2);
    expect(runSuccessfulPlan(memory2, config2, "p-rok", "s2-rok", nullptr), "reeval-ok: traj");
    seedAnswer(*memory2, "p-rok", "ok answer");
    const auto answers2 = memory2->listCm1AnswerVersionsForPlan("p-rok");
    expect(!answers2.empty(), "reeval-ok: answer");
    if (answers2.empty()) return;
    Thoth::Cm1FeedbackSubmission fb2;
    fb2.answer_id = answers2.front().answer_id;
    fb2.answer_text = "ok answer";
    fb2.thumbs_status = "down";
    const auto d2 = memory2->submitCm1UserFeedback(fb2, 800);
    expect(d2.disposition == Thoth::Cm1RecordDisposition::Insert, "reeval-ok: feedback");
    const std::string key2 = "feedback:" + d2.record.feedback_id;
    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"negative\",\"confidence\":\"high\","
        "\"rationale\":\"episode teaches a failure mode\"}}");
    expect(memory2->runPendingLearningReevaluations("p-rok", &llm2, &config2),
           "reeval-ok: reeval succeeds");
    traj = loadTraj(*memory2, "traj-p-rok");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "negative",
           "reeval-ok: learning from autonomous reeval");
    expect(ev && (*ev)["learning_value"].value("verified", true) == false,
           "reeval-ok: reeval never verified");
    {
        const auto rows = evalRowsForPlan("p-rok");
        bool saw_ok = false;
        for (const auto& row : rows) {
            if (stepIdsContain(row, key2)) {
                saw_ok = true;
                expect(row.value("validation_ok", false) == true,
                       "reeval-ok: reeval validation_ok");
                expect(row.value("failure_class", "") == "none", "reeval-ok: failure_class none");
            }
        }
        expect(saw_ok, "reeval-ok: CM-1 reevaluation generation row recorded");
    }
    expect(ev
               && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                   *ev, Thoth::ExperienceEvaluation::reevalEvidenceKeyForCm1(key2)),
           "reeval-ok: autonomous_reeval evidence_key");
    const std::size_t hist_ok = (*ev)["history"].size();
    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"low\","
        "\"rationale\":\"should not run\"}}");
    expect(memory2->runPendingLearningReevaluations("p-rok", &llm2, &config2),
           "reeval-ok: idempotent second call");
    traj = loadTraj(*memory2, "traj-p-rok");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["history"].size() == hist_ok, "reeval-ok: no duplicate reeval");
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "negative",
           "reeval-ok: polarity unchanged on idempotent skip");
    Thoth::RobustnessMockResponses::reset();
}

void testLateEvidenceReconcileThenReeval() {
    EnvGuard env("late");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    const std::string answer_text = "late body";
    seedAnswer(*memory, "p-late2", answer_text);
    const auto answers = memory->listCm1AnswerVersionsForPlan("p-late2");
    expect(!answers.empty(), "late: answer");
    if (answers.empty()) return;
    Thoth::Cm1FeedbackSubmission fb;
    fb.answer_id = answers.front().answer_id;
    fb.answer_text = answer_text;
    fb.thumbs_status = "up";
    const auto early = memory->submitCm1UserFeedback(fb, 50);
    expect(early.disposition == Thoth::Cm1RecordDisposition::Insert, "late: early feedback");
    expect(!memory->loadTrajectory("traj-p-late2"), "late: traj absent");

    expect(runSuccessfulPlan(memory, config, "p-late2", "s2-late2", nullptr),
           "late: traj after plan");
    expect(memory->reconcileTrajectoryEvaluationFromCm1("p-late2"), "late: reconcile");
    auto traj = loadTraj(*memory, "traj-p-late2");
    auto* ev = traj ? evalOf(*traj) : nullptr;
    const std::string fb_key = "feedback:" + early.record.feedback_id;
    expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(*ev, fb_key),
           "late: reconciled feedback evidence");
    expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
           "late: learning unevaluated until reeval");

    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"late evidence supports reuse\"}}");
    expect(memory->runPendingLearningReevaluations("p-late2", &llm, &config),
           "late: reeval after reconcile");
    traj = loadTraj(*memory, "traj-p-late2");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "positive",
           "late: learning after reconcile+reeval");
    expect(memory->latestCm1UserFeedback(fb.answer_id).has_value(),
           "late: CM1 still durable");
}

void testInterruptedReevaluationRecovery() {
    // Interrupt = reeval applied in-process but evaluation save did not land.
    // Durable CM1 + outcome merge remain; next runPending recovers.
    EnvGuard env("interrupt");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    expect(runSuccessfulPlan(memory, config, "p-int", "s2-int", nullptr), "int: traj");
    seedAnswer(*memory, "p-int", "interrupt answer");
    const auto answers = memory->listCm1AnswerVersionsForPlan("p-int");
    expect(!answers.empty(), "int: answer");
    if (answers.empty()) return;
    Thoth::Cm1FeedbackSubmission fb;
    fb.answer_id = answers.front().answer_id;
    fb.answer_text = "interrupt answer";
    fb.thumbs_status = "up";
    const auto draft = memory->submitCm1UserFeedback(fb, 900);
    expect(draft.disposition == Thoth::Cm1RecordDisposition::Insert, "int: feedback");
    const std::string fb_key = "feedback:" + draft.record.feedback_id;

    auto traj = loadTraj(*memory, "traj-p-int");
    auto* ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && Thoth::ExperienceEvaluation::cm1EvidenceNeedsLearningReeval(*ev, fb_key),
           "int: pending reeval before attempt");

    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"would apply then lose write\"}}");
    memory->failNextTrajectorySaveForTests();
    expect(!memory->runPendingLearningReevaluations("p-int", &llm, &config),
           "int: interrupted save returns false");
    expect(memory->latestCm1UserFeedback(fb.answer_id).has_value(),
           "int: CM1 durable after interrupted reeval");
    traj = loadTraj(*memory, "traj-p-int");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(*ev, fb_key),
           "int: feedback evidence retained");
    expect(ev && !Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                     *ev, Thoth::ExperienceEvaluation::reevalEvidenceKeyForCm1(fb_key)),
           "int: successful reeval key not durable after failed save");
    expect(ev && !Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                     *ev, Thoth::ExperienceEvaluation::reevalFailedKeyForCm1(fb_key)),
           "int: failed marker not durable after failed save");
    expect(ev && Thoth::ExperienceEvaluation::cm1EvidenceNeedsLearningReeval(*ev, fb_key),
           "int: still needs reeval (recoverable)");
    {
        const auto rows = evalRowsForPlan("p-int");
        bool saw_call = false;
        for (const auto& row : rows) {
            if (stepIdsContain(row, fb_key) && row.value("validation_ok", false) == true) {
                saw_call = true;
            }
        }
        expect(saw_call, "int: in-memory reeval merge is logged before failed save");
        expect(ev && (*ev)["learning_value"].value("status", "") == "unevaluated",
               "int: logged merge is not durable evaluation");
    }

    Thoth::RobustnessMockResponses::push(
        "{\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"high\","
        "\"rationale\":\"recovered after interrupt\"}}");
    expect(memory->runPendingLearningReevaluations("p-int", &llm, &config),
           "int: recovery reeval succeeds");
    traj = loadTraj(*memory, "traj-p-int");
    ev = traj ? evalOf(*traj) : nullptr;
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "positive",
           "int: learning after recovery");
    expect(ev && Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                     *ev, Thoth::ExperienceEvaluation::reevalEvidenceKeyForCm1(fb_key)),
           "int: reeval evidence durable after recovery");
    expect(memory->latestCm1UserFeedback(fb.answer_id).has_value(),
           "int: CM1 still durable after recovery");
}

}  // namespace

int main() {
    testUnitHelpers();
    testBudgetedPromptTruncationAndCoreOverflow();
    testVerifiedConflictPreservesBoth();
    testUnevaluatedInitNoLlm();
    testAutonomousInferAndFailClosed();
    testEvaluationCallTelemetry();
    testGoalSatisfactionIndependentJudgments();
    testMisplacedGoalProgressCannotAffirmContinuation();
    testCm1AtomicIdempotentReconcile();
    testLearningReevalIdempotentAndFailSafe();
    testLateEvidenceReconcileThenReeval();
    testInterruptedReevaluationRecovery();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 2 evaluation assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 2 evaluation regressions passed\n";
    return 0;
}
