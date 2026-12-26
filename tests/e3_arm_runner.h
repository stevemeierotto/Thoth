/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3 v1.0 isolated OFF/SHAM/ON experimental runner.
 * Research harness only. ON uses production LLMPlanner strategy selection
 * and injection. SHAM is inserted only by this harness. No live generation.
 *
 * Locked rules: docs/E3_PROTOCOL.md §§9–10.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#pragma once

#include "e3_scr_scorer.h"
#include "e3_strategy_transfer.h"
#include "config.h"
#include "embedding_engine.h"
#include "experience_capture.h"
#include "generation_call.h"
#include "grag_scorer.h"
#include "index_manager.h"
#include "inference_client.h"
#include "json.hpp"
#include "llm_interface.h"
#include "llm_planner.h"
#include "memory.h"
#include "mock_inference_client.h"
#include "planner_injection_config.h"
#include "prompt_factory.h"
#include "rag.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace Thoth {
namespace E3 {

inline constexpr const char* kShamMarker = "[E3 HARNESS SHAM BLOCK]";
inline constexpr const char* kOnStrategyMarker = "[RELEVANT STRATEGY";
inline constexpr const char* kSuccessfulPatternText = "Successful pattern detected";

enum class Arm {
    Off,
    Sham,
    On
};

enum class CaseStatus {
    Complete,
    ParseFailure,
    Fallback,
    DeliveryFailure,
    IsolationBreach,
    IsolationRejected
};

struct ScriptedInferenceClient final : public InferenceClient {
    std::vector<std::string> prompts;
    std::vector<std::string> responses;
    std::size_t next = 0;

    InferenceGenerateResult generate(const InferenceGenerateRequest& request) override {
        prompts.push_back(request.prompt);
        InferenceGenerateResult result;
        result.ok = true;
        result.finish_reason = "stop";
        if (next < responses.size()) {
            result.text = responses[next++];
        } else {
            result.ok = false;
            result.error = "E3 scripted inference exhausted";
        }
        return result;
    }

    InferenceGenerateResult generateChat(const InferenceChatRequest& request) override {
        return generate(chatRequestAsGenerateRequest(request));
    }

    InferenceEmbedResult embed(const InferenceEmbedRequest&) override {
        InferenceEmbedResult result;
        result.ok = false;
        result.error = "E3 scripted client does not embed";
        return result;
    }

    InferenceHealthResult health() override {
        InferenceHealthResult result;
        result.reachable = true;
        return result;
    }

