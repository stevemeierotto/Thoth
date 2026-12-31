/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EGAR Stage 3.2 provisional methodology extraction regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "executive_controller.h"
#include "experience_evaluation.h"
#include "experience_methodology.h"
#include "experience_skeleton.h"
#include "generation_budget.h"
#include "generation_call_log.h"
#include "json.hpp"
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
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

fs::path resolveStage32ArtifactBase() {
    std::error_code ec;
    fs::path cursor;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && !exe.empty()) {
        cursor = exe.parent_path();
    } else {
        cursor = fs::current_path(ec);
    }
    for (fs::path dir = cursor; !dir.empty();) {
        if (fs::exists(dir / "CMakeCache.txt", ec)) {
            return dir / "egar-s32-tmp";
        }
        const fs::path parent = dir.parent_path();
        if (parent.empty() || parent == dir) {
            break;
        }
        dir = parent;
    }
    return cursor / "egar-s32-tmp";
}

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
    const char* prev_method = nullptr;
    const char* prev_skel = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        prev_method = std::getenv("THOTH_METHODOLOGY_EXTRACTION");
        prev_skel = std::getenv("THOTH_SKELETON_EXTRACTION");
        const fs::path case_root = resolveStage32ArtifactBase() / name;
        root = case_root.string();
        fs::remove_all(case_root);
        fs::create_directories(case_root / "workspace");
        fs::create_directories(case_root / "logs");
        setenv("THOTH_WORKSPACE_PATH", (case_root / "workspace").string().c_str(), 1);
        setenv("THOTH_LOGS_PATH", (case_root / "logs").string().c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        unsetenv("THOTH_METHODOLOGY_EXTRACTION");
        unsetenv("THOTH_SKELETON_EXTRACTION");
        Thoth::RobustnessMockResponses::reset();
        Thoth::GenerationBudget::resetForTests();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
        Thoth::GenerationBudget::resetForTests();
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_MOCK_LLM", prev_mock);
        restore("THOTH_METHODOLOGY_EXTRACTION", prev_method);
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
    std::string description() const override { return "egar stage32 probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        if (ok_) return {{"status", "success"}, {"data", {{"probe", true}}}};
        return {{"status", "error"}, {"error_message", "egar stage32 fail"}};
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

const nlohmann::json* methodsOf(const Thoth::Trajectory& t) {
    if (!t.capture_present || !t.capture.contains("methodologies")) return nullptr;
    return &t.capture["methodologies"];
}

bool historyHas(const nlohmann::json& capture, const std::string& key) {
    const auto& ev = (capture.contains("evaluation") && capture["evaluation"].is_object())
                         ? capture["evaluation"]
                         : nlohmann::json::object();
    return Thoth::ExperienceEvaluation::historyHasEvidenceKey(ev, key);
}

bool runPlan(const std::shared_ptr<Memory>& memory,
             Config& config,
             const std::string& plan_id,
             const std::string& session,
             bool tool_ok,
             LLMInterface* llm,
             bool wait_for_methodology) {
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<StatusTool>(tool_ok ? "s32_ok" : "s32_fail", tool_ok));
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "stage32 goal " + plan_id;
    plan.plan_origin = "model";
    plan.steps = {toolStep(tool_ok ? "ok-1" : "fail-1", tool_ok ? "s32_ok" : "s32_fail")};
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
    return waitFor([&]() {
        if (ctrl.is_running()) {
            const auto row = memory->loadTrajectory(traj_id);
            if (!row) return false;
            try {
                const auto traj =
                    Thoth::Trajectory::from_json(nlohmann::json::parse(row->trajectory_json));
                const auto* ev = evalOf(traj);
                if (llm && !ev) return false;
                if (llm && ev) {
                    const bool stage2 =
                        Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                            *ev, "autonomous_infer:" + traj_id + ":0")
                        || Thoth::ExperienceEvaluation::historyHasEvidenceKey(
                            *ev, "autonomous_infer_failed:" + traj_id + ":0");
                    if (!stage2) return false;
                }
                if (config.enable_skeleton_extraction) {
                    if (!traj.capture_present || !traj.capture.contains("reasoning_skeletons")) {
                        return false;
                    }
                    if (!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(traj.capture,
                                                                                       traj_id)) {
                        return false;
                    }
                }
                if (wait_for_methodology) {
                    return Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(
                        traj.capture, traj_id);
                }
                return true;
            } catch (...) {
                return false;
            }
        }
        return memory->loadTrajectory(traj_id).has_value();
    });
}

