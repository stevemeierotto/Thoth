/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — synthesis prompt suffix regression.
 * The suffix follows the current goal's requested format. It does not add a
 * universal one-sentence or one-command limit. It requires every requested
 * section, then stops without invented rules, meta-commentary, or padding.
 *
 * SYNTH-FOOTER-AB-1: also verifies THOTH_SYNTHESIS_FOOTER_VARIANT legacy vs
 * revised (default when unset). Remove the legacy branch after the A/B closes.
 *
 * EGAR synthesis experience: THOTH_SYNTHESIS_TRAJECTORY_INJECTION=off|on|sham
 * (default off). Evidence stays authoritative; experience is budget-subordinate.
 *
 * LLM→LLM continuity: prior_steps LLM conclusions may appear under a provisional
 * intermediate-conclusions section. Evidence budget is never shrunk for them.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "embedding_engine.h"
#include "goal_text_utils.h"
#include "index_manager.h"
#include "json.hpp"
#include "memory.h"
#include "plan.h"
#include "planner_injection_config.h"
#include "plan_reuse_config.h"
#include "rag.h"
#include "trajectory.h"
#include "utf8_text.h"
#include "workflow_engine.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <unistd.h>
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

constexpr const char* kLegacyFooterTail =
    "Follow the answer format and stopping point requested in the current goal. "
    "Stop when that requested answer is complete. "
    "Do not continue past it with extra command variations. "
    "When the goal requests a longer explanation, write that explanation and then stop.";

constexpr const char* kRevisedFooterTail =
    "Follow the answer format requested in the current goal. "
    "Answer every section requested in the current goal before stopping. "
    "Once those sections are complete, stop. "
    "Do not invent additional instruction lists or rules. "
    "Do not add meta-commentary about satisfying the goal or meeting the requested format. "
    "Do not continue past the completed answer with extra elaboration, alternatives, or command variations.";

constexpr const char* kExcerptMarker =
    "Prior synthesis (unverified experience, excerpt): ";

struct SynthesisCallResult {
    std::string prompt;
    nlohmann::json audit;
    std::vector<std::string> cm1;
    nlohmann::json included_intermediate_conclusions = nlohmann::json::array();
    std::string intermediate_conclusions_delivery = "none";
    bool intermediate_conclusions_truncated = false;
    nlohmann::json included_evidence = nlohmann::json::array();
    nlohmann::json result_data = nlohmann::json::object();
    bool success = false;
};

std::string afterTask(const std::string& prompt) {
    const auto marker = prompt.rfind("[Task]\n");
    if (marker == std::string::npos) return {};
    return prompt.substr(marker);
}

std::string retrievedSection(const std::string& prompt) {
    const auto start = prompt.find("[Retrieved Context]\n");
    if (start == std::string::npos) return {};
    const auto lineage = prompt.find("[Predecessor Lineage", start);
    const auto intermediate = prompt.find(
        "[Prior Intermediate Conclusions — provisional / model-generated]\n", start);
    const auto experience = prompt.find("[Prior Experience — unverified]\n", start);
    const auto task = prompt.find("[Task]\n", start);
    std::size_t end = prompt.size();
    if (lineage != std::string::npos) end = std::min(end, lineage);
    if (intermediate != std::string::npos) end = std::min(end, intermediate);
    if (experience != std::string::npos) end = std::min(end, experience);
    if (task != std::string::npos) end = std::min(end, task);
    return prompt.substr(start, end - start);
}

constexpr const char* kIntermediateSection =
    "[Prior Intermediate Conclusions — provisional / model-generated]\n";

Thoth::PriorStepContext makeRetrievalPrior(const std::string& stepId,
                                           const std::string& file,
                                           const std::string& content) {
    Thoth::PriorStepContext prior;
    prior.step_id = stepId;
    prior.step_type = static_cast<int>(StepType::RETRIEVAL);
    prior.description = "Retrieve";
    prior.result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array({{{"file", file}, {"content", content}}})}}}};
    return prior;
}

Thoth::PriorStepContext makeLlmPrior(const std::string& stepId,
                                     const std::string& response) {
    Thoth::PriorStepContext prior;
    prior.step_id = stepId;
    prior.step_type = static_cast<int>(StepType::LLM);
    prior.description = "Prior synthesize";
    prior.result = {
        {"status", "success"},
        {"data", {{"response", response}, {"prompt_chars", response.size()}}}};
    return prior;
}

bool suffixHasRevisedTerminationGuidance(const std::string& suffix) {
    return suffix.find(kRevisedFooterTail) != std::string::npos
        && suffix.find("When the goal requests a longer explanation") == std::string::npos
        && suffix.find("stopping point requested") == std::string::npos;
}

bool suffixHasLegacyTerminationGuidance(const std::string& suffix) {
    return suffix.find(kLegacyFooterTail) != std::string::npos
        && suffix.find("Do not invent additional instruction lists or rules.") == std::string::npos
        && suffix.find("meta-commentary about satisfying the goal") == std::string::npos;
}

std::string sampleTrajectoryJson(const std::string& response) {
    nlohmann::json root;
    root["steps"] = nlohmann::json::array({
        {{"step_id", "retrieve-context"}, {"type", 1}, {"result", {{"status", "success"}}}},
        {{"step_id", "synthesize"},
         {"type", 2},
         {"result",
          {{"status", "success"},
           {"data", {{"response", response}, {"prompt_chars", 100}}}}}}
    });
    return root.dump();
}

std::string sampleTrajectoryJsonNoLlm() {
    nlohmann::json root;
    root["steps"] = nlohmann::json::array({
        {{"step_id", "retrieve-context"}, {"type", 1}, {"result", {{"status", "success"}}}}
    });
    return root.dump();
}

SynthesisCallResult runSynthesis(const std::string& goal,
                                 const std::string& task,
                                 const std::string& workspace,
                                 std::shared_ptr<Memory> memory,
                                 std::shared_ptr<RAGPipeline> rag,
                                 Config* config,
                                 const Thoth::StepExecutionContext& extraContext = {},
                                 const std::vector<std::string>& dependsOn = {}) {
    ::setenv("THOTH_WORKSPACE_PATH", workspace.c_str(), 1);
    ::setenv("THOTH_MOCK_LLM", "true", 1);
    Thoth::WorkflowEngine engine(nullptr, rag, memory, nullptr, nullptr);
    if (config) {
        engine.setConfig(config);
    }
    PlanStep step;
    step.step_id = "synthesize";
    step.type = StepType::LLM;
    step.description = task;
    step.depends_on = dependsOn;
    Thoth::StepExecutionContext context = extraContext;
    if (context.goal.empty()) {
        context.goal = goal;
    }
    const Thoth::StepResult result = engine.executeStep(step, "synthesis-prompt", context);
    SynthesisCallResult out;
    out.success = result.success;
    out.result_data = result.data;
    if (!result.success || !result.data.contains("data") || !result.data["data"].is_object()) {
        return out;
    }
    out.prompt = result.data["data"].value("synthesis_prompt", "");
    if (result.data.contains("synthesis_trajectory_injection")
        && result.data["synthesis_trajectory_injection"].is_object()) {
        out.audit = result.data["synthesis_trajectory_injection"];
    }
    if (result.data.contains("cm1_included_content_sha256")
        && result.data["cm1_included_content_sha256"].is_array()) {
        for (const auto& h : result.data["cm1_included_content_sha256"]) {
            if (h.is_string()) {
                out.cm1.push_back(h.get<std::string>());
            }
        }
    }
    if (result.data.contains("included_evidence") && result.data["included_evidence"].is_array()) {
        out.included_evidence = result.data["included_evidence"];
    }
    if (result.data.contains("included_intermediate_conclusions")
        && result.data["included_intermediate_conclusions"].is_array()) {
        out.included_intermediate_conclusions = result.data["included_intermediate_conclusions"];
    }
    out.intermediate_conclusions_delivery =
        result.data.value("intermediate_conclusions_delivery", "none");
    out.intermediate_conclusions_truncated =
        result.data.value("intermediate_conclusions_truncated", false);
    return out;
}

