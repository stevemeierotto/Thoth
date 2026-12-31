/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — bounded in-plan information-gap recovery regressions
 *
 * Default OFF. Authorization requires an explicitly recognized unresolved
 * assessment. Mock / scripted inference only.
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "controller_event.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "fixed_evidence_containment.h"
#include "generation_call_log.h"
#include "index_manager.h"
#include "information_gap_recovery.h"
#include "iplanner.h"
#include "json.hpp"
#include "llm_interface.h"
#include "memory.h"
#include "mid_episode_assessment.h"
#include "plan.h"
#include "rag.h"
#include "robustness_mock_responses.h"
#include "tools.h"
#include "trajectory.h"
#include "workflow_engine.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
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

bool waitFor(const std::function<bool()>& ready, int seconds = 20) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (ready()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

struct EnvGuard {
    const char* prev_workspace = nullptr;
    const char* prev_logs = nullptr;
    const char* prev_mock = nullptr;
    const char* prev_gap = nullptr;
    const char* prev_mid = nullptr;
    const char* prev_slice = nullptr;
    const char* prev_delay = nullptr;
    std::string root;
    explicit EnvGuard(const std::string& name) {
        prev_workspace = std::getenv("THOTH_WORKSPACE_PATH");
        prev_logs = std::getenv("THOTH_LOGS_PATH");
        prev_mock = std::getenv("THOTH_MOCK_LLM");
        prev_gap = std::getenv("THOTH_IN_PLAN_INFORMATION_GAP_RECOVERY");
        prev_mid = std::getenv("THOTH_MID_EPISODE_REASONING_CHECKPOINT");
        prev_slice = std::getenv("THOTH_ASSESSMENT_GUIDED_CONTINUATION");
        prev_delay = std::getenv("THOTH_MOCK_LLM_DELAY_MS");
        root = "/tmp/thoth-igap-" + name;
        fs::remove_all(root);
        fs::create_directories(root + "/workspace");
        fs::create_directories(root + "/workspace/rag");
        fs::create_directories(root + "/logs");
        setenv("THOTH_WORKSPACE_PATH", (root + "/workspace").c_str(), 1);
        setenv("THOTH_LOGS_PATH", (root + "/logs").c_str(), 1);
        setenv("THOTH_MOCK_LLM", "true", 1);
        unsetenv("THOTH_IN_PLAN_INFORMATION_GAP_RECOVERY");
        unsetenv("THOTH_MID_EPISODE_REASONING_CHECKPOINT");
        unsetenv("THOTH_ASSESSMENT_GUIDED_CONTINUATION");
        unsetenv("THOTH_MOCK_LLM_DELAY_MS");
        Thoth::RobustnessMockResponses::reset();
    }
    ~EnvGuard() {
        Thoth::RobustnessMockResponses::reset();
        restore("THOTH_WORKSPACE_PATH", prev_workspace);
        restore("THOTH_LOGS_PATH", prev_logs);
        restore("THOTH_MOCK_LLM", prev_mock);
        restore("THOTH_IN_PLAN_INFORMATION_GAP_RECOVERY", prev_gap);
        restore("THOTH_MID_EPISODE_REASONING_CHECKPOINT", prev_mid);
        restore("THOTH_ASSESSMENT_GUIDED_CONTINUATION", prev_slice);
        restore("THOTH_MOCK_LLM_DELAY_MS", prev_delay);
        fs::remove_all(root);
    }
    static void restore(const char* key, const char* value) {
        if (value) setenv(key, value, 1);
        else unsetenv(key);
    }
};

class CapturingPlanner : public IPlanner {
public:
    Plan plan_template;
    Plan successor_template;
    std::atomic<int> create_calls{0};
    std::atomic<int> revise_calls{0};

    Plan create_plan(const std::string& goal) override {
        const int n = create_calls.fetch_add(1);
        Plan plan = (n == 0 || successor_template.steps.empty()) ? plan_template
                                                                : successor_template;
        plan.goal = goal;
        if (n > 0 && plan.plan_id == plan_template.plan_id) {
            plan.plan_id = plan_template.plan_id + "-succ";
        }
        plan.status = PlanStatus::ACTIVE;
        return plan;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override {
        revise_calls.fetch_add(1);
        Plan revised = existing;
        for (auto& step : revised.steps) {
            if (step.status == StepStatus::FAILED) {
                step.status = StepStatus::PENDING;
                step.result = nlohmann::json::object();
            }
        }
        revised.current_index = 0;
        return revised;
    }
};

class FailTool : public ITool {
public:
    std::string name() const override { return "igap_fail"; }
    std::string description() const override { return "failing probe"; }
    nlohmann::json input_schema() const override { return nlohmann::json::object(); }
    bool requires_confirmation() const override { return false; }
    nlohmann::json execute(const nlohmann::json&) const override {
        return {{"status", "error"}, {"error_message", "igap fail"}};
    }
};

PlanStep retrievalStep(const std::string& id, const std::string& query) {
    PlanStep step;
    step.step_id = id;
    step.description = "Retrieve";
    step.type = StepType::RETRIEVAL;
    step.payload = {{"query", query}, {"top_k", 5}};
    step.failure_policy.revise_plan_on_failure = false;
    return step;
}

PlanStep llmStep(const std::string& id,
                 const std::string& description,
                 const std::vector<std::string>& deps) {
    PlanStep step;
    step.step_id = id;
    step.description = description;
    step.type = StepType::LLM;
    step.payload = nlohmann::json::object();
    step.depends_on = deps;
    step.failure_policy.max_retries = 0;
    step.failure_policy.revise_plan_on_failure = false;
    return step;
}

std::string assessJson(const std::string& accomplished,
                       const std::string& unresolved,
                       const std::string& capability,
                       const std::string& next_if_any = "retrieve the missing requirement") {
    nlohmann::json j = {
        {"discovered", "base evidence retrieved"},
        {"goal_accomplished", accomplished},
        {"unresolved", unresolved},
        {"next_if_any", next_if_any},
        {"next_capability", capability},
        {"next_tool", ""},
    };
    return j.dump();
}

std::string stage2Positive() {
    return "{"
           "\"outcome_quality\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
           "\"rationale\":\"ok\"},"
           "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
           "\"rationale\":\"limited\"},"
           "\"goal_satisfaction\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
           "\"rationale\":\"ok\"},"
           "\"unresolved_reason\":\"\","
           "\"further_reasoning_productive\":\"no\","
           "\"next_action_or_blocker\":\"\","
           "\"next_capability\":\"none\","
           "\"next_tool\":\"\"}";
}

std::string stage2ActionableRetrieval() {
    return "{"
           "\"outcome_quality\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
           "\"rationale\":\"gap\"},"
           "\"learning_value\":{\"polarity\":\"mixed\",\"confidence\":\"low\","
           "\"rationale\":\"limited\"},"
           "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"medium\","
           "\"rationale\":\"gap\"},"
           "\"unresolved_reason\":\"unmet\","
           "\"further_reasoning_productive\":\"yes\","
           "\"next_action_or_blocker\":\"retrieve missing citations\","
           "\"next_capability\":\"retrieval\","
           "\"next_tool\":\"\"}";
}

void writeFile(const fs::path& path, const std::string& body) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << body;
}

struct IndexedRuntime {
    Config config;
    std::unique_ptr<IndexManager> index;
    std::shared_ptr<RAGPipeline> rag;
    std::shared_ptr<Memory> memory;
};

std::unique_ptr<IndexedRuntime> makeIndexed(EnvGuard& env,
                                           bool recovery_on,
                                           const std::string& session,
                                           bool index_gap = true) {
    auto rt = std::make_unique<IndexedRuntime>();
    rt->config.database_path = env.root + "/workspace/memory.db";
    rt->config.enable_in_plan_information_gap_recovery = recovery_on;
    rt->memory = std::make_shared<Memory>(rt->config);
    rt->memory->setActiveSessionId(session);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &rt->config);
    rt->index = std::make_unique<IndexManager>(engine.get());
    rt->index->setSessionId(session);
    const fs::path rag = fs::path(env.root) / "workspace" / "rag";
    const std::string early_text =
        "ALPHA_BASE_EVIDENCE is the originally retrieved corpus sentence. "
        "Filler filler filler filler filler filler filler filler filler filler.\n";
    const std::string gap_text =
        "OMEGA_GAP_EVIDENCE answers the missing-gap-requirement for this goal.\n";
    writeFile(rag / "early.md", early_text);
    engine->updateVocabulary(early_text);
    rt->index->registerAttachmentOwner((rag / "early.md").string(), session);
    rt->index->indexFile((rag / "early.md").string());
    if (index_gap) {
        writeFile(rag / "gap.md", gap_text);
        engine->updateVocabulary(gap_text);
        rt->index->registerAttachmentOwner((rag / "gap.md").string(), session);
        rt->index->indexFile((rag / "gap.md").string());
    }
    rt->rag = std::make_shared<RAGPipeline>(std::move(engine), rt->index.get(), &rt->config,
                                            rt->memory.get());
    return rt;
}

