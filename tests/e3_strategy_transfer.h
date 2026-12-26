/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3 v1.0 isolated strategy acquisition and record transfer.
 * Research/evaluation utility only. Reuses StrategyEngine promotion and
 * Memory persistence. No live generation, SHAM, or production changes.
 *
 * Locked rules: docs/E3_PROTOCOL.md §8.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#pragma once

#include "e3_scr_scorer.h"
#include "config.h"
#include "embedding_engine.h"
#include "experience_provenance.h"
#include "file_handler.h"
#include "grag_scorer.h"
#include "json.hpp"
#include "memory.h"
#include "planner_injection_config.h"
#include "strategy_engine.h"
#include "trajectory.h"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Thoth {
namespace E3 {

inline constexpr int kAcquisitionGoalCap = 6;
inline constexpr int kQualifyingTrajectoryRequired = 3;
inline constexpr float kQualifyingSuccessFloor = 0.8f;
inline constexpr const char* kFrozenPatternKey = "RETRIEVAL->LLM->RETRIEVAL->LLM";

enum class AcquisitionStatus {
    Promoted,
    CapExhausted,
    UnsuccessfulPromotion,
    IsolationRejected,
    CapRejected
};

struct AcquisitionResult {
    AcquisitionStatus status = AcquisitionStatus::UnsuccessfulPromotion;
    std::string reason;
    int goals_attempted = 0;
    int qualifying_count = 0;
    std::optional<Memory::CognateStrategyRecord> strategy;
};

inline const char* acquisitionStatusName(AcquisitionStatus status) {
    switch (status) {
        case AcquisitionStatus::Promoted: return "promoted";
        case AcquisitionStatus::CapExhausted: return "cap_exhausted";
        case AcquisitionStatus::UnsuccessfulPromotion: return "unsuccessful_promotion";
        case AcquisitionStatus::IsolationRejected: return "isolation_rejected";
        case AcquisitionStatus::CapRejected: return "cap_rejected";
    }
    return "unsuccessful_promotion";
}

inline std::filesystem::path hostWorkspacePath() {
    FileHandler files;
    const char* previous = std::getenv("THOTH_WORKSPACE_PATH");
    const std::string saved = previous ? previous : "";
    unsetenv("THOTH_WORKSPACE_PATH");
    const std::filesystem::path host = files.getAgentWorkspacePath();
    if (!saved.empty()) {
        setenv("THOTH_WORKSPACE_PATH", saved.c_str(), 1);
    }
    return std::filesystem::weakly_canonical(host);
}

inline bool isolatedWorkspaceAllowed(const std::filesystem::path& workspace) {
    if (workspace.empty()) {
        return false;
    }
    const char* isolated = std::getenv("THOTH_WORKSPACE_PATH");
    if (isolated == nullptr || isolated[0] == '\0') {
        return false;
    }
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(workspace, ec);
    if (ec) {
        return false;
    }
    const auto host = hostWorkspacePath();
    if (canonical == host) {
        return false;
    }
    const auto isolation_root = std::filesystem::weakly_canonical(isolated, ec);
    if (ec) {
        return false;
    }
    const auto relative = canonical.lexically_relative(isolation_root);
    return !relative.empty() && relative.native().find("..") != 0;
}

inline std::string recordedPatternKey(const std::string& trajectory_json) {
    try {
        const auto parsed = nlohmann::json::parse(trajectory_json);
        if (!parsed.contains("steps") || !parsed["steps"].is_array()) {
            return {};
        }
        std::vector<std::string> labels;
        for (const auto& step : parsed["steps"]) {
            if (!step.is_object()) {
                continue;
            }
            std::string label;
            if (step.contains("tool") && step["tool"].is_string()) {
                const std::string tool_name = step["tool"].get<std::string>();
                if (!tool_name.empty() && tool_name != "none") {
                    label = "TOOL:" + tool_name;
                }
            }
            if (label.empty()) {
                if (!step.contains("type") || !step["type"].is_number_integer()) {
                    continue;
                }
                const int type = step["type"].get<int>();
                switch (type) {
                    case 1: label = "RETRIEVAL"; break;
                    case 2: label = "LLM"; break;
                    default: label = "STEP_" + std::to_string(type); break;
                }
            }
            labels.push_back(std::move(label));
        }
        if (labels.size() < 2) {
            return {};
        }
        std::string key;
        for (std::size_t i = 0; i < labels.size(); ++i) {
            if (i > 0) {
                key += "->";
            }
            key += labels[i];
        }
        return key;
    } catch (const nlohmann::json::exception&) {
        return {};
    }
}

inline bool patternJsonMatchesFrozen(const std::string& step_pattern_json) {
    const auto parsed = parsePatternJson(step_pattern_json);
    const auto frozen = parsePatternJson(kFrozenPatternJson);
    return parsed.has_value() && frozen.has_value() && *parsed == *frozen;
}

inline bool isQualifyingAcquisitionTrajectory(
    const Memory::CognateTrajectoryRecord& record) {
    return learningEligibleOrigin(record.plan_origin)
        && record.success_score >= kQualifyingSuccessFloor
        && recordedPatternKey(record.trajectory_json) == kFrozenPatternKey;
}

inline std::string fourStepTrajectoryJson() {
    nlohmann::json steps = nlohmann::json::array();
    const StepType types[] = {
        StepType::RETRIEVAL, StepType::LLM, StepType::RETRIEVAL, StepType::LLM};
    for (int i = 0; i < 4; ++i) {
        RecordedStep step;
        step.step_id = "e3-acq-step-" + std::to_string(i);
        step.description = step.step_id;
        step.type = types[i];
        step.tool = nullptr;
        steps.push_back(step.to_json());
    }
    return nlohmann::json{{"steps", steps}}.dump();
}

inline std::string twoStepTrajectoryJson() {
    nlohmann::json steps = nlohmann::json::array();
    const StepType types[] = {StepType::RETRIEVAL, StepType::LLM};
    for (int i = 0; i < 2; ++i) {
        RecordedStep step;
        step.step_id = "e3-short-step-" + std::to_string(i);
        step.description = step.step_id;
        step.type = types[i];
        step.tool = nullptr;
        steps.push_back(step.to_json());
    }
    return nlohmann::json{{"steps", steps}}.dump();
}

inline Memory::CognateTrajectoryRecord makeAcquisitionTrajectory(
    const std::string& id,
    const std::string& origin,
    float success,
    const std::string& trajectory_json) {
    Memory::CognateTrajectoryRecord record;
    record.trajectory_id = id;
    record.goal = "e3 acquisition fixture " + id;
    record.trajectory_json = trajectory_json;
    record.success_score = success;
    record.plan_origin = origin;
    record.embedding = {0.1f, 0.2f, 0.3f};
    record.created_at = 1000;
    return record;
}

inline std::shared_ptr<Memory> openIsolatedMemory(const std::filesystem::path& workspace) {
    std::filesystem::create_directories(workspace);
    Config config;
    config.database_path = (workspace / "memory.db").string();
    return std::make_shared<Memory>(config);
}

inline bool strategyRecordsEqual(const Memory::CognateStrategyRecord& left,
                                 const Memory::CognateStrategyRecord& right) {
    return left.strategy_id == right.strategy_id
        && left.description == right.description
        && left.step_pattern_json == right.step_pattern_json
        && left.success_rate == right.success_rate
        && left.created_at == right.created_at
        && left.experience_origin == right.experience_origin;
}

inline std::string strategyEmbedText(const Memory::CognateStrategyRecord& strategy) {
    return strategy.description + " " + strategy.step_pattern_json;
}

inline bool transferredStrategyEligibleForPlannerSelection(
    const Memory::CognateStrategyRecord& strategy,
    EmbeddingEngine& engine,
    const std::string& goal) {
    if (!learningEligibleOrigin(strategy.experience_origin)) {
        return false;
    }
    const std::string embed_text = strategyEmbedText(strategy);
    if (strategy.description.empty() || strategy.step_pattern_json.empty()) {
        return false;
    }
    engine.updateVocabulary(goal);
    engine.updateVocabulary(embed_text);
    const auto goal_embedding = engine.embed(goal);
    const auto strategy_embedding = engine.embed(embed_text);
    if (goal_embedding.empty() || strategy_embedding.empty()) {
        return false;
    }
    return GragScorer::cosine_similarity(goal_embedding, strategy_embedding)
        >= PlannerInjection::kMinStrategySimilarity;
}

class AcquisitionSession {
public:
    explicit AcquisitionSession(std::filesystem::path workspace)
        : workspace_(std::move(workspace)) {}