SynthesisCallResult synthesisPrompt(const std::string& goal,
                                    const std::string& task,
                                    const std::string& workspace) {
    return runSynthesis(goal, task, workspace, nullptr, nullptr, nullptr);
}

struct SeededRuntime {
    fs::path workspace;
    std::unique_ptr<Config> config;
    std::shared_ptr<Memory> memory;
    std::shared_ptr<RAGPipeline> rag;
    std::string compatId;
};

std::unique_ptr<SeededRuntime> makeRuntime(const std::string& workspaceRoot) {
    auto rt = std::make_unique<SeededRuntime>();
    rt->workspace = fs::path(workspaceRoot) / "egar-synth";
    fs::remove_all(rt->workspace);
    fs::create_directories(rt->workspace);
    rt->config = std::make_unique<Config>();
    rt->config->database_path = (rt->workspace / "memory.db").string();
    rt->memory = std::make_shared<Memory>(*rt->config);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    rt->compatId = engine->makeCompatibilityId();
    auto* index = new IndexManager(engine.get());
    rt->rag = std::make_shared<RAGPipeline>(
        std::move(engine), index, rt->config.get(), rt->memory.get());
    return rt;
}

/** TfIdf embed() is zero without a fitted corpus; tests supply explicit vectors. */
std::vector<float> unitEmbedding(int dimensions, int hotIndex) {
    std::vector<float> v(static_cast<std::size_t>(dimensions), 0.0f);
    if (dimensions > 0) {
        const int idx = ((hotIndex % dimensions) + dimensions) % dimensions;
        v[static_cast<std::size_t>(idx)] = 1.0f;
    }
    return v;
}

void seedTrajectory(SeededRuntime& rt,
                    const std::string& id,
                    const std::string& priorGoal,
                    const std::string& trajectoryJson,
                    const std::vector<float>& embedding,
                    float success = 1.0f) {
    Memory::CognateTrajectoryRecord rec;
    rec.trajectory_id = id;
    rec.goal = priorGoal;
    rec.trajectory_json = trajectoryJson;
    rec.success_score = success;
    rec.embedding = embedding;
    rec.embedding_compat_id = rt.compatId;
    rec.plan_origin = "model";
    rec.created_at = 1;
    expect(rt.memory->saveTrajectory(rec), "seed trajectory " + id);
}

Thoth::StepExecutionContext contextWithRetrieval(const std::string& goal,
                                                 const std::string& chunkContent,
                                                 const std::vector<float>& goalEmbedding) {
    Thoth::StepExecutionContext ctx;
    ctx.goal = goal;
    ctx.goal_embedding = goalEmbedding;
    Thoth::PriorStepContext prior;
    prior.step_id = "retrieve-context";
    prior.step_type = static_cast<int>(StepType::RETRIEVAL);
    prior.description = "Retrieve";
    prior.result = {
        {"status", "success"},
        {"data",
         {{"chunks",
           nlohmann::json::array(
               {{{"file", "evidence.md"}, {"content", chunkContent}}})}}}};
    ctx.prior_steps.push_back(prior);
    return ctx;
}

void testFooterRegression(const std::string& workspace) {
    const std::string boundedGoal =
        "Investigate the supplied evidence.\n"
        "State the cause in one sentence and the remedy as one command.\n"
        "Do not invent logs, test results, or successful repairs.";
    const std::string boundedTask =
        "Identify the most likely underlying cause and propose a remedy";

    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
    const auto bounded = synthesisPrompt(boundedGoal, boundedTask, workspace);
    const std::string boundedSuffix = afterTask(bounded.prompt);
    expect(!bounded.prompt.empty(), "bounded diagnostic prompt is built");
    expect(bounded.prompt.find(boundedGoal) != std::string::npos, "bounded prompt keeps the current goal");
    expect(bounded.prompt.find(boundedTask) != std::string::npos, "bounded prompt keeps the planner task");
    expect(boundedSuffix.find("Respond in natural language. Do not emit JSON or tool calls.")
               != std::string::npos,
           "bounded prompt still forbids JSON and tool calls");
    expect(suffixHasRevisedTerminationGuidance(boundedSuffix),
           "default (unset) uses revised footer");
    expect(boundedSuffix.find("one sentence") == std::string::npos
               && boundedSuffix.find("one command") == std::string::npos,
           "the suffix does not impose a one-sentence or one-command limit");
    expect(bounded.prompt.find(boundedTask) < bounded.prompt.find(
               "Follow the answer format requested in the current goal."),
           "the stopping reminder comes after the planner task");
    expect(bounded.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "default-off leaves experience section absent");
    expect(bounded.audit.value("mode", "") == "off"
               && bounded.audit.value("skip_reason", "") == "flag_off",
           "default-off audit reports flag_off");

    const std::string longGoal =
        "Write a full section-by-section analysis of the retrieved evidence, "
        "covering cause, alternatives, and remaining uncertainty.";
    const std::string longTask = "Write the full analysis";
    const auto longForm = synthesisPrompt(longGoal, longTask, workspace);
    const std::string longSuffix = afterTask(longForm.prompt);
    expect(!longForm.prompt.empty(), "long-form prompt is built");
    expect(longForm.prompt.find(longGoal) != std::string::npos, "long-form prompt keeps the requested analysis");
    expect(longForm.prompt.find(longTask) != std::string::npos, "long-form prompt keeps its task");
    expect(longForm.prompt.find("one sentence") == std::string::npos
               && longForm.prompt.find("one command") == std::string::npos,
           "a long-form request does not receive a one-sentence or one-command limit");
    expect(suffixHasRevisedTerminationGuidance(longSuffix),
           "long-form default uses revised footer");
    expect(longSuffix.find("longer explanation") == std::string::npos,
           "revised footer has no open-ended longer-explanation license");

    ::setenv("THOTH_SYNTHESIS_FOOTER_VARIANT", "revised", 1);
    const auto revisedExplicit = synthesisPrompt(boundedGoal, boundedTask, workspace);
    expect(suffixHasRevisedTerminationGuidance(afterTask(revisedExplicit.prompt)),
           "explicit revised variant matches repaired footer");

    ::setenv("THOTH_SYNTHESIS_FOOTER_VARIANT", "legacy", 1);
    const auto legacyPrompt = synthesisPrompt(boundedGoal, boundedTask, workspace);
    const std::string legacySuffix = afterTask(legacyPrompt.prompt);
    expect(suffixHasLegacyTerminationGuidance(legacySuffix),
           "legacy variant restores exact original footer");
    expect(legacySuffix.find("Respond in natural language. Do not emit JSON or tool calls.")
               != std::string::npos,
           "legacy variant still forbids JSON and tool calls");
    expect(legacyPrompt.prompt.find(boundedGoal) != std::string::npos,
           "legacy variant still keeps the current goal");

    ::setenv("THOTH_SYNTHESIS_FOOTER_VARIANT", "unknown-experimental", 1);
    const auto unknownPrompt = synthesisPrompt(boundedGoal, boundedTask, workspace);
    expect(suffixHasRevisedTerminationGuidance(afterTask(unknownPrompt.prompt)),
           "unknown variant falls back to revised footer");

    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
}