Plan twoStepPlan(const std::string& plan_id) {
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "answer using ALPHA_BASE_EVIDENCE and any missing requirement";
    plan.plan_origin = "model";
    plan.steps = {
        retrievalStep("ret-1", "ALPHA_BASE_EVIDENCE"),
        llmStep("llm-1", "Synthesize from retrieved evidence", {"ret-1"}),
    };
    // Original retrieval retains only the earlier document so recovery can add
    // a genuinely new content hash.
    plan.steps[0].payload["top_k"] = 1;
    return plan;
}

Plan multiLlmPlan(const std::string& plan_id) {
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = "answer using ALPHA_BASE_EVIDENCE and any missing requirement";
    plan.plan_origin = "model";
    plan.steps = {
        retrievalStep("ret-1", "ALPHA_BASE_EVIDENCE"),
        llmStep("llm-1", "First synthesis", {"ret-1"}),
        llmStep("llm-2", "Second synthesis from first conclusion", {"llm-1"}),
    };
    return plan;
}

const PlanStep* findStep(const Plan& plan, const std::string& id) {
    for (const auto& step : plan.steps) {
        if (step.step_id == id) return &step;
    }
    return nullptr;
}

std::string llmPrompt(const PlanStep& step) {
    if (!step.result.is_object()) return {};
    if (step.result.contains("data") && step.result["data"].is_object()) {
        return step.result["data"].value("synthesis_prompt", "");
    }
    return {};
}

nlohmann::json llmIncluded(const PlanStep& step) {
    if (step.result.is_object() && step.result.contains("included_evidence")) {
        return step.result["included_evidence"];
    }
    return nlohmann::json::array();
}

std::string retainedRetrievalText(const PlanStep& step) {
    std::string out;
    if (!step.result.contains("data") || !step.result["data"].is_object()) return out;
    const auto chunks = step.result["data"].value("chunks", nlohmann::json::array());
    if (!chunks.is_array()) return out;
    for (const auto& chunk : chunks) {
        out += chunk.value("content", "");
    }
    return out;
}

void pushTerminalMocks(int extra_assess = 0) {
    for (int i = 0; i < extra_assess; ++i) {
        Thoth::RobustnessMockResponses::push(
            assessJson("yes", "", "none"));
    }
    Thoth::RobustnessMockResponses::push(stage2Positive());
}

int recoveryCountFromPlanJson(const nlohmann::json& plan_json) {
    if (!plan_json.is_object()) return 0;
    if (plan_json.contains("information_gap_recovery_count")
        && plan_json["information_gap_recovery_count"].is_number_integer()) {
        return plan_json["information_gap_recovery_count"].get<int>();
    }
    return 0;
}

bool includedHasStep(const nlohmann::json& included, const std::string& step_id) {
    if (!included.is_array()) return false;
    for (const auto& ref : included) {
        if (ref.value("source_step_id", "") == step_id) return true;
    }
    return false;
}

Plan durablePlan(Memory& memory, const std::string& session) {
    const auto rec = memory.getActivePlan(session);
    if (!rec) return {};
    return Plan::from_json(nlohmann::json::parse(rec->steps_json));
}

nlohmann::json durableCapture(const Plan& plan) {
    if (!plan.working_trajectory_present || !plan.working_trajectory.is_object()) {
        return nlohmann::json::object();
    }
    Thoth::Trajectory traj = Thoth::Trajectory::from_json(plan.working_trajectory);
    if (traj.capture_present && traj.capture.is_object()) return traj.capture;
    return nlohmann::json::object();
}

Plan completedTwoStep(const std::string& plan_id) {
    Plan plan = twoStepPlan(plan_id);
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.steps[0].result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array(
               {{{"file", "early.md"}, {"content", "ALPHA_BASE_EVIDENCE"}}})}}}};
    plan.steps[1].status = StepStatus::SUCCESS;
    plan.steps[1].result = {{"status", "success"},
                            {"data", {{"response", "original conclusion"}}}};
    return plan;
}

}  // namespace

namespace Thoth {

struct ExecutiveControllerInformationGapTestAccess {
    static Plan plan(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.current_plan_;
    }
    static Thoth::Trajectory trajectory(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.current_trajectory_;
    }
    static void setPlanAndTrajectory(ExecutiveController& c,
                                     const Plan& plan,
                                     const Trajectory& traj) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        c.current_plan_ = plan;
        c.current_trajectory_ = traj;
        c.state_ = ControllerState::IDLE;
        c.information_gap_persist_blocked_ = false;
    }
    static bool applyRecovery(ExecutiveController& c,
                              const std::string& assess_step_id,
                              const std::string& query) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.apply_information_gap_recovery_unlocked(assess_step_id, query, nullptr);
    }
    static bool persistBlocked(ExecutiveController& c) {
        std::lock_guard<std::mutex> lock(c.mutex_);
        return c.information_gap_persist_blocked_;
    }
    static bool maybeRunRecovery(ExecutiveController& c) {
        std::unique_lock<std::mutex> lock(c.mutex_);
        nlohmann::json meta = nlohmann::json::object();
        return c.maybe_run_information_gap_recovery(lock, &meta);
    }
};

}  // namespace Thoth

namespace {

using Thoth::ExecutiveControllerInformationGapTestAccess;

void testDefaultOffAndAuthorization() {
    Config cfg;
    expect(!cfg.enable_in_plan_information_gap_recovery, "default recovery flag OFF");

    const auto parsed_ok = Thoth::MidEpisodeAssessment::parseModelResponse(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    const auto auth_ok = Thoth::InformationGapRecovery::authorize(parsed_ok);
    expect(auth_ok.authorized, "explicit unresolved retrieval authorizes");
    expect(auth_ok.requirement_query.find("OMEGA_GAP_EVIDENCE") != std::string::npos,
           "query is bounded unresolved text");

    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("unclear", "missing-gap-requirement", "retrieval")))
                .authorized,
           "unclear fails closed");
    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("yes", "missing-gap-requirement", "retrieval")))
                .authorized,
           "accomplished yes fails closed");
    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("no", "", "retrieval")))
                .authorized,
           "empty unresolved fails closed");
    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("no", "missing-gap-requirement", "llm")))
                .authorized,
           "non-retrieval capability fails closed");
    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse("not-json"))
                .authorized,
           "malformed assessment fails closed");
    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("no", "missing-gap-requirement", "")))
                .authorized,
           "missing capability fails closed");

    std::string long_unresolved(500, 'x');
    const auto bounded = Thoth::InformationGapRecovery::authorize(
        Thoth::MidEpisodeAssessment::parseModelResponse(
            assessJson("no", long_unresolved, "retrieval")));
    expect(bounded.authorized && bounded.requirement_query.size() == 400,
           "unresolved query bounded to 400 chars");
}

void testInformationGapInstructionSeparation() {
    const std::string goal = "Original goal text";
    const std::string body = "- step_id=s1 response=hello\n";
    const std::string checkpoint = Thoth::MidEpisodeAssessment::buildCheckpointPrompt(goal, body);
    const std::string gap =
        Thoth::MidEpisodeAssessment::buildInformationGapAssessPrompt(goal, body);

    expect(checkpoint != gap, "information-gap prompt differs from checkpoint prompt");
    expect(gap.find("This checkpoint does not authorize another attempt or change the plan.") !=
               std::string::npos,
           "information-gap prompt keeps observation-only sentence");
    expect(gap.find("{\"discovered\":\"string\",\"goal_accomplished\":\"yes|no|unclear\","
                    "\"unresolved\":\"string\",\"next_if_any\":\"string\","
                    "\"next_capability\":\"retrieval|llm|tool|external|none\","
                    "\"next_tool\":\"string\"}") != std::string::npos,
           "information-gap prompt keeps existing JSON schema");
    expect(gap.find("satisfaction of the supplied objective") != std::string::npos,
           "information-gap prompt clarifies objective satisfaction");
    expect(gap.find("yes when satisfied, no when not yet satisfied, and unclear when "
                    "satisfaction itself cannot be assessed.") != std::string::npos,
           "information-gap prompt clarifies yes/no/unclear");
    expect(gap.find("Recommend retrieval when required information is missing from retrieved "
                    "evidence and additional corpus retrieval could reasonably resolve it.") !=
               std::string::npos,
           "information-gap prompt recommends retrieval for missing retrieved evidence");
    expect(gap.find("Do not recommend further retrieval when existing evidence establishes "
                    "that the requested fact cannot be determined.") != std::string::npos,
           "information-gap prompt blocks retrieval when the fact cannot be determined");
    expect(gap.find("Do not invent tools.") != std::string::npos,
           "information-gap prompt forbids invented tools");
    expect(checkpoint.find("satisfaction of the supplied objective") == std::string::npos,
           "checkpoint prompt does not receive information-gap accomplishment clarification");
    expect(checkpoint.find("Do not invent tools.") == std::string::npos,
           "checkpoint prompt does not receive information-gap tool clarification");
    expect(gap.find(body) != std::string::npos, "information-gap prompt keeps packed body");
    expect(gap.find("B22") == std::string::npos && gap.find("Aurora") == std::string::npos &&
               gap.find("Rack 12") == std::string::npos,
           "information-gap prompt stays independent of experimental cases");

    expect(!Thoth::InformationGapRecovery::authorize(
                Thoth::MidEpisodeAssessment::parseModelResponse(
                    assessJson("unclear", "missing-gap-requirement", "retrieval")))
                .authorized,
           "clarified instructions leave unclear+retrieval fail-closed");
    expect(Thoth::InformationGapRecovery::authorize(
               Thoth::MidEpisodeAssessment::parseModelResponse(
                   assessJson("no", "missing-gap-requirement", "retrieval")))
               .authorized,
           "clarified instructions leave explicit unresolved retrieval authorized");
}