    bool open() {
        if (!isolatedWorkspaceAllowed(workspace_)) {
            status_ = AcquisitionStatus::IsolationRejected;
            reason_ = "acquisition workspace is not isolated";
            return false;
        }
        memory_ = openIsolatedMemory(workspace_);
        return memory_ != nullptr;
    }

    Memory& memory() { return *memory_; }
    const std::filesystem::path& workspace() const { return workspace_; }
    int goalsAttempted() const { return goals_attempted_; }
    int qualifyingCount() const { return qualifying_count_; }
    AcquisitionStatus status() const { return status_; }
    const std::string& reason() const { return reason_; }

    bool recordGoal(const Memory::CognateTrajectoryRecord& trajectory) {
        if (!memory_) {
            return false;
        }
        if (goals_attempted_ >= kAcquisitionGoalCap) {
            status_ = AcquisitionStatus::CapRejected;
            reason_ = "acquisition goal cap reached";
            return false;
        }
        if (!memory_->saveTrajectory(trajectory)) {
            status_ = AcquisitionStatus::UnsuccessfulPromotion;
            reason_ = "failed to persist acquisition trajectory";
            return false;
        }
        ++goals_attempted_;
        if (isQualifyingAcquisitionTrajectory(trajectory)) {
            ++qualifying_count_;
        }
        return true;
    }