void testSynthesisTrajectoryInjection(const std::string& workspace) {
    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
    const std::string evalGoal =
        "Explain why a VPN overwrite removes the resolver. Recommend safe checks.";
    const std::string priorGoal =
        "Determine why activating the VPN removes the existing nameserver.";
    const std::string diagnosis =
        "VPN profiles often rewrite resolv.conf; check NetworkManager and systemd-resolved.";
    const std::string task = "Summarize findings";
    const std::string evidenceChunk =
        "## Observed behavior\nResolver entries disappear after VPN connect.\n";

    auto rt = makeRuntime(workspace);
    const int dim = rt->rag->engine->getDimension();
    const auto matchedEmb = unitEmbedding(dim, 42);
    // Unboosted cosine 0.5 with matchedEmb; +0.1 success boost clears retrieve floor,
    // but excerpt gate still fails (unboosted < 0.55) → below_floor.
    auto belowFloorEmb = unitEmbedding(dim, 42);
    belowFloorEmb[42] = 0.5f;
    belowFloorEmb[99] = std::sqrt(0.75f);
    seedTrajectory(*rt,
                   "traj-eligible-1",
                   priorGoal,
                   sampleTrajectoryJson(diagnosis),
                   matchedEmb,
                   1.0f);

    // Baseline off equivalence (with runtime present).
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
    auto ctx = contextWithRetrieval(evalGoal, evidenceChunk, matchedEmb);
    const auto offUnset = runSynthesis(
        evalGoal, task, workspace, rt->memory, rt->rag, rt->config.get(), ctx);
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "off", 1);
    const auto offExplicit = runSynthesis(
        evalGoal, task, workspace, rt->memory, rt->rag, rt->config.get(), ctx);
    expect(offUnset.prompt == offExplicit.prompt,
           "unset and off produce identical synthesis prompts");
    expect(offUnset.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "off mode omits experience section");
    expect(offUnset.cm1 == offExplicit.cm1, "off modes keep identical cm1 evidence hashes");

    // Eligible on injection.
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "on", 1);
    const auto onEligible = runSynthesis(
        evalGoal, task, workspace, rt->memory, rt->rag, rt->config.get(), ctx);
    expect(onEligible.prompt.find("[Prior Experience — unverified]") != std::string::npos,
           "on mode inserts prior-experience section");
    expect(onEligible.prompt.find(diagnosis) != std::string::npos,
           "on mode includes the prior synthesis excerpt");
    expect(onEligible.prompt.find("not proof of diagnostic correctness") != std::string::npos,
           "on mode keeps mechanical success disclaimer");
    expect(onEligible.prompt.find("Verified diagnostic outcome: not recorded") != std::string::npos,
           "on mode states diagnostic outcome is not recorded");
    expect(onEligible.prompt.find("Prefer [Retrieved Context]") != std::string::npos,
           "on mode prefers retrieved context over experience");
    expect(onEligible.audit.value("experience_injected", false) == true,
           "on eligible audit marks experience_injected");
    expect(onEligible.audit.value("synthesis_included", false) == true,
           "on eligible audit marks synthesis_included");
    expect(onEligible.audit.value("trajectory_id", "") == "traj-eligible-1",
           "on eligible audit records trajectory_id");
    expect(retrievedSection(offUnset.prompt) == retrievedSection(onEligible.prompt),
           "on mode preserves retrieved evidence text exactly");
    expect(offUnset.cm1 == onEligible.cm1, "on mode preserves cm1 evidence hashes");
    expect(onEligible.prompt.find("[Retrieved Context]")
               < onEligible.prompt.find("[Prior Experience — unverified]"),
           "experience appears after retrieved context");
    expect(onEligible.prompt.find("[Prior Experience — unverified]")
               < onEligible.prompt.find("[Task]\n"),
           "experience appears before task");

    // Sham: wrapper + length-matched non-diagnostic excerpt.
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "sham", 1);
    const auto sham = runSynthesis(
        evalGoal, task, workspace, rt->memory, rt->rag, rt->config.get(), ctx);
    expect(sham.prompt.find("[Prior Experience — unverified]") != std::string::npos,
           "sham mode keeps experience wrapper");
    expect(sham.prompt.find("not proof of diagnostic correctness") != std::string::npos,
           "sham mode keeps mechanical labels");
    expect(sham.prompt.find(diagnosis) == std::string::npos,
           "sham mode removes diagnostic excerpt text");
    expect(sham.prompt.find("SHAM_NON_DIAGNOSTIC_PLACEHOLDER") != std::string::npos,
           "sham mode inserts non-diagnostic placeholder");
    expect(sham.audit.value("mode", "") == "sham", "sham audit mode is sham");
    expect(sham.audit.value("experience_injected", false) == true,
           "sham audit marks experience_injected");
    expect(retrievedSection(offUnset.prompt) == retrievedSection(sham.prompt),
           "sham mode preserves retrieved evidence text");
    const auto onExcerptPos = onEligible.prompt.find(kExcerptMarker);
    const auto shamExcerptPos = sham.prompt.find(kExcerptMarker);
    expect(onExcerptPos != std::string::npos && shamExcerptPos != std::string::npos,
           "on and sham both expose excerpt marker");
    if (onExcerptPos != std::string::npos && shamExcerptPos != std::string::npos) {
        const auto onRest = onEligible.prompt.substr(onExcerptPos + std::char_traits<char>::length(kExcerptMarker));
        const auto shamRest = sham.prompt.substr(shamExcerptPos + std::char_traits<char>::length(kExcerptMarker));
        const auto onEnd = onRest.find("Prefer [Retrieved Context]");
        const auto shamEnd = shamRest.find("Prefer [Retrieved Context]");
        const std::string onBody =
            onEnd == std::string::npos ? onRest : onRest.substr(0, onEnd);
        const std::string shamBody =
            shamEnd == std::string::npos ? shamRest : shamRest.substr(0, shamEnd);
        expect(onBody.size() == shamBody.size(),
               "sham excerpt body is length-matched to real excerpt region");
    }

    // Empty excerpt → skip (same prior goal text / embedding, no LLM response).
    auto rtEmpty = makeRuntime(workspace + "-empty");
    seedTrajectory(*rtEmpty,
                   "traj-no-excerpt",
                   priorGoal,
                   sampleTrajectoryJsonNoLlm(),
                   matchedEmb,
                   1.0f);
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "on", 1);
    const auto noExcerpt = runSynthesis(
        evalGoal, task, workspace, rtEmpty->memory, rtEmpty->rag, rtEmpty->config.get(), ctx);
    expect(noExcerpt.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "empty excerpt skips experience section");
    expect(noExcerpt.audit.value("skip_reason", "") == "no_excerpt",
           "empty excerpt audit skip_reason is no_excerpt");
    expect(noExcerpt.prompt.find(diagnosis) == std::string::npos,
           "empty-excerpt path does not leak diagnosis text");

    // Below-threshold: retrieved via boost, but unboosted excerpt gate fails.
    auto rtFar = makeRuntime(workspace + "-far");
    const std::string farGoal =
        "Compile a shopping list for office snacks and label the pantry shelves.";
    seedTrajectory(*rtFar,
                   "traj-far",
                   farGoal,
                   sampleTrajectoryJson("Buy pretzels and tea; ignore bootloaders."),
                   belowFloorEmb,
                   1.0f);
    const auto below = runSynthesis(
        evalGoal, task, workspace, rtFar->memory, rtFar->rag, rtFar->config.get(), ctx);
    expect(below.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "below-threshold trajectory skips experience");
    expect(below.audit.value("skip_reason", "") == "below_floor",
           "below-threshold audit skip_reason is below_floor");
    expect(below.audit.value("trajectory_id", "") == "traj-far",
           "below-threshold audit still records selected trajectory_id");

    // Same-goal hygiene skip.
    auto rtSame = makeRuntime(workspace + "-same");
    seedTrajectory(*rtSame,
                   "traj-same-goal",
                   evalGoal,
                   sampleTrajectoryJson(diagnosis),
                   matchedEmb,
                   1.0f);
    const auto sameGoal = runSynthesis(
        evalGoal, task, workspace, rtSame->memory, rtSame->rag, rtSame->config.get(), ctx);
    expect(sameGoal.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "same-goal trajectory is not injected into synthesis");
    expect(sameGoal.audit.value("skip_reason", "") == "same_goal",
           "same-goal audit skip_reason is same_goal");

    // Representative ~2.5k acquisition excerpt survives final synthesis assembly
    // under the default total budget (evidence-first; experience still subordinate).
    expect(Thoth::PlannerInjection::kMaxPriorSynthesisChars == 4096,
           "prior synthesis budget is 4096");
    std::string longDiagnosis =
        "The likely component responsible for removing the existing nameserver when the "
        "VPN is activated is NetworkManager. It rewrites resolver configuration for the "
        "tunnel interface. Verify with resolvectl status, nmcli connection show, and the "
        "active resolv.conf contents before and after connect.\n";
    while (longDiagnosis.size() < 2500) {
        longDiagnosis +=
            "Confirm the VPN profile does not force dns=none without a replacement resolver; "
            "document whether systemd-resolved or the VPN pushed DNS servers won the race. ";
    }
    expect(longDiagnosis.size() > 768
               && longDiagnosis.size() < Thoth::PlannerInjection::kMaxPriorSynthesisChars,
           "representative diagnosis exceeds the old 768-char Apollo cap");
    auto rtLong = makeRuntime(workspace + "-long");
    seedTrajectory(*rtLong,
                   "traj-long-excerpt",
                   priorGoal,
                   sampleTrajectoryJson(longDiagnosis),
                   matchedEmb,
                   1.0f);
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "on", 1);
    const auto longOn = runSynthesis(
        evalGoal, task, workspace, rtLong->memory, rtLong->rag, rtLong->config.get(), ctx);
    expect(longOn.prompt.find("[Prior Experience — unverified]") != std::string::npos,
           "sufficient-budget synthesis inserts prior-experience section");
    expect(longOn.prompt.find(longDiagnosis) != std::string::npos
               && longOn.prompt.find("...(truncated)...") == std::string::npos,
           "complete representative acquisition excerpt survives synthesis assembly");
    expect(longOn.audit.value("experience_injected", false) == true,
           "sufficient-budget long excerpt marks experience_injected");
    expect(longOn.audit.value("synthesis_excerpt_chars", 0)
               == static_cast<int>(longDiagnosis.size()),
           "audit records full excerpt length under raised prior-synthesis cap");
    expect(retrievedSection(offUnset.prompt) == retrievedSection(longOn.prompt),
           "long-excerpt injection preserves retrieved evidence text");
    expect(offUnset.cm1 == longOn.cm1, "long-excerpt injection preserves cm1 evidence hashes");

    // Over-cap synthesis response still truncates at kMaxPriorSynthesisChars.
    std::string hugeDiagnosis(Thoth::PlannerInjection::kMaxPriorSynthesisChars + 400, 'H');
    hugeDiagnosis.replace(0, 12, "HUGE-START-");
    hugeDiagnosis.replace(hugeDiagnosis.size() - 9, 9, "HUGE-END");
    auto rtHuge = makeRuntime(workspace + "-huge");
    seedTrajectory(*rtHuge,
                   "traj-huge-excerpt",
                   priorGoal,
                   sampleTrajectoryJson(hugeDiagnosis),
                   matchedEmb,
                   1.0f);
    const auto hugeOn = runSynthesis(
        evalGoal, task, workspace, rtHuge->memory, rtHuge->rag, rtHuge->config.get(), ctx);
    expect(hugeOn.prompt.find("HUGE-START-") != std::string::npos
               && hugeOn.prompt.find("...(truncated)...") != std::string::npos
               && hugeOn.prompt.find("HUGE-END") == std::string::npos,
           "over-cap excerpt is truncated before synthesis assembly");
    const int expectedHugeExcerptChars = static_cast<int>(
        Thoth::PlannerInjection::kMaxPriorSynthesisChars
        + std::string("\n...(truncated)...").size());
    expect(hugeOn.audit.value("synthesis_excerpt_chars", 0) == expectedHugeExcerptChars,
           "over-cap audit reports capped excerpt length including truncation marker");

    // Budget: tiny total budget leaves no room after goal/evidence/task/footer.
    auto rtBudget = makeRuntime(workspace + "-budget");
    seedTrajectory(*rtBudget,
                   "traj-budget",
                   priorGoal,
                   sampleTrajectoryJson(diagnosis),
                   matchedEmb,
                   1.0f);
    rtBudget->config->synthesis_max_context_chars = 180;
    const auto budgeted = runSynthesis(
        evalGoal, task, workspace, rtBudget->memory, rtBudget->rag, rtBudget->config.get(), ctx);
    expect(budgeted.prompt.find("[Prior Experience — unverified]") == std::string::npos,
           "insufficient total budget skips experience");
    expect(budgeted.audit.value("experience_dropped_for_budget", false) == true
               || budgeted.audit.value("skip_reason", "") == "budget",
           "budget skip is recorded");
    expect(budgeted.prompt.find(evidenceChunk) != std::string::npos
               || budgeted.prompt.find("[Retrieved Context]") != std::string::npos,
           "budget skip still builds retrieved context path");
    // Evidence must not be shrunk relative to off under the same tight budget.
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "off", 1);
    const auto budgetOff = runSynthesis(
        evalGoal, task, workspace, rtBudget->memory, rtBudget->rag, rtBudget->config.get(), ctx);
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "on", 1);
    expect(retrievedSection(budgetOff.prompt) == retrievedSection(budgeted.prompt),
           "budget handling does not alter retrieved evidence vs off");
    expect(budgetOff.cm1 == budgeted.cm1, "budget handling preserves cm1 hashes vs off");

    // Long excerpt still drops when total budget is insufficient (evidence priority).
    auto rtLongBudget = makeRuntime(workspace + "-long-budget");
    seedTrajectory(*rtLongBudget,
                   "traj-long-budget",
                   priorGoal,
                   sampleTrajectoryJson(longDiagnosis),
                   matchedEmb,
                   1.0f);
    rtLongBudget->config->synthesis_max_context_chars = 180;
    const auto longBudgeted = runSynthesis(evalGoal,
                                           task,
                                           workspace,
                                           rtLongBudget->memory,
                                           rtLongBudget->rag,
                                           rtLongBudget->config.get(),
                                           ctx);
    expect(longBudgeted.prompt.find("[Prior Experience — unverified]") == std::string::npos
               && longBudgeted.prompt.find(longDiagnosis) == std::string::npos,
           "insufficient budget drops long acquisition excerpt entirely");
    expect(longBudgeted.audit.value("experience_dropped_for_budget", false) == true
               || longBudgeted.audit.value("skip_reason", "") == "budget",
           "long-excerpt budget skip is recorded");
    expect(retrievedSection(budgetOff.prompt) == retrievedSection(longBudgeted.prompt),
           "long-excerpt budget drop preserves retrieved evidence vs off");

    // Unknown env value falls back to off.
    ::setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION", "maybe", 1);
    const auto unknown = runSynthesis(
        evalGoal, task, workspace, rt->memory, rt->rag, rt->config.get(), ctx);
    expect(unknown.prompt == offExplicit.prompt,
           "unknown injection mode preserves off prompt");
    expect(unknown.audit.value("mode", "") == "off", "unknown mode audits as off");

    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
}