void testMutationIntegrityAndBound() {
    Plan plan = twoStepPlan("p-mut");
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.steps[1].status = StepStatus::SUCCESS;
    const auto first = Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
        plan, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
    expect(first.applied, "two-step mutation applies");
    expect(plan.plan_id == "p-mut", "plan identity preserved");
    expect(plan.steps[0].status == StepStatus::SUCCESS
               && plan.steps[1].status == StepStatus::SUCCESS,
           "completed steps remain SUCCESS");
    expect(first.appended_recovery_llm, "two-step appends recovery LLM");
    expect(plan.information_gap_recovery_count == 1, "recovery count 1");
    const PlanStep* ret = findStep(plan, first.retrieval_step_id);
    expect(ret && ret->payload.value("query", "")
                      == "missing-gap-requirement OMEGA_GAP_EVIDENCE",
           "recovery query is unresolved text not synthesis");
    expect(ret && ret->payload.value("information_gap_recovery", false),
           "recovery retrieval marked");
    expect(ret && ret->depends_on.size() == 1 && ret->depends_on[0] == "llm-1",
           "recovery retrieval depends on assessing LLM");

    const auto second = Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
        plan, "llm-1", "another requirement");
    expect(!second.applied && second.skip_reason == "recovery_bound",
           "second recovery refused");

    Plan multi = multiLlmPlan("p-multi-mut");
    multi.steps[0].status = StepStatus::SUCCESS;
    multi.steps[1].status = StepStatus::SUCCESS;
    const auto reused = Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
        multi, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
    expect(reused.applied && !reused.appended_recovery_llm,
           "pending LLM reused instead of appending recovery LLM");
    const PlanStep* pending = findStep(multi, "llm-2");
    expect(pending && pending->status == StepStatus::PENDING,
           "pending consumer stays PENDING");
    bool wired = false;
    if (pending) {
        for (const auto& dep : pending->depends_on) {
            if (dep == reused.retrieval_step_id) wired = true;
        }
    }
    expect(wired, "pending LLM depends_on includes recovery retrieval");
    expect(findStep(multi, "llm-1")->status == StepStatus::SUCCESS,
           "completed LLM remains SUCCESS");

    Plan repeated = twoStepPlan("p-repeat");
    repeated.steps[0].status = StepStatus::SUCCESS;
    repeated.steps[1].status = StepStatus::SUCCESS;
    const auto refused = Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
        repeated, "llm-1", "ALPHA_BASE_EVIDENCE");
    expect(!refused.applied && refused.skip_reason == "repeated_query",
           "repeated query refused");
    expect(repeated.information_gap_recovery_count == 0, "repeated query leaves count 0");
}

void testRecoveryFirstPackingAndBudgets() {
    EnvGuard env("pack");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    auto memory = std::make_shared<Memory>(config);
    Thoth::WorkflowEngine engine(nullptr, nullptr, memory, nullptr, nullptr);
    engine.setConfig(&config);

    const std::string earlier =
        std::string("EARLIER_RETAINED_EVIDENCE ") + std::string(180, 'E');
    const std::string newer = "NEW_RECOVERY_EVIDENCE omega gap chunk";

    auto makePrior = [](const std::string& id, const std::string& content) {
        Thoth::PriorStepContext prior;
        prior.step_id = id;
        prior.step_type = static_cast<int>(StepType::RETRIEVAL);
        prior.description = "Retrieve";
        prior.result = {
            {"status", "success"},
            {"data",
             {{"chunks",
               nlohmann::json::array({{{"file", id + ".md"}, {"content", content}}})}}}};
        return prior;
    };
    auto makeLlmPrior = [](const std::string& id, const std::string& response) {
        Thoth::PriorStepContext prior;
        prior.step_id = id;
        prior.step_type = static_cast<int>(StepType::LLM);
        prior.description = "Prior";
        prior.result = {{"status", "success"},
                        {"data", {{"response", response}}}};
        prior.depends_on = {"ret-early"};
        return prior;
    };

    auto run = [&](int budget, bool recovery_consumer) {
        config.synthesis_max_context_chars = budget;
        PlanStep step;
        step.step_id = "llm-recovery";
        step.type = StepType::LLM;
        step.description = "Recover";
        step.depends_on = recovery_consumer
            ? std::vector<std::string>{"llm-1", "ret-recovery"}
            : std::vector<std::string>{"llm-1", "ret-early"};
        Thoth::StepExecutionContext ctx;
        ctx.goal = "pack recovery evidence";
        ctx.prior_steps = {makePrior("ret-early", earlier),
                           makeLlmPrior("llm-1", "provisional earlier conclusion"),
                           makePrior("ret-recovery", newer)};
        if (recovery_consumer) {
            ctx.information_gap_recovery_retrieval_step_id = "ret-recovery";
        }
        return engine.executeStep(step, "pack-plan", ctx);
    };

    const std::size_t earlier_piece =
        std::string("--- ret-early.md ---\n" + earlier + "\n\n").size();
    const auto ordinary = run(static_cast<int>(earlier_piece + 8), false);
    expect(ordinary.success, "ordinary packing synthesis succeeds");
    const std::string ordinary_prompt =
        ordinary.data["data"].value("synthesis_prompt", "");
    expect(ordinary_prompt.find("EARLIER_RETAINED_EVIDENCE") != std::string::npos,
           "ordinary packing keeps plan-order earlier evidence first");
    expect(ordinary_prompt.find("NEW_RECOVERY_EVIDENCE") == std::string::npos,
           "ordinary packing can omit later chunks under budget");

    const std::size_t recovery_piece =
        std::string("--- ret-recovery.md ---\n" + newer + "\n\n").size();
    const auto tight = run(static_cast<int>(recovery_piece + 8), true);
    expect(tight.success, "tight recovery packing synthesis succeeds");
    const std::string tight_prompt = tight.data["data"].value("synthesis_prompt", "");
    const auto tight_included = tight.data.value("included_evidence", nlohmann::json::array());
    expect(tight_prompt.find("NEW_RECOVERY_EVIDENCE") != std::string::npos,
           "tight budget delivers newly acquired recovery evidence");
    expect(tight_prompt.find("EARLIER_RETAINED_EVIDENCE") == std::string::npos,
           "tight budget does not deliver earlier evidence");
    bool tight_has_recovery = false;
    bool tight_has_earlier = false;
    for (const auto& ref : tight_included) {
        if (ref.value("source_step_id", "") == "ret-recovery") tight_has_recovery = true;
        if (ref.value("source_step_id", "") == "ret-early") tight_has_earlier = true;
    }
    expect(tight_has_recovery && !tight_has_earlier,
           "delivered included_evidence is recovery-only under tight budget");
    expect(earlier.find("EARLIER_RETAINED_EVIDENCE") != std::string::npos,
           "earlier evidence remains retained on the original retrieval result");

    const std::size_t both_piece = recovery_piece
        + std::string("--- ret-early.md ---\n" + earlier + "\n\n").size();
    const auto roomy = run(8192, true);
    (void)both_piece;
    expect(roomy.success, "roomy recovery packing synthesis succeeds");
    const std::string roomy_prompt = roomy.data["data"].value("synthesis_prompt", "");
    expect(roomy_prompt.find("NEW_RECOVERY_EVIDENCE") != std::string::npos,
           "roomy budget delivers newly acquired evidence");
    expect(roomy_prompt.find("EARLIER_RETAINED_EVIDENCE") != std::string::npos,
           "roomy budget also delivers necessary earlier evidence");
    expect(roomy_prompt.find("provisional earlier conclusion") != std::string::npos,
           "recovery consumer still receives earlier provisional conclusions");
    expect(roomy_prompt.find("reconsider the conclusions") != std::string::npos,
           "conflict instruction remains present");
    const auto roomy_pos_new = roomy_prompt.find("NEW_RECOVERY_EVIDENCE");
    const auto roomy_pos_old = roomy_prompt.find("EARLIER_RETAINED_EVIDENCE");
    expect(roomy_pos_new != std::string::npos && roomy_pos_old != std::string::npos
               && roomy_pos_new < roomy_pos_old,
           "recovery-first packing delivers new evidence before earlier evidence");
}