nlohmann::json fidelityFixtureTraj() {
    const std::string c1 = "Held-out ledger paragraph alpha.";
    const std::string c2 = "Held-out handbook paragraph beta.";
    const std::string sha1 = Thoth::sha256Hex(c1);
    const std::string sha2 = Thoth::sha256Hex(c2);

    nlohmann::json retrieve = nlohmann::json::object();
    retrieve["step_id"] = "retrieve-1";
    retrieve["description"] = "retrieve";
    retrieve["result"]["data"]["chunks"] = nlohmann::json::array(
        {{{"file", "ledger.txt"}, {"content", c1}, {"content_sha256", sha1}},
         {{"file", "handbook.txt"}, {"content", c2}, {"content_sha256", sha2}}});

    nlohmann::json llm = nlohmann::json::object();
    llm["step_id"] = "llm-1";
    llm["description"] = "synthesize";
    llm["result"]["data"]["response"] = "Model closing answer about the relay.";
    llm["result"]["included_evidence"] = nlohmann::json::array(
        {{{"source_step_id", "retrieve-1"},
          {"content_sha256", sha1},
          {"chunk_index", 0},
          {"file", "ledger.txt"}},
         {{"source_step_id", "retrieve-1"},
          {"content_sha256", sha2},
          {"chunk_index", 1},
          {"file", "handbook.txt"}}});

    nlohmann::json traj = nlohmann::json::object();
    traj["trajectory_id"] = "traj-s32-fidelity";
    traj["goal"] = "fidelity goal";
    traj["steps"] = nlohmann::json::array({retrieve, llm});
    traj["capture"]["mechanical_completion"] = {{"kind", "mechanical"}, {"score", 1.0}};
    traj["capture"]["evaluation"] = {
        {"schema_version", 1},
        {"outcome_quality",
         {{"status", "assessed"}, {"polarity", "positive"}, {"confidence", "medium"}}},
        {"learning_value",
         {{"status", "assessed"}, {"polarity", "mixed"}, {"confidence", "low"}}},
        {"history", nlohmann::json::array()}};
    nlohmann::json skeleton = nlohmann::json::object();
    skeleton["skeleton_id"] = "skel-0";
    skeleton["summary"] = "SKELETON_SHOULD_NOT_APPEAR";
    skeleton["supporting_evidence"] =
        nlohmann::json::array({{{"type", "step_id"}, {"id", "llm-1"}}});
    traj["capture"]["reasoning_skeletons"]["schema_version"] = 1;
    traj["capture"]["reasoning_skeletons"]["status"] = "provisional";
    traj["capture"]["reasoning_skeletons"]["verified"] = false;
    traj["capture"]["reasoning_skeletons"]["skeletons"] = nlohmann::json::array({skeleton});
    return traj;
}

nlohmann::json unitTraj() {
    return {
        {"goal", "g"},
        {"steps",
         nlohmann::json::array({{{"step_id", "s1"},
                                 {"description", "d1"},
                                 {"result", nlohmann::json::object()}}})},
        {"capture", {{"mechanical_completion", {{"score", 0.0}}}}},
    };
}

void testLegacyTrajectoryLoadsClean() {
    const nlohmann::json legacy = {
        {"trajectory_id", "traj-legacy-s32"},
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
    expect(!t.capture.contains("methodologies"), "legacy: no methodologies field");
    expect(t.capture.contains("evaluation"), "legacy: Stage2 evaluation intact");
    const auto built = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        legacy, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget, "legacy: prompt builds within default budget");
}