void testLlmToLlmContinuity(const std::string& workspace) {
    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");

    const std::string goal = "Investigate the supplied evidence and state the cause.";
    const std::string task = "Synthesize the final answer";
    const std::string evidenceChunk =
        "Evidence: NetworkManager overwrote resolv.conf when the VPN connected.";

    // Baseline: retrieval-only prior (single LLM consumer) — no intermediate section.
    Thoth::StepExecutionContext retrievalOnly =
        contextWithRetrieval(goal, evidenceChunk, {});
    const auto baseline = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, retrievalOnly);
    expect(baseline.success, "continuity: retrieval-only synthesis succeeds");
    expect(baseline.prompt.find(kIntermediateSection) == std::string::npos,
           "continuity: single-LLM path omits intermediate conclusions section");
    expect(baseline.intermediate_conclusions_delivery == "none",
           "continuity: delivery is none without prior LLM");
    expect(baseline.included_intermediate_conclusions.empty(),
           "continuity: intermediate provenance empty without prior LLM");
    expect(baseline.prompt.find(evidenceChunk) != std::string::npos,
           "continuity: retrieval-only keeps evidence in prompt");

    // Byte-identical: same retrieval-only context again.
    const auto baseline2 = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, retrievalOnly);
    expect(baseline.prompt == baseline2.prompt,
           "continuity: single-LLM prompts are byte-identical across runs");

    // Two prior LLM conclusions fully delivered with modest evidence.
    const std::string c1 = "Intermediate conclusion A: VPN DNS rewrite is the proximate cause.";
    const std::string c2 = "Intermediate conclusion B: Check nmcli and resolvectl next.";
    Thoth::StepExecutionContext multi = retrievalOnly;
    multi.prior_steps.push_back(makeLlmPrior("synthesize-1", c1));
    multi.prior_steps.push_back(makeLlmPrior("synthesize-2", c2));
    const auto multiFull = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, multi);
    expect(multiFull.success, "continuity: multi-LLM synthesis succeeds");
    expect(multiFull.prompt.find(kIntermediateSection) != std::string::npos,
           "continuity: multi-LLM inserts provisional intermediate section");
    expect(multiFull.prompt.find(c1) != std::string::npos
               && multiFull.prompt.find(c2) != std::string::npos,
           "continuity: both prior conclusions appear in prompt");
    expect(multiFull.prompt.find("provisional, model-generated") != std::string::npos,
           "continuity: section labels conclusions as provisional model-generated");
    expect(multiFull.prompt.find("Do not automatically accept either source") != std::string::npos,
           "continuity: instructs conflict reconsideration vs automatic accept");
    expect(multiFull.prompt.find(evidenceChunk) != std::string::npos,
           "continuity: retrieved evidence still present with conclusions");
    expect(retrievedSection(multiFull.prompt) == retrievedSection(baseline.prompt),
           "continuity: retrieved evidence text unchanged vs single-LLM");
    expect(multiFull.cm1 == baseline.cm1,
           "continuity: cm1 evidence hashes unchanged vs single-LLM");
    expect(multiFull.included_evidence == baseline.included_evidence,
           "continuity: included_evidence remains retrieval-only");
    expect(multiFull.intermediate_conclusions_delivery == "full",
           "continuity: delivery is full when both conclusions fit");
    expect(multiFull.intermediate_conclusions_truncated == false,
           "continuity: truncated flag false on full delivery");
    expect(multiFull.included_intermediate_conclusions.is_array()
               && multiFull.included_intermediate_conclusions.size() == 2,
           "continuity: provenance lists both prior LLM steps");
    expect(multiFull.included_intermediate_conclusions[0].value("delivery", "") == "full"
               && multiFull.included_intermediate_conclusions[1].value("delivery", "") == "full",
           "continuity: per-entry delivery is full");
    expect(multiFull.included_intermediate_conclusions[0].value("step_id", "") == "synthesize-1",
           "continuity: first provenance step_id matches");
    expect(multiFull.included_intermediate_conclusions[0].value("content_sha256", "")
               == Thoth::sha256Hex(c1),
           "continuity: provenance sha matches full conclusion text");
    expect(multiFull.prompt.find("[Retrieved Context]")
               < multiFull.prompt.find(kIntermediateSection),
           "continuity: retrieved section precedes intermediate conclusions");
    expect(multiFull.prompt.find(kIntermediateSection)
               < multiFull.prompt.find("[Task]\n"),
           "continuity: intermediate conclusions precede task");

    // Empty LLM response prior is ignored (no section / none delivery).
    Thoth::StepExecutionContext emptyLlm = retrievalOnly;
    emptyLlm.prior_steps.push_back(makeLlmPrior("synthesize-empty", ""));
    const auto emptyOut = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, emptyLlm);
    expect(emptyOut.prompt == baseline.prompt,
           "continuity: empty prior LLM response preserves single-LLM prompt bytes");
    expect(emptyOut.intermediate_conclusions_delivery == "none",
           "continuity: empty prior LLM yields delivery none");

    // Realistic retrieval load: large evidence leaves little room for conclusions.
    // Default synthesis budget is large; pin a realistic-but-tight total budget so
    // evidence fills first and conclusions compete for leftover.
    Config tightCfg;
    // Goal + retrieved header + large chunk + task/footer leave a controlled remainder.
    const std::string largeEvidence(3500, 'E');
    Thoth::StepExecutionContext heavy;
    heavy.goal = goal;
    heavy.prior_steps.push_back(makeRetrievalPrior("retrieve-heavy", "heavy.md", largeEvidence));
    const std::string longConclusion =
        std::string("LONG-START-") + std::string(1200, 'C') + "LONG-END";
    heavy.prior_steps.push_back(makeLlmPrior("synthesize-prior", longConclusion));

    // Measure base (no LLM prior) prompt size under a generous budget first.
    Config measureCfg;
    measureCfg.synthesis_max_context_chars = 8192;
    Thoth::StepExecutionContext heavyEvidenceOnly = heavy;
    heavyEvidenceOnly.prior_steps.resize(1); // drop LLM prior
    const auto measure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &measureCfg, heavyEvidenceOnly);
    expect(measure.success && !measure.prompt.empty(),
           "continuity: realistic-load measure synthesis succeeds");
    const std::size_t basePromptChars = measure.prompt.size();
    // Leave room for the intermediate header (~400 chars) plus a partial body.
    tightCfg.synthesis_max_context_chars = static_cast<int>(basePromptChars + 900);

    const auto partialOut = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &tightCfg, heavy);
    expect(partialOut.success, "continuity: realistic-load synthesis succeeds");
    expect(partialOut.prompt.find(largeEvidence) != std::string::npos,
           "continuity: realistic load still delivers retrieval evidence");
    expect(retrievedSection(partialOut.prompt).find(largeEvidence) != std::string::npos,
           "continuity: realistic load keeps evidence inside retrieved section");
    expect(partialOut.prompt.find("LONG-START-") != std::string::npos,
           "continuity: realistic load delivers start of prior conclusion");
    expect(partialOut.prompt.find("LONG-END") == std::string::npos
               || partialOut.intermediate_conclusions_delivery == "partial",
           "continuity: realistic load reports partial when conclusion cannot fit whole");
    expect(partialOut.intermediate_conclusions_delivery == "partial",
           "continuity: realistic load overall delivery is partial");
    expect(partialOut.intermediate_conclusions_truncated == true,
           "continuity: realistic load sets truncated flag on partial delivery");
    expect(partialOut.included_intermediate_conclusions.is_array()
               && !partialOut.included_intermediate_conclusions.empty()
               && partialOut.included_intermediate_conclusions[0].value("delivery", "")
                      == "partial",
           "continuity: realistic load per-entry delivery is partial");
    expect(partialOut.included_intermediate_conclusions[0].value("content_sha256", "")
               == Thoth::sha256Hex(longConclusion),
           "continuity: partial delivery still records full-source content sha");
    expect(partialOut.included_evidence.is_array()
               && !partialOut.included_evidence.empty(),
           "continuity: realistic load keeps retrieval included_evidence");

    // Exact prefix: delivered prompt body must equal source.substr(0, delivered_chars).
    const auto& partialEntry = partialOut.included_intermediate_conclusions[0];
    const int deliveredChars = partialEntry.value("delivered_chars", -1);
    const int sourceChars = partialEntry.value("source_chars", -1);
    expect(deliveredChars > 0 && sourceChars == static_cast<int>(longConclusion.size())
               && deliveredChars < sourceChars,
           "continuity: partial delivery reports positive delivered_chars below source");
    const std::string expectedPrefix =
        longConclusion.substr(0, static_cast<std::size_t>(deliveredChars));
    const std::string priorMarker =
        "--- prior_step:synthesize-prior (provisional) ---\n";
    const auto priorPos = partialOut.prompt.find(priorMarker);
    expect(priorPos != std::string::npos,
           "continuity: partial prompt contains provisional prior_step marker");
    if (priorPos != std::string::npos) {
        const std::size_t bodyStart = priorPos + priorMarker.size();
        expect(partialOut.prompt.compare(bodyStart, expectedPrefix.size(), expectedPrefix) == 0,
               "continuity: partial prompt body equals recorded source prefix");
        expect(partialOut.prompt.compare(bodyStart + expectedPrefix.size(),
                                         std::char_traits<char>::length("\n...(truncated)...\n"),
                                         "\n...(truncated)...\n")
                   == 0,
               "continuity: truncation marker follows exact delivered prefix");
    }

    // SQLite persistence: continuity provenance survives Memory saveTrajectory/loadTrajectory.
    {
        auto rtPersist = makeRuntime(workspace + "-ic-persist");
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-ic-persist";
        traj.goal = goal;
        traj.final_status = PlanStatus::COMPLETED;
        traj.success_score = 1.0f;
        traj.created_at = 1;

        Thoth::RecordedStep retrieval;
        retrieval.step_id = "retrieve-heavy";
        retrieval.type = StepType::RETRIEVAL;
        retrieval.result = heavy.prior_steps.front().result;
        traj.steps.push_back(retrieval);

        Thoth::RecordedStep priorLlm;
        priorLlm.step_id = "synthesize-prior";
        priorLlm.type = StepType::LLM;
        priorLlm.result = {
            {"status", "success"},
            {"conclusion_kind", "model_generated"},
            {"data", {{"response", longConclusion}, {"prompt_chars", longConclusion.size()}}}};
        traj.steps.push_back(priorLlm);

        Thoth::RecordedStep consumerLlm;
        consumerLlm.step_id = "synthesize";
        consumerLlm.type = StepType::LLM;
        consumerLlm.result = partialOut.result_data;
        traj.steps.push_back(consumerLlm);

        Memory::CognateTrajectoryRecord rec;
        rec.trajectory_id = traj.trajectory_id;
        rec.goal = goal;
        rec.trajectory_json = traj.to_json().dump();
        rec.success_score = 1.0f;
        rec.plan_origin = "model";
        rec.created_at = 1;
        rec.embedding = unitEmbedding(8, 0);
        rec.embedding_compat_id = rtPersist->compatId;
        expect(rtPersist->memory->saveTrajectory(rec),
               "continuity: Memory::saveTrajectory stores provenance trajectory");

        const auto loaded = rtPersist->memory->loadTrajectory(traj.trajectory_id);
        expect(loaded.has_value(), "continuity: Memory::loadTrajectory reloads provenance trajectory");
        if (loaded.has_value()) {
            Thoth::Trajectory reloaded;
            bool parsed = false;
            try {
                reloaded = Thoth::Trajectory::from_json(nlohmann::json::parse(loaded->trajectory_json));
                parsed = true;
            } catch (...) {
                parsed = false;
            }
            expect(parsed, "continuity: reloaded trajectory_json parses");
            expect(reloaded.steps.size() == 3,
                   "continuity: reloaded trajectory keeps three steps");
            if (reloaded.steps.size() == 3) {
                const auto& r = reloaded.steps[2].result;
                expect(r.value("intermediate_conclusions_delivery", "") == "partial",
                       "continuity: reloaded delivery remains partial");
                expect(r.value("intermediate_conclusions_truncated", false) == true,
                       "continuity: reloaded truncated flag remains true");
                expect(r.contains("included_intermediate_conclusions")
                           && r["included_intermediate_conclusions"].is_array()
                           && !r["included_intermediate_conclusions"].empty(),
                       "continuity: reloaded included_intermediate_conclusions present");
                if (r.contains("included_intermediate_conclusions")
                    && r["included_intermediate_conclusions"].is_array()
                    && !r["included_intermediate_conclusions"].empty()) {
                    const auto& e = r["included_intermediate_conclusions"][0];
                    expect(e.value("step_id", "") == "synthesize-prior",
                           "continuity: reloaded provenance step_id preserved");
                    expect(e.value("content_sha256", "") == Thoth::sha256Hex(longConclusion),
                           "continuity: reloaded content_sha256 preserved");
                    expect(e.value("delivery", "") == "partial",
                           "continuity: reloaded per-entry delivery preserved");
                    expect(e.value("delivered_chars", -1) == deliveredChars,
                           "continuity: reloaded delivered_chars preserved");
                    expect(e.value("source_chars", -1) == sourceChars,
                           "continuity: reloaded source_chars preserved");
                }
                expect(r.contains("included_evidence") && r["included_evidence"].is_array()
                           && !r["included_evidence"].empty(),
                       "continuity: reloaded included_evidence still retrieval-only and present");
            }
        }
    }

    // Omitted: evidence consumes entire budget; no room for conclusions section.
    Config omitCfg;
    omitCfg.synthesis_max_context_chars = static_cast<int>(basePromptChars);
    const auto omittedOut = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &omitCfg, heavy);
    expect(omittedOut.success, "continuity: omit-path synthesis succeeds");
    expect(omittedOut.prompt.find(kIntermediateSection) == std::string::npos,
           "continuity: omitted conclusions leave no intermediate section");
    expect(omittedOut.prompt.find("LONG-START-") == std::string::npos,
           "continuity: omitted conclusions absent from prompt");
    expect(omittedOut.intermediate_conclusions_delivery == "omitted",
           "continuity: delivery is omitted when budget exhausted by evidence");
    expect(omittedOut.included_intermediate_conclusions.is_array()
               && omittedOut.included_intermediate_conclusions.size() == 1
               && omittedOut.included_intermediate_conclusions[0].value("delivery", "")
                      == "omitted",
           "continuity: provenance records omitted entry with zero delivered_chars");
    expect(omittedOut.included_intermediate_conclusions[0].value("delivered_chars", -1) == 0,
           "continuity: omitted entry delivered_chars is 0");
    expect(retrievedSection(omittedOut.prompt) == retrievedSection(measure.prompt)
               || omittedOut.prompt.find(largeEvidence) != std::string::npos,
           "continuity: omit-path preserves retrieval evidence priority");

    // Mixed: first conclusion fits fully, second omitted under tight leftover.
    Config mixedCfg;
    const std::string shortC = "SHORT-FULL-CONCLUSION";
    const std::string secondC = std::string(2000, 'Z');
    Thoth::StepExecutionContext mixed = heavyEvidenceOnly;
    mixed.prior_steps.push_back(makeLlmPrior("synth-short", shortC));
    mixed.prior_steps.push_back(makeLlmPrior("synth-long", secondC));
    // Measure with short only to size a budget that fits short+header but not second.
    Thoth::StepExecutionContext shortOnly = heavyEvidenceOnly;
    shortOnly.prior_steps.push_back(makeLlmPrior("synth-short", shortC));
    Config roomy;
    roomy.synthesis_max_context_chars = 8192;
    const auto shortMeasure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &roomy, shortOnly);
    mixedCfg.synthesis_max_context_chars =
        static_cast<int>(shortMeasure.prompt.size() + 80); // tiny slack, not enough for second
    const auto mixedOut = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &mixedCfg, mixed);
    expect(mixedOut.success, "continuity: mixed delivery synthesis succeeds");
    expect(mixedOut.prompt.find(shortC) != std::string::npos,
           "continuity: mixed path includes full short conclusion");
    expect(mixedOut.intermediate_conclusions_delivery == "partial",
           "continuity: mixed full+omitted reports overall partial");
    expect(mixedOut.included_intermediate_conclusions.size() == 2,
           "continuity: mixed provenance lists both candidates");
    expect(mixedOut.included_intermediate_conclusions[0].value("delivery", "") == "full",
           "continuity: mixed first entry delivery full");
    expect(mixedOut.included_intermediate_conclusions[1].value("delivery", "") == "omitted"
               || mixedOut.included_intermediate_conclusions[1].value("delivery", "")
                      == "partial",
           "continuity: mixed second entry omitted or partial");

    std::cout << "continuity realistic-load report:"
              << " partial_delivery=" << partialOut.intermediate_conclusions_delivery
              << " truncated=" << (partialOut.intermediate_conclusions_truncated ? "true" : "false")
              << " delivered_chars="
              << (partialOut.included_intermediate_conclusions.empty()
                      ? 0
                      : partialOut.included_intermediate_conclusions[0].value("delivered_chars", 0))
              << " source_chars="
              << (partialOut.included_intermediate_conclusions.empty()
                      ? 0
                      : partialOut.included_intermediate_conclusions[0].value("source_chars", 0))
              << " omit_delivery=" << omittedOut.intermediate_conclusions_delivery
              << " evidence_chars=" << largeEvidence.size()
              << "\n";
}