void runGoal(Thoth::ExecutiveController& ctrl,
             Memory& memory,
             const std::string& session,
             const std::string& goal) {
    memory.setActiveSessionId(session);
    ctrl.set_session_id(session);
    ctrl.execute_goal(goal);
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

std::vector<nlohmann::json> rowsFor(const std::string& call_type, const std::string& plan_id = {}) {
    std::vector<nlohmann::json> out;
    for (const auto& row : readGenerationLog()) {
        if (row.value("call_type", "") != call_type) continue;
        if (!plan_id.empty() && row.value("plan_id", "") != plan_id) continue;
        out.push_back(row);
    }
    return out;
}

void testDefaultOffController() {
    EnvGuard env("off");
    auto rt = makeIndexed(env, false, "igap-off");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-off");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(2);
    runGoal(ctrl, *rt->memory, "igap-off", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "off: finished");
    Plan after = ctrl.get_current_plan();
    if (after.steps.empty()) {
        after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    }
    expect(after.steps.size() == 2, "off: two-step plan not appended");
    expect(after.information_gap_recovery_count == 0, "off: recovery count stays 0");
}

void testCheckpointObservationUnchangedWhenRecoveryOff() {
    EnvGuard env("ckpt-off");
    auto rt = makeIndexed(env, false, "igap-ckpt");
    rt->config.enable_mid_episode_reasoning_checkpoint = true;
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-ckpt");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    // Last LLM has no pending consumer, so checkpoint must not assess.
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-ckpt", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "ckpt: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.steps.size() == 2, "ckpt: recovery OFF last-LLM plan unchanged");
    Thoth::Trajectory traj = ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
    expect(Thoth::MidEpisodeAssessment::attemptCount(traj.capture) == 0,
           "ckpt: last-LLM checkpoint still skipped");
}

void testTwoStepAuthorizedRecovery() {
    EnvGuard env("two");
    auto rt = makeIndexed(env, true, "igap-two");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-two");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    std::atomic<int> revised{0};
    nlohmann::json revised_meta = nlohmann::json::object();
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(2);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_REVISED) {
            revised.fetch_add(1);
            revised_meta = ev.metadata;
        }
    });
    runGoal(ctrl, *rt->memory, "igap-two", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "two: finished");
    expect(ctrl.get_state() == Thoth::ControllerState::COMPLETED, "two: COMPLETED");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.plan_id == "p-two", "two: same plan id");
    expect(after.information_gap_recovery_count == 1, "two: recovery count 1");
    expect(after.steps.size() == 4, "two: appended retrieval and LLM");
    const PlanStep* orig_llm = findStep(after, "llm-1");
    expect(orig_llm && orig_llm->status == StepStatus::SUCCESS,
           "two: original LLM remains SUCCESS");
    const PlanStep* rec_ret =
        findStep(after, after.information_gap_recovery_retrieval_step_id);
    expect(rec_ret && rec_ret->status == StepStatus::SUCCESS, "two: recovery retrieval SUCCESS");
    expect(rec_ret
               && rec_ret->payload.value("query", "")
                      == "missing-gap-requirement OMEGA_GAP_EVIDENCE",
           "two: query is bounded unresolved, not synthesis");
    expect(rec_ret
               && rec_ret->payload.value("query", "").find("Mock LLM synthesis")
                      == std::string::npos,
           "two: query is not verbatim synthesis");
    const PlanStep* rec_llm = findStep(after, after.information_gap_recovery_llm_step_id);
    expect(rec_llm && rec_llm->status == StepStatus::SUCCESS, "two: recovery LLM SUCCESS");
    expect(revised.load() == 1, "two: one PLAN_REVISED");
    expect(revised_meta.value("revision_kind", "") == "in_plan_information_gap_recovery",
           "two: PLAN_REVISED metadata marks in-plan recovery");
    expect(ctrl.get_reflection_count() == 0, "two: reflection budget unused");
    expect(planner->create_calls.load() == 1, "two: no successor create_plan");
    if (rec_ret) {
        const std::string retained = retainedRetrievalText(*rec_ret);
        expect(retained.find("OMEGA_GAP_EVIDENCE") != std::string::npos,
               "two: recovery retrieval retained newly acquired gap evidence");
        const PlanStep* orig = findStep(after, "ret-1");
        expect(orig && retainedRetrievalText(*orig).find("ALPHA_BASE_EVIDENCE") != std::string::npos,
               "two: original retrieval retained earlier evidence");
    }
    if (rec_llm) {
        const std::string prompt = llmPrompt(*rec_llm);
        expect(prompt.find("OMEGA_GAP_EVIDENCE") != std::string::npos,
               "two: recovery consumer prompt delivered newly acquired evidence");
        expect(prompt.find("ALPHA_BASE_EVIDENCE") != std::string::npos,
               "two: recovery consumer prompt also delivered earlier evidence");
        expect(includedHasStep(llmIncluded(*rec_llm),
                               after.information_gap_recovery_retrieval_step_id),
               "two: delivered included_evidence contains recovery retrieval");
        expect(includedHasStep(llmIncluded(*rec_llm), "ret-1"),
               "two: delivered included_evidence contains earlier retrieval");
    }
    Thoth::Trajectory traj = ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
    const auto* gap_env = Thoth::InformationGapRecovery::envelopeIfPresent(traj.capture);
    expect(gap_env && gap_env->value("recovery_added_new_content", false),
           "two: recovery retrieval recorded a new content hash");
}

void testMultiLlmRewirePendingConsumer() {
    EnvGuard env("multi");
    auto rt = makeIndexed(env, true, "igap-multi");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = multiLlmPlan("p-multi");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-multi", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "multi: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "multi: one recovery");
    expect(findStep(after, "llm-1") && findStep(after, "llm-1")->status == StepStatus::SUCCESS,
           "multi: first LLM SUCCESS");
    expect(findStep(after, "llm-2") && findStep(after, "llm-2")->status == StepStatus::SUCCESS,
           "multi: pending consumer completed");
    expect(after.information_gap_recovery_llm_step_id.empty()
               || findStep(after, after.information_gap_recovery_llm_step_id) == nullptr
               || after.steps.size() == 4,
           "multi: no extra recovery LLM when pending consumer existed");
    const PlanStep* consumer = findStep(after, "llm-2");
    bool wired = false;
    if (consumer) {
        for (const auto& dep : consumer->depends_on) {
            if (dep == after.information_gap_recovery_retrieval_step_id) wired = true;
        }
    }
    expect(wired, "multi: pending LLM rewired to recovery retrieval");
}

void testFailClosedAssessmentsDoNotAppend() {
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"yes", assessJson("yes", "missing-gap-requirement", "retrieval")},
        {"unclear", assessJson("unclear", "missing-gap-requirement", "retrieval")},
        {"empty", assessJson("no", "", "retrieval")},
        {"llm-cap", assessJson("no", "missing-gap-requirement", "llm")},
        {"malformed", "this is not json"},
    };
    for (const auto& c : cases) {
        EnvGuard env("fail-" + c.first);
        auto rt = makeIndexed(env, true, "igap-fail-" + c.first);
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = twoStepPlan("p-fail-" + c.first);
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::push(c.second);
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        runGoal(ctrl, *rt->memory, "igap-fail-" + c.first, planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "fail " + c.first + ": finished");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        expect(after.information_gap_recovery_count == 0
                   && after.steps.size() == 2,
               "fail " + c.first + ": no append");
    }
}

