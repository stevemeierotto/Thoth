/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — F.1 read-only lifecycle observation projection tests
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "json.hpp"
#include "lifecycle_observation.h"
#include "plan.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

nlohmann::json axis(const std::string& status, const std::string& polarity) {
    return {
        {"status", status},
        {"polarity", polarity},
        {"confidence", status == "unevaluated" ? "none" : "medium"},
        {"verified", false},
    };
}

nlohmann::json evaluationEnvelope(const std::string& traj_id,
                                  const std::string& infer,
                                  const nlohmann::json& outcome,
                                  const nlohmann::json& learning,
                                  const nlohmann::json& goal) {
    nlohmann::json history = nlohmann::json::array();
    history.push_back({{"evidence_key", "history_store:" + traj_id}, {"trigger", "history_store"}});
    if (infer == "merged") {
        history.push_back({{"evidence_key", "autonomous_infer:" + traj_id + ":0"},
                           {"trigger", "autonomous_infer"}});
    } else if (infer == "failed") {
        history.push_back({{"evidence_key", "autonomous_infer_failed:" + traj_id + ":0"},
                           {"trigger", "autonomous_infer_failed"}});
    }
    return {
        {"outcome_quality", outcome},
        {"learning_value", learning},
        {"goal_satisfaction", goal},
        {"history", history},
    };
}

nlohmann::json retrievalStep(int chunks) {
    return {
        {"step_id", "retrieve-context"},
        {"type", static_cast<int>(StepType::RETRIEVAL)},
        {"error", ""},
        {"result", {{"status", "success"}, {"retrieved_chunk_count", chunks}}},
    };
}

nlohmann::json synthesisStep(int included, bool truncated) {
    nlohmann::json evidence = nlohmann::json::array();
    for (int i = 0; i < included; ++i) {
        evidence.push_back({{"sha256", "hash-" + std::to_string(i)}});
    }
    return {
        {"step_id", "synthesize"},
        {"type", static_cast<int>(StepType::LLM)},
        {"error", ""},
        {"result",
         {{"status", "success"},
          {"included_evidence", evidence},
          {"synthesis_context_truncated", truncated},
          {"synthesis_output_incomplete", false}}},
    };
}

nlohmann::json makeTrajectory(const std::string& plan_id,
                              int final_status,
                              double score,
                              const nlohmann::json& capture,
                              int retrieved = 5,
                              int included = 3) {
    const std::string traj_id = "traj-" + plan_id;
    nlohmann::json traj = {
        {"trajectory_id", traj_id},
        {"goal", "Summarize GRAG"},
        {"plan_initial", {{"plan_id", plan_id}, {"goal", "Summarize GRAG"}}},
        {"steps", nlohmann::json::array({retrievalStep(retrieved), synthesisStep(included, false)})},
        {"final_status", final_status},
        {"success_score", score},
        {"capture", capture},
    };
    return traj;
}