void testUnitSanitizeEmptyRefsAndIdempotency() {
    const auto traj = unitTraj();

    nlohmann::json bad = {
        {"name", "ungrounded"},
        {"procedure", "invented"},
        {"supporting_evidence", nlohmann::json::array({{{"type", "step_id"}, {"id", "missing"}}})},
        {"uncertainty", "medium"},
    };
    expect(!Thoth::ExperienceMethodology::sanitizeMethodology(traj, bad, "method-0").has_value(),
           "unit: unresolvable refs rejected");

    nlohmann::json invalid_u = {
        {"name", "bad-u"},
        {"procedure", "x"},
        {"supporting_evidence", nlohmann::json::array({{{"type", "step_id"}, {"id", "s1"}}})},
        {"uncertainty", "certain"},
    };
    expect(!Thoth::ExperienceMethodology::sanitizeMethodology(traj, invalid_u, "method-0")
                .has_value(),
           "unit: invalid uncertainty rejected");

    nlohmann::json good = {
        {"name", "check-then-stop"},
        {"procedure", "inspect the tool result, then halt"},
        {"applicability_conditions", nlohmann::json::array({"tool completed"})},
        {"assumptions", nlohmann::json::array({"tool available"})},
        {"decision_criteria", nlohmann::json::array({"status success"})},
        {"verification_procedures", nlohmann::json::array({"re-read status"})},
        {"supporting_evidence", nlohmann::json::array({{{"type", "step_id"}, {"id", "s1"}}})},
        {"unknowns", nlohmann::json::array()},
        {"uncertainty", "high"},
        {"verified", true},
    };
    auto method = Thoth::ExperienceMethodology::sanitizeMethodology(traj, good, "method-0");
    expect(method.has_value(), "unit: grounded method accepted");
    if (method) {
        expect((*method)["verified"] == false, "unit: verified forced false");
        expect((*method)["procedure"] == "inspect the tool result, then halt",
               "unit: open procedure preserved");
        expect((*method)["applicability_conditions"].is_array()
                   && (*method)["applicability_conditions"].size() == 1,
               "unit: applicability preserved");
        expect((*method)["method_id"] == "method-0", "unit: method_id assigned");
    }

    nlohmann::json capture = nlohmann::json::object();
    expect(Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj, "traj-u", "{\"methodologies\":[]}", 10),
           "unit: honest empty apply");
    expect(capture["methodologies"].value("status", "") == "provisional",
           "unit: empty is provisional");
    expect(capture["methodologies"]["methods"].is_array()
               && capture["methodologies"]["methods"].empty(),
           "unit: empty methods array");
    expect(capture["methodologies"]["verified"] == false, "unit: envelope unverified");
    expect(Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(capture, "traj-u"),
           "unit: extract key recorded");
    expect(!Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj, "traj-u",
               "{\"methodologies\":[{\"name\":\"x\",\"procedure\":\"y\","
               "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"s1\"}],"
               "\"uncertainty\":\"low\"}]}",
               11),
           "unit: idempotent second apply");
}

void testMixedRefsKeepCanonical() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    nlohmann::json mixed = {
        {"name", "mixed-refs"},
        {"procedure", "cite resolvable evidence"},
        {"supporting_evidence",
         nlohmann::json::array(
             {{{"type", "step_id"}, {"id", "missing"}},
              {{"source_step_id", "retrieve-1"}, {"content_sha256", sha1}, {"chunk_index", 0}}})},
        {"uncertainty", "low"},
    };
    auto method = Thoth::ExperienceMethodology::sanitizeMethodology(traj, mixed, "method-0");
    expect(method.has_value(), "refs: mixed refs sanitize via resolvable object");
    if (method) {
        expect((*method)["supporting_evidence"].size() == 1, "refs: only resolvable kept");
        expect((*method)["supporting_evidence"][0].value("content_sha256", "") == sha1,
               "refs: canonical included-evidence object retained");
    }

    nlohmann::json capture = traj["capture"];
    expect(Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture,
               traj,
               "traj-drop",
               "{\"methodologies\":[{\"name\":\"dropped\",\"procedure\":\"x\","
               "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"missing\"}],"
               "\"uncertainty\":\"medium\"}]}",
               20),
           "refs: all-dropped methods still apply as empty provisional");
    expect(capture["methodologies"]["methods"].empty(),
           "refs: dropped methods are not invented");
}

void testExtractFailedWithoutFabrication() {
    nlohmann::json capture = nlohmann::json::object();
    const auto traj = unitTraj();
    expect(!Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj, "traj-fail", "not-json", 30),
           "fail: parse miss returns false");
    Thoth::ExperienceMethodology::recordMethodologyExtractFailed(capture, "traj-fail", 31);
    expect(capture["methodologies"].value("status", "") == "extract_failed",
           "fail: extract_failed recorded");
    expect(capture["methodologies"]["methods"].is_array()
               && capture["methodologies"]["methods"].empty(),
           "fail: no fabricated methods");
    expect(historyHas(capture, Thoth::ExperienceMethodology::methodologyExtractFailedKey("traj-fail")),
           "fail: failure key recorded");
    Thoth::ExperienceMethodology::recordMethodologyExtractFailed(capture, "traj-fail", 32);
    expect(!Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj, "traj-fail", "{\"methodologies\":[]}", 33),
           "fail: later apply refused after failure key");
}

void testPromptContentsAndSkeletonExclusion() {
    const auto traj = fidelityFixtureTraj();
    const auto sha1 = traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"]
                          .get<std::string>();
    const auto c1 =
        traj["steps"][0]["result"]["data"]["chunks"][0]["content"].get<std::string>();
    const auto built = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget && !built.truncated, "prompt: full prompt fits");
    expect(built.prompt.find("[Model-generated conclusions / responses") != std::string::npos,
           "prompt: conclusions labeled");
    expect(built.prompt.find("reasoning actually performed") != std::string::npos,
           "prompt: performed reasoning labeled");
    expect(built.prompt.find("Model closing answer about the relay.") != std::string::npos,
           "prompt: conclusion content present");
    expect(built.prompt.find("[Resolved included evidence]") != std::string::npos,
           "prompt: evidence section present");
    expect(built.prompt.find(sha1) != std::string::npos && built.prompt.find(c1) != std::string::npos,
           "prompt: evidence ref and content present");
    expect(built.prompt.find("SKELETON_SHOULD_NOT_APPEAR") == std::string::npos,
           "prompt: skeleton JSON excluded");
    expect(built.prompt.find("{\"methodologies\":") != std::string::npos,
           "prompt: methodology JSON contract present");
}