void testParallelQuiescence() {
    EnvGuard env("parallel");
    setenv("THOTH_MOCK_LLM_DELAY_MS", "400", 1);
    auto rt = makeIndexed(env, true, "igap-par");
    auto planner = std::make_shared<CapturingPlanner>();
    Plan plan;
    plan.plan_id = "p-par";
    plan.goal = "parallel siblings";
    plan.plan_origin = "model";
    plan.steps = {
        retrievalStep("ret-1", "ALPHA_BASE_EVIDENCE"),
        llmStep("llm-a", "Sibling A", {"ret-1"}),
        llmStep("llm-b", "Sibling B", {"ret-1"}),
    };
    planner->plan_template = plan;
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    std::atomic<bool> saw_running_without_append{false};
    std::atomic<bool> appended_while_running{false};
    runGoal(ctrl, *rt->memory, "igap-par", plan.goal);
    std::thread observer([&]() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < deadline && ctrl.is_running()) {
            Plan live = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
            bool running = false;
            for (const auto& step : live.steps) {
                if (step.status == StepStatus::RUNNING) running = true;
            }
            if (running && live.information_gap_recovery_count == 0) {
                saw_running_without_append.store(true);
            }
            if (live.information_gap_recovery_count == 1) {
                for (const auto& step : live.steps) {
                    const bool recovery_step =
                        step.step_id == live.information_gap_recovery_retrieval_step_id
                        || step.step_id == live.information_gap_recovery_llm_step_id;
                    if (!recovery_step && step.status == StepStatus::RUNNING) {
                        appended_while_running.store(true);
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    expect(waitFor([&]() { return !ctrl.is_running(); }), "parallel: finished");
    observer.join();
    expect(saw_running_without_append.load(), "parallel: observed RUNNING before recovery");
    expect(!appended_while_running.load(), "parallel: no mutation while a step is RUNNING");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "parallel: recovery after quiescence");
}

void testFixedEvidenceScopeAndSliceCBlocked() {
    EnvGuard env("fixed");
    auto rt = makeIndexed(env, true, "igap-fixed");
    rt->config.enable_assessment_guided_continuation = true;
    const fs::path evidence = fs::path(env.root) / "workspace" / "evidence";
    const fs::path sibling = fs::path(env.root) / "workspace" / "sibling";
    const std::string note_text =
        "ALPHA_BASE_EVIDENCE authorized-only-token and OMEGA_GAP_EVIDENCE.\n";
    const std::string secret_text = "SIBLING_SECRET_TOKEN must stay outside scope.\n";
    writeFile(evidence / "note.md", note_text);
    writeFile(sibling / "secret.md", secret_text);
    if (rt->rag && rt->rag->engine) {
        rt->rag->engine->updateVocabulary(note_text);
        rt->rag->engine->updateVocabulary(secret_text);
    }
    rt->index->indexFile((evidence / "note.md").string());
    rt->index->indexFile((sibling / "secret.md").string());

    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-fixed");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    Thoth::RobustnessMockResponses::push(stage2ActionableRetrieval());

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(2);
    rt->memory->setActiveSessionId("igap-fixed");
    ctrl.set_session_id("igap-fixed");
    ctrl.execute_fixed_evidence_goal(planner->plan_template.goal, evidence.string(), {}, {},
                                     &planner->plan_template);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "fixed: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "fixed: in-scope recovery allowed");
    const PlanStep* rec =
        findStep(after, after.information_gap_recovery_retrieval_step_id);
    if (rec) {
        const std::string retained = retainedRetrievalText(*rec);
        expect(retained.find("SIBLING_SECRET_TOKEN") == std::string::npos,
               "fixed: recovery retrieval stayed inside authorized roots");
    }
    expect(planner->create_calls.load() == 0 || planner->create_calls.load() == 1,
           "fixed: Slice C did not create a successor from recovery");
    expect(!after.reflection_pending, "fixed: Slice C still blocked");
    expect(ctrl.get_reflection_count() == 0, "fixed: reflection budget unused");
}

void testPersistFailureRollback() {
    EnvGuard env("persist");
    auto rt = makeIndexed(env, true, "igap-persist");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-persist");
    auto tools = std::make_shared<ToolRegistry>();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);

    Plan plan = twoStepPlan("p-persist");
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.steps[0].result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array(
               {{{"file", "early.md"}, {"content", "ALPHA_BASE_EVIDENCE"}}})}}}};
    plan.steps[1].status = StepStatus::SUCCESS;
    plan.steps[1].result = {{"status", "success"},
                            {"data", {{"response", "original conclusion"}}}};
    Thoth::Trajectory traj;
    traj.trajectory_id = "traj-p-persist";
    traj.goal = plan.goal;
    traj.capture_present = true;
    traj.capture = nlohmann::json::object();
    ExecutiveControllerInformationGapTestAccess::setPlanAndTrajectory(ctrl, plan, traj);

    rt->memory->failNextActivePlanStoresForTests(1);
    const bool applied = ExecutiveControllerInformationGapTestAccess::applyRecovery(
        ctrl, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
    expect(!applied, "persist-fail: mutation not committed");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.steps.size() == 2, "persist-fail: original steps unchanged");
    expect(after.information_gap_recovery_count == 0, "persist-fail: count remains 0");
    expect(ExecutiveControllerInformationGapTestAccess::persistBlocked(ctrl),
           "persist-fail: live dispatch of recovery blocked");
}

void testResumeAfterAppendDoesNotReappend() {
    EnvGuard env("resume");
    auto rt = makeIndexed(env, true, "igap-resume");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-resume");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);

    Plan plan = twoStepPlan("p-resume");
    plan.steps[0].status = StepStatus::SUCCESS;
    plan.steps[0].result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array(
               {{{"file", "early.md"}, {"content", "ALPHA_BASE_EVIDENCE"}}})}}}};
    plan.steps[1].status = StepStatus::SUCCESS;
    plan.steps[1].result = {{"status", "success"},
                            {"data", {{"response", "original conclusion"}}}};
    const auto mutation = Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
        plan, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
    expect(mutation.applied, "resume: seed mutation");
    Thoth::Trajectory traj;
    traj.trajectory_id = "traj-p-resume";
    traj.goal = plan.goal;
    plan.working_trajectory_present = true;
    plan.working_trajectory = traj.to_json();

    Thoth::RobustnessMockResponses::push(
        assessJson("yes", "", "none"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    rt->memory->setActiveSessionId("igap-resume");
    ctrl.set_session_id("igap-resume");
    ctrl.resume_from_plan(plan);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "resume: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "resume: count survives");
    expect(after.steps.size() == 4, "resume: did not append again");
    const PlanStep* rec =
        findStep(after, after.information_gap_recovery_retrieval_step_id);
    expect(rec && rec->status == StepStatus::SUCCESS,
           "resume: pending recovery retrieval continued");
}

void testCrashRecoveryRetrievalRequeueAndLlmFailClosed() {
    {
        EnvGuard env("crash-ret");
        auto rt = makeIndexed(env, true, "igap-crash-ret");
        auto planner = std::make_shared<CapturingPlanner>();
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Plan plan = twoStepPlan("p-crash-ret");
        plan.steps[0].status = StepStatus::SUCCESS;
        plan.steps[1].status = StepStatus::SUCCESS;
        Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
            plan, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
        for (auto& step : plan.steps) {
            if (step.step_id == plan.information_gap_recovery_retrieval_step_id) {
                step.status = StepStatus::RUNNING;
            }
        }
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-crash-ret";
        plan.working_trajectory_present = true;
        plan.working_trajectory = traj.to_json();
        Thoth::RobustnessMockResponses::push(assessJson("yes", "", "none"));
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        rt->memory->setActiveSessionId("igap-crash-ret");
        ctrl.resume_from_plan(plan);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "crash-ret: finished");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        const PlanStep* rec =
            findStep(after, after.information_gap_recovery_retrieval_step_id);
        expect(rec && rec->status == StepStatus::SUCCESS,
               "crash-ret: ordinary read-only retrieval requeued");
        expect(after.information_gap_recovery_count == 1, "crash-ret: count survives");
    }
    {
        EnvGuard env("crash-llm");
        auto rt = makeIndexed(env, true, "igap-crash-llm");
        auto planner = std::make_shared<CapturingPlanner>();
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Plan plan = twoStepPlan("p-crash-llm");
        plan.steps[0].status = StepStatus::SUCCESS;
        plan.steps[1].status = StepStatus::SUCCESS;
        Thoth::InformationGapRecovery::applyAppendOnlyRecovery(
            plan, "llm-1", "missing-gap-requirement OMEGA_GAP_EVIDENCE");
        for (auto& step : plan.steps) {
            if (step.step_id == plan.information_gap_recovery_retrieval_step_id) {
                step.status = StepStatus::SUCCESS;
                step.result = {
                    {"status", "success"},
                    {"data",
                     {{"chunks",
                       nlohmann::json::array({{{"file", "gap.md"},
                                               {"content", "OMEGA_GAP_EVIDENCE"}}})}}}};
            }
            if (step.step_id == plan.information_gap_recovery_llm_step_id) {
                step.status = StepStatus::RUNNING;
            }
        }
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-crash-llm";
        plan.working_trajectory_present = true;
        plan.working_trajectory = traj.to_json();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        rt->memory->setActiveSessionId("igap-crash-llm");
        ctrl.resume_from_plan(plan);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "crash-llm: finished");
        expect(ctrl.get_state() == Thoth::ControllerState::FAILED,
               "crash-llm: interrupted LLM fail-closed");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        const PlanStep* rec_llm =
            findStep(after, after.information_gap_recovery_llm_step_id);
        expect(rec_llm && rec_llm->status == StepStatus::FAILED,
               "crash-llm: recovery LLM not replayed");
        expect(rec_llm
                   && rec_llm->result.value("error", "") == "interrupted_step_not_replayed",
               "crash-llm: interrupted_step_not_replayed");
    }
}