    std::string backendName() const override { return "e3-scripted"; }
};

struct ArmCaseResult {
    Arm arm = Arm::Off;
    CaseStatus status = CaseStatus::IsolationRejected;
    std::string reason;
    std::string goal;
    std::string first_prompt;
    std::string first_response;
    std::optional<Plan> first_plan;
    Score score;
    std::string plan_id;
    std::string session_id;
    bool parse_failure = false;
    bool fallback = false;
    bool strategy_record_present = false;
    bool strategy_injection = false;
    bool experience_dropped = false;
    bool trajectory_injection = false;
    bool plan_reuse = false;
    bool synthesis_injection_enabled = false;
    bool sham_delivered = false;
    bool on_delivered = false;
    int on_strategy_tokens = 0;
    int sham_tokens = 0;
    int token_mismatch = 0;
    std::string token_count_method = "e3-ci-alnum";
};

inline const char* armName(Arm arm) {
    switch (arm) {
        case Arm::Off: return "OFF";
        case Arm::Sham: return "SHAM";
        case Arm::On: return "ON";
    }
    return "OFF";
}

inline const char* caseStatusName(CaseStatus status) {
    switch (status) {
        case CaseStatus::Complete: return "complete";
        case CaseStatus::ParseFailure: return "parse_failure";
        case CaseStatus::Fallback: return "fallback";
        case CaseStatus::DeliveryFailure: return "delivery_failure";
        case CaseStatus::IsolationBreach: return "isolation_breach";
        case CaseStatus::IsolationRejected: return "isolation_rejected";
    }
    return "isolation_rejected";
}

inline bool envIsOn(const char* key) {
    const char* value = std::getenv(key);
    if (value == nullptr || value[0] == '\0') {
        return false;
    }
    const std::string flag(value);
    return flag == "on" || flag == "sham" || flag == "1" || flag == "true";
}

inline int countAlnumTokens(const std::string& text) {
    int count = 0;
    bool in_token = false;
    for (unsigned char ch : text) {
        if (std::isalnum(ch)) {
            if (!in_token) {
                ++count;
                in_token = true;
            }
        } else {
            in_token = false;
        }
    }
    return count;
}

inline std::string extractAfterGoal(const std::string& prompt) {
    const auto goal = prompt.find("Goal:");
    if (goal == std::string::npos) {
        return {};
    }
    const auto line_end = prompt.find('\n', goal);
    if (line_end == std::string::npos) {
        return {};
    }
    return prompt.substr(line_end + 1);
}

inline std::string extractOnStrategyBlock(const std::string& prompt) {
    const auto start = prompt.find(kOnStrategyMarker);
    if (start == std::string::npos) {
        return {};
    }
    return prompt.substr(start);
}

inline std::string makeInertShamBlock(int target_tokens) {
    std::ostringstream oss;
    oss << kShamMarker << "\n"
        << "- Note: inert experimental filler with no strategy content.\n"
        << "- Tokens:";
    int tokens = countAlnumTokens(oss.str());
    while (tokens < target_tokens) {
        oss << " filler";
        ++tokens;
    }
    oss << "\n";
    return oss.str();
}

inline std::string validTwoStepPlanJson() {
    return R"({"plan":[{"step_id":"retrieve-context","step_type":"RETRIEVAL","description":"Retrieve relevant corpus context","payload":{"query":"e3 fixture","top_k":5}},{"step_id":"synthesize","step_type":"LLM","description":"Summarize findings","depends_on":["retrieve-context"],"payload":{}}]})";
}

inline bool promptHasTrajectoryOrReuse(const std::string& prompt) {
    return prompt.find("PAST EXPERIENCE") != std::string::npos
        || prompt.find("RELEVANT PAST APPROACHES") != std::string::npos
        || prompt.find("Prior synthesis") != std::string::npos;
}

inline std::optional<nlohmann::json> lastPlannerAssembly(
    const std::filesystem::path& workspace,
    const std::string& goal = {}) {
    const auto path = workspace / "app_log.jsonl";
    std::ifstream in(path);
    if (!in) {
        const char* isolated = std::getenv("THOTH_WORKSPACE_PATH");
        if (isolated == nullptr) {
            return std::nullopt;
        }
        in.open(std::filesystem::path(isolated) / "app_log.jsonl");
        if (!in) {
            return std::nullopt;
        }
    }
    std::optional<nlohmann::json> last;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        try {
            const auto parsed = nlohmann::json::parse(line);
            const bool assembly = parsed.value("event", "") == "PLANNER_CONTEXT_ASSEMBLY"
                || parsed.value("action", "") == "PLANNER_CONTEXT_ASSEMBLY"
                || parsed.value("event_type", "") == "PLANNER_CONTEXT_ASSEMBLY"
                || parsed.value("event_name", "") == "PLANNER_CONTEXT_ASSEMBLY"
                || (parsed.contains("metadata") && parsed["metadata"].is_object()
                    && parsed["metadata"].contains("strategy_injection"));
            if (!assembly) {
                continue;
            }
            if (!goal.empty()) {
                std::string recorded_goal;
                if (parsed.contains("metadata") && parsed["metadata"].is_object()) {
                    recorded_goal = parsed["metadata"].value("goal", "");
                }
                if (recorded_goal.empty()) {
                    recorded_goal = parsed.value("goal", "");
                }
                if (!recorded_goal.empty() && recorded_goal != goal) {
                    continue;
                }
            }
            last = parsed;
        } catch (const nlohmann::json::exception&) {
        }
    }
    return last;
}

inline bool assemblyFlag(const nlohmann::json& entry, const char* key, bool fallback) {
    if (entry.contains(key) && entry[key].is_boolean()) {
        return entry[key].get<bool>();
    }
    if (entry.contains("metadata") && entry["metadata"].is_object()
        && entry["metadata"].contains(key) && entry["metadata"][key].is_boolean()) {
        return entry["metadata"][key].get<bool>();
    }
    return fallback;
}