    bool readyToPromote() const {
        return qualifying_count_ >= kQualifyingTrajectoryRequired;
    }

    AcquisitionResult promote() {
        AcquisitionResult result;
        result.goals_attempted = goals_attempted_;
        result.qualifying_count = qualifying_count_;
        if (!memory_ || !isolatedWorkspaceAllowed(workspace_)) {
            result.status = AcquisitionStatus::IsolationRejected;
            result.reason = "acquisition workspace is not isolated";
            return result;
        }
        if (qualifying_count_ < kQualifyingTrajectoryRequired) {
            result.status = goals_attempted_ >= kAcquisitionGoalCap
                ? AcquisitionStatus::CapExhausted
                : AcquisitionStatus::UnsuccessfulPromotion;
            result.reason = "fewer than 3 qualifying acquisition trajectories";
            status_ = result.status;
            reason_ = result.reason;
            return result;
        }

        StrategyEngine engine(memory_);
        engine.processTrajectories();

        std::vector<Memory::CognateStrategyRecord> matches;
        for (const auto& strategy : memory_->getAllStrategies()) {
            if (patternJsonMatchesFrozen(strategy.step_pattern_json)) {
                matches.push_back(strategy);
            }
        }
        if (matches.size() != 1) {
            result.status = AcquisitionStatus::UnsuccessfulPromotion;
            result.reason = "frozen-pattern strategy was not uniquely promoted";
            status_ = result.status;
            reason_ = result.reason;
            return result;
        }
        result.status = AcquisitionStatus::Promoted;
        result.strategy = matches.front();
        status_ = result.status;
        reason_.clear();
        return result;
    }

private:
    std::filesystem::path workspace_;
    std::shared_ptr<Memory> memory_;
    int goals_attempted_ = 0;
    int qualifying_count_ = 0;
    AcquisitionStatus status_ = AcquisitionStatus::UnsuccessfulPromotion;
    std::string reason_;
};

inline bool copyStrategyRecordOnly(const Memory::CognateStrategyRecord& strategy,
                                   Memory& destination) {
    return destination.saveStrategy(strategy);
}

inline bool destinationContainsOnlyStrategy(
    Memory& destination,
    const Memory::CognateStrategyRecord& expected) {
    const auto strategies = destination.getAllStrategies();
    if (strategies.size() != 1 || !strategyRecordsEqual(strategies.front(), expected)) {
        return false;
    }
    if (!destination.getAllTrajectories().empty()) {
        return false;
    }
    if (!destination.getAllPastPlans().empty()) {
        return false;
    }
    const auto graph = destination.getGraphStatistics();
    if (graph.total_nodes != 0 || graph.total_edges != 0) {
        return false;
    }
    if (destination.getRepo() && !destination.getRepo()->getAllCognatePlans().empty()) {
        return false;
    }
    if (!destination.getAllEpisodeSteps().empty()) {
        return false;
    }
    return true;
}

}  // namespace E3
}  // namespace Thoth