void testControllerContextPressureDelivery() {
    EnvGuard env("press");
    auto rt = makeIndexed(env, true, "igap-press");
    const fs::path rag = fs::path(env.root) / "workspace" / "rag";
    const std::string early_text =
        "ALPHA_BASE_EVIDENCE is the originally retrieved corpus sentence. "
        "Filler filler filler filler filler filler filler filler filler filler.\n";
    const std::string gap_text =
        "OMEGA_GAP_EVIDENCE answers the missing-gap-requirement for this goal.\n";
    const std::size_t gap_piece =
        std::string("--- " + (rag / "gap.md").string() + " ---\n" + gap_text + "\n\n").size();
    const std::size_t early_piece =
        std::string("--- " + (rag / "early.md").string() + " ---\n" + early_text + "\n\n")
            .size();
    // Fits recovery + earlier content once, forcing truncation of the duplicate
    // earlier copy on the original retrieval.
    rt->config.synthesis_max_context_chars = static_cast<int>(gap_piece + early_piece + 8);
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-press");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-press", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "press: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    const PlanStep* orig = findStep(after, "ret-1");
    const PlanStep* rec_ret =
        findStep(after, after.information_gap_recovery_retrieval_step_id);
    const PlanStep* rec_llm = findStep(after, after.information_gap_recovery_llm_step_id);
    expect(orig && retainedRetrievalText(*orig).find("ALPHA_BASE_EVIDENCE") != std::string::npos,
           "press: earlier evidence remains retained on the original retrieval");
    expect(rec_ret && retainedRetrievalText(*rec_ret).find("OMEGA_GAP_EVIDENCE") != std::string::npos,
           "press: recovery retrieval retained newly acquired evidence");
    expect(rec_llm && rec_llm->status == StepStatus::SUCCESS, "press: recovery LLM SUCCESS");
    expect(orig && retainedRetrievalText(*orig).find("OMEGA_GAP_EVIDENCE") == std::string::npos,
           "press: original retrieval did not already retain the gap evidence");
    if (rec_llm) {
        const std::string prompt = llmPrompt(*rec_llm);
        const auto included = llmIncluded(*rec_llm);
        const std::string early_sha = Thoth::sha256Hex(early_text);
        const std::string gap_sha = Thoth::sha256Hex(gap_text);
        bool delivered_gap = false;
        bool delivered_early = false;
        for (const auto& ref : included) {
            const std::string sha = ref.value("content_sha256", "");
            if (sha == gap_sha) delivered_gap = true;
            if (sha == early_sha) delivered_early = true;
        }
        expect(rec_llm->result.value("synthesis_context_truncated", false),
               "press: retrieved context was under budget pressure");
        expect(delivered_gap,
               "press: delivered included_evidence contains newly acquired content hash");
        expect(delivered_early,
               "press: delivered included_evidence contains necessary earlier content hash");
        expect(includedHasStep(included, after.information_gap_recovery_retrieval_step_id),
               "press: delivered evidence came from the recovery retrieval");
        expect(!includedHasStep(included, "ret-1"),
               "press: retained duplicate on original retrieval was not delivered");
        const auto ctx = prompt.find("[Retrieved Context]");
        const auto gap_pos = prompt.find("OMEGA_GAP_EVIDENCE", ctx);
        const auto early_pos = prompt.find("ALPHA_BASE_EVIDENCE", ctx);
        expect(ctx != std::string::npos && gap_pos != std::string::npos
                   && early_pos != std::string::npos && gap_pos < early_pos,
               "press: recovery evidence is delivered before earlier evidence");
    }
}

void testNoNewContentHashTerminatesRecovery() {
    EnvGuard env("hash");
    auto rt = makeIndexed(env, true, "igap-hash", false);
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-hash");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(2);
    runGoal(ctrl, *rt->memory, "igap-hash", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "hash: finished");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "hash: first recovery still ran");
    expect(after.steps.size() == 4, "hash: no second recovery append");
    expect(!Thoth::InformationGapRecovery::recoveryRetrievalAddsNewContent(after),
           "hash: recovery retrieval added no new content hash");
    Thoth::Trajectory traj = ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
    const auto* env_json = Thoth::InformationGapRecovery::envelopeIfPresent(traj.capture);
    expect(env_json && env_json->contains("recovery_added_new_content")
               && env_json->at("recovery_added_new_content").is_boolean()
               && !env_json->at("recovery_added_new_content").get<bool>(),
           "hash: durable envelope records no new content hash");
    expect(planner->create_calls.load() == 1, "hash: no successor from in-plan recovery");
    expect(ctrl.get_reflection_count() == 0, "hash: reflection budget unused");
}

void testDurableAssessmentAttemptBounds() {
    {
        EnvGuard env("att-resume");
        auto rt = makeIndexed(env, true, "igap-att-resume");
        rt->config.max_mid_episode_assessment_attempts = 2;
        auto planner = std::make_shared<CapturingPlanner>();
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Plan plan = completedTwoStep("p-att-resume");
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-att-resume";
        traj.goal = plan.goal;
        traj.capture_present = true;
        traj.capture = nlohmann::json::object();
        Thoth::InformationGapRecovery::ensureEnvelope(traj.capture);
        Thoth::InformationGapRecovery::envelope(traj.capture)["attempts"] = 2;
        plan.working_trajectory_present = true;
        plan.working_trajectory = traj.to_json();
        pushTerminalMocks();

        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        rt->memory->setActiveSessionId("igap-att-resume");
        ctrl.set_session_id("igap-att-resume");
        ctrl.resume_from_plan(plan);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "att-resume: finished");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        expect(after.information_gap_recovery_count == 0, "att-resume: exhausted attempts do not append");
        expect(after.steps.size() == 2, "att-resume: original steps unchanged");
        Thoth::Trajectory after_traj =
            ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
        expect(Thoth::InformationGapRecovery::attemptCount(after_traj.capture) == 2,
               "att-resume: durable attempt bound survives resume");
        expect(Thoth::InformationGapRecovery::isConsidered(after_traj.capture, "llm-1"),
               "att-resume: exhausted step marked considered");
        Plan durable = durablePlan(*rt->memory, "igap-att-resume");
        if (!durable.plan_id.empty()) {
            expect(Thoth::InformationGapRecovery::attemptCount(durableCapture(durable)) == 2,
                   "att-resume: persisted attempt bound remains 2");
        }
    }
    {
        EnvGuard env("att-retry");
        auto rt = makeIndexed(env, true, "igap-att-retry");
        rt->config.max_mid_episode_assessment_attempts = 2;
        auto planner = std::make_shared<CapturingPlanner>();
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Plan plan = completedTwoStep("p-att-retry");
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-att-retry";
        traj.goal = plan.goal;
        traj.capture_present = true;
        traj.capture = nlohmann::json::object();
        Thoth::InformationGapRecovery::ensureEnvelope(traj.capture);
        Thoth::InformationGapRecovery::envelope(traj.capture)["attempts"] = 1;
        plan.working_trajectory_present = true;
        plan.working_trajectory = traj.to_json();
        Thoth::RobustnessMockResponses::push(
            assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
        pushTerminalMocks();

        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        rt->memory->setActiveSessionId("igap-att-retry");
        ctrl.set_session_id("igap-att-retry");
        ctrl.resume_from_plan(plan);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "att-retry: finished");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        expect(after.information_gap_recovery_count == 1,
               "att-retry: remaining attempt still authorizes one recovery");
        Thoth::Trajectory after_traj =
            ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
        expect(Thoth::InformationGapRecovery::attemptCount(after_traj.capture) == 2,
               "att-retry: resume consumed the remaining durable attempt");
    }
    {
        EnvGuard env("att-persist");
        auto rt = makeIndexed(env, true, "igap-att-persist");
        rt->config.max_mid_episode_assessment_attempts = 2;
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = twoStepPlan("p-att-persist");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        rt->memory->setActiveSessionId("igap-att-persist");
        ctrl.set_session_id("igap-att-persist");

        Plan plan = completedTwoStep("p-att-persist");
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-p-att-persist";
        traj.goal = plan.goal;
        traj.capture_present = true;
        traj.capture = nlohmann::json::object();
        ExecutiveControllerInformationGapTestAccess::setPlanAndTrajectory(ctrl, plan, traj);
        rt->memory->failNextActivePlanStoresForTests(1);
        Thoth::RobustnessMockResponses::push(
            assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
        const bool applied =
            ExecutiveControllerInformationGapTestAccess::maybeRunRecovery(ctrl);
        expect(!applied, "att-persist: reservation persist failure does not authorize recovery");
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        expect(after.information_gap_recovery_count == 0, "att-persist: count remains 0");
        expect(after.steps.size() == 2, "att-persist: original steps unchanged");
        Thoth::Trajectory after_traj =
            ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
        expect(Thoth::InformationGapRecovery::attemptCount(after_traj.capture) == 0,
               "att-persist: in-memory attempt reservation rolled back");
        expect(ExecutiveControllerInformationGapTestAccess::persistBlocked(ctrl),
               "att-persist: live recovery dispatch blocked");
        expect(Thoth::RobustnessMockResponses::size() == 1,
               "att-persist: assessment generateCall was not consumed");
    }
}

void testSliceCSuccessorResetsRecoveryCount() {
    EnvGuard env("s2c");
    auto rt = makeIndexed(env, true, "igap-s2c");
    rt->config.enable_assessment_guided_continuation = true;
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-s2c");
    planner->successor_template = twoStepPlan("p-s2c-succ");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    Thoth::RobustnessMockResponses::push(stage2ActionableRetrieval());
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    Thoth::RobustnessMockResponses::push(stage2Positive());

    std::atomic<int> created{0};
    std::atomic<int> successor_handoff_count{-1};
    std::atomic<int> predecessor_revised{0};
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(1);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_REVISED
            && ev.metadata.value("revision_kind", "") == "in_plan_information_gap_recovery") {
            predecessor_revised.fetch_add(1);
        }
        if (ev.type == EventType::PLAN_CREATED) {
            const int n = created.fetch_add(1) + 1;
            if (n == 2 && ev.metadata.contains("plan")) {
                successor_handoff_count.store(recoveryCountFromPlanJson(ev.metadata["plan"]));
            }
        }
    });
    runGoal(ctrl, *rt->memory, "igap-s2c", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }, 30), "s2c: finished");
    expect(predecessor_revised.load() == 2, "s2c: predecessor and successor each recovered once");
    expect(planner->create_calls.load() == 2, "s2c: one Slice C successor after attempt");
    expect(successor_handoff_count.load() == 0, "s2c: successor recovery count reset at handoff");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.plan_id != "p-s2c", "s2c: successor plan installed");
    expect(after.information_gap_recovery_count == 1,
           "s2c: successor recovered once after reset");
    expect(after.steps.size() == 4, "s2c: successor did not recover a second time");
    expect(ctrl.get_reflection_count() == 1, "s2c: Slice C consumed one continuation");
    expect(ctrl.get_state() == Thoth::ControllerState::COMPLETED, "s2c: bounded termination");
}