void testDualPreservingBudgetTruncation() {
    auto traj = fidelityFixtureTraj();
    const std::string long_reason =
        "COMPARE_HARMONIC_AMPLITUDES_AGAINST_THRESHOLDS " + std::string(120, 'R');
    const std::string c1 = "EVIDENCE_ALPHA " + std::string(180, 'A');
    const std::string c2 = "EVIDENCE_BETA " + std::string(180, 'B');
    traj["steps"][0]["result"]["data"]["chunks"][0]["content"] = c1;
    traj["steps"][0]["result"]["data"]["chunks"][1]["content"] = c2;
    traj["steps"][0]["result"]["data"]["chunks"][0]["content_sha256"] = Thoth::sha256Hex(c1);
    traj["steps"][0]["result"]["data"]["chunks"][1]["content_sha256"] = Thoth::sha256Hex(c2);
    traj["steps"][1]["result"]["included_evidence"][0]["content_sha256"] = Thoth::sha256Hex(c1);
    traj["steps"][1]["result"]["included_evidence"][1]["content_sha256"] = Thoth::sha256Hex(c2);
    traj["steps"][1]["result"]["data"]["response"] = long_reason;

    const auto full = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        traj, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!full.core_exceeds_budget, "budget: full fixture core fits");

    const auto conclusions = Thoth::ExperienceMethodology::collectConclusionPieces(traj);
    const auto evidence = Thoth::ExperienceMethodology::collectEvidencePieces(traj);
    expect(conclusions.size() == 1 && evidence.size() == 2, "budget: fixture pieces collected");

    const std::string conclusions_hdr =
        "[Model-generated conclusions / responses — reasoning actually performed; "
        "do not copy as the method]\n";
    const std::string evidence_hdr = "[Resolved included evidence]\n";
    const std::size_t first_reasoning = conclusions_hdr.size() + conclusions.front().size();
    const std::size_t first_evidence = evidence_hdr.size() + evidence.front().size();
    const std::size_t tight_body = first_reasoning + first_evidence;
    const std::size_t tight_budget = full.core_chars + tight_body;

    const auto tight =
        Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(traj, tight_budget);
    expect(!tight.core_exceeds_budget, "budget: tight core still fits");
    expect(tight.truncated, "budget: tight budget marks truncation");
    expect(tight.prompt.find(long_reason) != std::string::npos,
           "budget: performed reasoning retained under evidence pressure");
    expect(tight.prompt.find(c1) != std::string::npos, "budget: first evidence content retained");
    expect(tight.prompt.find(Thoth::sha256Hex(c1)) != std::string::npos,
           "budget: first evidence ref retained with content");
    expect(tight.prompt.find(c2) == std::string::npos, "budget: second evidence omitted atomically");
    expect(!(tight.prompt.find(Thoth::sha256Hex(c1)) != std::string::npos
             && tight.prompt.find(c1) == std::string::npos),
           "budget: no orphaned sha without content");

    // Evidence-first counterfactual: if evidence were filled first, this body
    // would be consumed by both evidence pieces and drop the reasoning.
    const std::size_t evidence_first_body =
        evidence_hdr.size() + evidence[0].size() + evidence[1].size();
    expect(evidence_first_body >= tight_body || long_reason.size() > 0,
           "budget: fixture large enough that evidence-first could starve reasoning");
    const std::size_t starve_budget = full.core_chars + evidence_first_body;
    const auto starved = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        traj, starve_budget);
    expect(starved.prompt.find(long_reason) != std::string::npos,
           "budget: reasoning survives a body sized only for both evidence pieces");
    expect(starved.prompt.find(c1) != std::string::npos,
           "budget: first evidence still present when reasoning is reserved");
}