class ArmRuntime {
public:
    ArmRuntime(std::filesystem::path workspace, std::vector<std::string> responses)
        : workspace_(std::move(workspace)), responses_(std::move(responses)) {}

    bool open() {
        if (!isolatedWorkspaceAllowed(workspace_)) {
            return false;
        }
        std::filesystem::create_directories(workspace_);
        config_.database_path = (workspace_ / "memory.db").string();
        config_.llm_model = "e3-scripted";
        memory_ = std::make_shared<Memory>(config_);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        engine_ = engine.get();
        index_ = std::make_unique<IndexManager>(engine_);
        rag_ = std::make_shared<RAGPipeline>(std::move(engine), index_.get(), &config_, memory_.get());
        prompts_ = std::make_shared<PromptFactory>(*memory_, *rag_);
        llm_ = std::make_unique<LLMInterface>(LLMBackend::Ollama, &config_);
        auto client = std::make_unique<ScriptedInferenceClient>();
        client_ = client.get();
        client_->responses = responses_;
        llm_->setInferenceClientForTests(std::move(client));
        planner_ = std::make_shared<LLMPlanner>(memory_, rag_, prompts_, llm_.get());
        planner_->setConfig(&config_);
        return true;
    }

    Memory& memory() { return *memory_; }
    EmbeddingEngine& engine() { return *engine_; }
    PromptFactory& prompts() { return *prompts_; }
    LLMInterface& llm() { return *llm_; }
    LLMPlanner& planner() { return *planner_; }
    ScriptedInferenceClient& client() { return *client_; }
    const std::filesystem::path& workspace() const { return workspace_; }

    void primeVocabulary(const std::string& goal, const std::string& strategy_text) {
        engine_->updateVocabulary(goal);
        if (!strategy_text.empty()) {
            engine_->updateVocabulary(strategy_text);
        }
    }

private:
    std::filesystem::path workspace_;
    std::vector<std::string> responses_;
    Config config_;
    std::shared_ptr<Memory> memory_;
    EmbeddingEngine* engine_ = nullptr;
    std::unique_ptr<IndexManager> index_;
    std::shared_ptr<RAGPipeline> rag_;
    std::shared_ptr<PromptFactory> prompts_;
    std::unique_ptr<LLMInterface> llm_;
    ScriptedInferenceClient* client_ = nullptr;
    std::shared_ptr<LLMPlanner> planner_;
};

