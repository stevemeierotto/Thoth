/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — IEGR research acquisition harness (tests / research probes only).
 * Executes RETRIEVAL and intermediate LLM steps in dependency order before a
 * coverage gate; final synthesis LLM runs only if the gate passes.
 * Reuses WorkflowEngine::executeStep and query_from_depends_on. Not production.
 *
 * Corpus indexing for hybrid retrieval experiments should use
 * iegr_research_index.h (production-equivalent TF-IDF by default; explicit
 * DenseOnlyAblation preserved). Prior IEGR seals under untrained TF-IDF are
 * indexing-conditioned (iegr_index_tfidf_ab_v0_20261215).
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */
#pragma once

#include "plan.h"
#include "workflow_engine.h"
#include "json.hpp"

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Thoth {
namespace IegrAcquisitionHarness {

/** LLM step_ids that appear in any RETRIEVAL step's depends_on. */
inline std::unordered_set<std::string> llmIdsRequiredByRetrieval(const Plan& plan) {
    std::unordered_set<std::string> llm_ids;
    for (const auto& s : plan.steps) {
        if (s.type == StepType::LLM) {
            llm_ids.insert(s.step_id);
        }
    }
    std::unordered_set<std::string> required;
    for (const auto& s : plan.steps) {
        if (s.type != StepType::RETRIEVAL) {
            continue;
        }
        for (const auto& dep : s.depends_on) {
            if (llm_ids.count(dep)) {
                required.insert(dep);
            }
        }
    }
    return required;
}

/** True when this LLM is not required by any RETRIEVAL (final synthesis class). */
inline bool isFinalSynthesisLlm(const PlanStep& step, const Plan& plan) {
    if (step.type != StepType::LLM) {
        return false;
    }
    return llmIdsRequiredByRetrieval(plan).count(step.step_id) == 0;
}

/** Acquisition phase: RETRIEVAL + LLM steps required by a RETRIEVAL. */
inline bool isAcquisitionStep(const PlanStep& step, const Plan& plan) {
    if (step.type == StepType::RETRIEVAL) {
        return true;
    }
    if (step.type == StepType::LLM) {
        return llmIdsRequiredByRetrieval(plan).count(step.step_id) > 0;
    }
    return false;
}

using StepExecutor = std::function<StepResult(const PlanStep& step,
                                              const std::string& plan_id,
                                              const StepExecutionContext& ctx)>;

struct CoverageGroup {
    std::string id;
    std::vector<std::string> any_of;
};

struct RunOptions {
    std::string goal;
    std::vector<float> goal_embedding;
    std::vector<float> current_embedding;
    std::size_t delivered_budget_chars = 8192;
    /** When non-empty, gate must pass before final synthesis LLMs run. */
    std::vector<CoverageGroup> coverage_groups;
    /**
     * When true (default), skip final synthesis on coverage failure.
     * When coverage_groups empty, gate is treated as pass.
     */
    bool enforce_coverage_before_synthesis = true;
    /**
     * When > 0, every RETRIEVAL step's payload top_k is clamped to this value
     * before execute (protocol pin). Requested (pre-clamp) and effective
     * (post-clamp) are recorded on the executed_steps row and result data.
     * When 0 (default), payload top_k is unchanged.
     */
    int protocol_top_k = 0;
};

/** Resolve requested vs effective top_k for a RETRIEVAL step under optional pin. */
inline void resolveRetrievalTopK(const PlanStep& step,
                                 int protocol_top_k,
                                 int& requested_out,
                                 int& effective_out,
                                 bool& pin_applied_out) {
    requested_out = 5;
    if (step.payload.is_object() && step.payload.contains("top_k")) {
        requested_out = step.payload.value("top_k", 5);
    }
    pin_applied_out = protocol_top_k > 0;
    effective_out = pin_applied_out ? protocol_top_k : requested_out;
}

struct RunReport {
    std::vector<std::string> execution_order;
    std::vector<PriorStepContext> priors;
    nlohmann::json executed_steps = nlohmann::json::array();
    std::string delivered_context;
    bool delivered_truncated = false;
    bool coverage_pass = true;
    nlohmann::json coverage_detail = nlohmann::json::array();
    bool synthesis_invoked = false;
    nlohmann::json synthesis_steps = nlohmann::json::array();
    std::string outcome;  // COMPLETE | COVERAGE_GATE_FAIL | STEP_FAILED | EMPTY_PLAN
    std::string error;
};

inline std::string toLowerCopy(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

inline bool coveragePass(const std::string& delivered,
                         const std::vector<CoverageGroup>& groups,
                         nlohmann::json& detail_out) {
    detail_out = nlohmann::json::array();
    if (groups.empty()) {
        return true;
    }
    const std::string low = toLowerCopy(delivered);
    bool all = true;
    for (const auto& g : groups) {
        bool ok = false;
        std::string matched;
        for (const auto& tok : g.any_of) {
            const std::string tl = toLowerCopy(tok);
            if (low.find(tl) != std::string::npos) {
                ok = true;
                matched = tok;
                break;
            }
        }
        detail_out.push_back({{"id", g.id},
                              {"pass", ok},
                              {"matched_token", ok ? nlohmann::json(matched) : nullptr}});
        if (!ok) {
            all = false;
        }
    }
    return all;
}

/** Concatenate RETRIEVAL chunk text from priors (research coverage / delivery). */
inline std::string buildDeliveredRetrievalContext(const std::vector<PriorStepContext>& priors,
                                                  std::size_t max_chars,
                                                  bool* truncated_out) {
    if (truncated_out) {
        *truncated_out = false;
    }
    std::string out;
    std::size_t used = 0;
    for (const auto& prior : priors) {
        if (static_cast<StepType>(prior.step_type) != StepType::RETRIEVAL) {
            continue;
        }
        if (!prior.result.contains("data") || !prior.result["data"].is_object()) {
            continue;
        }
        const auto& data = prior.result["data"];
        if (!data.contains("chunks") || !data["chunks"].is_array()) {
            continue;
        }
        for (const auto& chunk : data["chunks"]) {
            if (!chunk.is_object()) {
                continue;
            }
            const std::string file = chunk.value("file", "");
            const std::string content = chunk.value("content", "");
            if (content.empty()) {
                continue;
            }
            std::string piece;
            if (!file.empty()) {
                piece += "--- " + file + " ---\n";
            }
            piece += content;
            piece += "\n\n";
            if (max_chars > 0 && used + piece.size() > max_chars) {
                if (truncated_out) {
                    *truncated_out = true;
                }
                return out;
            }
            out += piece;
            used += piece.size();
        }
    }
    return out;
}

inline bool depsSatisfied(const PlanStep& step,
                          const std::unordered_set<std::string>& done) {
    for (const auto& d : step.depends_on) {
        if (!done.count(d)) {
            return false;
        }
    }
    return true;
}

/**
 * Run acquisition steps (RETRIEVAL + intermediate LLM) in dependency order,
 * apply coverage gate, then optionally run final synthesis LLM steps.
 */
inline RunReport runDependencyOrderedAcquisition(
    const Plan& plan,
    const RunOptions& options,
    const StepExecutor& executor) {
    RunReport report;
    if (plan.steps.empty()) {
        report.outcome = "EMPTY_PLAN";
        report.error = "plan has no steps";
        return report;
    }

    std::unordered_map<std::string, const PlanStep*> by_id;
    for (const auto& s : plan.steps) {
        by_id[s.step_id] = &s;
    }

    std::unordered_set<std::string> done;
    std::unordered_set<std::string> acquisition_ids;
    for (const auto& s : plan.steps) {
        if (isAcquisitionStep(s, plan)) {
            acquisition_ids.insert(s.step_id);
        }
    }

    auto push_prior = [&](const PlanStep& s, const StepResult& res) {
        PriorStepContext p;
        p.step_id = s.step_id;
        p.step_type = static_cast<int>(s.type);
        p.description = s.description;
        p.depends_on = s.depends_on;
        p.result = res.data;
        if (s.type == StepType::TOOL && s.payload.is_object()) {
            p.tool_name = s.payload.value("tool", "");
        }
        report.priors.push_back(std::move(p));
    };

    auto make_ctx = [&]() {
        StepExecutionContext ctx;
        ctx.goal = options.goal.empty() ? plan.goal : options.goal;
        ctx.goal_embedding = options.goal_embedding;
        ctx.current_embedding = options.current_embedding;
        ctx.prior_steps = report.priors;
        return ctx;
    };

    // Acquisition phase: ready-set schedule among acquisition steps only.
    while (done.size() < acquisition_ids.size()) {
        const PlanStep* next = nullptr;
        for (const auto& s : plan.steps) {
            if (!acquisition_ids.count(s.step_id) || done.count(s.step_id)) {
                continue;
            }
            if (!depsSatisfied(s, done)) {
                continue;
            }
            next = &s;
            break;  // stable plan order among ready set
        }
        if (!next) {
            report.outcome = "STEP_FAILED";
            report.error = "acquisition dependency cycle or missing dependency";
            return report;
        }

        PlanStep exec_step = *next;
        int requested_top_k = 5;
        int effective_top_k = 5;
        bool top_k_pin_applied = false;
        if (exec_step.type == StepType::RETRIEVAL) {
            resolveRetrievalTopK(exec_step, options.protocol_top_k, requested_top_k,
                                 effective_top_k, top_k_pin_applied);
            if (!exec_step.payload.is_object()) {
                exec_step.payload = nlohmann::json::object();
            }
            exec_step.payload["top_k"] = effective_top_k;
        }

        StepResult res = executor(exec_step, plan.plan_id, make_ctx());
        if (exec_step.type == StepType::RETRIEVAL) {
            if (!res.data.is_object()) {
                res.data = nlohmann::json::object();
            }
            res.data["requested_top_k"] = requested_top_k;
            res.data["effective_top_k"] = effective_top_k;
            res.data["protocol_top_k_pin"] = top_k_pin_applied;
        }

        report.execution_order.push_back(next->step_id);
        nlohmann::json row = {
            {"step_id", next->step_id},
            {"type", next->type == StepType::RETRIEVAL ? "RETRIEVAL" : "LLM"},
            {"success", res.success},
            {"phase", "acquisition"},
        };
        if (next->type == StepType::RETRIEVAL) {
            row["effective_query"] = res.data.value("effective_query", "");
            row["query_provenance"] = res.data.value("query_provenance", "");
            row["planned_query"] = next->payload.value("query", "");
            row["query_from_depends_on"] =
                next->payload.value("query_from_depends_on", false);
            row["requested_top_k"] = requested_top_k;
            row["effective_top_k"] = effective_top_k;
            row["protocol_top_k_pin"] = top_k_pin_applied;
        }
        if (!res.success) {
            row["error_message"] = res.error_message;
            report.executed_steps.push_back(row);
            report.outcome = "STEP_FAILED";
            report.error = res.error_message.empty() ? "acquisition step failed"
                                                     : res.error_message;
            return report;
        }
        report.executed_steps.push_back(row);
        push_prior(exec_step, res);
        done.insert(next->step_id);
    }

    report.delivered_context = buildDeliveredRetrievalContext(
        report.priors, options.delivered_budget_chars, &report.delivered_truncated);
    report.coverage_pass =
        coveragePass(report.delivered_context, options.coverage_groups, report.coverage_detail);

    if (options.enforce_coverage_before_synthesis && !report.coverage_pass) {
        report.synthesis_invoked = false;
        report.outcome = "COVERAGE_GATE_FAIL";
        return report;
    }

    // Final synthesis LLM steps (not required by RETRIEVAL), dependency order.
    std::unordered_set<std::string> synthesis_ids;
    for (const auto& s : plan.steps) {
        if (isFinalSynthesisLlm(s, plan)) {
            synthesis_ids.insert(s.step_id);
        }
    }
    if (synthesis_ids.empty()) {
        report.synthesis_invoked = false;
        report.outcome = "COMPLETE";
        return report;
    }

    while (true) {
        bool any_remaining = false;
        for (const auto& id : synthesis_ids) {
            if (!done.count(id)) {
                any_remaining = true;
                break;
            }
        }
        if (!any_remaining) {
            break;
        }
        const PlanStep* next = nullptr;
        for (const auto& s : plan.steps) {
            if (!synthesis_ids.count(s.step_id) || done.count(s.step_id)) {
                continue;
            }
            if (!depsSatisfied(s, done)) {
                continue;
            }
            next = &s;
            break;
        }
        if (!next) {
            report.outcome = "STEP_FAILED";
            report.error = "synthesis dependency cycle or missing dependency";
            return report;
        }

        report.synthesis_invoked = true;
        const StepResult res = executor(*next, plan.plan_id, make_ctx());
        report.execution_order.push_back(next->step_id);
        nlohmann::json row = {
            {"step_id", next->step_id},
            {"type", "LLM"},
            {"success", res.success},
            {"phase", "synthesis"},
        };
        report.synthesis_steps.push_back(row);
        report.executed_steps.push_back(row);
        if (!res.success) {
            report.outcome = "STEP_FAILED";
            report.error = res.error_message.empty() ? "synthesis step failed"
                                                     : res.error_message;
            return report;
        }
        push_prior(*next, res);
        done.insert(next->step_id);
    }

    report.outcome = "COMPLETE";
    return report;
}

/** Convenience: bind WorkflowEngine::executeStep as the executor. */
inline StepExecutor workflowExecutor(WorkflowEngine& workflow) {
    return [&workflow](const PlanStep& step,
                       const std::string& plan_id,
                       const StepExecutionContext& ctx) {
        return workflow.executeStep(step, plan_id, ctx);
    };
}

}  // namespace IegrAcquisitionHarness
}  // namespace Thoth