void testIsolatedGenerationCeiling() {
    EnvGuard env("ceil");
    Config config;
    expect(config.max_tokens == 512, "ceil: shared default remains 512");
    expect(Thoth::ExperienceMethodology::kMethodologyMaxTokens == 1024,
           "ceil: methodology ceiling constant is 1024");
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::GenerationCallContext call;
    call.call_type = "experience_skeleton";
    Thoth::RobustnessMockResponses::push("{\"reasoning_skeletons\":[]}");
    const auto skeleton = llm.generateCall("skeleton-budget-probe", -1, {}, call);
    expect(skeleton.ok, "ceil: skeleton mock generate ok");
    expect(skeleton.requested_max_tokens == 512, "ceil: default -1 resolves to 512");

    call.call_type = "experience_methodology";
    Thoth::RobustnessMockResponses::push("{\"methodologies\":[]}");
    const auto methodology = llm.generateCall(
        "methodology-budget-probe", Thoth::ExperienceMethodology::kMethodologyMaxTokens, {}, call);
    expect(methodology.ok, "ceil: methodology mock generate ok");
    expect(methodology.requested_max_tokens == 1024, "ceil: methodology override is 1024");
    expect(config.max_tokens == 512, "ceil: Config::max_tokens unchanged after methodology call");

    Thoth::RobustnessMockResponses::push("{\"outcome_quality\":{}}");
    call.call_type = "experience_eval";
    const auto eval = llm.generateCall("eval-budget-probe", -1, {}, call);
    expect(eval.requested_max_tokens == 512, "ceil: other call budgets still 512");
}

void testInterruptedSaveRecovers() {
    EnvGuard env("int");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    expect(runPlan(memory, config, "p-int", "s32-int", true, nullptr, false), "int: traj no llm");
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
    expect(Thoth::ExperienceSkeleton::applySkeletonExtractionResult(
               capture,
               traj->to_json(),
               "traj-p-int",
               "{\"reasoning_skeletons\":[{\"summary\":\"keep-skel\","
               "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
               "\"uncertainty\":\"medium\"}]}"),
           "int: skeleton applied");
    nlohmann::json traj_json = traj->to_json();
    traj_json["capture"] = capture;
    expect(memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: Stage2 and skeleton durable");

    Thoth::RobustnessMockResponses::reset();
    Thoth::RobustnessMockResponses::push(
        "{\"methodologies\":[{\"name\":\"recover-me\",\"procedure\":\"retry save\","
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"medium\"}]}");
    auto loaded = memory->loadTrajectory("traj-p-int");
    expect(loaded.has_value(), "int: reload");
    if (!loaded) return;
    traj_json = nlohmann::json::parse(loaded->trajectory_json);
    capture = traj_json["capture"];
    expect(!Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(capture,
                                                                                "traj-p-int"),
           "int: methodology not yet attempted");
    const auto built = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        traj_json, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    expect(!built.core_exceeds_budget, "int: budget ok");
    LLMInterface llm2(LLMBackend::Ollama, &config);
    Thoth::GenerationCallContext call;
    call.call_type = "experience_methodology";
    Thoth::GenerationCallScope scope(call);
    const auto generated = llm2.generateCall(
        built.prompt, Thoth::ExperienceMethodology::kMethodologyMaxTokens, {}, call);
    expect(generated.ok, "int: generate ok");
    expect(generated.requested_max_tokens == 1024, "int: recovery generate uses 1024");
    expect(Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj_json, "traj-p-int", generated.text),
           "int: apply in memory");
    traj_json["capture"] = capture;
    memory->failNextTrajectorySaveForTests();
    expect(!memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: methodology save interrupted");

    traj = loadTraj(*memory, "traj-p-int");
    expect(traj.has_value(), "int: after interrupt");
    if (!traj) return;
    expect(evalOf(*traj) && (*evalOf(*traj))["outcome_quality"].value("polarity", "") == "positive",
           "int: Stage2 preserved after interrupt");
    expect(skelOf(*traj) && (*skelOf(*traj)).value("status", "") == "provisional",
           "int: skeleton preserved after interrupt");
    expect(!Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(traj->capture,
                                                                                "traj-p-int"),
           "int: methodology still recoverable");

    Thoth::RobustnessMockResponses::push(
        "{\"methodologies\":[{\"name\":\"recovered\",\"procedure\":\"saved\","
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"low\"}]}");
    capture = traj->capture;
    traj_json = traj->to_json();
    const auto built2 = Thoth::ExperienceMethodology::buildBudgetedMethodologyExtractionPrompt(
        traj_json, Thoth::ExperienceEvaluation::kEvalMinBudgetChars);
    const auto gen2 = llm2.generateCall(
        built2.prompt, Thoth::ExperienceMethodology::kMethodologyMaxTokens, {}, call);
    expect(Thoth::ExperienceMethodology::applyMethodologyExtractionResult(
               capture, traj_json, "traj-p-int", gen2.text),
           "int: recovery apply");
    traj_json["capture"] = capture;
    expect(memory->saveTrajectoryEvaluationJson("traj-p-int", traj_json.dump()),
           "int: recovery save");
    traj = loadTraj(*memory, "traj-p-int");
    const auto* methods = traj ? methodsOf(*traj) : nullptr;
    expect(methods && (*methods).value("status", "") == "provisional", "int: recovered provisional");
    expect(methods && !(*methods)["methods"].empty(), "int: recovered method present");
    expect(evalOf(*traj) && (*evalOf(*traj))["outcome_quality"].value("polarity", "") == "positive",
           "int: Stage2 still intact after recovery");
    expect(skelOf(*traj) && !(*skelOf(*traj))["skeletons"].empty(),
           "int: skeleton still intact after recovery");
}

void testFlagOffMakesNoMethodologyCall() {
    EnvGuard env("off");
    Config config;
    expect(!config.enable_methodology_extraction, "off: default flag OFF");
    expect(!config.enable_skeleton_extraction, "off: skeleton default flag OFF");
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push(
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"}}");

    expect(runPlan(memory, config, "p-off", "s32-off", true, &llm, false), "off: traj");
    auto traj = loadTraj(*memory, "traj-p-off");
    expect(traj.has_value(), "off: parse");
    if (!traj) return;
    expect(!traj->capture.contains("methodologies"), "off: no methodologies key written");
    expect(!Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(traj->capture,
                                                                                "traj-p-off"),
           "off: no methodology history key");
    expect(!traj->capture.contains("reasoning_skeletons"),
           "off: default-off skeleton extraction writes no skeletons key");
    expect(!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(traj->capture,
                                                                          "traj-p-off"),
           "off: no skeleton success or failure marker");
    expect(evalOf(*traj) && (*evalOf(*traj))["outcome_quality"].value("polarity", "") == "positive",
           "off: Stage2 intact");
}

void testSkeletonOptInIndependentOfMethodologyFlag() {
    EnvGuard env("skel");
    Config config;
    expect(!config.enable_methodology_extraction, "skel: methodology remains OFF");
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
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"medium\"}]}");

    expect(runPlan(memory, config, "p-skel", "s32-skel", true, &llm, false), "skel: traj");
    auto traj = loadTraj(*memory, "traj-p-skel");
    expect(traj.has_value(), "skel: parse");
    if (!traj) return;
    expect(skelOf(*traj) && (*skelOf(*traj)).value("status", "") == "provisional",
           "skel: opt-in still extracts skeleton");
    expect(!traj->capture.contains("methodologies"),
           "skel: methodology stays off while skeleton is on");
}