void testDependencyPriorityContinuity(const std::string& workspace) {
    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");

    const std::string goal = "Investigate the supplied evidence and state the cause.";
    const std::string task = "Synthesize the final answer";
    const std::string evidenceChunk =
        "Evidence: NetworkManager overwrote resolv.conf when the VPN connected.";

    Thoth::StepExecutionContext retrievalOnly =
        contextWithRetrieval(goal, evidenceChunk, {});
    const auto single = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, retrievalOnly,
        {"retrieve-context"});
    const auto singleAgain = runSynthesis(
        goal, task, workspace, nullptr, nullptr, nullptr, retrievalOnly,
        {"retrieve-context"});
    expect(single.success && single.prompt == singleAgain.prompt,
           "dependency: single-LLM prompts stay byte-identical");
    expect(single.prompt.find(kIntermediateSection) == std::string::npos,
           "dependency: single-LLM path still omits intermediate conclusions");
    expect(single.intermediate_conclusions_delivery == "none",
           "dependency: single-LLM delivery remains none");

    const std::string analyze =
        std::string("ANALYZE-NONDEP-") + std::string(900, 'A') + "-ANALYZE-END";
    const std::string oem = "OEM-DIRECT-DEPENDENCY-CONCLUSION ≥ 2.5 — inspect mounts.";
    Thoth::StepExecutionContext b22 = retrievalOnly;
    b22.prior_steps.push_back(makeLlmPrior("analyze-findings", analyze));
    b22.prior_steps.push_back(makeLlmPrior("check-oem-guidance", oem));

    Config roomy;
    roomy.synthesis_max_context_chars = 8192;
    const auto fullFitPlanOrder = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &roomy, b22);
    const auto fullFitWithDeps = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &roomy, b22,
        {"check-oem-guidance"});
    expect(fullFitPlanOrder.success && fullFitWithDeps.success,
           "dependency: full-fit syntheses succeed");
    expect(fullFitPlanOrder.prompt == fullFitWithDeps.prompt,
           "dependency: full-fit prompt identity preserves plan order");
    expect(fullFitWithDeps.prompt.find(analyze) != std::string::npos
               && fullFitWithDeps.prompt.find(oem) != std::string::npos,
           "dependency: full-fit still delivers both conclusions");
    expect(fullFitWithDeps.prompt.find(analyze) < fullFitWithDeps.prompt.find(oem),
           "dependency: full-fit keeps analyze before OEM in plan order");
    expect(fullFitWithDeps.intermediate_conclusions_delivery == "full",
           "dependency: full-fit delivery remains full");
    expect(fullFitWithDeps.included_intermediate_conclusions.size() == 2
               && fullFitWithDeps.included_intermediate_conclusions[0].value("step_id", "")
                      == "analyze-findings"
               && fullFitWithDeps.included_intermediate_conclusions[1].value("step_id", "")
                      == "check-oem-guidance",
           "dependency: full-fit provenance stays in plan order");
    expect(fullFitWithDeps.included_intermediate_conclusions[1].value("content_sha256", "")
               == Thoth::sha256Hex(oem),
           "dependency: full-fit OEM hash covers the full UTF-8 source");
    expect(Thoth::Utf8::isWellFormed(fullFitWithDeps.prompt),
           "dependency: full-fit prompt remains well-formed UTF-8");

    Thoth::StepExecutionContext oemOnly = retrievalOnly;
    oemOnly.prior_steps.push_back(makeLlmPrior("check-oem-guidance", oem));
    const auto oemMeasure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &roomy, oemOnly,
        {"check-oem-guidance"});
    expect(oemMeasure.success && oemMeasure.prompt.find(oem) != std::string::npos,
           "dependency: OEM-only measure delivers the dependency conclusion");
    Config tight;
    tight.synthesis_max_context_chars = static_cast<int>(oemMeasure.prompt.size());

    const auto planOrderPressure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &tight, b22);
    expect(planOrderPressure.success,
           "dependency: plan-order pressure synthesis succeeds");
    expect(planOrderPressure.prompt.find(oem) == std::string::npos,
           "dependency: without declared deps, leftover prefers earlier analyze text");

    const auto b22Pressure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &tight, b22,
        {"check-oem-guidance"});
    expect(b22Pressure.success, "dependency: B22-shape pressure synthesis succeeds");
    expect(b22Pressure.prompt.find(evidenceChunk) != std::string::npos,
           "dependency: B22-shape pressure keeps retrieved evidence");
    expect(retrievedSection(b22Pressure.prompt) == retrievedSection(oemMeasure.prompt),
           "dependency: B22-shape pressure preserves evidence section");
    expect(b22Pressure.prompt.find(oem) != std::string::npos,
           "dependency: B22-shape pressure delivers the direct OEM conclusion");
    expect(b22Pressure.prompt.find("ANALYZE-END") == std::string::npos,
           "dependency: B22-shape pressure does not spend leftover on non-dependency analyze");
    expect(b22Pressure.prompt.find(kIntermediateSection) != std::string::npos,
           "dependency: B22-shape pressure keeps provisional labels");
    expect(b22Pressure.prompt.find("provisional, model-generated") != std::string::npos,
           "dependency: B22-shape pressure keeps model-generated labeling");
    expect(b22Pressure.included_intermediate_conclusions.size() == 2,
           "dependency: B22-shape provenance lists both candidates");
    expect(b22Pressure.included_intermediate_conclusions[0].value("step_id", "")
               == "check-oem-guidance"
               && b22Pressure.included_intermediate_conclusions[0].value("delivery", "")
                      == "full"
               && b22Pressure.included_intermediate_conclusions[0].value("content_sha256", "")
                      == Thoth::sha256Hex(oem)
               && b22Pressure.included_intermediate_conclusions[0].value("delivered_chars", -1)
                      == static_cast<int>(oem.size()),
           "dependency: B22-shape provenance records full OEM delivery first");
    expect(b22Pressure.included_intermediate_conclusions[1].value("step_id", "")
               == "analyze-findings"
               && (b22Pressure.included_intermediate_conclusions[1].value("delivery", "")
                       == "omitted"
                   || b22Pressure.included_intermediate_conclusions[1].value("delivery", "")
                          == "partial"),
           "dependency: B22-shape non-dependency analyze is omitted or partial after OEM");
    expect(Thoth::Utf8::isWellFormed(b22Pressure.prompt),
           "dependency: B22-shape pressure prompt remains well-formed UTF-8");

    const std::string directA = "DIRECT-A-CONCLUSION";
    const std::string nondirectB = std::string("NONDIRECT-B-") + std::string(500, 'B');
    const std::string directC = "DIRECT-C-CONCLUSION";
    Thoth::StepExecutionContext multi = retrievalOnly;
    multi.prior_steps.push_back(makeLlmPrior("dep-a", directA));
    multi.prior_steps.push_back(makeLlmPrior("other-b", nondirectB));
    multi.prior_steps.push_back(makeLlmPrior("dep-c", directC));
    Thoth::StepExecutionContext directsOnly = retrievalOnly;
    directsOnly.prior_steps.push_back(makeLlmPrior("dep-a", directA));
    directsOnly.prior_steps.push_back(makeLlmPrior("dep-c", directC));
    const auto directsMeasure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &roomy, directsOnly,
        {"dep-a", "dep-c"});
    Config multiTight;
    multiTight.synthesis_max_context_chars =
        static_cast<int>(directsMeasure.prompt.size());
    const auto multiPressure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &multiTight, multi,
        {"dep-a", "dep-c"});
    expect(multiPressure.success, "dependency: multiple direct deps synthesis succeeds");
    expect(multiPressure.prompt.find(directA) != std::string::npos
               && multiPressure.prompt.find(directC) != std::string::npos,
           "dependency: multiple direct deps deliver both declared conclusions");
    expect(multiPressure.prompt.find(directA) < multiPressure.prompt.find(directC),
           "dependency: multiple direct deps keep plan order among directs");
    expect(multiPressure.prompt.find("NONDIRECT-B-") == std::string::npos,
           "dependency: multiple direct deps defer the non-dependency conclusion");
    expect(multiPressure.included_intermediate_conclusions.size() == 3
               && multiPressure.included_intermediate_conclusions[0].value("step_id", "")
                      == "dep-a"
               && multiPressure.included_intermediate_conclusions[1].value("step_id", "")
                      == "dep-c",
           "dependency: multiple direct provenance packs declared deps first");

    const std::string longDep =
        std::string("UTF8-START-≥-") + std::string(1200, 'C') + "-UTF8-END—tail";
    Thoth::StepExecutionContext partialDep = retrievalOnly;
    partialDep.prior_steps.push_back(makeLlmPrior("analyze-findings", analyze));
    partialDep.prior_steps.push_back(makeLlmPrior("check-oem-guidance", longDep));
    Thoth::StepExecutionContext evidenceOnly = retrievalOnly;
    Config measureCfg;
    measureCfg.synthesis_max_context_chars = 8192;
    const auto evidenceMeasure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &measureCfg, evidenceOnly);
    Config partialCfg;
    partialCfg.synthesis_max_context_chars =
        static_cast<int>(evidenceMeasure.prompt.size() + 900);
    const auto partialPressure = runSynthesis(
        goal, task, workspace, nullptr, nullptr, &partialCfg, partialDep,
        {"check-oem-guidance"});
    expect(partialPressure.success, "dependency: partial dependency synthesis succeeds");
    expect(partialPressure.prompt.find(evidenceChunk) != std::string::npos,
           "dependency: partial dependency path keeps evidence");
    expect(partialPressure.included_intermediate_conclusions.size() == 2
               && partialPressure.included_intermediate_conclusions[0].value("step_id", "")
                      == "check-oem-guidance",
           "dependency: partial path prefers the direct dependency conclusion");
    const auto& partialEntry = partialPressure.included_intermediate_conclusions[0];
    const int deliveredChars = partialEntry.value("delivered_chars", -1);
    const int sourceChars = partialEntry.value("source_chars", -1);
    expect(partialEntry.value("delivery", "") == "partial"
               && deliveredChars > 0 && sourceChars == static_cast<int>(longDep.size())
               && deliveredChars < sourceChars,
           "dependency: partial dependency records honest prefix lengths");
    expect(partialEntry.value("content_sha256", "") == Thoth::sha256Hex(longDep),
           "dependency: partial dependency hash covers the full source");
    const std::string expectedPrefix =
        Thoth::Utf8::truncatePrefix(longDep, static_cast<std::size_t>(deliveredChars));
    expect(expectedPrefix.size() == static_cast<std::size_t>(deliveredChars)
               && Thoth::Utf8::isWellFormed(expectedPrefix),
           "dependency: partial prefix is a well-formed UTF-8 source prefix");
    const std::string priorMarker =
        "--- prior_step:check-oem-guidance (provisional) ---\n";
    const auto priorPos = partialPressure.prompt.find(priorMarker);
    expect(priorPos != std::string::npos,
           "dependency: partial prompt contains the dependency prior_step marker");
    if (priorPos != std::string::npos) {
        const std::size_t bodyStart = priorPos + priorMarker.size();
        expect(partialPressure.prompt.compare(bodyStart, expectedPrefix.size(), expectedPrefix)
                   == 0,
               "dependency: partial prompt body equals the UTF-8 source prefix");
        expect(partialPressure.prompt.compare(
                   bodyStart + expectedPrefix.size(),
                   std::char_traits<char>::length("\n...(truncated)...\n"),
                   "\n...(truncated)...\n")
                   == 0,
               "dependency: truncation marker follows the delivered prefix");
    }
    expect(partialPressure.intermediate_conclusions_truncated,
           "dependency: partial dependency sets truncated");
    expect(Thoth::Utf8::isWellFormed(partialPressure.prompt),
           "dependency: partial prompt remains well-formed UTF-8");
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/thoth-synthesis-prompt-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        std::cerr << "FAIL: could not create a temporary workspace\n";
        return 1;
    }
    const std::string workspace = dir;

    testFooterRegression(workspace);
    testSynthesisTrajectoryInjection(workspace);
    testLlmToLlmContinuity(workspace);
    testDependencyPriorityContinuity(workspace);

    ::unsetenv("THOTH_SYNTHESIS_FOOTER_VARIANT");
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
    ::unsetenv("THOTH_MOCK_LLM");
    std::error_code ec;
    fs::remove_all(workspace, ec);
    std::cout << "synthesis_prompt_tests failures=" << g_failures << "\n";
    return g_failures == 0 ? 0 : 1;
}