nlohmann::json completeCapture(const std::string& plan_id,
                               const std::string& predecessor_plan = "") {
    const std::string traj_id = "traj-" + plan_id;
    nlohmann::json capture = {
        {"mechanical_completion",
         {{"kind", "mechanical"},
          {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
          {"success_score", 1.0}}},
        {"evaluation",
         evaluationEnvelope(traj_id, "merged", axis("evaluated", "positive"),
                            axis("evaluated", "mixed"), axis("evaluated", "negative"))},
    };
    if (!predecessor_plan.empty()) {
        capture["predecessor_plan_id"] = predecessor_plan;
        capture["predecessor_trajectory_id"] = "traj-" + predecessor_plan;
    }
    return capture;
}

nlohmann::json unevaluatedCapture(const std::string& plan_id, bool infer_failed) {
    const std::string traj_id = "traj-" + plan_id;
    return {
        {"mechanical_completion",
         {{"kind", "mechanical"},
          {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
          {"success_score", 1.0}}},
        {"evaluation",
         evaluationEnvelope(traj_id, infer_failed ? "failed" : "", axis("unevaluated", "unknown"),
                            axis("unevaluated", "unknown"), axis("unevaluated", "unknown"))},
    };
}

nlohmann::json metricsRow(const std::string& plan_id,
                          const std::string& outcome,
                          double score,
                          int retrieved,
                          int tokens,
                          bool partial = false) {
    return {
        {"event", "GOAL_COGNITIVE_METRICS"},
        {"metrics_id", plan_id},
        {"plan_id", plan_id},
        {"outcome", outcome},
        {"final_success_score", score},
        {"retrieved_chunk_count", retrieved},
        {"total_tokens", tokens},
        {"metrics_partial", partial},
        {"synthesis_output_incomplete", false},
        {"synthesis_context_truncated", false},
    };
}

nlohmann::json evalGenerationRow(const std::string& plan_id,
                                 const std::string& generation_id,
                                 const std::string& evidence_id,
                                 bool provider_ok,
                                 bool parse_ok,
                                 bool validation_ok,
                                 const std::string& failure_class,
                                 const std::string& finish_reason) {
    nlohmann::json row = {
        {"event", "GENERATION_CALL"},
        {"plan_id", plan_id},
        {"generation_id", generation_id},
        {"call_type", "experience_eval"},
        {"provider_ok", provider_ok},
        {"provider_usage", "reported"},
        {"total_tokens", 40},
        {"prompt_tokens", 20},
        {"completion_tokens", 20},
        {"parse_ok", parse_ok},
        {"validation_ok", validation_ok},
        {"failure_class", failure_class},
        {"finish_reason", finish_reason},
        {"step_ids", nlohmann::json::array({evidence_id})},
    };
    if (!provider_ok) {
        row.erase("parse_ok");
        row.erase("validation_ok");
    }
    return row;
}

nlohmann::json embeddingRow(const std::string& plan_id,
                            const std::string& request_id,
                            int input_count,
                            bool provider_ok,
                            bool output_usable,
                            bool fallback_used,
                            int elapsed_ms) {
    nlohmann::json row = {
        {"event", "EMBEDDING_REQUEST"},
        {"request_id", request_id},
        {"input_count", input_count},
        {"provider_ok", provider_ok},
        {"output_usable", output_usable},
        {"fallback_used", fallback_used},
        {"elapsed_ms", elapsed_ms},
        {"method", "External"},
    };
    if (!plan_id.empty()) {
        row["plan_id"] = plan_id;
    }
    return row;
}

nlohmann::json generationRow(const std::string& plan_id,
                             const std::string& generation_id,
                             const std::string& call_type,
                             bool usage_reported,
                             int tokens) {
    nlohmann::json row = {
        {"event", "GENERATION_CALL"},
        {"plan_id", plan_id},
        {"generation_id", generation_id},
        {"call_type", call_type},
        {"provider_ok", true},
        {"provider_usage", usage_reported ? "reported" : "unavailable"},
    };
    if (usage_reported) {
        row["total_tokens"] = tokens;
        row["prompt_tokens"] = tokens / 2;
        row["completion_tokens"] = tokens - tokens / 2;
    }
    return row;
}

const nlohmann::json* findAttempt(const nlohmann::json& projection, const std::string& plan_id) {
    for (const auto& attempt : projection["attempts"]) {
        if (attempt.value("plan_id", "") == plan_id) return &attempt;
    }
    return nullptr;
}

const nlohmann::json* findLifecycle(const nlohmann::json& projection, const std::string& root) {
    for (const auto& life : projection["lifecycles"]) {
        if (life.value("root_plan_id", "") == root) return &life;
    }
    return nullptr;
}

nlohmann::json goalProgress(const std::string& status,
                            const std::string& unresolved,
                            const std::string& action,
                            const std::string& capability,
                            const std::string& tool = "") {
    return {
        {"status", status},
        {"unresolved_reason", unresolved},
        {"next_action_or_blocker", action},
        {"next_capability", capability},
        {"next_tool", tool},
        {"further_reasoning_productive", status == "unevaluated" ? "unknown" : "yes"},
    };
}

nlohmann::json requirementsEnvelope(const nlohmann::json& items) {
    return {
        {"schema_version", 1},
        {"scope", "post_attempt_stage2_assessment_only"},
        {"items", items},
    };
}

nlohmann::json f51Capture(const std::string& plan_id,
                          const nlohmann::json& goal,
                          const nlohmann::json& progress,
                          const nlohmann::json& requirements,
                          const std::string& predecessor_plan = "") {
    nlohmann::json capture = completeCapture(plan_id, predecessor_plan);
    capture["evaluation"]["goal_satisfaction"] = goal;
    if (!progress.is_null()) {
        capture["evaluation"]["goal_progress"] = progress;
    }
    if (!requirements.is_null()) {
        capture["information_requirements"] = requirements;
    }
    return capture;
}

nlohmann::json revisionCall(const std::string& plan_id,
                            const std::string& generation_id,
                            const std::string& disposition,
                            bool kept_existing) {
    nlohmann::json row = generationRow(plan_id, generation_id, "revision", true, 80);
    row["attempt_disposition"] = disposition;
    row["kept_existing_plan"] = kept_existing;
    return row;
}

nlohmann::json recoveryRetrieval(const std::string& step_id, const nlohmann::json& result) {
    return {
        {"step_id", step_id},
        {"type", static_cast<int>(StepType::RETRIEVAL)},
        {"error", ""},
        {"result", result},
    };
}

nlohmann::json selfCorrectStep(bool valid, const std::string& reason) {
    return {
        {"step_id", "self-correct"},
        {"type", static_cast<int>(StepType::TOOL)},
        {"tool", "self_correct"},
        {"error", ""},
        {"result",
         {{"status", "success"},
          {"tool", "self_correct"},
          {"data", {{"valid", valid}, {"reason", reason}}}}},
    };
}

nlohmann::json llmConclusionStep(const std::string& step_id,
                                const std::string& response,
                                bool incomplete = false,
                                const std::string& finish = "stop") {
    return {
        {"step_id", step_id},
        {"type", static_cast<int>(StepType::LLM)},
        {"error", ""},
        {"result",
         {{"status", "success"},
          {"conclusion_kind", "model_generated"},
          {"generation_id", "gen-" + step_id},
          {"finish_reason", finish},
          {"synthesis_output_incomplete", incomplete},
          {"included_evidence", nlohmann::json::array()},
          {"synthesis_context_truncated", false},
          {"included_intermediate_conclusions", nlohmann::json::array()},
          {"intermediate_conclusions_delivery", "none"},
          {"intermediate_conclusions_truncated", false},
          {"data", {{"response", response}}}}},
    };
}

nlohmann::json conclusionRef(const std::string& step_id,
                             const std::string& response,
                             const std::string& delivery,
                             int source_chars,
                             int delivered_chars) {
    return {
        {"type", "prior_llm_step"},
        {"step_id", step_id},
        {"content_sha256", Thoth::sha256Hex(response)},
        {"delivery", delivery},
        {"source_chars", source_chars},
        {"delivered_chars", delivered_chars},
    };
}

bool recordsContainKind(const nlohmann::json& layer, const std::string& kind) {
    if (!layer.contains("records") || !layer["records"].is_array()) return false;
    for (const auto& rec : layer["records"]) {
        if (rec.value("kind", "") == kind) return true;
    }
    return false;
}

const nlohmann::json* firstRecord(const nlohmann::json& layer) {
    if (!layer.contains("records") || !layer["records"].is_array() || layer["records"].empty()) {
        return nullptr;
    }
    return &layer["records"][0];
}

} // namespace

int main() {
    using Thoth::LifecycleObservation::Sources;
    using Thoth::LifecycleObservation::kInapplicable;
    using Thoth::LifecycleObservation::kMeasured;
    using Thoth::LifecycleObservation::kUnknown;
    using Thoth::LifecycleObservation::kUnmeasured;
    using Thoth::LifecycleObservation::project;

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-complete", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-complete")));
        sources.cognitive_metrics.push_back(metricsRow("plan-complete", "completed", 1.0, 5, 1200));
        sources.generation_calls.push_back(
            generationRow("plan-complete", "gen-plan", "plan", true, 400));
        sources.generation_calls.push_back(
            generationRow("plan-complete", "gen-syn", "synthesis", true, 800));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-complete");
        const auto* life = findLifecycle(projection, "plan-complete");
        expect(projection.value("runtime_cognition_depends_on_projection", true) == false,
               "complete: projection is diagnostic only");
        expect(attempt != nullptr, "complete: attempt present");
        expect(life != nullptr, "complete: lifecycle present");
        if (attempt && life) {
            expect(attempt->at("execution_success").value("state", "") == kMeasured
                       && attempt->at("execution_success").value("value", false) == true,
                   "complete: execution success measured from plan completion");
            expect(attempt->at("objective_satisfaction").value("state", "") == kMeasured
                       && attempt->at("objective_satisfaction").value("polarity", "") == "negative",
                   "complete: objective satisfaction stays a separate Stage 2 axis");
            expect(attempt->at("learning_value").value("state", "") == kMeasured
                       && attempt->at("learning_value").value("polarity", "") == "mixed",
                   "complete: learning value stays a separate Stage 2 axis");
            expect(attempt->at("stage2").at("outcome_quality").value("polarity", "") == "positive",
                   "complete: positive outcome quality does not rewrite goal satisfaction");
            expect(attempt->at("retrieval_delivery").at("included_evidence_count").value("value", 0)
                       == 3,
                   "complete: included evidence counted from synthesis result");
            expect(attempt->at("skeleton_extraction").value("state", "") == kUnmeasured,
                   "complete: absent skeleton record stays unmeasured");
            expect(attempt->at("methodology_extraction").value("state", "") == kUnmeasured,
                   "complete: absent methodology record stays unmeasured");
            expect(life->at("attempt_count") == 1, "complete: single-attempt lifecycle");
            expect(life->at("retrieved_chunk_count").value("value", 0) == 5,
                   "complete: lifecycle retrieval uses terminal metrics once");
            expect(life->value("lineage_complete", false) == true,
                   "complete: single-attempt lineage is complete");
            expect(life->at("computational_measurements").value("state", "") == kMeasured,
                   "complete: computational measurements require complete terminal metrics");
        }
    }

    {
        Sources sources;
        auto traj = makeTrajectory("plan-incomplete", static_cast<int>(PlanStatus::ACTIVE), 0.0,
                                   unevaluatedCapture("plan-incomplete", false));
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-incomplete");
        expect(attempt != nullptr, "incomplete: attempt present");
        if (attempt) {
            expect(attempt->at("execution_success").value("state", "") == kUnmeasured,
                   "incomplete: active plan execution is unmeasured");
            expect(!attempt->at("execution_success").contains("value")
                       || attempt->at("execution_success").value("state", "") != kMeasured,
                   "incomplete: unmeasured execution is not coerced to failure");
            expect(attempt->at("objective_satisfaction").value("state", "") == kUnknown,
                   "incomplete: unevaluated goal satisfaction stays unknown");
            expect(attempt->at("learning_value").value("state", "") == kUnknown,
                   "incomplete: unevaluated learning value stays unknown");
            expect(attempt->at("joins").at("missing").dump().find("cognitive_metrics")
                       != std::string::npos,
                   "incomplete: missing metrics join is recorded");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-missing-join", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           unevaluatedCapture("plan-missing-join", true)));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-missing-join");
        const auto* life = findLifecycle(projection, "plan-missing-join");
        expect(attempt != nullptr && life != nullptr, "missing join: records present");
        if (attempt && life) {
            expect(attempt->at("execution_success").value("state", "") == kMeasured
                       && attempt->at("execution_success").value("value", false) == true,
                   "missing join: execution success still readable from trajectory");
            expect(attempt->at("metrics_tokens").value("state", "") == kUnmeasured,
                   "missing join: metrics tokens unmeasured");
            expect(attempt->at("generation").at("call_count").value("state", "") == kUnmeasured,
                   "missing join: generation calls unmeasured");
            expect(attempt->at("generation").at("experience_eval_calls").value("state", "")
                       == kUnmeasured,
                   "missing join: experience_eval telemetry stays unmeasured");
            expect(attempt->at("stage2").at("latest_generation").value("state", "") == kUnmeasured,
                   "missing join: latest Stage 2 generation outcome unmeasured");
            expect(attempt->at("objective_satisfaction").value("state", "") == kUnknown,
                   "missing join: failed Stage 2 leaves satisfaction unknown");
            expect(attempt->at("learning_value").value("state", "") == kUnknown,
                   "missing join: failed Stage 2 leaves learning value unknown");
            expect(attempt->at("stage2").at("infer").value("outcome", "")
                       == "autonomous_infer_failed",
                   "missing join: infer failure is recorded without becoming execution failure");
            expect(life->at("metrics_tokens").value("state", "") == kUnmeasured,
                   "missing join: lifecycle tokens unmeasured");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-root", static_cast<int>(PlanStatus::FAILED), 0.0,
                           completeCapture("plan-root"), 5, 2));
        sources.trajectories.push_back(
            makeTrajectory("plan-succ", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-succ", "plan-root"), 5, 3));
        sources.cognitive_metrics.push_back(metricsRow("plan-succ", "completed", 1.0, 10, 2500));
        sources.generation_calls.push_back(generationRow("plan-root", "gen-root-plan", "plan", true, 300));
        sources.generation_calls.push_back(
            generationRow("plan-root", "gen-root-syn", "synthesis", true, 400));
        sources.generation_calls.push_back(
            generationRow("plan-succ", "gen-succ-plan", "plan", true, 350));
        sources.generation_calls.push_back(
            generationRow("plan-succ", "gen-succ-syn", "synthesis", true, 450));
        const auto projection = project(sources);
        const auto* root = findAttempt(projection, "plan-root");
        const auto* succ = findAttempt(projection, "plan-succ");
        const auto* life = findLifecycle(projection, "plan-root");
        expect(root && succ && life, "lineage: predecessor and successor projected");
        if (root && succ && life) {
            expect(root->at("execution_success").value("value", true) == false,
                   "lineage: predecessor execution failure stays on the attempt");
            expect(succ->at("predecessor_plan_id") == "plan-root",
                   "lineage: successor keeps predecessor_plan_id");
            expect(life->value("attempt_count", 0) == 2, "lineage: one lifecycle with two attempts");
            expect(life->value("terminal_plan_id", "") == "plan-succ",
                   "lineage: terminal plan is the successor");
            expect(life->at("execution_success").value("value", false) == true,
                   "lineage: lifecycle execution comes from the terminal attempt");
            expect(life->at("retrieved_chunk_count").value("value", 0) == 10,
                   "lineage: terminal metrics retrieval is counted once");
            expect(life->at("retrieved_chunk_count").value("source", "")
                       == "terminal_cognitive_metrics",
                   "lineage: lifecycle retrieval does not add attempt totals to metrics");
            expect(life->at("generation_call_count").value("value", 0) == 4,
                   "lineage: generation calls sum unique ids across the chain");
            expect(life->at("metrics_tokens").value("value", 0) == 2500,
                   "lineage: metrics tokens counted once from the terminal row");
            expect(findLifecycle(projection, "plan-succ") == nullptr,
                   "lineage: successor is not a second goal lifecycle");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-partial-root", static_cast<int>(PlanStatus::FAILED), 0.0,
                           completeCapture("plan-partial-root"), 5, 2));
        sources.trajectories.push_back(
            makeTrajectory("plan-partial-succ", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-partial-succ", "plan-partial-root"), 5, 3));
        sources.cognitive_metrics.push_back(
            metricsRow("plan-partial-succ", "completed", 1.0, 10, 2500, true));
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-partial-root");
        expect(life != nullptr, "partial metrics: lifecycle present");
        if (life) {
            expect(life->value("lineage_complete", false) == true,
                   "partial metrics: complete lineage is recorded separately");
            expect(life->value("metrics_partial", false) == true,
                   "partial metrics: terminal metrics_partial is preserved");
            expect(life->at("retrieved_chunk_count").value("state", "") == kUnmeasured,
                   "partial metrics: complete lineage does not complete retrieval totals");
            expect(life->at("metrics_tokens").value("state", "") == kUnmeasured,
                   "partial metrics: complete lineage does not complete token totals");
            expect(life->at("computational_measurements").value("state", "") == kUnmeasured,
                   "partial metrics: computational measurements stay unmeasured");
            expect(life->value("lineage_complete_implies_complete_computational_measurements", true)
                       == false,
                   "partial metrics: lineage completeness is not computational completeness");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-skel-absent", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-skel-absent")));
        auto disabled = completeCapture("plan-skel-disabled");
        disabled["skeleton_extraction"] = {{"enabled", false}, {"status", "disabled"}};
        disabled["methodology_extraction"] = {{"enabled", false}, {"status", "disabled"}};
        sources.trajectories.push_back(
            makeTrajectory("plan-skel-disabled", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           disabled));
        auto historical = completeCapture("plan-skel-historical");
        historical["reasoning_skeletons"] = {{"status", "extract_failed"}};
        sources.trajectories.push_back(
            makeTrajectory("plan-skel-historical", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           historical));
        nlohmann::json metrics_only = metricsRow("plan-no-traj", "completed", 1.0, 4, 100);
        sources.cognitive_metrics.push_back(metrics_only);
        const auto projection = project(sources);
        const auto* absent = findAttempt(projection, "plan-skel-absent");
        const auto* disabled_attempt = findAttempt(projection, "plan-skel-disabled");
        const auto* historical_attempt = findAttempt(projection, "plan-skel-historical");
        const auto* no_traj = findAttempt(projection, "plan-no-traj");
        expect(absent && disabled_attempt && historical_attempt && no_traj,
               "extraction: classification fixtures present");
        if (absent && disabled_attempt && historical_attempt && no_traj) {
            expect(absent->at("skeleton_extraction").value("state", "") == kUnmeasured,
                   "extraction: absent historical skeleton is unmeasured");
            expect(disabled_attempt->at("skeleton_extraction").value("state", "") == kInapplicable,
                   "extraction: disabled skeleton evidence is inapplicable");
            expect(disabled_attempt->at("methodology_extraction").value("state", "") == kInapplicable,
                   "extraction: disabled methodology evidence is inapplicable");
            expect(historical_attempt->at("skeleton_extraction").value("state", "") == kMeasured
                       && historical_attempt->at("skeleton_extraction").value("status", "")
                              == "extract_failed",
                   "extraction: historical skeleton record is measured");
            expect(no_traj->at("skeleton_extraction").value("state", "") == kUnmeasured,
                   "extraction: missing trajectory does not make extraction inapplicable");
            expect(no_traj->at("retrieval_delivery").at("included_evidence_count").value("state", "")
                       == kUnmeasured,
                   "extraction: missing trajectory steps leave synthesis delivery unmeasured");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = {
            {"trajectory_id", "traj-plan-retrieval-only"},
            {"plan_initial", {{"plan_id", "plan-retrieval-only"}}},
            {"steps", nlohmann::json::array({retrievalStep(2)})},
            {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
            {"success_score", 1.0},
            {"capture", completeCapture("plan-retrieval-only")},
        };
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-retrieval-only");
        expect(attempt != nullptr, "retrieval-only: attempt present");
        if (attempt) {
            expect(attempt->at("retrieval_delivery").at("included_evidence_count").value("state", "")
                       == kInapplicable,
                   "retrieval-only: recorded steps with no LLM make synthesis inapplicable");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-rev", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-rev")));
        sources.generation_calls.push_back(generationRow("plan-rev", "gen-p", "plan", true, 100));
        sources.generation_calls.push_back(
            generationRow("plan-rev", "gen-r", "revision", true, 80));
        sources.generation_calls.push_back(
            generationRow("plan-rev", "gen-r", "revision", true, 80));
        sources.generation_calls.push_back(generationRow("plan-rev", "gen-s", "synthesis", true, 90));
        sources.cognitive_metrics.push_back(metricsRow("plan-rev", "completed", 1.0, 5, 270));
        sources.cognitive_metrics.push_back(metricsRow("plan-rev", "completed", 1.0, 5, 270));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-rev");
        const auto* life = findLifecycle(projection, "plan-rev");
        expect(attempt && life, "revision/resume: records present");
        if (attempt && life) {
            expect(projection["attempts"].size() == 1, "revision: one plan attempt");
            expect(attempt->at("generation").at("call_count").value("value", 0) == 3,
                   "revision: duplicate generation_id is not double counted");
            expect(attempt->at("generation").at("revision_call_count").value("value", 0) == 1,
                   "revision: revision stays inside the same plan_id");
            expect(attempt->value("duplicate_metrics", false) == true,
                   "resume: duplicate metrics_id is recorded");
            expect(life->at("metrics_tokens").value("value", 0) == 270,
                   "resume: duplicate metrics tokens counted once");
            expect(life->value("attempt_count", 0) == 1,
                   "resume: same plan_id remains one lifecycle attempt");
        }
    }

    {
        Sources sources;
        auto succ = makeTrajectory("plan-orphan", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                   completeCapture("plan-orphan", "plan-missing-pred"));
        sources.trajectories.push_back(succ);
        sources.cognitive_metrics.push_back(metricsRow("plan-orphan", "completed", 1.0, 9, 500));
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-orphan");
        expect(life != nullptr, "missing predecessor: lifecycle present");
        if (life) {
            expect(life->value("lineage_complete", true) == false,
                   "missing predecessor: lineage marked incomplete");
            expect(life->value("lineage_issue", "") == "missing_predecessor",
                   "missing predecessor: issue recorded");
            expect(life->at("retrieved_chunk_count").value("state", "") == kUnmeasured,
                   "missing predecessor: lifecycle retrieval not invented from partial lineage");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-score", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           unevaluatedCapture("plan-score", false)));
        sources.cognitive_metrics.push_back(metricsRow("plan-score", "completed", 1.0, 5, 0));
        sources.generation_calls.push_back(
            generationRow("plan-score", "gen-u", "synthesis", false, 0));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-score");
        expect(attempt != nullptr, "unknown satisfaction: attempt present");
        if (attempt) {
            expect(attempt->at("execution_success").value("value", false) == true,
                   "unknown satisfaction: mechanical completion remains execution success");
            expect(attempt->at("execution_success").at("mechanical_success_score").value("value", 0.0)
                       == 1.0,
                   "unknown satisfaction: success_score 1.0 is execution health");
            expect(attempt->at("objective_satisfaction").value("state", "") == kUnknown,
                   "unknown satisfaction: unevaluated goal satisfaction is unknown");
            expect(attempt->at("learning_value").value("state", "") == kUnknown,
                   "unknown satisfaction: unevaluated learning value is unknown");
            expect(attempt->at("metrics_tokens").value("state", "") == kUnmeasured,
                   "unknown satisfaction: zero metric tokens are unmeasured");
            expect(attempt->at("generation").at("tokens").value("state", "") == kUnmeasured,
                   "unknown satisfaction: unavailable provider usage is unmeasured");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-eval", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-eval")));
        sources.cognitive_metrics.push_back(metricsRow("plan-eval", "completed", 1.0, 5, 1200));
        sources.generation_calls.push_back(
            generationRow("plan-eval", "gen-plan", "plan", true, 400));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-eval", "gen-eval", "autonomous_infer:traj-plan-eval:0", true, true, true, "none",
            "stop"));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-eval", "gen-eval", "autonomous_infer:traj-plan-eval:0", true, true, true, "none",
            "stop"));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-eval", "gen-reeval", "feedback:fb-1", true, true, true, "none", "stop"));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-eval");
        expect(attempt != nullptr, "eval telemetry: attempt present");
        if (attempt) {
            expect(attempt->at("generation").at("call_count").value("value", 0) == 3,
                   "eval telemetry: duplicate generation_id counted once");
            expect(attempt->at("generation").at("experience_eval_calls").value("value", 0) == 2,
                   "eval telemetry: Stage 2 and CM-1 rows both counted");
            expect(attempt->at("generation").at("stage2_eval_calls").value("value", 0) == 1,
                   "eval telemetry: Stage 2 role counted separately");
            expect(attempt->at("generation").at("learning_reeval_calls").value("value", 0) == 1,
                   "eval telemetry: CM-1 reevaluation counted separately");
            expect(attempt->at("stage2").at("latest_generation").at("validation_ok").value("value",
                                                                                          false)
                       == true,
                   "eval telemetry: latest Stage 2 validation projected");
            expect(attempt->at("stage2").at("infer").value("outcome", "") == "merged",
                   "eval telemetry: durable evaluation still comes from capture");
            expect(attempt->at("objective_satisfaction").value("polarity", "") == "negative",
                   "eval telemetry: generation success does not rewrite satisfaction");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-unsaved", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           unevaluatedCapture("plan-unsaved", false)));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-unsaved", "gen-unsaved", "autonomous_infer:traj-plan-unsaved:0", true, true, true,
            "none", "stop"));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-unsaved");
        expect(attempt != nullptr, "unsaved merge: attempt present");
        if (attempt) {
            expect(attempt->at("stage2").at("latest_generation").at("in_memory_merge").get<bool>()
                       == true,
                   "unsaved merge: generation row records in-memory merge");
            expect(attempt->at("stage2").at("durable_evaluation").value("state", "") == kUnmeasured,
                   "unsaved merge: durable evaluation stays unmeasured");
            expect(attempt->at("stage2").at("infer").value("outcome", "") == "unevaluated",
                   "unsaved merge: capture remains unevaluated");
            expect(attempt->at("objective_satisfaction").value("state", "") == kUnknown,
                   "unsaved merge: satisfaction stays unknown");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-retry", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-retry")));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-retry", "gen-retry-1", "autonomous_infer:traj-plan-retry:0", true, true, true,
            "none", "stop"));
        sources.generation_calls.push_back(evalGenerationRow(
            "plan-retry", "gen-retry-2", "autonomous_infer:traj-plan-retry:0", false, false, false,
            "provider", ""));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-retry");
        expect(attempt != nullptr, "retry: attempt present");
        if (attempt) {
            expect(attempt->at("generation").at("stage2_eval_calls").value("value", 0) == 2,
                   "retry: both Stage 2 generation calls counted");
            expect(attempt->at("stage2").at("latest_generation").at("provider_ok").value("value",
                                                                                        true)
                       == false,
                   "retry: latest generation outcome is the later provider failure");
            expect(attempt->at("stage2").at("infer").value("outcome", "") == "merged",
                   "retry: durable evaluation remains the saved merge");
        }
    }

    {
        const fs::path dir = fs::temp_directory_path() / "thoth-lifecycle-observation-f1";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const fs::path metrics = dir / "cognitive_metrics.jsonl";
        {
            std::ofstream out(metrics);
            out << metricsRow("plan-file", "completed", 1.0, 5, 111).dump() << "\n";
            out << "{not-json\n";
            out << metricsRow("plan-file", "failed", 0.0, 1, 1).dump() << "\n";
        }
        int skipped = 0;
        const auto rows = Thoth::LifecycleObservation::loadJsonlReadOnly(metrics.string(), &skipped);
        expect(rows.size() == 2, "jsonl: valid objects loaded read-only");
        expect(skipped == 1, "jsonl: malformed line skipped");
        Sources sources = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), "", "",
            {makeTrajectory("plan-file", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-file"))});
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-file");
        expect(attempt != nullptr && attempt->value("duplicate_metrics", false) == true,
               "jsonl: second metrics row for the same id is not a second measurement");
        expect(projection.at("sources").at("cognitive_metrics").value("skipped_malformed", 0) == 1,
               "jsonl: malformed skip count is surfaced");
        expect(projection.at("sources").at("cognitive_metrics").value("availability", "")
                   == "available",
               "jsonl: metrics file is available");
        fs::remove_all(dir);
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-dup", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-dup")));
        sources.cognitive_metrics.push_back(metricsRow("plan-dup", "completed", 1.0, 5, 270));
        sources.cognitive_metrics.push_back(metricsRow("plan-dup", "failed", 0.0, 1, 999));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-dup");
        const auto* life = findLifecycle(projection, "plan-dup");
        expect(attempt && life, "conflicting duplicate metrics: records present");
        if (attempt && life) {
            expect(attempt->value("duplicate_metrics", false) == true,
                   "conflicting duplicate metrics: later row is recorded as duplicate");
            expect(attempt->at("metrics_tokens").value("value", 0.0) == 270.0,
                   "conflicting duplicate metrics: first payload wins");
            expect(life->at("metrics_tokens").value("value", 0.0) == 270.0,
                   "conflicting duplicate metrics: lifecycle tokens keep the first payload");
            expect(attempt->at("execution_success").value("value", false) == true,
                   "conflicting duplicate metrics: later failed outcome does not replace trajectory");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-unowned-gen", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-unowned-gen")));
        sources.cognitive_metrics.push_back(
            metricsRow("plan-unowned-gen", "completed", 1.0, 5, 1200));
        sources.generation_calls.push_back(
            generationRow("plan-unowned-gen", "gen-owned", "plan", true, 400));
        nlohmann::json unowned = generationRow("", "gen-unowned", "plan", true, 50);
        unowned.erase("plan_id");
        sources.generation_calls.push_back(unowned);
        sources.generation_calls.push_back(unowned);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-unowned-gen");
        expect(attempt != nullptr, "unowned generation: attempt present");
        expect(projection["attempts"].size() == 1,
               "unowned generation: empty plan_id does not create an attempt");
        if (attempt) {
            expect(attempt->at("generation").at("call_count").value("value", 0) == 1,
                   "unowned generation: unowned row does not inflate the plan count");
        }
        expect(projection.at("unowned_generation_calls").at("observed_call_count").value("value", 0)
                   == 1,
               "unowned generation: duplicate unowned generation_id counted once");
        expect(projection.at("unowned_generation_calls").value("attached_to_active_plan", true)
                   == false,
               "unowned generation: row is not attached to the active plan");
    }

    {
        const fs::path dir = fs::temp_directory_path() / "thoth-lifecycle-observation-f41";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const fs::path metrics = dir / "cognitive_metrics.jsonl";
        const fs::path generation = dir / "generation_calls.jsonl";
        const fs::path embedding = dir / "embedding_calls.jsonl";
        const fs::path retrieval = dir / "retrieval.jsonl";
        const fs::path missing = dir / "missing.jsonl";
        const fs::path empty_generation = dir / "empty_generation.jsonl";
        {
            std::ofstream out(metrics);
            out << metricsRow("plan-f41", "completed", 1.0, 5, 1200).dump() << "\n";
        }
        {
            std::ofstream out(generation);
            out << generationRow("plan-f41", "gen-plan", "plan", true, 400).dump() << "\n";
            out << "{not-json\n";
        }
        {
            std::ofstream out(embedding);
            out << embeddingRow("plan-f41", "emb-1", 1, true, true, false, 9).dump() << "\n";
        }
        {
            std::ofstream out(empty_generation);
        }
        Sources malformed_generation = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), generation.string(), "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto malformed_generation_projection = project(malformed_generation);
        const auto* gen_attempt = findAttempt(malformed_generation_projection, "plan-f41");
        const auto* gen_life = findLifecycle(malformed_generation_projection, "plan-f41");
        expect(gen_attempt && gen_life, "malformed generation source: records present");
        if (gen_attempt && gen_life) {
            expect(malformed_generation_projection.at("sources")
                           .at("generation_calls")
                           .value("skipped_malformed", 0)
                       == 1,
                   "malformed generation source: skip count surfaced");
            expect(gen_attempt->at("generation").at("call_count").value("value", 0) == 1,
                   "malformed generation source: surviving owned row stays an observed count");
            expect(gen_life->at("generation_call_count").value("state", "") == kUnmeasured,
                   "malformed generation source: lifecycle generation total stays unmeasured");
            expect(gen_attempt->at("execution_success").value("state", "") == kMeasured,
                   "malformed generation source: trajectory execution remains independently measured");
            expect(gen_life->at("computational_measurements").value("state", "") == kMeasured,
                   "malformed generation source: metrics-backed computational measurements stay");
            expect(gen_life->at("observed_embedding_request_count").value("value", 0) == 1,
                   "malformed generation source: clean embedding observations stay");
        }

        {
            std::ofstream out(metrics);
            out << metricsRow("plan-f41", "completed", 1.0, 5, 1200).dump() << "\n";
            out << "{bad-metrics\n";
        }
        {
            std::ofstream out(generation);
            out << generationRow("plan-f41", "gen-plan", "plan", true, 400).dump() << "\n";
        }
        Sources malformed_metrics = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), generation.string(), "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto malformed_metrics_projection = project(malformed_metrics);
        const auto* met_attempt = findAttempt(malformed_metrics_projection, "plan-f41");
        const auto* met_life = findLifecycle(malformed_metrics_projection, "plan-f41");
        expect(met_attempt && met_life, "malformed metrics source: records present");
        if (met_attempt && met_life) {
            expect(met_life->at("computational_measurements").value("state", "") == kUnmeasured,
                   "malformed metrics source: computational measurements stay unmeasured");
            expect(met_life->at("metrics_tokens").value("state", "") == kUnmeasured,
                   "malformed metrics source: lifecycle tokens stay unmeasured");
            expect(met_attempt->at("execution_success").value("value", false) == true,
                   "malformed metrics source: trajectory execution remains measured");
            expect(met_attempt->at("objective_satisfaction").value("state", "") == kMeasured,
                   "malformed metrics source: Stage 2 satisfaction remains independently measured");
            expect(met_attempt->at("retrieval_delivery").value("retrieved_chunk_count_source", "")
                       == "plan_attempt_records",
                   "malformed metrics source: trajectory retrieval remains independently measured");
            expect(met_life->at("retrieved_chunk_count").value("source", "")
                       == "sum_plan_attempt_retrievals",
                   "malformed metrics source: lifecycle retrieval falls back to trajectory sums");
            expect(met_life->at("generation_call_count").value("value", 0) == 1,
                   "malformed metrics source: clean generation observations stay");
        }

        {
            std::ofstream out(retrieval);
            out << "{bad-retrieval\n";
        }
        Sources malformed_retrieval = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), generation.string(), retrieval.string(),
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto malformed_retrieval_projection = project(malformed_retrieval);
        const auto* ret_attempt = findAttempt(malformed_retrieval_projection, "plan-f41");
        expect(malformed_retrieval_projection.at("sources")
                       .at("retrieval_diagnostics")
                       .value("skipped_malformed", 0)
                   == 1,
               "malformed retrieval source: skip count surfaced");
        expect(ret_attempt != nullptr
                   && ret_attempt->at("retrieval_delivery").value("retrieved_chunk_count_source", "")
                          == "plan_attempt_records",
               "malformed retrieval source: trajectory delivery remains independently measured");

        {
            std::ofstream out(embedding);
            out << embeddingRow("plan-f41", "emb-1", 1, true, true, false, 9).dump() << "\n";
            out << "{bad-embed\n";
        }
        {
            std::ofstream out(metrics);
            out << metricsRow("plan-f41", "completed", 1.0, 5, 1200).dump() << "\n";
        }
        Sources malformed_embedding = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), generation.string(), "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto malformed_embedding_projection = project(malformed_embedding);
        const auto* emb_attempt = findAttempt(malformed_embedding_projection, "plan-f41");
        const auto* emb_life = findLifecycle(malformed_embedding_projection, "plan-f41");
        expect(emb_attempt && emb_life, "malformed embedding source: records present");
        if (emb_attempt && emb_life) {
            expect(emb_attempt->at("embedding").at("observed_request_count").value("value", 0) == 1,
                   "malformed embedding source: surviving owned request stays observed");
            expect(emb_life->at("observed_embedding_request_count").value("state", "")
                       == kUnmeasured,
                   "malformed embedding source: lifecycle observed embedding total unmeasured");
            expect(emb_life->at("complete_embedding_request_count").value("state", "")
                       == kUnmeasured,
                   "malformed embedding source: complete embedding total stays unmeasured");
            expect(emb_life->at("computational_measurements").value("state", "") == kMeasured,
                   "malformed embedding source: metrics-backed computational measurements stay");
        }

        Sources omitted = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), "", "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))});
        const auto omitted_projection = project(omitted);
        expect(omitted_projection.at("sources").at("generation_calls").value("availability", "")
                   == "not_provided",
               "source availability: omitted generation path is not_provided");
        expect(omitted_projection.at("sources")
                       .at("generation_calls")
                       .value("complete_telemetry_established", true)
                   == false,
               "source availability: omitted path does not establish completeness");

        Sources missing_source = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), missing.string(), "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto missing_projection = project(missing_source);
        const auto* missing_life = findLifecycle(missing_projection, "plan-f41");
        expect(missing_projection.at("sources").at("generation_calls").value("availability", "")
                   == "unavailable",
               "source availability: missing generation file is unavailable");
        expect(missing_life != nullptr
                   && missing_life->at("generation_call_count").value("state", "") == kUnmeasured,
               "source availability: unavailable generation source keeps lifecycle counts unmeasured");
        expect(missing_life != nullptr
                   && missing_life->at("computational_measurements").value("state", "") == kMeasured,
               "source availability: unavailable generation does not unmeasure metrics");

        Sources empty_source = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), empty_generation.string(), "",
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto empty_projection = project(empty_source);
        expect(empty_projection.at("sources").at("generation_calls").value("availability", "")
                   == "available",
               "source availability: empty generation file is available");
        expect(empty_projection.at("sources").at("generation_calls").value("loaded_object_rows", -1)
                   == 0,
               "source availability: empty generation file loaded zero rows");
        expect(empty_projection.at("sources").value("clean_source_establishes_telemetry_completeness",
                                                    true)
                   == false,
               "source availability: a clean source does not establish telemetry completeness");

        {
            std::ofstream out(generation);
            out << generationRow("plan-f41", "gen-plan", "plan", true, 400).dump() << "\n";
        }
        {
            std::ofstream out(embedding);
            out << embeddingRow("plan-f41", "emb-1", 1, true, true, false, 9).dump() << "\n";
        }
        Sources clean = Thoth::LifecycleObservation::loadSourcesReadOnly(
            metrics.string(), generation.string(), missing.string(),
            {makeTrajectory("plan-f41", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                            completeCapture("plan-f41"))},
            embedding.string());
        const auto clean_projection = project(clean);
        const auto* clean_life = findLifecycle(clean_projection, "plan-f41");
        expect(clean_projection.at("sources").at("cognitive_metrics").value("availability", "")
                   == "available",
               "clean source: metrics file available");
        expect(clean_projection.at("sources")
                       .at("cognitive_metrics")
                       .value("complete_telemetry_established", true)
                   == false,
               "clean source: available metrics file does not establish telemetry completeness");
        expect(clean_life != nullptr
                   && clean_life->value("telemetry_completeness_established", true) == false,
               "clean source: lifecycle does not claim telemetry completeness");
        expect(clean_life != nullptr
                   && clean_life->at("computational_measurements").value("state", "") == kMeasured,
               "clean source: complete terminal metrics still support computational measurements");
        expect(clean_life != nullptr
                   && clean_life->at("generation_call_count").value("complete_total", true) == false,
               "clean source: lifecycle generation count is observed, not a complete total");
        expect(clean_projection.at("sources").at("retrieval_diagnostics").value("availability", "")
                   == "unavailable",
               "clean source: missing optional retrieval file is unavailable");
        const auto* clean_attempt = findAttempt(clean_projection, "plan-f41");
        expect(clean_attempt != nullptr
                   && clean_attempt->at("retrieval_delivery").value("retrieved_chunk_count_source", "")
                          == "plan_attempt_records",
               "clean source: unavailable retrieval diagnostics do not unmeasure trajectory delivery");
        fs::remove_all(dir);
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-embed", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-embed")));
        sources.cognitive_metrics.push_back(metricsRow("plan-embed", "completed", 1.0, 5, 1200));
        sources.generation_calls.push_back(
            generationRow("plan-embed", "gen-plan", "plan", true, 400));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-embed");
        expect(attempt != nullptr, "missing embed: attempt present");
        if (attempt) {
            expect(attempt->at("embedding").at("observed_request_count").value("state", "")
                       == kUnmeasured,
                   "missing embed: observed count unmeasured");
            expect(attempt->at("embedding").at("complete_request_count").value("state", "")
                       == kUnmeasured,
                   "missing embed: complete total unmeasured");
            expect(attempt->at("generation").at("call_count").value("value", 0) == 1,
                   "missing embed: generation count unchanged");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-embed", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-embed")));
        sources.generation_calls.push_back(
            generationRow("plan-embed", "gen-plan", "plan", true, 400));
        sources.generation_calls.push_back(
            embeddingRow("plan-embed", "emb-should-not-count", 1, true, true, false, 12));
        sources.embedding_calls.push_back(
            embeddingRow("plan-embed", "emb-1", 2, true, true, false, 15));
        sources.embedding_calls.push_back(
            embeddingRow("plan-embed", "emb-1", 2, true, true, false, 15));
        sources.embedding_calls.push_back(
            embeddingRow("plan-embed", "emb-2", 1, false, false, true, 8));
        sources.embedding_calls.push_back(
            embeddingRow("", "emb-unowned", 1, true, true, false, 4));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-embed");
        const auto* life = findLifecycle(projection, "plan-embed");
        expect(attempt != nullptr && life != nullptr, "embed telemetry: records present");
        if (attempt && life) {
            expect(attempt->at("generation").at("call_count").value("value", 0) == 1,
                   "embed telemetry: mixed embedding row does not inflate generation count");
            expect(attempt->at("embedding").at("observed_request_count").value("value", 0) == 2,
                   "embed telemetry: duplicate request_id counted once");
            expect(attempt->at("embedding").at("complete_request_count").value("state", "")
                       == kUnmeasured,
                   "embed telemetry: complete total stays unmeasured");
            expect(attempt->at("embedding").value("observed_counts_are_complete_totals", true)
                       == false,
                   "embed telemetry: observed counts are not complete totals");
            expect(attempt->at("embedding").at("observed_sum_elapsed_ms").value("value", 0.0)
                       == 23.0,
                   "embed telemetry: summed request duration recorded");
            expect(attempt->at("embedding").at("wall_clock_ms").value("state", "") == kUnmeasured,
                   "embed telemetry: summed duration is not wall-clock time");
            expect(attempt->at("embedding").at("observed_fallback_count").value("value", 0) == 1,
                   "embed telemetry: fallback counted");
            expect(attempt->at("embedding").at("observed_unusable_output_count").value("value", 0)
                       == 1,
                   "embed telemetry: unusable output counted separately from provider success");
            expect(life->at("observed_embedding_request_count").value("value", 0) == 2,
                   "embed telemetry: lifecycle observed count");
            expect(life->at("complete_embedding_request_count").value("state", "") == kUnmeasured,
                   "embed telemetry: lifecycle complete total unmeasured");
        }
        expect(projection.at("unowned_embedding_requests").at("observed_request_count")
                       .value("value", 0)
                   == 1,
               "embed telemetry: unowned pre-plan row stays unowned");
        expect(projection.at("unowned_embedding_requests").value("attached_to_active_plan", true)
                   == false,
               "embed telemetry: unowned row is not attached to the active plan");
        expect(projection.at("measurement_limitations").dump().find(
                   "pre_plan_goal_embedding_unowned")
                   != std::string::npos,
               "embed telemetry: pre-plan unowned limitation is explicit");
    }

    {
        using Json = nlohmann::json;
        const int done = static_cast<int>(PlanStatus::COMPLETED);
        auto diag = [](const std::string& plan) {
            return Json{{"diagnostics",
                         {{"plan_id", plan}, {"chunks_retrieved", 30}, {"chunks_reranked", 30}}}};
        };
        auto traj = [&](const std::string& plan, int n, const std::string& pred = "") {
            return makeTrajectory(plan, done, 1.0, completeCapture(plan, pred), n);
        };
        auto uncounted = []() {
            return Json{{"step_id", "retrieve-timeout"},
                        {"type", static_cast<int>(StepType::RETRIEVAL)},
                        {"error", "timed out"},
                        {"result", {{"status", "failed"}}}};
        };
        auto is = [&](const Json& o, int v) {
            return o.value("state", "") == kMeasured && o.value("value", -1) == v;
        };
        auto withheld = [&](const Json& o, const std::string& reason) {
            return o.value("state", "") == kUnmeasured && !o.contains("value")
                && o.value("reason", "") == reason;
        };
        const std::string gap = "retrieval_step_count_missing";

        Sources s;
        s.trajectories = {traj("zero", 0), traj("some", 4)};
        s.cognitive_metrics = {metricsRow("zero", "completed", 1.0, 7, 100),
                               metricsRow("met", "completed", 1.0, 6, 100)};
        s.retrieval_diagnostics = {diag("zero"), diag("some"), diag("met"), diag("none")};
        auto p = project(s);
        auto del = [&](const std::string& id) {
            return findAttempt(p, id)->at("retrieval_delivery");
        };
        expect(is(del("zero")["retrieved_chunk_count"], 0),
               "f43: recorded zero survives diagnostics and metrics");
        expect(is(del("some")["retrieved_chunk_count"], 4), "f43: nonzero recorded count kept");
        expect(is(del("met")["retrieved_chunk_count"], 6)
                   && del("met").value("retrieved_chunk_count_source", "") == "cognitive_metrics",
               "f43: diagnostics do not displace metrics fallback");
        expect(del("none")["retrieved_chunk_count"].value("state", "") == kUnmeasured,
               "f43: diagnostics alone leave delivery unmeasured");
        expect(findLifecycle(p, "none")->at("retrieved_chunk_count").value("state", "")
                   == kUnmeasured,
               "f43: diagnostics alone leave lifecycle delivery unmeasured");
        expect(!del("zero").contains("observed_retrieved_chunk_count"),
               "f43: complete counts carry no partial field");
        expect(!findAttempt(p, "zero")->contains("record_origin")
                   && !p["sources"].contains("trajectories")
                   && !findLifecycle(p, "zero")->contains("member_plan_ids"),
               "f43: assembly fields are off by default");

        for (bool with_metrics : {false, true}) {
            s = Sources{};
            Json mixed = traj("mixed", 3);
            mixed["steps"].push_back(uncounted());
            Json only = traj("only", 0);
            only["steps"] = Json::array({uncounted()});
            Json zero = traj("zero", 0);
            zero["steps"].push_back(uncounted());
            Json bad = traj("bad", 0);
            bad["steps"][0]["result"]["retrieved_chunk_count"] = "5";
            s.trajectories = {mixed, only, zero, bad, traj("root", 2)};
            Json child = traj("child", 1, "root");
            child["steps"].push_back(uncounted());
            s.trajectories.push_back(child);
            if (with_metrics) {
                for (const char* id : {"mixed", "only", "zero", "bad", "child"}) {
                    s.cognitive_metrics.push_back(metricsRow(id, "completed", 1.0, 9, 100));
                }
            }
            p = project(s);
            const std::string tag = with_metrics ? "f43 gap+metrics: " : "f43 gap: ";
            for (const char* id : {"mixed", "only", "zero", "bad"}) {
                expect(withheld(del(id)["retrieved_chunk_count"], gap), tag + id + " attempt");
                expect(withheld(findLifecycle(p, id)->at("retrieved_chunk_count"), gap),
                       tag + id + " lifecycle");
            }
            const Json observed = del("mixed")["observed_retrieved_chunk_count"];
            expect(is(observed, 3) && observed.value("complete_total", true) == false
                       && observed.value("uncounted_steps", 0) == 1,
                   tag + "observed count kept as incomplete");
            expect(is(del("zero")["observed_retrieved_chunk_count"], 0),
                   tag + "observed zero kept");
            expect(del("only")["observed_retrieved_chunk_count"].value("state", "")
                       == kUnmeasured,
                   tag + "no observed count is unmeasured");
            const Json& life = *findLifecycle(p, "root");
            expect(withheld(life["retrieved_chunk_count"], gap)
                       && is(life["observed_retrieved_chunk_count"], 3)
                       && life["observed_retrieved_chunk_count"].value("complete_total", true)
                              == false,
                   tag + "chain keeps observed sum only");
        }
    }

    {
        Sources sources;
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-unverified", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-f51-unverified")));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-unverified");
        expect(attempt != nullptr, "f51 unverified: attempt present");
        if (attempt) {
            expect(attempt->at("execution_success").value("value", false) == true,
                   "f51 unverified: mechanical completion stays measured true");
            expect(attempt->at("objective_satisfaction").value("state", "") == kMeasured
                       && attempt->at("objective_satisfaction").value("polarity", "") == "negative",
                   "f51 unverified: model satisfaction keeps recorded polarity");
            expect(attempt->at("verification_status").value("state", "") == kMeasured
                       && attempt->at("verification_status").value("status", "") == "unverified",
                   "f51 unverified: verification status is measured unverified");
            expect(attempt->at("verified_satisfaction").value("state", "") == kUnmeasured
                       && attempt->at("verified_satisfaction").value("reason", "") == "unverified"
                       && !attempt->at("verified_satisfaction").contains("value"),
                   "f51 unverified: verified satisfaction stays unmeasured, not false");
        }
    }

    {
        Sources sources;
        auto goal = axis("evaluated", "negative");
        goal["verified"] = true;
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-verified", static_cast<int>(PlanStatus::COMPLETED), 1.0,
            f51Capture("plan-f51-verified", goal, nullptr, nullptr)));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-verified");
        expect(attempt != nullptr, "f51 verified: attempt present");
        if (attempt) {
            expect(attempt->at("verification_status").value("status", "") == "verified",
                   "f51 verified: verification status is verified");
            expect(attempt->at("verified_satisfaction").value("state", "") == kMeasured
                       && attempt->at("verified_satisfaction").value("polarity", "") == "negative",
                   "f51 verified: verified satisfaction preserves recorded polarity");
            expect(attempt->at("objective_satisfaction").value("polarity", "") == "negative",
                   "f51 verified: model satisfaction polarity stays distinct");
        }
    }

    {
        Sources sources;
        auto goal = axis("evaluated", "positive");
        goal["verified"] = true;
        goal["verified_conflict"] = true;
        auto capture = f51Capture("plan-f51-conflict", goal, nullptr, nullptr);
        capture["evaluation"]["outcome_quality"]["verified"] = true;
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-conflict", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-conflict");
        expect(attempt != nullptr, "f51 conflict: attempt present");
        if (attempt) {
            expect(attempt->at("verification_status").value("status", "") == "conflict",
                   "f51 conflict: verification status records the conflict");
            expect(attempt->at("verified_satisfaction").value("state", "") == kUnmeasured
                       && attempt->at("verified_satisfaction").value("reason", "")
                              == "verified_conflict"
                       && !attempt->at("verified_satisfaction").contains("polarity"),
                   "f51 conflict: conflicting verification is not an authoritative judgment");
            expect(attempt->at("objective_satisfaction").value("polarity", "") == "positive",
                   "f51 conflict: model satisfaction remains separately readable");
        }
    }

    {
        Sources sources;
        auto capture = completeCapture("plan-f51-oq");
        capture["evaluation"]["outcome_quality"]["verified"] = true;
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-oq", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-oq");
        expect(attempt != nullptr, "f51 outcome quality: attempt present");
        if (attempt) {
            expect(attempt->at("stage2").at("outcome_quality").value("verified", false) == true,
                   "f51 outcome quality: verified outcome quality is visible");
            expect(attempt->at("verified_satisfaction").value("state", "") == kUnmeasured
                       && attempt->at("verified_satisfaction").value("reason", "") == "unverified",
                   "f51 outcome quality: verified outcome quality is not verified satisfaction");
        }
    }

    {
        Sources sources;
        auto capture = unevaluatedCapture("plan-f51-uneval", false);
        capture["evaluation"]["goal_progress"] = goalProgress("unevaluated", "", "", "");
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-uneval", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-uneval");
        expect(attempt != nullptr, "f51 unevaluated: attempt present");
        if (attempt) {
            expect(attempt->at("objective_satisfaction").value("state", "") == kUnknown,
                   "f51 unevaluated: model satisfaction stays unknown");
            expect(attempt->at("verified_satisfaction").value("state", "") == kUnmeasured,
                   "f51 unevaluated: verified satisfaction stays unmeasured");
            expect(attempt->at("goal_progress").value("state", "") == kUnknown,
                   "f51 unevaluated: unevaluated progress stays unknown");
            expect(attempt->at("assessment_classification").value("state", "") == kUnknown
                       && attempt->at("assessment_classification").value("skip_reason", "")
                              == "goal_satisfaction_unavailable"
                       && !attempt->at("assessment_classification").contains("class"),
                   "f51 unevaluated: unavailable satisfaction is not a blocked objective");
            expect(attempt->at("assessment_classification")
                           .value("unavailable_satisfaction_is_not_evidence_of_blocked_objective",
                                  false)
                       == true,
                   "f51 unevaluated: classification records the unavailable-satisfaction limit");
        }
    }

    {
        Sources sources;
        auto traj = makeTrajectory("plan-f51-missing", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                   completeCapture("plan-f51-missing"));
        traj.erase("capture");
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-missing");
        expect(attempt != nullptr, "f51 missing capture: attempt present");
        if (attempt) {
            expect(attempt->at("verification_status").value("state", "") == kUnmeasured
                       && attempt->at("verified_satisfaction").value("state", "") == kUnmeasured
                       && attempt->at("goal_progress").value("state", "") == kUnmeasured
                       && attempt->at("information_requirements").value("state", "") == kUnmeasured
                       && attempt->at("assessment_classification").value("state", "")
                              == kUnmeasured,
                   "f51 missing capture: F.5.1 joins stay unmeasured");
            expect(attempt->at("assessment_classification").value("skip_reason", "")
                       == "evaluation_missing"
                       && !attempt->at("assessment_classification").contains("class"),
                   "f51 missing capture: missing evaluation is not a blocked objective");
        }
    }

    {
        Sources sources;
        auto goal = axis("evaluated", "positive");
        auto capture = f51Capture("plan-f51-empty", goal,
                                  goalProgress("provisional", "", "", "none"),
                                  requirementsEnvelope(nlohmann::json::array()));
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-empty", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-empty");
        expect(attempt != nullptr, "f51 empty progress: attempt present");
        if (attempt) {
            expect(attempt->at("goal_progress").value("state", "") == kMeasured
                       && attempt->at("goal_progress").value("unresolved_reason", "missing") == "",
                   "f51 empty progress: evaluated empty unresolved_reason is measured");
            expect(attempt->at("information_requirements").value("state", "") == kMeasured
                       && attempt->at("information_requirements").value("item_count", -1) == 0,
                   "f51 empty progress: empty envelope is measured count 0");
        }
    }

    {
        Sources sources;
        auto goal = axis("evaluated", "negative");
        nlohmann::json item = {
            {"requirement_id", "req-1"},
            {"statement", "Need the catalog page"},
            {"status", "provisional"},
            {"source", {{"kind", "stage2_assessment"}, {"trajectory_id", "traj-plan-f51-item"}}},
            {"next_action_or_blocker", "Retrieve the catalog"},
            {"next_capability", "retrieval"},
            {"further_reasoning_productive", "yes"},
        };
        auto capture = f51Capture(
            "plan-f51-item", goal,
            goalProgress("provisional", "Need the catalog page", "Retrieve the catalog",
                         "retrieval"),
            requirementsEnvelope(nlohmann::json::array({item})));
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-item", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-item");
        expect(attempt != nullptr, "f51 item: attempt present");
        if (attempt) {
            const auto& req = attempt->at("information_requirements");
            expect(req.value("state", "") == kMeasured && req.value("item_count", 0) == 1,
                   "f51 item: stored requirement is copied");
            expect(req["items"][0].value("statement", "") == "Need the catalog page"
                       && req["items"][0].value("requirement_id", "") == "req-1"
                       && !req["items"][0].contains("justification")
                       && !req["items"][0].contains("epistemic_class"),
                   "f51 item: copied fields omit invented justification");
            expect(attempt->at("goal_progress").value("unresolved_reason", "")
                       == "Need the catalog page",
                   "f51 item: unresolved_reason is copied from goal_progress");
        }
    }

    {
        Sources sources;
        auto capture = completeCapture("plan-f51-malformed");
        capture["information_requirements"] = {{"scope", "post_attempt_stage2_assessment_only"},
                                               {"items", "not-an-array"}};
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-malformed", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-malformed");
        expect(attempt != nullptr, "f51 malformed: attempt present");
        if (attempt) {
            expect(attempt->at("information_requirements").value("state", "") == kUnmeasured
                       && attempt->at("information_requirements").value("reason", "")
                              == "information_requirements_malformed"
                       && !attempt->at("information_requirements").contains("item_count"),
                   "f51 malformed: malformed envelope is unmeasured, not zero");
        }
    }

    {
        Sources sources;
        auto capture = f51Capture("plan-f51-satisfied", axis("evaluated", "positive"),
                                  goalProgress("provisional", "", "", "none"), nullptr);
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-satisfied", static_cast<int>(PlanStatus::FAILED), 0.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-satisfied");
        expect(attempt != nullptr, "f51 satisfied class: attempt present");
        if (attempt) {
            expect(attempt->at("execution_success").value("value", true) == false,
                   "f51 satisfied class: execution failure stays separate");
            expect(attempt->at("assessment_classification").value("state", "") == kMeasured
                       && attempt->at("assessment_classification").value("class", "") == "satisfied"
                       && attempt->at("assessment_classification").value("observation_only", false)
                              == true
                       && attempt->at("assessment_classification")
                                  .value("authorizes_continuation", true)
                              == false,
                   "f51 satisfied class: positive satisfaction classifies satisfied diagnostically");
            expect(attempt->at("assessment_classification")["assumed_context"].value(
                       "reflection_count", -1)
                       == 0
                       && attempt->at("assessment_classification")["unavailable_runtime_constraints"]
                                  .dump()
                                  .find("tool_registry")
                              != std::string::npos,
                   "f51 satisfied class: assumed context and unavailable constraints are explicit");
        }
    }

    {
        Sources sources;
        auto capture = f51Capture(
            "plan-f51-actionable", axis("evaluated", "negative"),
            goalProgress("provisional", "missing page", "Retrieve the missing page", "retrieval"),
            nullptr);
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-actionable", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-actionable");
        expect(attempt != nullptr, "f51 actionable: attempt present");
        if (attempt) {
            expect(attempt->at("assessment_classification").value("class", "") == "actionable",
                   "f51 actionable: negative satisfaction with retrieval is actionable");
        }
    }

    {
        Sources sources;
        auto capture = f51Capture("plan-f51-blocked", axis("evaluated", "negative"),
                                  goalProgress("provisional", "still unresolved", "", "none"),
                                  nullptr);
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-blocked", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-blocked");
        expect(attempt != nullptr, "f51 blocked: attempt present");
        if (attempt) {
            expect(attempt->at("assessment_classification").value("class", "") == "blocked"
                       && attempt->at("assessment_classification").value("skip_reason", "")
                              == "unresolved_without_next_action",
                   "f51 blocked: available negative satisfaction without a next action is blocked");
        }
    }

    {
        Sources sources;
        auto capture = f51Capture(
            "plan-f51-tool", axis("evaluated", "negative"),
            goalProgress("provisional", "need tests", "Run the tests", "tool", "run_tests"),
            nullptr);
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-tool", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-tool");
        expect(attempt != nullptr, "f51 tool: attempt present");
        if (attempt) {
            expect(attempt->at("assessment_classification").value("state", "") == kUnmeasured
                       && attempt->at("assessment_classification").value("reason", "")
                              == "tool_permission_not_recorded"
                       && attempt->at("assessment_classification").value("next_tool", "")
                              == "run_tests"
                       && !attempt->at("assessment_classification").contains("class"),
                   "f51 tool: tool permission is unmeasured and not a measured block");
        }
    }

    {
        Sources sources;
        auto capture = completeCapture("plan-f51-mid");
        capture["mid_episode_assessment"] = {{"status", "accepted"},
                                             {"goal_satisfaction", axis("evaluated", "positive")}};
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-mid", static_cast<int>(PlanStatus::COMPLETED), 1.0, capture));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f51-mid");
        expect(attempt != nullptr, "f51 mid-episode: attempt present");
        if (attempt) {
            expect(attempt->at("objective_satisfaction").value("polarity", "") == "negative",
                   "f51 mid-episode: in-episode checkpoint does not rewrite Stage 2 satisfaction");
            expect(attempt->at("goal_progress").value("state", "") == kUnmeasured,
                   "f51 mid-episode: checkpoint is not read as post-attempt progress");
        }
    }

    {
        Sources sources;
        auto terminal_goal = axis("evaluated", "negative");
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-root", static_cast<int>(PlanStatus::FAILED), 0.0,
            f51Capture("plan-f51-root", axis("evaluated", "positive"),
                       goalProgress("provisional", "", "", "none"),
                       requirementsEnvelope(nlohmann::json::array()))));
        sources.trajectories.push_back(makeTrajectory(
            "plan-f51-succ", static_cast<int>(PlanStatus::COMPLETED), 1.0,
            f51Capture("plan-f51-succ", terminal_goal,
                       goalProgress("provisional", "still missing", "Retrieve again", "retrieval"),
                       requirementsEnvelope(nlohmann::json::array(
                           {{{"requirement_id", "req-term"},
                             {"statement", "still missing"},
                             {"status", "provisional"}}})),
                       "plan-f51-root")));
        const auto projection = project(sources);
        const auto* succ = findAttempt(projection, "plan-f51-succ");
        const auto* life = findLifecycle(projection, "plan-f51-root");
        expect(succ && life, "f51 lifecycle: chain present");
        if (succ && life) {
            expect(life->at("verified_satisfaction") == succ->at("verified_satisfaction")
                       && life->at("goal_progress") == succ->at("goal_progress")
                       && life->at("information_requirements")
                              == succ->at("information_requirements")
                       && life->at("assessment_classification")
                              == succ->at("assessment_classification"),
                   "f51 lifecycle: F.5.1 fields copy the terminal attempt");
            expect(life->at("information_requirements").value("item_count", 0) == 1,
                   "f51 lifecycle: requirement counts are not summed across the chain");
        }
    }

    {
        Sources sources;
        sources.assembly_fields = true;
        sources.trajectories.push_back(
            makeTrajectory("plan-f51-gap-root", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-f51-gap-root")));
        Thoth::LifecycleObservation::UnrecordedSuccessor successor;
        successor.plan_id = "plan-f51-gap-succ";
        successor.links.push_back({"plan-f51-gap-root", "traj-plan-f51-gap-root", "plans"});
        sources.unrecorded_successors.push_back(successor);
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-f51-gap-root");
        expect(life != nullptr, "f51 withhold: lifecycle present");
        if (life) {
            expect(life->value("lineage_issue", "") == "successor_trajectory_missing"
                       || (life->contains("lineage_issues")
                           && life->at("lineage_issues").dump().find("successor_trajectory_missing")
                                  != std::string::npos),
                   "f51 withhold: missing successor keeps the lineage issue");
            expect(life->at("verified_satisfaction").value("state", "") == kUnmeasured
                       && life->at("verified_satisfaction").value("reason", "")
                              == "successor_trajectory_missing"
                       && life->at("goal_progress").value("state", "") == kUnmeasured
                       && life->at("information_requirements").value("state", "") == kUnmeasured
                       && life->at("assessment_classification").value("state", "") == kUnmeasured
                       && life->at("verification_status").value("state", "") == kUnmeasured,
                   "f51 withhold: missing successor withholds F.5.1 lifecycle fields");
            expect(!life->at("assessment_classification").contains("class"),
                   "f51 withhold: withheld classification is not a blocked objective");
        }
    }

    {
        const std::string same = "duplicate chunk text";
        const std::string hash = Thoth::sha256Hex(same);
        nlohmann::json traj = makeTrajectory("plan-f52-dup", static_cast<int>(PlanStatus::COMPLETED),
                                             1.0, completeCapture("plan-f52-dup"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 2},
               {"data",
                {{"chunks", nlohmann::json::array({{{"file", "a.txt"}, {"content", same}},
                                                  {{"file", "b.txt"}, {"content", same}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", hash},
                                        {"file", "a.txt"}}})},
               {"cm1_included_content_sha256", nlohmann::json::array({hash})},
               {"synthesis_context_truncated", true},
               {"synthesis_output_incomplete", false}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-dup");
        expect(attempt != nullptr, "f52 duplicate: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition").value("state", "") == kMeasured
                       && attempt->at("information_acquisition").value("complete_total", false)
                              == true,
                   "f52 duplicate: acquisition set is complete");
            const auto& delivered =
                attempt->at("information_delivery")["steps"][0]["included_evidence"][0];
            expect(delivered.value("state", "") == kMeasured
                       && delivered.value("chunk_index", -1) == 0
                       && delivered.value("content_sha256", "") == hash,
                   "f52 duplicate: delivery uses source_step_id, chunk_index, and hash");
            const auto& omission = attempt->at("information_omission");
            expect(omission.value("state", "") == kMeasured
                       && omission.at("omitted_count").value("value", -1) == 1,
                   "f52 duplicate: omitted occurrence is counted separately from duplicate content");
            bool saw_omitted_index_one = false;
            for (const auto& row : omission["steps"][0]["observed_omitted_or_unestablished"]) {
                if (row.value("relationship", "") == "omitted" && row.value("chunk_index", -1) == 1
                    && row.value("content_sha256", "") == hash) {
                    saw_omitted_index_one = true;
                }
            }
            expect(saw_omitted_index_one,
                   "f52 duplicate: second occurrence with the same hash stays a distinct omission");
            expect(attempt->at("semantic_reliance").value("state", "") == kUnmeasured
                       && attempt->at("actual_contribution").value("state", "") == kUnmeasured,
                   "f52 duplicate: delivery is not reliance or contribution");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-mismatch",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-mismatch"));
        const std::string content = "only stored chunk";
        const std::string hash = Thoth::sha256Hex(content);
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 2},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", hash}}})},
               {"synthesis_context_truncated", false}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-mismatch");
        expect(attempt != nullptr, "f52 mismatch: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition").value("complete_total", true) == false
                       && attempt->at("information_acquisition")["incomplete_reasons"].dump().find(
                              "count_content_mismatch")
                              != std::string::npos,
                   "f52 mismatch: count/content mismatch qualifies acquisition");
            expect(attempt->at("information_delivery")["steps"][0]["included_evidence"][0]
                           .value("state", "")
                       == kMeasured,
                   "f52 mismatch: established delivery observation is preserved");
            expect(attempt->at("information_omission").value("complete_total", true) == false
                       && attempt->at("information_omission").at("omitted_count").value("state", "")
                              == kUnmeasured,
                   "f52 mismatch: incomplete acquisition does not claim a complete omission total");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-absent-chunks",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-absent-chunks"));
        traj["steps"] = nlohmann::json::array({
            retrievalStep(1),
            synthesisStep(1, false),
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-absent-chunks");
        expect(attempt != nullptr, "f52 absent chunks: attempt present");
        if (attempt) {
            expect(attempt->at("retrieval_delivery").at("retrieved_chunk_count").value("value", 0)
                       == 1,
                   "f52 absent chunks: established retrieval count stays measured");
            expect(attempt->at("information_acquisition").value("complete_total", true) == false
                       && attempt->at("information_acquisition")["incomplete_reasons"].dump().find(
                              "acquisition_chunks_absent")
                              != std::string::npos,
                   "f52 absent chunks: missing chunk contents qualify acquisition");
            expect(attempt->at("information_omission").at("omitted_count").value("state", "")
                       == kUnmeasured,
                   "f52 absent chunks: omission total stays unmeasured");
        }
    }

    {
        const std::string content = "resolvable chunk";
        const std::string hash = Thoth::sha256Hex(content);
        nlohmann::json traj = makeTrajectory("plan-f52-malformed",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-malformed"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"content_sha256", hash}}})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-malformed");
        expect(attempt != nullptr, "f52 malformed ref: attempt present");
        if (attempt) {
            expect(attempt->at("information_delivery")["steps"][0]["included_evidence"][0]
                           .value("reason", "")
                       == "malformed_delivery_reference",
                   "f52 malformed ref: missing chunk_index is malformed");
            expect(attempt->at("information_omission").value("complete_total", true) == false
                       && attempt->at("information_omission").at("omitted_count").value("state", "")
                              == kUnmeasured,
                   "f52 malformed ref: omission total stays unmeasured");
        }
    }

    {
        const std::string content = "resolvable chunk";
        nlohmann::json traj = makeTrajectory("plan-f52-unresolved",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-unresolved"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", "deadbeef"}}})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-unresolved");
        expect(attempt != nullptr, "f52 unresolved ref: attempt present");
        if (attempt) {
            expect(attempt->at("information_delivery")["steps"][0]["included_evidence"][0]
                           .value("reason", "")
                       == "unresolved_delivery_reference",
                   "f52 unresolved ref: hash mismatch is unresolved");
            expect(attempt->at("information_acquisition").value("complete_total", false) == true,
                   "f52 unresolved ref: acquisition observation stays established");
            expect(attempt->at("information_omission").at("omitted_count").value("state", "")
                       == kUnmeasured,
                   "f52 unresolved ref: omission total stays unmeasured");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-comp-omit",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-comp-omit"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "eval-1"},
             {"type", static_cast<int>(StepType::TOOL)},
             {"tool", {{"name", "evaluate"}}},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"data",
                {{"kind", "framework_computation"},
                 {"verification_scope", "arithmetic_comparison_boolean_only"},
                 {"ops", nlohmann::json::array()}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence", nlohmann::json::array()},
               {"included_computations",
                nlohmann::json::array({{{"source_step_id", "eval-1"},
                                        {"delivery", "omitted"},
                                        {"content_sha256", "comp-hash"}}})},
               {"computations_delivery", "omitted"}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-comp-omit");
        expect(attempt != nullptr, "f52 computation omit: attempt present");
        if (attempt) {
            const auto& later = attempt->at("operation_records")["computations"][0]["later_delivery"][0];
            expect(later.value("state", "") == kMeasured
                       && later.value("explicit_omission", false) == true
                       && later.value("delivery", "") == "omitted",
                   "f52 computation omit: explicit omitted delivery is measured");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-comp-absent",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-comp-absent"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "eval-1"},
             {"type", static_cast<int>(StepType::TOOL)},
             {"tool", {{"name", "evaluate"}}},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"data",
                {{"kind", "framework_computation"},
                 {"ops", nlohmann::json::array()}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result", {{"status", "success"}, {"included_evidence", nlohmann::json::array()}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-comp-absent");
        expect(attempt != nullptr, "f52 computation absent: attempt present");
        if (attempt) {
            const auto& later = attempt->at("operation_records")["computations"][0]["later_delivery"][0];
            expect(later.value("state", "") == kUnmeasured
                       && later.value("reason", "") == "computation_delivery_absent"
                       && later.value("explicit_omission", true) == false,
                   "f52 computation absent: missing delivery record stays unmeasured");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-zero", static_cast<int>(PlanStatus::COMPLETED),
                                             1.0, completeCapture("plan-f52-zero"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 0},
               {"data", {{"chunks", nlohmann::json::array()}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"}, {"included_evidence", nlohmann::json::array()}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-zero");
        expect(attempt != nullptr, "f52 zero: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition").value("state", "") == kMeasured
                       && attempt->at("information_acquisition")["steps"][0]["retrieved_chunk_count"]
                                  .value("value", -1)
                              == 0
                       && attempt->at("information_acquisition").value("complete_total", false)
                              == true,
                   "f52 zero: recorded retrieval zero remains a measured complete set");
            expect(attempt->at("information_omission").at("omitted_count").value("value", -1) == 0,
                   "f52 zero: empty acquisition yields a measured empty omission total");
        }
    }

    {
        const std::string content = "hashed stored chunk";
        const std::string hash = Thoth::sha256Hex(content);
        nlohmann::json traj = makeTrajectory("plan-f52-hash", static_cast<int>(PlanStatus::COMPLETED),
                                             1.0, completeCapture("plan-f52-hash"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", hash}}})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-hash");
        expect(attempt != nullptr, "f52 hash: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition")["steps"][0]["chunks"][0].value(
                       "content_sha256", "")
                       == hash,
                   "f52 hash: stored chunk content yields a computed hash");
            expect(attempt->at("information_delivery")["steps"][0]["included_evidence"][0].value(
                       "resolved", false)
                       == true,
                   "f52 hash: included ref resolves against the named retrieval step");
            expect(attempt->at("information_omission").at("omitted_count").value("value", -1) == 0,
                   "f52 hash: delivered occurrence is not counted as omitted");
        }
    }

    {
        const std::string content = "kept chunk";
        const std::string hash = Thoth::sha256Hex(content);
        nlohmann::json traj = makeTrajectory("plan-f52-empty-chunk",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-empty-chunk"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 2},
               {"data",
                {{"chunks", nlohmann::json::array({{{"file", "empty.txt"}, {"content", ""}},
                                                  {{"file", "keep.txt"},
                                                   {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 1},
                                        {"content_sha256", hash}}})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-empty-chunk");
        expect(attempt != nullptr, "f52 empty chunk: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition")["steps"][0]["chunks"][0].value(
                       "eligible_for_delivery", true)
                       == false,
                   "f52 empty chunk: empty content is ineligible for delivery");
            bool saw_ineligible = false;
            for (const auto& row :
                 attempt->at("information_omission")["steps"][0]["observed_omitted_or_unestablished"]) {
                if (row.value("relationship", "") == "ineligible" && row.value("chunk_index", -1) == 0) {
                    saw_ineligible = true;
                }
            }
            expect(saw_ineligible, "f52 empty chunk: empty content is ineligible, not delivered");
            expect(attempt->at("information_omission").at("omitted_count").value("value", -1) == 0,
                   "f52 empty chunk: ineligible content is not counted as an omitted delivery");
        }
    }

    {
        const std::string content = "absent evidence chunk";
        nlohmann::json traj = makeTrajectory("plan-f52-absent-evidence",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-absent-evidence"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result", {{"status", "success"}, {"synthesis_context_truncated", false}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-absent-evidence");
        expect(attempt != nullptr, "f52 absent evidence: attempt present");
        if (attempt) {
            expect(attempt->at("information_delivery")["steps"][0].value("reason", "")
                       == "included_evidence_absent",
                   "f52 absent evidence: missing included_evidence leaves delivery unmeasured");
            expect(attempt->at("information_omission").at("omitted_count").value("state", "")
                       == kUnmeasured,
                   "f52 absent evidence: missing included_evidence leaves omission unmeasured");
        }
    }

    {
        const std::string content = "conflict hash chunk";
        const std::string hash = Thoth::sha256Hex(content);
        nlohmann::json traj = makeTrajectory("plan-f52-hash-conflict",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-hash-conflict"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", content}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", hash}}})},
               {"cm1_included_content_sha256", nlohmann::json::array({"other-hash"})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-hash-conflict");
        expect(attempt != nullptr, "f52 hash conflict: attempt present");
        if (attempt) {
            const auto& delivered = attempt->at("information_delivery")["steps"][0];
            expect(delivered.at("hash_list_agreement").value("value", true) == false
                       && delivered.at("hash_list_agreement").value("reason", "")
                              == "hash_list_conflict"
                       && delivered.value("authoritative_delivered_hashes", true) == false,
                   "f52 hash conflict: disagreeing hash lists are not an authoritative delivered set");
            expect(attempt->at("information_omission").at("omitted_count").value("state", "")
                       == kUnmeasured,
                   "f52 hash conflict: omission total stays unmeasured");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-diag", static_cast<int>(PlanStatus::COMPLETED),
                                             1.0, completeCapture("plan-f52-diag"));
        Sources sources;
        sources.trajectories.push_back(traj);
        sources.retrieval_diagnostics.push_back(
            {{"diagnostics",
              {{"plan_id", "plan-f52-diag"},
               {"chunks_retrieved", 9},
               {"chunk_hashes", nlohmann::json::array({"diag-hash"})}}}});
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-diag");
        expect(attempt != nullptr, "f52 diagnostics: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition").value("complete_total", true) == false
                       && attempt->at("information_acquisition").dump().find("diag-hash")
                              == std::string::npos,
                   "f52 diagnostics: diagnostics do not supply delivered counts or hashes");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-tool", static_cast<int>(PlanStatus::COMPLETED),
                                             1.0, completeCapture("plan-f52-tool"));
        traj["steps"] = nlohmann::json::array({
            {{"step_id", "tool-1"},
             {"type", static_cast<int>(StepType::TOOL)},
             {"tool", {{"name", "summarize_text"}}},
             {"error", ""},
             {"result", {{"status", "success"}, {"data", {{"summary", "recorded"}}}}}},
            {{"step_id", "eval-1"},
             {"type", static_cast<int>(StepType::TOOL)},
             {"tool", {{"name", "evaluate"}}},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"data",
                {{"kind", "framework_computation"},
                 {"verification_scope", "arithmetic_comparison_boolean_only"}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence", nlohmann::json::array()},
               {"included_computations",
                nlohmann::json::array({{{"source_step_id", "eval-1"},
                                        {"delivery", "full"},
                                        {"content_sha256", "comp-full"}}})},
               {"computations_delivery", "full"}}}},
        });
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-tool");
        expect(attempt != nullptr, "f52 tool: attempt present");
        if (attempt) {
            expect(attempt->at("operation_records")["tool_steps"][0].at("status").value("value", false)
                       == true,
                   "f52 tool: tool success is recorded");
            expect(attempt->at("semantic_reliance").value("state", "") == kUnmeasured
                       && attempt->at("actual_contribution").value("state", "") == kUnmeasured,
                   "f52 tool: reliance and contribution stay unmeasured");
            const auto& later = attempt->at("operation_records")["computations"][0]["later_delivery"][0];
            expect(later.value("state", "") == kMeasured && later.value("delivery", "") == "full"
                       && later.value("explicit_omission", true) == false,
                   "f52 tool: full computation delivery is copied");
        }
    }

    {
        nlohmann::json traj = makeTrajectory("plan-f52-no-steps",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-no-steps"));
        traj.erase("steps");
        Sources sources;
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-no-steps");
        expect(attempt != nullptr, "f52 missing steps: attempt present");
        if (attempt) {
            expect(attempt->at("information_acquisition").value("state", "") == kUnmeasured
                       && attempt->at("information_delivery").value("reason", "")
                              == "trajectory_steps_absent"
                       && attempt->at("information_omission").value("state", "") == kUnmeasured
                       && attempt->at("operation_records").value("state", "") == kUnmeasured,
                   "f52 missing steps: missing trajectory steps leave F.5.2 joins unmeasured");
        }
    }

    {
        const std::string same = "lifecycle copy chunk";
        const std::string hash = Thoth::sha256Hex(same);
        nlohmann::json root = makeTrajectory("plan-f52-life-root",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f52-life-root"));
        nlohmann::json succ = makeTrajectory("plan-f52-life-succ",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f52-life-succ", "plan-f52-life-root"));
        succ["steps"] = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", static_cast<int>(StepType::RETRIEVAL)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"retrieved_chunk_count", 1},
               {"data", {{"chunks", nlohmann::json::array({{{"file", "a.txt"},
                                                           {"content", same}}})}}}}}},
            {{"step_id", "synthesize"},
             {"type", static_cast<int>(StepType::LLM)},
             {"error", ""},
             {"result",
              {{"status", "success"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"chunk_index", 0},
                                        {"content_sha256", hash}}})}}}},
        });
        Sources sources;
        sources.trajectories.push_back(root);
        sources.trajectories.push_back(succ);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f52-life-succ");
        const auto* life = findLifecycle(projection, "plan-f52-life-root");
        expect(attempt && life, "f52 lifecycle: chain present");
        if (attempt && life) {
            expect(life->at("information_acquisition") == attempt->at("information_acquisition")
                       && life->at("information_delivery") == attempt->at("information_delivery")
                       && life->at("information_omission") == attempt->at("information_omission")
                       && life->at("operation_records") == attempt->at("operation_records")
                       && life->at("semantic_reliance") == attempt->at("semantic_reliance")
                       && life->at("actual_contribution") == attempt->at("actual_contribution"),
                   "f52 lifecycle: F.5.2 fields copy the terminal attempt");
        }
    }

    {
        Sources sources;
        sources.assembly_fields = true;
        sources.trajectories.push_back(
            makeTrajectory("plan-f52-gap-root", static_cast<int>(PlanStatus::COMPLETED), 1.0,
                           completeCapture("plan-f52-gap-root")));
        Thoth::LifecycleObservation::UnrecordedSuccessor successor;
        successor.plan_id = "plan-f52-gap-succ";
        successor.links.push_back({"plan-f52-gap-root", "traj-plan-f52-gap-root", "plans"});
        sources.unrecorded_successors.push_back(successor);
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-f52-gap-root");
        expect(life != nullptr, "f52 withhold: lifecycle present");
        if (life) {
            expect(life->at("information_acquisition").value("state", "") == kUnmeasured
                       && life->at("information_delivery").value("state", "") == kUnmeasured
                       && life->at("information_omission").value("state", "") == kUnmeasured
                       && life->at("operation_records").value("state", "") == kUnmeasured
                       && life->at("semantic_reliance").value("reason", "")
                              == "successor_trajectory_missing",
                   "f52 withhold: missing successor withholds F.5.2 lifecycle fields");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-plain",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-plain"));
        traj["revisions"] = nlohmann::json::array();
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-plain");
        expect(attempt != nullptr, "f53 none: attempt present");
        if (attempt) {
            expect(attempt->at("correction_assessment").value("state", "") == kInapplicable
                       && attempt->at("correction_initiation").value("state", "") == kInapplicable
                       && attempt->at("correction_action_completion").value("state", "")
                              == kInapplicable
                       && attempt->at("substantive_change").value("state", "") == kInapplicable
                       && attempt->at("correction_assessment").value("reason", "")
                              == "no_correction_recorded",
                   "f53 none: absent correction is inapplicable, not a failure");
            expect(attempt->at("verified_problem_resolution").value("state", "") == kUnmeasured
                       && attempt->at("verified_problem_resolution").value("reason", "")
                              == "correction_does_not_establish_verified_resolution"
                       && attempt->at("correction_causality").value("state", "") == kUnmeasured
                       && attempt->at("correction_effectiveness").value("state", "")
                              == kUnmeasured,
                   "f53 none: verified resolution, causality, and effectiveness stay unmeasured");
            expect(attempt->value("revisions_array_usable", true) == false,
                   "f53 none: empty revisions[] is not a usable revision history");
            expect(attempt->at("outcome_changes").value("state", "") == kUnmeasured
                       && attempt->at("outcome_changes").value("reason", "")
                              == "no_comparable_before_after_on_attempt"
                       && attempt->at("subsequent_outcomes").value("state", "") == kMeasured
                       && !attempt->at("subsequent_outcomes")["records"].empty(),
                   "f53 none: subsequent outcomes stay separate from comparable changes");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-rev",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f53-rev"));
        traj["revisions"] = nlohmann::json::array({nlohmann::json::object()});
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-rev", "gen-rev", "accepted", false));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-rev");
        expect(attempt != nullptr, "f53 accepted revision: attempt present");
        if (attempt) {
            expect(attempt->value("revisions_array_usable", false) == true,
                   "f53 accepted revision: non-empty revisions[] is usable as a history flag");
            expect(attempt->at("correction_initiation").value("state", "") == kMeasured
                       && recordsContainKind(attempt->at("correction_initiation"), "plan_revision"),
                   "f53 accepted revision: revision generation is initiation");
            const auto* done = firstRecord(attempt->at("correction_action_completion"));
            expect(attempt->at("correction_action_completion").value("state", "") == kMeasured
                       && done && done->value("action_completed", false)
                       && done->value("substantive_change_established", true) == false,
                   "f53 accepted revision: accepted revision is action completion only");
            expect(attempt->at("substantive_change").value("state", "") == kUnmeasured
                       && firstRecord(attempt->at("substantive_change"))
                       && firstRecord(attempt->at("substantive_change"))->value("reason", "")
                              == "accepted_revision_is_not_substantive_change",
                   "f53 accepted revision: accepted revision does not establish substantive change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-keep",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-keep"));
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-keep", "gen-keep", "kept_existing", true));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-keep");
        expect(attempt != nullptr, "f53 kept existing: attempt present");
        if (attempt) {
            expect(attempt->at("correction_initiation").value("state", "") == kMeasured
                       && attempt->at("correction_action_completion").value("state", "")
                              == kMeasured
                       && attempt->at("substantive_change").value("state", "") == kUnmeasured
                       && firstRecord(attempt->at("substantive_change"))
                       && firstRecord(attempt->at("substantive_change"))->value("reason", "")
                              == "accepted_revision_is_not_substantive_change",
                   "f53 kept existing: keep-existing completion is not substantive change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-changed",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-changed"));
        traj["plan_initial"]["steps"] = nlohmann::json::array(
            {{{"step_id", "retrieve-context"}}, {{"step_id", "synthesize"}}});
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-changed", "gen-changed", "accepted", false));
        sources.plan_snapshots.push_back(
            {{"plan_id", "plan-f53-changed"},
             {"steps",
              nlohmann::json::array({{{"step_id", "retrieve-context"}},
                                     {{"step_id", "igap-ret-1"}},
                                     {{"step_id", "synthesize"}}})}});
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-changed");
        expect(attempt != nullptr, "f53 snapshot change: attempt present");
        if (attempt) {
            const auto* rec = firstRecord(attempt->at("substantive_change"));
            expect(attempt->at("substantive_change").value("state", "") == kMeasured && rec
                       && rec->value("changed", false) == true
                       && rec->value("source", "") == "plan_initial_vs_plan_snapshot",
                   "f53 snapshot change: comparable plan snapshots establish substantive change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-same",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-same"));
        traj["plan_initial"]["steps"] = nlohmann::json::array(
            {{{"step_id", "retrieve-context"}}, {{"step_id", "synthesize"}}});
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-same", "gen-same", "accepted", false));
        sources.checkpoint_snapshots.push_back(
            {{"plan_id", "plan-f53-same"},
             {"steps",
              nlohmann::json::array(
                  {{{"step_id", "retrieve-context"}}, {{"step_id", "synthesize"}}})}});
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-same");
        expect(attempt != nullptr, "f53 snapshot same: attempt present");
        if (attempt) {
            const auto* rec = firstRecord(attempt->at("substantive_change"));
            expect(attempt->at("substantive_change").value("state", "") == kMeasured && rec
                       && rec->value("changed", true) == false
                       && rec->value("reason", "") == "accepted_revision_is_not_substantive_change",
                   "f53 snapshot same: identical snapshots measure no substantive change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-recover",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-recover"));
        traj["capture"]["information_gap_assessment"] = {
            {"attempts", 1},
            {"considered_step_ids", nlohmann::json::array({"synthesize"})},
            {"records",
             nlohmann::json::array({{{"after_step_id", "synthesize"},
                                     {"status", "gap"},
                                     {"goal_accomplished", "no"},
                                     {"unresolved", "need more evidence"}}})},
        };
        traj["steps"].push_back(recoveryRetrieval("igap-ret-1", {{"retrieved_chunk_count", 1}}));
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-recover");
        expect(attempt != nullptr, "f53 recovery presence: attempt present");
        if (attempt) {
            expect(attempt->at("correction_assessment").value("state", "") == kMeasured
                       && recordsContainKind(attempt->at("correction_assessment"),
                                             "information_gap_assessment"),
                   "f53 recovery presence: gap envelope is assessment");
            const auto* done = firstRecord(attempt->at("correction_action_completion"));
            expect(attempt->at("correction_action_completion").value("state", "") == kMeasured
                       && done && done->value("step_recorded", false)
                       && done->at("retrieval_success").value("state", "") == kUnmeasured
                       && done->at("retrieval_success").value("reason", "")
                              == "recovery_step_presence_is_not_retrieval_success",
                   "f53 recovery presence: recovery-step presence is not retrieval success");
            expect(attempt->at("substantive_change").value("state", "") == kUnmeasured
                       && firstRecord(attempt->at("substantive_change"))
                       && firstRecord(attempt->at("substantive_change"))->value("reason", "")
                              == "recovery_step_presence_is_not_substantive_change",
                   "f53 recovery presence: recovery-step presence is not substantive change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-recover-ok",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-recover-ok"));
        traj["capture"]["information_gap_assessment"] = {
            {"attempts", 1},
            {"recovery_added_new_content", true},
            {"records", nlohmann::json::array()},
        };
        traj["steps"].push_back(
            recoveryRetrieval("igap-ret-1", {{"status", "success"}, {"retrieved_chunk_count", 2}}));
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-recover-ok");
        expect(attempt != nullptr, "f53 recovery success: attempt present");
        if (attempt) {
            const auto* done = firstRecord(attempt->at("correction_action_completion"));
            expect(done && done->at("retrieval_success").value("state", "") == kMeasured
                       && done->at("retrieval_success").value("value", false) == true,
                   "f53 recovery success: recorded retrieval status establishes success");
            expect(attempt->at("substantive_change").value("state", "") == kMeasured
                       && firstRecord(attempt->at("substantive_change"))
                       && firstRecord(attempt->at("substantive_change"))
                              ->value("changed", false) == true,
                   "f53 recovery success: recovery_added_new_content is substantive change evidence");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f53-self",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f53-self"));
        traj["steps"].push_back(selfCorrectStep(false, "missing citation"));
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f53-self");
        expect(attempt != nullptr, "f53 self_correct: attempt present");
        if (attempt) {
            expect(attempt->at("correction_assessment").value("state", "") == kMeasured
                       && recordsContainKind(attempt->at("correction_assessment"), "self_correct")
                       && attempt->at("correction_initiation").value("state", "") == kMeasured
                       && attempt->at("correction_action_completion").value("state", "")
                              == kMeasured,
                   "f53 self_correct: verification is assessment and completed action");
            expect(attempt->at("verified_problem_resolution").value("state", "") == kUnmeasured,
                   "f53 self_correct: completed verification is not verified resolution");
        }
    }

    {
        Sources sources;
        nlohmann::json pred = makeTrajectory("plan-f53-life-root",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f53-life-root"));
        pred["plan_initial"]["steps"] =
            nlohmann::json::array({{{"step_id", "retrieve-context"}}, {{"step_id", "synthesize"}}});
        nlohmann::json succ = makeTrajectory(
            "plan-f53-life-succ", static_cast<int>(PlanStatus::COMPLETED), 1.0,
            completeCapture("plan-f53-life-succ", "plan-f53-life-root"));
        succ["capture"]["evaluation"]["goal_satisfaction"] = axis("unevaluated", "unknown");
        sources.trajectories.push_back(pred);
        sources.trajectories.push_back(succ);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-life-root", "gen-life-rev", "accepted", false));
        const auto projection = project(sources);
        const auto* root = findAttempt(projection, "plan-f53-life-root");
        const auto* succ_attempt = findAttempt(projection, "plan-f53-life-succ");
        const auto* life = findLifecycle(projection, "plan-f53-life-root");
        expect(root && succ_attempt && life, "f53 lifecycle: chain present");
        if (root && succ_attempt && life) {
            const auto& correction = life->at("correction_relationships");
            expect(correction.value("terminal_attempt_only", true) == false
                       && correction.value("aggregate_correction_counts", true) == false
                       && correction["attempts"].size() == 2
                       && correction["attempts"][0]["plan_id"] == "plan-f53-life-root"
                       && correction["attempts"][1]["plan_id"] == "plan-f53-life-succ",
                   "f53 lifecycle: correction relationships keep predecessor and successor attempts");
            expect(root->at("correction_initiation").value("state", "") == kMeasured
                       && succ_attempt->at("correction_initiation").value("state", "") == kMeasured
                       && recordsContainKind(succ_attempt->at("correction_initiation"),
                                             "successor_continuation"),
                   "f53 lifecycle: predecessor revision and successor continuation stay on attempts");
            expect(!correction["relationships"].empty()
                       && correction["relationships"][0]["predecessor_plan_id"]
                              == "plan-f53-life-root"
                       && correction["relationships"][0]["successor_plan_id"] == "plan-f53-life-succ"
                       && correction["relationships"][0].value("mechanical_comparable", false)
                       && correction["relationships"][0].value("satisfaction_comparable", true)
                              == false,
                   "f53 lifecycle: pairwise relation reports comparable mechanical change only");
            bool saw_mechanical_change = false;
            bool saw_satisfaction_change = false;
            for (const auto& change : correction["outcome_changes"]) {
                if (change.value("axis", "") == "execution_success"
                    && change.value("before", true) == false && change.value("after", false) == true
                    && change.value("changed", false)) {
                    saw_mechanical_change = true;
                }
                if (change.value("axis", "") == "goal_satisfaction") saw_satisfaction_change = true;
            }
            expect(saw_mechanical_change && !saw_satisfaction_change,
                   "f53 lifecycle: outcome changes require comparable before-and-after observations");
            bool pred_subsequent = false;
            bool succ_subsequent = false;
            for (const auto& row : correction["subsequent_outcomes"]) {
                if (row.value("plan_id", "") == "plan-f53-life-root") pred_subsequent = true;
                if (row.value("plan_id", "") == "plan-f53-life-succ") succ_subsequent = true;
            }
            expect(pred_subsequent && succ_subsequent,
                   "f53 lifecycle: subsequent outcomes are preserved per attempt");
            expect(life->at("information_delivery") == succ_attempt->at("information_delivery"),
                   "f53 lifecycle: F.5.2 still copies the terminal attempt");
        }
    }

    {
        Sources sources;
        sources.assembly_fields = true;
        nlohmann::json pred = makeTrajectory("plan-f53-gap-root",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f53-gap-root"));
        sources.trajectories.push_back(pred);
        sources.generation_calls.push_back(
            revisionCall("plan-f53-gap-root", "gen-gap-rev", "accepted", false));
        Thoth::LifecycleObservation::UnrecordedSuccessor successor;
        successor.plan_id = "plan-f53-gap-succ";
        successor.links.push_back({"plan-f53-gap-root", "traj-plan-f53-gap-root", "plans"});
        sources.unrecorded_successors.push_back(successor);
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-f53-gap-root");
        expect(life != nullptr, "f53 withhold: lifecycle present");
        if (life) {
            const auto& correction = life->at("correction_relationships");
            expect(life->at("verified_satisfaction").value("reason", "")
                           == "successor_trajectory_missing"
                       && correction.value("predecessor_observations_preserved", false)
                       && correction.value("reason", "") == "successor_trajectory_missing"
                       && correction["attempts"].size() >= 1
                       && correction["attempts"][0]["plan_id"] == "plan-f53-gap-root"
                       && correction["attempts"][0]["correction_initiation"].value("state", "")
                              == kMeasured,
                   "f53 withhold: predecessor correction observations stay when successor is missing");
            bool mechanical_change = false;
            for (const auto& change : correction["outcome_changes"]) {
                if (change.value("axis", "") == "execution_success") mechanical_change = true;
            }
            expect(!mechanical_change,
                   "f53 withhold: missing successor leaves no comparable mechanical change");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-generated",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-generated"));
        traj["steps"] = nlohmann::json::array(
            {llmConclusionStep("reason-1", "provisional conclusion")});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-generated");
        expect(attempt != nullptr, "f54 generated: attempt present");
        if (attempt) {
            const auto& generated = attempt->at("generated_reasoning");
            expect(generated.value("recorded_model_generated_conclusions", false)
                       && generated.value("meaningful_or_correct_reasoning", true) == false
                       && generated["records"][0].value("response_recorded", false)
                       && generated["records"][0].value("conclusion_kind", "") == "model_generated"
                       && generated["records"][0].value("content_sha256", "")
                              == Thoth::sha256Hex("provisional conclusion")
                       && !generated["records"][0].contains("response"),
                   "f54 generated: recorded model-generated conclusion is not meaningful or correct reasoning");
            expect(attempt->at("verified_reasoning_correctness").value("state", "") == kUnmeasured
                       && attempt->at("verified_reasoning_correctness").value("reason", "")
                              == "model_generated_or_provisional_is_not_verified",
                   "f54 generated: verified correctness stays unmeasured");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-incomplete",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-incomplete"));
        traj["steps"] = nlohmann::json::array(
            {llmConclusionStep("reason-cut", "truncated output", true, "length")});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-incomplete");
        expect(attempt != nullptr, "f54 incomplete: attempt present");
        if (attempt) {
            const auto& rec = attempt->at("generated_reasoning")["records"][0];
            expect(rec.value("response_recorded", false)
                       && rec.value("incomplete_output", false) == true
                       && rec.value("complete_conclusion", true) == false
                       && rec.at("synthesis_output_incomplete").value("value", false) == true
                       && rec.value("finish_reason", "") == "length",
                   "f54 incomplete: incomplete-output qualifications stay on the recorded conclusion");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-true-flag",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-true-flag"));
        traj["steps"] = nlohmann::json::array(
            {llmConclusionStep("reason-cut-flag", "incomplete flag output", true, "stop")});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-true-flag");
        expect(attempt != nullptr, "f54 incomplete true: attempt present");
        if (attempt) {
            const auto& rec = attempt->at("generated_reasoning")["records"][0];
            expect(rec.contains("incomplete_output") && rec["incomplete_output"].is_boolean()
                       && rec["incomplete_output"].get<bool>() == true
                       && rec.contains("complete_conclusion")
                       && rec["complete_conclusion"].is_boolean()
                       && rec["complete_conclusion"].get<bool>() == false
                       && rec.at("synthesis_output_incomplete").value("value", false) == true,
                   "f54 incomplete true: explicit true flag leaves the recorded conclusion incomplete");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-complete-flag",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-complete-flag"));
        traj["steps"] = nlohmann::json::array(
            {llmConclusionStep("reason-full", "complete output", false, "stop")});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-complete-flag");
        expect(attempt != nullptr, "f54 incomplete false: attempt present");
        if (attempt) {
            const auto& rec = attempt->at("generated_reasoning")["records"][0];
            expect(rec.contains("incomplete_output") && rec["incomplete_output"].is_boolean()
                       && rec["incomplete_output"].get<bool>() == false
                       && rec.contains("complete_conclusion")
                       && rec["complete_conclusion"].is_boolean()
                       && rec["complete_conclusion"].get<bool>() == true
                       && rec.at("synthesis_output_incomplete").value("value", true) == false,
                   "f54 incomplete false: explicit false flag measures a complete recorded conclusion");
        }
    }

    {
        Sources sources;
        nlohmann::json step = llmConclusionStep("reason-missing", "missing flag output");
        step["result"].erase("synthesis_output_incomplete");
        nlohmann::json traj = makeTrajectory("plan-f54-missing-flag",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-missing-flag"));
        traj["steps"] = nlohmann::json::array({step});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-missing-flag");
        expect(attempt != nullptr, "f54 incomplete missing: attempt present");
        if (attempt) {
            const auto& rec = attempt->at("generated_reasoning")["records"][0];
            expect(rec.at("incomplete_output").value("state", "") == kUnmeasured
                       && rec.at("incomplete_output").value("reason", "")
                              == "synthesis_output_incomplete_absent"
                       && rec.at("complete_conclusion").value("state", "") == kUnmeasured
                       && rec.at("complete_conclusion").value("reason", "")
                              == "incomplete_output_unmeasured"
                       && rec.at("synthesis_output_incomplete").value("state", "") == kUnmeasured,
                   "f54 incomplete missing: missing flag leaves conclusion completeness unmeasured");
        }
    }

    {
        Sources sources;
        nlohmann::json step = llmConclusionStep("reason-null", "null flag output");
        step["result"]["synthesis_output_incomplete"] = nullptr;
        nlohmann::json traj = makeTrajectory("plan-f54-null-flag",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-null-flag"));
        traj["steps"] = nlohmann::json::array({step});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-null-flag");
        expect(attempt != nullptr, "f54 incomplete null: attempt present");
        if (attempt) {
            const auto& rec = attempt->at("generated_reasoning")["records"][0];
            expect(rec.at("incomplete_output").value("state", "") == kUnmeasured
                       && rec.at("incomplete_output").value("reason", "")
                              == "synthesis_output_incomplete_null"
                       && rec.at("complete_conclusion").value("state", "") == kUnmeasured
                       && rec.at("complete_conclusion").value("reason", "")
                              == "incomplete_output_unmeasured"
                       && rec.at("synthesis_output_incomplete").value("state", "") == kUnmeasured,
                   "f54 incomplete null: null flag leaves conclusion completeness unmeasured");
        }
    }

    {
        Sources sources;
        const std::string first = "first conclusion";
        nlohmann::json first_step = llmConclusionStep("llm-1", first);
        nlohmann::json second = llmConclusionStep("llm-2", "second conclusion");
        second["result"]["included_intermediate_conclusions"] = nlohmann::json::array(
            {conclusionRef("llm-1", first, "full", static_cast<int>(first.size()),
                           static_cast<int>(first.size()))});
        second["result"]["intermediate_conclusions_delivery"] = "full";
        second["result"]["intermediate_conclusions_truncated"] = false;
        nlohmann::json traj = makeTrajectory("plan-f54-deliver",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-deliver"));
        traj["steps"] = nlohmann::json::array({first_step, second});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-deliver");
        expect(attempt != nullptr, "f54 deliver: attempt present");
        if (attempt) {
            const auto& consumer = attempt->at("intermediate_conclusion_delivery")["records"][1];
            expect(consumer.value("state", "") == kMeasured
                       && consumer.value("authoritative_delivery", false)
                       && consumer["included_intermediate_conclusions"][0].value("resolved", false)
                       && consumer["included_intermediate_conclusions"][0].value(
                              "recorded_delivery", "")
                              == "full"
                       && attempt->at("intermediate_conclusion_omission").value("complete_total",
                                                                                false)
                       && attempt->at("intermediate_conclusion_omission")
                                  .at("omitted_count")
                                  .value("value", -1)
                              == 0,
                   "f54 deliver: consistent full delivery is measured and not omitted");
        }
    }

    {
        Sources sources;
        const std::string first = "partial source text";
        nlohmann::json first_step = llmConclusionStep("llm-1", first);
        nlohmann::json second = llmConclusionStep("llm-2", "later");
        second["result"]["included_intermediate_conclusions"] = nlohmann::json::array(
            {conclusionRef("llm-1", first, "partial", static_cast<int>(first.size()), 7)});
        second["result"]["intermediate_conclusions_delivery"] = "partial";
        second["result"]["intermediate_conclusions_truncated"] = true;
        nlohmann::json traj = makeTrajectory("plan-f54-partial",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-partial"));
        traj["steps"] = nlohmann::json::array({first_step, second});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-partial");
        expect(attempt != nullptr, "f54 partial: attempt present");
        if (attempt) {
            expect(attempt->at("intermediate_conclusion_delivery")["records"][1]
                           .at("included_intermediate_conclusions")[0]
                           .value("recorded_delivery", "")
                       == "partial"
                       && attempt->at("intermediate_conclusion_omission")
                                  .at("omitted_count")
                                  .value("value", -1)
                              == 0,
                   "f54 partial: partial delivery is truncated delivery, not omission");
        }
    }

    {
        Sources sources;
        const std::string first = "omitted conclusion";
        nlohmann::json first_step = llmConclusionStep("llm-1", first);
        nlohmann::json second = llmConclusionStep("llm-2", "later");
        second["result"]["included_intermediate_conclusions"] = nlohmann::json::array(
            {conclusionRef("llm-1", first, "omitted", static_cast<int>(first.size()), 0)});
        second["result"]["intermediate_conclusions_delivery"] = "omitted";
        second["result"]["intermediate_conclusions_truncated"] = false;
        nlohmann::json traj = makeTrajectory("plan-f54-omit",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-omit"));
        traj["steps"] = nlohmann::json::array({first_step, second});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-omit");
        expect(attempt != nullptr, "f54 omit: attempt present");
        if (attempt) {
            expect(attempt->at("intermediate_conclusion_omission").value("state", "") == kMeasured
                       && attempt->at("intermediate_conclusion_omission")
                                  .at("omitted_count")
                                  .value("value", 0)
                              == 1,
                   "f54 omit: explicit omitted delivery is a measured omission");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-missing-del",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-missing-del"));
        auto only = llmConclusionStep("llm-1", "only");
        only["result"].erase("included_intermediate_conclusions");
        only["result"].erase("intermediate_conclusions_delivery");
        only["result"].erase("intermediate_conclusions_truncated");
        traj["steps"] = nlohmann::json::array({only});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-missing-del");
        expect(attempt != nullptr, "f54 missing delivery: attempt present");
        if (attempt) {
            expect(attempt->at("intermediate_conclusion_delivery")["records"][0].value("reason", "")
                           == "intermediate_conclusion_delivery_absent"
                       && attempt->at("intermediate_conclusion_omission").value("state", "")
                              == kUnmeasured
                       && attempt->at("intermediate_conclusion_omission").value("complete_total",
                                                                                true)
                              == false,
                   "f54 missing delivery: absent provenance is unmeasured, not omission");
        }
    }

    {
        Sources sources;
        const std::string first = "conflict source";
        nlohmann::json first_step = llmConclusionStep("llm-1", first);
        nlohmann::json second = llmConclusionStep("llm-2", "later");
        auto bad = conclusionRef("llm-1", first, "full", static_cast<int>(first.size()), 3);
        second["result"]["included_intermediate_conclusions"] = nlohmann::json::array({bad});
        second["result"]["intermediate_conclusions_delivery"] = "full";
        second["result"]["intermediate_conclusions_truncated"] = false;
        nlohmann::json traj = makeTrajectory("plan-f54-conflict",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-conflict"));
        traj["steps"] = nlohmann::json::array({first_step, second});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-conflict");
        expect(attempt != nullptr, "f54 conflict: attempt present");
        if (attempt) {
            const auto& ref = attempt->at("intermediate_conclusion_delivery")["records"][1]
                                  .at("included_intermediate_conclusions")[0];
            expect(ref.value("recorded_delivery", "") == "full"
                       && ref.value("delivered_chars", 0) == 3
                       && ref.value("conflict", false)
                       && ref.value("reason", "") == "delivery_character_count_conflict"
                       && attempt->at("intermediate_conclusion_delivery")["records"][1].value(
                              "authoritative_delivery", true)
                              == false
                       && attempt->at("intermediate_conclusion_omission").value("complete_total",
                                                                                true)
                              == false,
                   "f54 conflict: classification and character-count disagreement is preserved without authoritative delivery");
        }
    }

    {
        Sources sources;
        const std::string first = "identity source";
        nlohmann::json first_step = llmConclusionStep("llm-1", first);
        nlohmann::json second = llmConclusionStep("llm-2", "later");
        auto bad = conclusionRef("missing-source", first, "full", static_cast<int>(first.size()),
                                 static_cast<int>(first.size()));
        second["result"]["included_intermediate_conclusions"] = nlohmann::json::array({bad});
        second["result"]["intermediate_conclusions_delivery"] = "full";
        second["result"]["intermediate_conclusions_truncated"] = false;
        nlohmann::json traj = makeTrajectory("plan-f54-identity",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-identity"));
        traj["steps"] = nlohmann::json::array({first_step, second});
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-identity");
        expect(attempt != nullptr, "f54 identity: attempt present");
        if (attempt) {
            const auto& ref = attempt->at("intermediate_conclusion_delivery")["records"][1]
                                  .at("included_intermediate_conclusions")[0];
            expect(ref.value("step_id", "") == "missing-source"
                       && ref.value("reason", "") == "unresolved_source_identity"
                       && ref.value("conflict", false)
                       && attempt->at("intermediate_conclusion_delivery").value(
                              "authoritative_delivery", true)
                              == false,
                   "f54 identity: unresolved source identity is preserved without authoritative delivery");
        }
    }

    {
        Sources sources;
        auto capture = completeCapture("plan-f54-check");
        capture["mid_episode_assessment"] = {
            {"schema_version", 1},
            {"scope", "in_episode_reasoning_checkpoint_only"},
            {"attempts", 1},
            {"records",
             nlohmann::json::array({{{"status", "accepted"},
                                     {"after_step_id", "llm-1"},
                                     {"evidence_key", "mid_episode_assess:traj:llm-1:1"},
                                     {"discovered", "found a gap"},
                                     {"goal_accomplished", "no"},
                                     {"unresolved", "need more"},
                                     {"next_if_any", "retrieve"},
                                     {"next_capability", "retrieval"},
                                     {"brief_text", "checkpoint brief"}}})},
        };
        nlohmann::json traj = makeTrajectory("plan-f54-check",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0, capture);
        traj["steps"] = nlohmann::json::array(
            {llmConclusionStep("llm-1", "first"), llmConclusionStep("llm-2", "second")});
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            generationRow("plan-f54-check", "gen-mid", "mid_episode_assess", true, 40));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-check");
        expect(attempt != nullptr, "f54 checkpoint: attempt present");
        if (attempt) {
            expect(attempt->at("checkpoint_assessment").value("state", "") == kMeasured
                       && attempt->at("checkpoint_assessment").at("durable_acceptance").value(
                              "value", false)
                       && attempt->at("model_assessed_progress").value("scope", "")
                              == "in_episode_reasoning_checkpoint_only"
                       && attempt->at("model_assessed_progress")["records"][0].value(
                              "goal_accomplished", "")
                              == "no"
                       && attempt->at("objective_satisfaction").value("polarity", "") == "negative"
                       && attempt->at("goal_progress").value("state", "") == kUnmeasured,
                   "f54 checkpoint: model-assessed progress stays distinct from Stage 2");
            expect(attempt->at("checkpoint_delivery").value("state", "") == kUnmeasured
                       && attempt->at("checkpoint_delivery").value("reason", "")
                              == "checkpoint_delivery_not_recorded",
                   "f54 checkpoint: later LLM does not establish checkpoint delivery");
        }
    }

    {
        Sources sources;
        nlohmann::json traj = makeTrajectory("plan-f54-gen-only",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0,
                                             completeCapture("plan-f54-gen-only"));
        sources.trajectories.push_back(traj);
        sources.generation_calls.push_back(
            generationRow("plan-f54-gen-only", "gen-mid-only", "mid_episode_assess", true, 20));
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-gen-only");
        expect(attempt != nullptr, "f54 generation only: attempt present");
        if (attempt) {
            expect(attempt->at("checkpoint_assessment").value("reason", "")
                           == "mid_episode_assessment_absent"
                       && attempt->at("checkpoint_assessment").at("latest_generation").contains(
                              "generation_id")
                       && attempt->at("model_assessed_progress").value("state", "") == kUnmeasured,
                   "f54 generation only: generation success is not durable checkpoint acceptance");
        }
    }

    {
        Sources sources;
        auto capture = completeCapture("plan-f54-extract");
        capture["reasoning_skeletons"] = {
            {"status", "provisional"}, {"verified", false}, {"skeletons", nlohmann::json::array()}};
        nlohmann::json traj = makeTrajectory("plan-f54-extract",
                                             static_cast<int>(PlanStatus::COMPLETED), 1.0, capture);
        sources.trajectories.push_back(traj);
        const auto projection = project(sources);
        const auto* attempt = findAttempt(projection, "plan-f54-extract");
        expect(attempt != nullptr, "f54 extraction: attempt present");
        if (attempt) {
            expect(attempt->at("skeleton_extraction").value("status", "") == "provisional"
                       && attempt->at("extraction_status")["skeleton"].value("status", "")
                              == "provisional"
                       && attempt->at("extraction_status")["skeleton"].value("verified", true)
                              == false
                       && attempt->at("extraction_status")["skeleton"]
                                  .at("verified_correctness")
                                  .value("state", "")
                              == kUnmeasured,
                   "f54 extraction: provisional extraction status is not verified correctness");
        }
    }

    {
        Sources sources;
        nlohmann::json pred = makeTrajectory("plan-f54-life-root",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f54-life-root"));
        pred["steps"] = nlohmann::json::array({llmConclusionStep("pred-llm", "predecessor")});
        nlohmann::json succ = makeTrajectory(
            "plan-f54-life-succ", static_cast<int>(PlanStatus::COMPLETED), 1.0,
            completeCapture("plan-f54-life-succ", "plan-f54-life-root"));
        succ["steps"] = nlohmann::json::array({llmConclusionStep("succ-llm", "successor")});
        sources.trajectories.push_back(pred);
        sources.trajectories.push_back(succ);
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-f54-life-root");
        expect(life != nullptr, "f54 lifecycle: chain present");
        if (life) {
            const auto& reasoning = life->at("intermediate_reasoning_observations");
            expect(reasoning.value("terminal_attempt_only", true) == false
                       && reasoning.value("aggregate_counts", true) == false
                       && reasoning["attempts"].size() == 2
                       && reasoning["attempts"][0]["plan_id"] == "plan-f54-life-root"
                       && reasoning["attempts"][0]["generated_reasoning"]["records"][0].value(
                              "step_id", "")
                              == "pred-llm"
                       && reasoning["attempts"][1]["generated_reasoning"]["records"][0].value(
                              "step_id", "")
                              == "succ-llm",
                   "f54 lifecycle: predecessor and successor reasoning observations stay listed");
        }
    }

    {
        Sources sources;
        sources.assembly_fields = true;
        nlohmann::json pred = makeTrajectory("plan-f54-gap-root",
                                             static_cast<int>(PlanStatus::FAILED), 0.0,
                                             completeCapture("plan-f54-gap-root"));
        pred["steps"] = nlohmann::json::array({llmConclusionStep("gap-llm", "predecessor")});
        sources.trajectories.push_back(pred);
        Thoth::LifecycleObservation::UnrecordedSuccessor successor;
        successor.plan_id = "plan-f54-gap-succ";
        successor.links.push_back({"plan-f54-gap-root", "traj-plan-f54-gap-root", "plans"});
        sources.unrecorded_successors.push_back(successor);
        const auto projection = project(sources);
        const auto* life = findLifecycle(projection, "plan-f54-gap-root");
        expect(life != nullptr, "f54 withhold: lifecycle present");
        if (life) {
            const auto& reasoning = life->at("intermediate_reasoning_observations");
            expect(life->at("verified_satisfaction").value("reason", "")
                           == "successor_trajectory_missing"
                       && reasoning.value("predecessor_observations_preserved", false)
                       && reasoning.value("reason", "") == "successor_trajectory_missing"
                       && reasoning["attempts"].size() >= 1
                       && reasoning["attempts"][0]["plan_id"] == "plan-f54-gap-root"
                       && reasoning["attempts"][0]["generated_reasoning"]["records"][0].value(
                              "response_recorded", false),
                   "f54 withhold: predecessor reasoning observations stay when successor is missing");
            expect(life->at("correction_relationships").contains("attempts"),
                   "f54 withhold: F.5.3 correction relationships stay present");
        }
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All lifecycle observation tests passed\n";
    return 0;
}