void testFlagOnPersistsWithoutAlteringPriorCapture() {
    EnvGuard env("on");
    setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
    Config config;
    expect(config.enable_methodology_extraction, "on: env enables flag");
    expect(!config.enable_skeleton_extraction, "on: skeleton remains default OFF");
    expect(config.max_tokens == 512, "on: shared max_tokens still 512");
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    LLMInterface llm(LLMBackend::Ollama, &config);

    Thoth::RobustnessMockResponses::push(
        "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
        "\"rationale\":\"ok\"},"
        "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
        "\"rationale\":\"partial\"}}");
    Thoth::RobustnessMockResponses::push(
        "{\"methodologies\":[{\"name\":\"observe-after-tool\","
        "\"procedure\":\"run the tool, then inspect status\","
        "\"applicability_conditions\":[\"tool available\"],"
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"medium\"}]}");

    expect(runPlan(memory, config, "p-on", "s32-on", true, &llm, true), "on: traj");
    auto traj = loadTraj(*memory, "traj-p-on");
    expect(traj.has_value(), "on: parse");
    if (!traj) return;
    const auto* ev = evalOf(*traj);
    const auto* methods = methodsOf(*traj);
    expect(ev && (*ev)["outcome_quality"].value("polarity", "") == "positive",
           "on: Stage2 outcome intact");
    expect(ev && (*ev)["learning_value"].value("polarity", "") == "mixed",
           "on: Stage2 learning intact");
    expect(!traj->capture.contains("reasoning_skeletons"),
           "on: methodology does not require or write skeletons");
    expect(!Thoth::ExperienceSkeleton::skeletonExtractionAlreadyAttempted(traj->capture,
                                                                          "traj-p-on"),
           "on: no skeleton success or failure marker");
    expect(methods && (*methods).value("status", "") == "provisional", "on: methodologies provisional");
    expect(methods && (*methods)["verified"] == false, "on: methodologies unverified");
    expect(methods && (*methods)["methods"].is_array() && (*methods)["methods"].size() == 1,
           "on: one method persisted");
    expect(methods && (*methods)["methods"][0].value("name", "") == "observe-after-tool",
           "on: method name persisted");
    expect(methods && (*methods)["methods"][0]["verified"] == false, "on: method unverified");
    expect(historyHas(traj->capture,
                      Thoth::ExperienceMethodology::methodologyExtractKey("traj-p-on")),
           "on: success history key recorded");
    expect(traj->capture.contains("mechanical_completion"), "on: Stage1 mechanical survives");
}