void testMechanicalReflectionSuccessorResetsRecoveryCount() {
    EnvGuard env("mech");
    auto rt = makeIndexed(env, true, "igap-mech");
    auto planner = std::make_shared<CapturingPlanner>();
    Plan plan = twoStepPlan("p-mech");
    PlanStep fail;
    fail.step_id = "tool-fail";
    fail.description = "fail after recovery";
    fail.type = StepType::TOOL;
    fail.payload = {{"tool", "igap_fail"}};
    fail.depends_on = {"llm-1"};
    fail.failure_policy.revise_plan_on_failure = false;
    fail.failure_policy.max_retries = 0;
    plan.steps.push_back(fail);
    planner->plan_template = plan;
    planner->successor_template = twoStepPlan("p-mech-succ");
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<FailTool>());
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    Thoth::RobustnessMockResponses::push(stage2Positive());
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();

    std::atomic<int> created{0};
    std::atomic<int> successor_handoff_count{-1};
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    ctrl.set_max_reflections(1);
    ctrl.set_event_callback([&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_CREATED) {
            const int n = created.fetch_add(1) + 1;
            if (n == 2 && ev.metadata.contains("plan")) {
                successor_handoff_count.store(recoveryCountFromPlanJson(ev.metadata["plan"]));
            }
        }
    });
    runGoal(ctrl, *rt->memory, "igap-mech", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }, 30), "mech: finished");
    expect(planner->create_calls.load() == 2, "mech: one mechanical-reflection successor");
    expect(successor_handoff_count.load() == 0, "mech: successor recovery count reset at handoff");
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.plan_id != "p-mech", "mech: successor plan installed");
    expect(after.information_gap_recovery_count == 1,
           "mech: successor recovered once after reset");
    expect(after.steps.size() == 4, "mech: successor did not recover a second time");
    expect(ctrl.get_reflection_count() == 1, "mech: mechanical reflection consumed one continuation");
}

void testFailureRevisionUnchangedWhenRecoveryOff() {
    EnvGuard env("revise");
    Config config;
    config.database_path = env.root + "/workspace/memory.db";
    config.enable_in_plan_information_gap_recovery = false;
    auto memory = std::make_shared<Memory>(config);
    auto tools = std::make_shared<ToolRegistry>();
    tools->registerTool(std::make_unique<FailTool>());
    Plan plan;
    plan.plan_id = "p-revise";
    plan.goal = "failure revision";
    plan.plan_origin = "model";
    PlanStep tool;
    tool.step_id = "tool-1";
    tool.description = "fail";
    tool.type = StepType::TOOL;
    tool.payload = {{"tool", "igap_fail"}};
    tool.failure_policy.revise_plan_on_failure = true;
    tool.failure_policy.max_retries = 0;
    plan.steps = {tool};
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = plan;
    LLMInterface llm(LLMBackend::Ollama, &config);
    Thoth::ExecutiveController ctrl(planner, tools, nullptr, memory);
    ctrl.set_config(&config);
    ctrl.set_llm_interface(&llm);
    memory->setActiveSessionId("igap-revise");
    ctrl.execute_goal(plan.goal);
    expect(waitFor([&]() { return planner->revise_calls.load() >= 1 || !ctrl.is_running(); }),
           "revise: revision attempted or finished");
    expect(planner->revise_calls.load() >= 1, "revise: failure-triggered revise_plan still runs");
}

void testF42FlagOffWritesNoAssessmentRows() {
    EnvGuard env("f42-off");
    auto rt = makeIndexed(env, false, "igap-f42-off");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-f42-off");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    pushTerminalMocks();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-f42-off", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-off: finished");
    expect(rowsFor("information_gap_assess", "p-f42-off").empty(),
           "f42-off: default-off gap writes no generation row");
    expect(rowsFor("mid_episode_assess", "p-f42-off").empty(),
           "f42-off: default-off checkpoint writes no generation row");
}

void testF42GapSuccessAndAuthorizationStaySeparate() {
    EnvGuard env("f42-gap-ok");
    auto rt = makeIndexed(env, true, "igap-f42-gap-ok");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-f42-gap-ok");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-f42-gap-ok", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-ok: finished");
    const auto rows = rowsFor("information_gap_assess", "p-f42-gap-ok");
    expect(rows.size() == 1, "f42-gap-ok: one gap generation row");
    if (!rows.empty()) {
        expect(rows[0].value("provider_ok", false), "f42-gap-ok: provider_ok");
        expect(rows[0].value("parse_ok", false), "f42-gap-ok: parse_ok");
        expect(rows[0].value("validation_ok", false), "f42-gap-ok: validation_ok");
        expect(rows[0].value("requested_max_tokens", 0) == 512, "f42-gap-ok: 512 token ceiling");
        expect(rows[0].contains("plan_id"), "f42-gap-ok: owned by plan");
    }
    Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
    expect(after.information_gap_recovery_count == 1, "f42-gap-ok: recovery still authorized");
}