inline void fillIsolationFlags(ArmCaseResult& result, Memory& memory, const std::string& prompt) {
    result.strategy_record_present = !memory.getAllStrategies().empty();
    result.trajectory_injection = !memory.getAllTrajectories().empty()
        || prompt.find("PAST EXPERIENCE") != std::string::npos;
    result.plan_reuse = prompt.find("RELEVANT PAST APPROACHES") != std::string::npos
        || !memory.getAllPastPlans().empty();
    result.synthesis_injection_enabled = envIsOn("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
    if (promptHasTrajectoryOrReuse(prompt)) {
        result.trajectory_injection = result.trajectory_injection
            || prompt.find("PAST EXPERIENCE") != std::string::npos
            || prompt.find("Prior synthesis") != std::string::npos;
        result.plan_reuse = result.plan_reuse
            || prompt.find("RELEVANT PAST APPROACHES") != std::string::npos;
    }
}

inline void applyAssemblyAudit(ArmCaseResult& result, const std::filesystem::path& workspace) {
    const auto assembly = lastPlannerAssembly(workspace, result.goal);
    if (!assembly.has_value()) {
        return;
    }
    result.strategy_injection = assemblyFlag(*assembly, "strategy_injection", result.strategy_injection);
    result.experience_dropped = assemblyFlag(*assembly, "experience_dropped", result.experience_dropped);
    if (assemblyFlag(*assembly, "trajectory_injection", false)) {
        result.trajectory_injection = true;
    }
    if (assemblyFlag(*assembly, "plan_reuse_in_goal", false)) {
        result.plan_reuse = true;
    }
}

inline void scoreFirstPlan(ArmCaseResult& result) {
    const auto pattern = parsePatternJson(kFrozenPatternJson).value_or(std::vector<std::string>{});
    if (!result.first_plan.has_value()) {
        result.score = scoreParseFailure(pattern);
        result.status = CaseStatus::ParseFailure;
        result.reason = "first generated plan failed parse or validation";
        return;
    }
    result.first_plan->plan_origin = "model";
    result.score = scoreGeneratedPlan(*result.first_plan, pattern);
}

inline CaseStatus classifyArm(ArmCaseResult& result) {
    if (result.synthesis_injection_enabled || result.trajectory_injection || result.plan_reuse) {
        result.reason = "trajectory injection, plan reuse, or synthesis injection was present";
        return CaseStatus::IsolationBreach;
    }
    if (result.arm == Arm::Off) {
        if (result.strategy_record_present
            || result.first_prompt.find(kOnStrategyMarker) != std::string::npos
            || result.first_prompt.find(kShamMarker) != std::string::npos
            || result.strategy_injection) {
            result.reason = "OFF delivered strategy or SHAM content";
            return CaseStatus::DeliveryFailure;
        }
    } else if (result.arm == Arm::Sham) {
        result.sham_delivered = result.first_prompt.find(kShamMarker) != std::string::npos;
        const std::string experience = extractAfterGoal(result.first_prompt);
        if (result.strategy_record_present || result.strategy_injection
            || experience.find(kOnStrategyMarker) != std::string::npos
            || experience.find(kSuccessfulPatternText) != std::string::npos) {
            result.reason = "SHAM contained a strategy record or strategy delivery";
            return CaseStatus::IsolationBreach;
        }
        if (!result.sham_delivered) {
            result.reason = "SHAM inert block was not delivered";
            return CaseStatus::DeliveryFailure;
        }
        if (experience.find(kFrozenPatternJson) != std::string::npos) {
            result.reason = "SHAM contained the frozen strategy pattern";
            return CaseStatus::IsolationBreach;
        }
    } else {
        const bool prompt_has_strategy =
            result.first_prompt.find(kOnStrategyMarker) != std::string::npos;
        result.on_delivered = result.strategy_injection && !result.experience_dropped
            && prompt_has_strategy;
        if (!result.strategy_record_present || !result.on_delivered) {
            result.reason = "ON failed strategy delivery after the 0.40 gate";
            return CaseStatus::DeliveryFailure;
        }
        if (result.first_prompt.find(kShamMarker) != std::string::npos) {
            result.reason = "ON prompt contained the SHAM block";
            return CaseStatus::IsolationBreach;
        }
    }
    if (!result.first_plan.has_value()) {
        return CaseStatus::ParseFailure;
    }
    return CaseStatus::Complete;
}

inline ArmCaseResult runOffOrOnCase(Arm arm,
                                    const std::filesystem::path& workspace,
                                    const std::string& goal,
                                    const std::optional<Memory::CognateStrategyRecord>& strategy,
                                    const std::vector<std::string>& responses) {
    ArmCaseResult result;
    result.arm = arm;
    result.goal = goal;
    setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "off", 1);
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    unsetenv("THOTH_TEST_SUITE_DEV");
    unsetenv("THOTH_MOCK_LLM_UNAVAILABLE");

    ArmRuntime runtime(workspace, responses);
    if (!runtime.open()) {
        result.status = CaseStatus::IsolationRejected;
        result.reason = "arm workspace is not isolated";
        return result;
    }
    if (strategy.has_value()) {
        if (!copyStrategyRecordOnly(*strategy, runtime.memory())) {
            result.status = CaseStatus::DeliveryFailure;
            result.reason = "failed to copy strategy into the arm workspace";
            return result;
        }
        runtime.primeVocabulary(goal, strategyEmbedText(*strategy));
    } else if (arm == Arm::On) {
        result.status = CaseStatus::DeliveryFailure;
        result.reason = "ON workspace is missing the copied strategy";
        return result;
    } else {
        runtime.primeVocabulary(goal, {});
    }

    const Plan planned = runtime.planner().create_plan(goal);
    result.plan_id = planned.plan_id;
    result.fallback = planned.plan_origin == "fallback";
    if (!runtime.client().prompts.empty()) {
        result.first_prompt = runtime.client().prompts.front();
    }
    if (!runtime.client().responses.empty()) {
        result.first_response = runtime.client().responses.front();
        const auto assessment = assessGeneratedPlan(
            result.first_response, planned.plan_id, goal, ToolPlanPolicy::None, false);
        result.first_plan = assessment.plan;
        result.parse_failure = !assessment.plan.has_value();
    } else {
        result.parse_failure = true;
    }
    fillIsolationFlags(result, runtime.memory(), result.first_prompt);
    applyAssemblyAudit(result, workspace);
    if (planned.experience_capture_present && planned.experience_capture.is_object()
        && planned.experience_capture.contains("observed_planner_context")) {
        const auto& observed = planned.experience_capture["observed_planner_context"];
        if (observed.contains("delivered") && observed["delivered"].is_object()) {
            result.experience_dropped = observed["delivered"].value(
                "experience_dropped", result.experience_dropped);
            if (observed["delivered"].value("strategy_delivered", false)) {
                result.strategy_injection = true;
            }
            if (observed["delivered"].value("trajectory_delivered", false)) {
                result.trajectory_injection = true;
            }
            if (observed["delivered"].value("plan_reuse_delivered", false)) {
                result.plan_reuse = true;
            }
        }
    }
    if (arm == Arm::On && strategy.has_value()) {
        result.on_strategy_tokens = countAlnumTokens(extractOnStrategyBlock(result.first_prompt));
        if (result.first_prompt.find(strategy->strategy_id) == std::string::npos
            || result.first_prompt.find(strategy->step_pattern_json) == std::string::npos) {
            result.strategy_injection = false;
        }
    }
    scoreFirstPlan(result);
    const CaseStatus classified = classifyArm(result);
    if (classified != CaseStatus::Complete) {
        result.status = classified;
    } else {
        result.status = CaseStatus::Complete;
        result.reason.clear();
    }
    return result;
}