void testFlagOnPreservesExistingSkeletonWhenBothEnabled() {
    EnvGuard env("both");
    setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
    Config config;
    expect(config.enable_methodology_extraction, "both: methodology env enables flag");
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
        "\"uncertainty\":\"medium\"}]}");
    Thoth::RobustnessMockResponses::push(
        "{\"methodologies\":[{\"name\":\"observe-after-tool\","
        "\"procedure\":\"run the tool, then inspect status\","
        "\"applicability_conditions\":[\"tool available\"],"
        "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
        "\"uncertainty\":\"medium\"}]}");

    expect(runPlan(memory, config, "p-both", "s32-both", true, &llm, true), "both: traj");
    auto traj = loadTraj(*memory, "traj-p-both");
    expect(traj.has_value(), "both: parse");
    if (!traj) return;
    const auto* rs = skelOf(*traj);
    const auto* methods = methodsOf(*traj);
    expect(rs && (*rs).value("status", "") == "provisional", "both: skeleton provisional");
    expect(rs && (*rs)["skeletons"].is_array() && (*rs)["skeletons"].size() == 1,
           "both: skeleton unchanged");
    expect(rs && (*rs)["skeletons"][0]["structure"]["kind"] == "open-method-v1",
           "both: skeleton structure preserved");
    expect(methods && (*methods)["methods"].is_array() && (*methods)["methods"].size() == 1,
           "both: one method persisted");
}

std::vector<nlohmann::json> methodologyRows(const std::string& plan_id) {
    std::vector<nlohmann::json> out;
    std::ifstream in(Thoth::GenerationCallLog::logFilePath());
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            const auto row = nlohmann::json::parse(line);
            if (row.value("call_type", "") == "experience_methodology"
                && row.value("plan_id", "") == plan_id) {
                out.push_back(row);
            }
        } catch (...) {
        }
    }
    return out;
}