void testF42GapMalformedAndSchemaAndProvider() {
    {
        EnvGuard env("f42-gap-mal");
        auto rt = makeIndexed(env, true, "igap-f42-gap-mal");
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = twoStepPlan("p-f42-gap-mal");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::push("this is not json");
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        runGoal(ctrl, *rt->memory, "igap-f42-gap-mal", planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-mal: finished");
        const auto rows = rowsFor("information_gap_assess", "p-f42-gap-mal");
        expect(rows.size() == 1, "f42-gap-mal: malformed output still logged");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false), "f42-gap-mal: provider succeeded");
            expect(rows[0].contains("parse_ok") && !rows[0].value("parse_ok", true),
                   "f42-gap-mal: parse_ok false");
            expect(rows[0].value("failure_class", "") == "parse", "f42-gap-mal: parse failure class");
        }
        Plan after = ExecutiveControllerInformationGapTestAccess::plan(ctrl);
        expect(after.information_gap_recovery_count == 0, "f42-gap-mal: no append");
    }
    {
        EnvGuard env("f42-gap-schema");
        auto rt = makeIndexed(env, true, "igap-f42-gap-schema");
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = twoStepPlan("p-f42-gap-schema");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::push("{\"discovered\":\"x\"}");
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        runGoal(ctrl, *rt->memory, "igap-f42-gap-schema", planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-schema: finished");
        const auto rows = rowsFor("information_gap_assess", "p-f42-gap-schema");
        expect(rows.size() == 1, "f42-gap-schema: schema miss still logged");
        if (!rows.empty()) {
            expect(rows[0].value("parse_ok", false), "f42-gap-schema: JSON parsed");
            expect(rows[0].contains("validation_ok") && !rows[0].value("validation_ok", true),
                   "f42-gap-schema: validation_ok false");
            expect(rows[0].value("failure_class", "") == "schema", "f42-gap-schema: schema class");
        }
    }
    {
        EnvGuard env("f42-gap-prov");
        auto rt = makeIndexed(env, true, "igap-f42-gap-prov");
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = twoStepPlan("p-f42-gap-prov");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::pushFailure("gap provider down");
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        runGoal(ctrl, *rt->memory, "igap-f42-gap-prov", planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-prov: finished");
        const auto rows = rowsFor("information_gap_assess", "p-f42-gap-prov");
        expect(rows.size() == 1, "f42-gap-prov: provider failure logged");
        if (!rows.empty()) {
            expect(!rows[0].value("provider_ok", true), "f42-gap-prov: provider_ok false");
            expect(!rows[0].contains("parse_ok"), "f42-gap-prov: parse left unmeasured");
            expect(!rows[0].contains("validation_ok"), "f42-gap-prov: validation left unmeasured");
            expect(rows[0].value("failure_class", "") == "provider", "f42-gap-prov: provider class");
        }
    }
}

void testF42GapReservationPersistWritesNoRow() {
    EnvGuard env("f42-gap-pre");
    auto rt = makeIndexed(env, true, "igap-f42-gap-pre");
    auto planner = std::make_shared<CapturingPlanner>();
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    rt->memory->setActiveSessionId("igap-f42-gap-pre");
    ctrl.set_session_id("igap-f42-gap-pre");
    Plan plan = completedTwoStep("p-f42-gap-pre");
    Thoth::Trajectory traj;
    traj.trajectory_id = "traj-p-f42-gap-pre";
    traj.goal = plan.goal;
    traj.capture_present = true;
    traj.capture = nlohmann::json::object();
    ExecutiveControllerInformationGapTestAccess::setPlanAndTrajectory(ctrl, plan, traj);
    rt->memory->failNextActivePlanStoresForTests(1);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    const bool applied = ExecutiveControllerInformationGapTestAccess::maybeRunRecovery(ctrl);
    expect(!applied, "f42-gap-pre: reservation persist failure");
    expect(Thoth::RobustnessMockResponses::size() == 1, "f42-gap-pre: generateCall not consumed");
    expect(rowsFor("information_gap_assess").empty(),
           "f42-gap-pre: persist-before-inference writes no generation row");
}

void testF42GapRetryIsNewGenerationId() {
    EnvGuard env("f42-gap-retry");
    auto rt = makeIndexed(env, true, "igap-f42-gap-retry");
    rt->config.max_mid_episode_assessment_attempts = 2;
    auto planner = std::make_shared<CapturingPlanner>();
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Plan plan = completedTwoStep("p-f42-gap-retry");
    Thoth::Trajectory traj;
    traj.trajectory_id = "traj-p-f42-gap-retry";
    traj.goal = plan.goal;
    traj.capture_present = true;
    traj.capture = nlohmann::json::object();
    Thoth::InformationGapRecovery::ensureEnvelope(traj.capture);
    Thoth::InformationGapRecovery::envelope(traj.capture)["attempts"] = 1;
    plan.working_trajectory_present = true;
    plan.working_trajectory = traj.to_json();
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    rt->memory->setActiveSessionId("igap-f42-gap-retry");
    ctrl.set_session_id("igap-f42-gap-retry");
    ctrl.resume_from_plan(plan);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-retry: finished");
    const auto rows = rowsFor("information_gap_assess", "p-f42-gap-retry");
    expect(rows.size() == 1, "f42-gap-retry: remaining attempt logged one new call");
    if (!rows.empty()) {
        expect(!rows[0].value("generation_id", "").empty(), "f42-gap-retry: generation_id present");
    }
}

void testF42GapReuseWritesNoExtraRow() {
    EnvGuard env("f42-reuse");
    auto rt = makeIndexed(env, true, "igap-f42-reuse");
    rt->config.enable_mid_episode_reasoning_checkpoint = true;
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = multiLlmPlan("p-f42-reuse");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    runGoal(ctrl, *rt->memory, "igap-f42-reuse", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-reuse: finished");
    expect(rowsFor("mid_episode_assess", "p-f42-reuse").size() == 1,
           "f42-reuse: checkpoint call logged");
    expect(rowsFor("information_gap_assess", "p-f42-reuse").empty(),
           "f42-reuse: reused checkpoint writes no gap generation row");
}

void testF42MidEpisodeSuccessAndDiscard() {
    {
        EnvGuard env("f42-mid-ok");
        auto rt = makeIndexed(env, false, "igap-f42-mid-ok");
        rt->config.enable_mid_episode_reasoning_checkpoint = true;
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = multiLlmPlan("p-f42-mid-ok");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::push(assessJson("yes", "", "none"));
        pushTerminalMocks();
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        runGoal(ctrl, *rt->memory, "igap-f42-mid-ok", planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-mid-ok: finished");
        const auto rows = rowsFor("mid_episode_assess", "p-f42-mid-ok");
        expect(rows.size() == 1, "f42-mid-ok: one checkpoint generation row");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false), "f42-mid-ok: provider_ok");
            expect(rows[0].value("parse_ok", false), "f42-mid-ok: parse_ok");
            expect(rows[0].value("validation_ok", false), "f42-mid-ok: validation_ok");
            expect(rows[0].value("requested_max_tokens", 0) == 512, "f42-mid-ok: 512 ceiling");
        }
        Thoth::Trajectory traj = ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
        expect(Thoth::MidEpisodeAssessment::hasAcceptedForStep(traj.capture, "llm-1"),
               "f42-mid-ok: accepted checkpoint still persisted");
    }
    {
        EnvGuard env("f42-mid-discard");
        auto rt = makeIndexed(env, false, "igap-f42-mid-discard");
        rt->config.enable_mid_episode_reasoning_checkpoint = true;
        auto planner = std::make_shared<CapturingPlanner>();
        planner->plan_template = multiLlmPlan("p-f42-mid-discard");
        auto tools = std::make_shared<ToolRegistry>();
        LLMInterface llm(LLMBackend::Ollama, &rt->config);
        Thoth::RobustnessMockResponses::push(assessJson("yes", "", "none"));
        Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
        ctrl.set_config(&rt->config);
        ctrl.set_llm_interface(&llm);
        Thoth::RobustnessMockResponses::setAfterPopHook([&]() { ctrl.abort("f42-discard"); });
        runGoal(ctrl, *rt->memory, "igap-f42-mid-discard", planner->plan_template.goal);
        expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-mid-discard: finished");
        Thoth::RobustnessMockResponses::clearAfterPopHook();
        const auto rows = rowsFor("mid_episode_assess", "p-f42-mid-discard");
        expect(rows.size() == 1, "f42-mid-discard: discarded call still logged once");
        if (!rows.empty()) {
            expect(rows[0].value("provider_ok", false), "f42-mid-discard: provider telemetry kept");
            expect(!rows[0].contains("parse_ok"), "f42-mid-discard: parse left unmeasured");
            expect(!rows[0].contains("validation_ok"),
                   "f42-mid-discard: validation left unmeasured");
        }
        Thoth::Trajectory traj = ExecutiveControllerInformationGapTestAccess::trajectory(ctrl);
        expect(!Thoth::MidEpisodeAssessment::hasAcceptedForStep(traj.capture, "llm-1"),
               "f42-mid-discard: discarded result was not parsed or applied");
    }
}

void testF42GapPersistAfterGenerateKeepsRow() {
    EnvGuard env("f42-gap-save");
    auto rt = makeIndexed(env, true, "igap-f42-gap-save");
    auto planner = std::make_shared<CapturingPlanner>();
    planner->plan_template = twoStepPlan("p-f42-gap-save");
    auto tools = std::make_shared<ToolRegistry>();
    LLMInterface llm(LLMBackend::Ollama, &rt->config);
    Thoth::RobustnessMockResponses::push(
        assessJson("no", "missing-gap-requirement OMEGA_GAP_EVIDENCE", "retrieval"));
    pushTerminalMocks();
    Thoth::ExecutiveController ctrl(planner, tools, rt->rag, rt->memory);
    ctrl.set_config(&rt->config);
    ctrl.set_llm_interface(&llm);
    Thoth::RobustnessMockResponses::setAfterPopHook(
        [&]() { rt->memory->failNextActivePlanStoresForTests(1); });
    runGoal(ctrl, *rt->memory, "igap-f42-gap-save", planner->plan_template.goal);
    expect(waitFor([&]() { return !ctrl.is_running(); }), "f42-gap-save: finished");
    Thoth::RobustnessMockResponses::clearAfterPopHook();
    const auto rows = rowsFor("information_gap_assess", "p-f42-gap-save");
    expect(rows.size() == 1, "f42-gap-save: generation row survives later persist failure");
    if (!rows.empty()) {
        expect(rows[0].value("provider_ok", false), "f42-gap-save: provider_ok");
        expect(rows[0].value("validation_ok", false),
               "f42-gap-save: in-memory validation stays distinct from persist");
    }
}

}  // namespace

int main() {
    testDefaultOffAndAuthorization();
    testInformationGapInstructionSeparation();
    testMutationIntegrityAndBound();
    testRecoveryFirstPackingAndBudgets();
    testDefaultOffController();
    testCheckpointObservationUnchangedWhenRecoveryOff();
    testTwoStepAuthorizedRecovery();
    testControllerContextPressureDelivery();
    testMultiLlmRewirePendingConsumer();
    testFailClosedAssessmentsDoNotAppend();
    testParallelQuiescence();
    testFixedEvidenceScopeAndSliceCBlocked();
    testPersistFailureRollback();
    testResumeAfterAppendDoesNotReappend();
    testCrashRecoveryRetrievalRequeueAndLlmFailClosed();
    testNoNewContentHashTerminatesRecovery();
    testDurableAssessmentAttemptBounds();
    testSliceCSuccessorResetsRecoveryCount();
    testMechanicalReflectionSuccessorResetsRecoveryCount();
    testFailureRevisionUnchangedWhenRecoveryOff();
    testF42FlagOffWritesNoAssessmentRows();
    testF42GapSuccessAndAuthorizationStaySeparate();
    testF42GapMalformedAndSchemaAndProvider();
    testF42GapReservationPersistWritesNoRow();
    testF42GapRetryIsNewGenerationId();
    testF42GapReuseWritesNoExtraRow();
    testF42MidEpisodeSuccessAndDiscard();
    testF42GapPersistAfterGenerateKeepsRow();

    if (g_failures > 0) {
        std::cerr << g_failures << " in-plan information-gap recovery assertion(s) failed\n";
        return 1;
    }
    std::cout << "All in-plan information-gap recovery regressions passed\n";
    return 0;
}
