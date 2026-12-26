/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3 v1.0 deterministic LCS scorer.
 * Research/evaluation utility only. Independent of live inference and
 * production planner, StrategyEngine, and synthesis behavior.
 *
 * Locked rules: docs/E3_PROTOCOL.md §§5–6.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#pragma once

#include "json.hpp"
#include "plan.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Thoth {
namespace E3 {

inline constexpr const char* kFrozenPatternJson =
    "[\"RETRIEVAL\",\"LLM\",\"RETRIEVAL\",\"LLM\"]";

enum class ScoreStatus {
    Scored,
    ParseFailure,
    FallbackExcluded,
    EmptyPlan,
    Unscorable
};

struct Score {
    ScoreStatus status = ScoreStatus::Unscorable;
    std::vector<std::string> plan_labels;
    std::vector<std::string> pattern;
    int lcs_length = 0;
    std::optional<double> scr;
    std::optional<double> coverage;
    std::optional<bool> exact_sequence_match;
    bool included_in_primary = false;
};

inline const char* statusName(ScoreStatus status) {
    switch (status) {
        case ScoreStatus::Scored: return "scored";
        case ScoreStatus::ParseFailure: return "parse_failure";
        case ScoreStatus::FallbackExcluded: return "fallback_excluded";
        case ScoreStatus::EmptyPlan: return "empty_plan";
        case ScoreStatus::Unscorable: return "unscorable";
    }
    return "unscorable";
}

inline std::string toolNameFromPayload(const nlohmann::json& payload) {
    if (!payload.is_object()) {
        return {};
    }
    if (payload.contains("tool") && payload["tool"].is_string()) {
        const std::string name = payload["tool"].get<std::string>();
        if (!name.empty() && name != "none") {
            return name;
        }
    }
    if (payload.contains("tool_name") && payload["tool_name"].is_string()) {
        const std::string name = payload["tool_name"].get<std::string>();
        if (!name.empty() && name != "none") {
            return name;
        }
    }
    return {};
}

// Generated-plan labels follow E3 v1.0 §5. RETRIEVAL/LLM/STEP_n match the
// existing StrategyEngine type mapping. TOOL names come from payload because
// PlanParser does not copy a tool string onto PlanStep.tool.
inline std::string labelGeneratedStep(const PlanStep& step) {
    switch (step.type) {
        case StepType::RETRIEVAL:
            return "RETRIEVAL";
        case StepType::LLM:
            return "LLM";
        case StepType::NODE:
            return "NODE";
        case StepType::TOOL: {
            std::string name = toolNameFromPayload(step.payload);
            if (name.empty() && step.tool.is_string()) {
                name = step.tool.get<std::string>();
            }
            if (!name.empty() && name != "none") {
                return "TOOL:" + name;
            }
            return "STEP_0";
        }
    }
    return "STEP_" + std::to_string(static_cast<int>(step.type));
}

inline std::vector<std::string> labelGeneratedPlan(const Plan& plan) {
    std::vector<std::string> labels;
    labels.reserve(plan.steps.size());
    for (const auto& step : plan.steps) {
        labels.push_back(labelGeneratedStep(step));
    }
    return labels;
}

inline std::optional<std::vector<std::string>> parsePatternJson(
    const std::string& step_pattern_json) {
    try {
        const auto parsed = nlohmann::json::parse(step_pattern_json);
        if (!parsed.is_array()) {
            return std::nullopt;
        }
        std::vector<std::string> pattern;
        pattern.reserve(parsed.size());
        for (const auto& item : parsed) {
            if (!item.is_string() || item.get<std::string>().empty()) {
                return std::nullopt;
            }
            pattern.push_back(item.get<std::string>());
        }
        return pattern;
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}

inline int lcsLength(const std::vector<std::string>& plan_labels,
                     const std::vector<std::string>& pattern) {
    const std::size_t n = plan_labels.size();
    const std::size_t m = pattern.size();
    std::vector<int> prev(m + 1, 0);
    std::vector<int> cur(m + 1, 0);
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = 0;
        for (std::size_t j = 1; j <= m; ++j) {
            if (plan_labels[i - 1] == pattern[j - 1]) {
                cur[j] = prev[j - 1] + 1;
            } else {
                cur[j] = prev[j] > cur[j - 1] ? prev[j] : cur[j - 1];
            }
        }
        prev.swap(cur);
    }
    return prev[m];
}

inline Score unscored(ScoreStatus status, const std::vector<std::string>& pattern) {
    Score score;
    score.status = status;
    score.pattern = pattern;
    score.included_in_primary = false;
    return score;
}

inline Score scoreLabels(const std::vector<std::string>& plan_labels,
                         const std::vector<std::string>& pattern) {
    if (plan_labels.empty()) {
        Score score = unscored(ScoreStatus::EmptyPlan, pattern);
        score.plan_labels = plan_labels;
        return score;
    }
    if (pattern.empty()) {
        Score score = unscored(ScoreStatus::Unscorable, pattern);
        score.plan_labels = plan_labels;
        return score;
    }

    Score score;
    score.status = ScoreStatus::Scored;
    score.plan_labels = plan_labels;
    score.pattern = pattern;
    score.lcs_length = lcsLength(plan_labels, pattern);
    score.scr = static_cast<double>(score.lcs_length)
        / static_cast<double>(plan_labels.size());
    score.coverage = static_cast<double>(score.lcs_length)
        / static_cast<double>(pattern.size());
    score.exact_sequence_match = plan_labels == pattern;
    score.included_in_primary = true;
    return score;
}

inline Score scoreParseFailure(const std::vector<std::string>& pattern) {
    return unscored(ScoreStatus::ParseFailure, pattern);
}

inline Score scoreGeneratedPlan(const Plan& plan,
                                const std::vector<std::string>& pattern) {
    if (plan.plan_origin == "fallback") {
        Score score = unscored(ScoreStatus::FallbackExcluded, pattern);
        score.plan_labels = labelGeneratedPlan(plan);
        return score;
    }
    if (plan.steps.empty()) {
        return unscored(ScoreStatus::EmptyPlan, pattern);
    }
    return scoreLabels(labelGeneratedPlan(plan), pattern);
}

// PlanParser returns nullopt for malformed JSON and for an empty plan array.
// E3 maps that outcome to parse failure with null metrics, never SCR 0.
inline Score scoreParsedFirstPlan(const std::optional<Plan>& parsed,
                                  const std::vector<std::string>& pattern) {
    if (!parsed.has_value()) {
        return scoreParseFailure(pattern);
    }
    return scoreGeneratedPlan(*parsed, pattern);
}

}  // namespace E3
}  // namespace Thoth