void testF42MethodologyTelemetry() {
    {
        EnvGuard env("f42-off");
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"partial\"}}");
        expect(runPlan(memory, config, "p-f42-off", "s32-f42-off", true, &llm, false),
               "f42-method-off: traj");
        expect(methodologyRows("p-f42-off").empty(), "f42-method-off: default-off writes no row");
    }
    {
        EnvGuard env("f42-ok");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
        Config config;
        expect(config.enable_methodology_extraction, "f42-method-ok: flag on");
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"partial\"}}");
        Thoth::RobustnessMockResponses::push(
            "{\"methodologies\":[{\"name\":\"observe-after-tool\","
            "\"procedure\":\"run the tool, then inspect status\","
            "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
            "\"uncertainty\":\"medium\"}]}");
        expect(runPlan(memory, config, "p-f42-ok", "s32-f42-ok", true, &llm, true),
               "f42-method-ok: traj");
        const auto rows = methodologyRows("p-f42-ok");
        expect(rows.size() == 1, "f42-method-ok: one methodology generation row");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false), "f42-method-ok: provider_ok");
            expect(rows[0].value("parse_ok", false), "f42-method-ok: parse_ok");
            expect(rows[0].value("validation_ok", false), "f42-method-ok: validation_ok");
            expect(rows[0].value("requested_max_tokens", 0) == 1024,
                   "f42-method-ok: isolated 1024 ceiling");
        }
        expect(config.max_tokens == 512, "f42-method-ok: shared max_tokens unchanged");
    }
    {
        EnvGuard env("f42-mal");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"partial\"}}");
        Thoth::RobustnessMockResponses::push("not-json");
        expect(runPlan(memory, config, "p-f42-mal", "s32-f42-mal", true, &llm, true),
               "f42-method-mal: traj");
        const auto rows = methodologyRows("p-f42-mal");
        expect(rows.size() == 1, "f42-method-mal: malformed output logged");
        if (!rows.empty()) {
            expect(rows[0].contains("parse_ok") && !rows[0].value("parse_ok", true),
                   "f42-method-mal: parse_ok false");
        }
    }
    {
        EnvGuard env("f42-schema");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"partial\"}}");
        Thoth::RobustnessMockResponses::push("{\"not_methods\":[]}");
        expect(runPlan(memory, config, "p-f42-schema", "s32-f42-schema", true, &llm, true),
               "f42-method-schema: traj");
        const auto rows = methodologyRows("p-f42-schema");
        expect(rows.size() == 1, "f42-method-schema: schema miss logged");
        if (!rows.empty()) {
            expect(rows[0].value("parse_ok", false), "f42-method-schema: JSON parsed");
            expect(rows[0].contains("validation_ok") && !rows[0].value("validation_ok", true),
                   "f42-method-schema: validation_ok false");
        }
    }
    {
        EnvGuard env("f42-prov");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
        Config config;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        Thoth::RobustnessMockResponses::push(
            "{\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"ok\"},"
            "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
            "\"rationale\":\"partial\"}}");
        int stage2_pops = 0;
        Thoth::RobustnessMockResponses::setAfterPopHook([&]() {
            if (++stage2_pops == 1) {
                Thoth::RobustnessMockResponses::pushFailure("methodology provider down");
            }
        });
        expect(runPlan(memory, config, "p-f42-prov", "s32-f42-prov", true, &llm, true),
               "f42-method-prov: traj");
        Thoth::RobustnessMockResponses::clearAfterPopHook();
        const auto rows = methodologyRows("p-f42-prov");
        expect(rows.size() == 1, "f42-method-prov: provider failure logged");
        if (!rows.empty()) {
            expect(!rows[0].value("provider_ok", true), "f42-method-prov: provider_ok false");
            expect(!rows[0].contains("parse_ok"), "f42-method-prov: parse unmeasured");
        }
    }
    {
        EnvGuard env("f42-budget");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
        Config config;
        config.synthesis_max_context_chars = 8;
        config.database_path = env.root + "/workspace/memory.db";
        auto memory = std::make_shared<Memory>(config);
        LLMInterface llm(LLMBackend::Ollama, &config);
        expect(runPlan(memory, config, "p-f42-budget", "s32-f42-budget", true, &llm, false),
               "f42-method-budget: traj");
        expect(methodologyRows("p-f42-budget").empty(),
               "f42-method-budget: core_exceeds_budget writes no generation row");
    }
    {
        EnvGuard env("f42-save");
        setenv("THOTH_METHODOLOGY_EXTRACTION", "1", 1);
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
            "{\"methodologies\":[{\"name\":\"save-fail\",\"procedure\":\"retry\","
            "\"supporting_evidence\":[{\"type\":\"step_id\",\"id\":\"ok-1\"}],"
            "\"uncertainty\":\"medium\"}]}");
        int pops = 0;
        Thoth::RobustnessMockResponses::setAfterPopHook([&]() {
            if (++pops == 2) memory->failNextTrajectorySaveForTests();
        });
        auto tools = std::make_shared<ToolRegistry>();
        tools->registerTool(std::make_unique<StatusTool>("s32_ok", true));
        Plan plan;
        plan.plan_id = "p-f42-save";
        plan.goal = "stage32 goal p-f42-save";
        plan.plan_origin = "model";
        plan.steps = {toolStep("ok-1", "s32_ok")};
        auto planner = std::make_shared<ScriptPlanner>();
        planner->plan = plan;
        Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
        ctrl.set_config(&config);
        ctrl.set_session_id("s32-f42-save");
        ctrl.set_max_reflections(0);
        ctrl.set_llm_interface(&llm);
        memory->setActiveSessionId("s32-f42-save");
        ctrl.execute_goal(plan.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-method-save: finished");
        Thoth::RobustnessMockResponses::clearAfterPopHook();
        const auto rows = methodologyRows("p-f42-save");
        expect(rows.size() == 1, "f42-method-save: generation row survives save failure");
        if (!rows.empty()) {
            expect(rows[0].value("validation_ok", false),
                   "f42-method-save: in-memory apply stays distinct from persist");
        }
        auto traj = loadTraj(*memory, "traj-p-f42-save");
        if (traj) {
            expect(!Thoth::ExperienceMethodology::methodologyExtractionAlreadyAttempted(
                       traj->capture, "traj-p-f42-save"),
                   "f42-method-save: failed save leaves extract marker non-durable");
        }
    }
}

} // namespace

int main() {
    testLegacyTrajectoryLoadsClean();
    testUnitSanitizeEmptyRefsAndIdempotency();
    testMixedRefsKeepCanonical();
    testExtractFailedWithoutFabrication();
    testPromptContentsAndSkeletonExclusion();
    testDualPreservingBudgetTruncation();
    testIsolatedGenerationCeiling();
    testInterruptedSaveRecovers();
    testFlagOffMakesNoMethodologyCall();
    testSkeletonOptInIndependentOfMethodologyFlag();
    testFlagOnPersistsWithoutAlteringPriorCapture();
    testFlagOnPreservesExistingSkeletonWhenBothEnabled();
    testF42MethodologyTelemetry();

    if (g_failures > 0) {
        std::cerr << g_failures << " Stage 3.2 methodology assertion(s) failed\n";
        return 1;
    }
    std::cout << "All EGAR Stage 3.2 methodology regressions passed\n";
    return 0;
}