inline ArmCaseResult runShamCase(const std::filesystem::path& workspace,
                                 const std::string& goal,
                                 const std::string& on_strategy_block,
                                 const std::vector<std::string>& responses,
                                 bool omit_inert_block = false) {
    ArmCaseResult result;
    result.arm = Arm::Sham;
    result.goal = goal;
    setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "off", 1);
    setenv("THOTH_EXPERIMENTAL_PROMPT_CAPTURE", "1", 1);
    unsetenv("THOTH_TEST_SUITE_DEV");
    unsetenv("THOTH_MOCK_LLM_UNAVAILABLE");

    ArmRuntime runtime(workspace, responses);
    if (!runtime.open()) {
        result.status = CaseStatus::IsolationRejected;
        result.reason = "arm workspace is not isolated";
        return result;
    }
    runtime.primeVocabulary(goal, {});
    result.on_strategy_tokens = countAlnumTokens(on_strategy_block);
    const std::string sham_block = omit_inert_block
        ? std::string()
        : makeInertShamBlock(result.on_strategy_tokens);
    result.sham_tokens = countAlnumTokens(sham_block);
    result.token_mismatch = std::abs(result.on_strategy_tokens - result.sham_tokens);

    const std::string prompt = runtime.prompts().buildPlanPrompt(goal, sham_block, "");
    GenerationCallContext context;
    context.call_type = "plan";
    context.plan_id = "e3-sham";
    const GenerationOutcome first = runtime.llm().generateCall(prompt, -1, {}, context);
    result.plan_id = "e3-sham";
    result.first_prompt = runtime.client().prompts.empty() ? prompt : runtime.client().prompts.front();
    result.first_response = first.ok ? first.text : first.error;
    if (first.ok) {
        const auto assessment = assessGeneratedPlan(
            first.text, "e3-sham", goal, ToolPlanPolicy::None, false);
        result.first_plan = assessment.plan;
        result.parse_failure = !assessment.plan.has_value();
        result.fallback = false;
    } else {
        result.parse_failure = true;
    }
    fillIsolationFlags(result, runtime.memory(), result.first_prompt);
    scoreFirstPlan(result);
    const CaseStatus classified = classifyArm(result);
    result.status = classified;
    if (classified == CaseStatus::Complete) {
        result.reason.clear();
    }
    return result;
}

}  // namespace E3
}  // namespace Thoth
