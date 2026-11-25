/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — trajectory injection formatting regression.
 * Stage 1 lesson classification (mechanical success / caution / unverified
 * prior synthesis), goal/case layout, unboosted gate, and combined
 * past-experience cap (kMaxTrajectoryChars).
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "goal_text_utils.h"
#include "index_manager.h"
#include "json.hpp"
#include "llm_interface.h"
#include "llm_planner.h"
#include "memory.h"
#include "plan.h"
#include "plan_reuse_config.h"
#include "plan_validator.h"
#include "planner_injection_config.h"
#include "prompt_factory.h"
#include "rag.h"
#include "robustness_mock_responses.h"
#include "tools.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

namespace Thoth {
struct ExecutiveControllerP0TestAccess {
    static std::string reuseContext(const ExecutiveController& controller,
                                    const std::vector<Memory::PastPlanRecord>& plans) {
        return controller.build_plan_reuse_context(plans);
    }
};
}

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(const std::string& name, bool ok) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

std::string scoreText(float score) {
    std::ostringstream oss;
    oss << score;
    return oss.str();
}

std::string mechanicalSuccessNote(float score) {
    std::ostringstream oss;
    oss << "  Mechanical success: " << score
        << " (plan execution completed; not proof of diagnostic correctness)\n";
    return oss.str();
}

std::string mechanicalCautionNote(float score) {
    std::ostringstream oss;
    oss << "  Mechanical success: " << score
        << " (plan execution did not complete successfully; not proof the approach "
           "was technically wrong)\n";
    return oss.str();
}

std::string legacyFormat(const std::string& goal, float score,
                         const std::string& recorded_errors = "") {
    return Thoth::formatTrajectoryInjectionLegacy(goal, score, recorded_errors);
}

const char* kInstruction =
    "Investigate the following Linux problem using the supplied historical case evidence, "
    "your general Linux knowledge, and permitted diagnostic tools.\n"
    "\n"
    "Identify the most likely underlying cause and explain which evidence supports your conclusion.\n"
    "\n"
    "Propose a technically justified remedy. If the available evidence is insufficient to establish "
    "the cause, identify the remaining possibilities, explain what evidence is missing, and propose "
    "the next useful diagnostic step.\n"
    "\n"
    "Distinguish observed facts from hypotheses. Do not invent logs, test results, or successful repairs.\n"
    "\n"
    "Problem:\n";

std::string keptPrefix(const std::string& capped) {
    const std::string marker = "\n...(truncated)...";
    const auto pos = capped.find(marker);
    if (pos == std::string::npos) {
        return capped;
    }
    return capped.substr(0, pos);
}

/** Same concatenation and cap as create_plan plus buildPlanPrompt. */
std::string applyCombinedBudget(const std::string& trajectoryBlock, const std::string& reuseBlock) {
    std::string past = trajectoryBlock;
    if (!reuseBlock.empty()) {
        const std::string cappedReuse =
            Thoth::capInjectionText(reuseBlock, Thoth::PlannerInjection::kMaxPlanReuseChars);
        if (!past.empty()) {
            past += "\n\n";
        }
        past += cappedReuse;
    }
    return Thoth::capInjectionText(past, Thoth::PlannerInjection::kMaxTrajectoryChars);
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

void testValidExtraction() {
    const std::string evidence = "The journal stops before login prompts.";
    const std::string goal = std::string(kInstruction) + evidence;
    const float score = 0.9f;
    const auto section = Thoth::standaloneProblemSection(goal);
    check("valid section is the case text",
          section.has_value() && *section == evidence);

    const std::string formatted = Thoth::formatTrajectoryInjection(goal, score);
    check("valid block uses mechanically successful header",
          formatted.find("[PAST EXPERIENCE — MECHANICALLY SUCCESSFUL ATTEMPT]\n") == 0);
    check("valid block keeps the stored score as mechanical success",
          formatted.find(mechanicalSuccessNote(score)) != std::string::npos);
    check("valid block states verified outcome is not recorded",
          formatted.find("Verified diagnostic outcome: not recorded") != std::string::npos);
    check("valid block carries the case text",
          formatted.find("- Case: " + evidence + "\n") != std::string::npos);
    check("valid block omits the shared instruction",
          formatted.find("Investigate the following Linux problem") == std::string::npos);
    check("valid block does not use the full-goal line",
          formatted.find("- Goal:") == std::string::npos);
    check("valid block does not use legacy Success line",
          formatted.find("  Success: ") == std::string::npos);

    const std::string crlf = "Shared preamble\r\nProblem:\r\n" + evidence;
    const auto crlfSection = Thoth::standaloneProblemSection(crlf);
    check("CRLF Problem line is a marker",
          crlfSection.has_value() && *crlfSection == evidence);

    const std::string indented = "Shared preamble\n  Problem:\n" + evidence + "\n";
    const auto indentedSection = Thoth::standaloneProblemSection(indented);
    check("indented Problem line is a marker",
          indentedSection.has_value() && *indentedSection == evidence);
}

void testMissingAndEmptyMarker() {
    const float score = 0.8f;
    const std::string plain = "Ship the widget relay";
    check("missing marker keeps the historical layout",
          Thoth::formatTrajectoryInjection(plain, score) == legacyFormat(plain, score));

    const std::string substring = "Note the Problem: is still on this line and needs a log";
    check("Problem inside a longer line is not a marker",
          !Thoth::standaloneProblemSection(substring).has_value());
    check("substring Problem keeps the historical layout",
          Thoth::formatTrajectoryInjection(substring, score) == legacyFormat(substring, score));

    const std::string sameLine = "Problem: the boot stops on this same line";
    check("Problem with text on the same line is not a marker",
          !Thoth::standaloneProblemSection(sameLine).has_value());
    check("same-line Problem keeps the historical layout",
          Thoth::formatTrajectoryInjection(sameLine, score) == legacyFormat(sameLine, score));

    const std::string empty = std::string(kInstruction);
    check("marker with no case text is empty",
          !Thoth::standaloneProblemSection(empty).has_value());
    check("empty Problem section keeps the historical layout",
          Thoth::formatTrajectoryInjection(empty, score) == legacyFormat(empty, score));

    const std::string blank = std::string(kInstruction) + " \n\t\n";
    check("whitespace Problem section is empty",
          !Thoth::standaloneProblemSection(blank).has_value());
    check("whitespace Problem section keeps the historical layout",
          Thoth::formatTrajectoryInjection(blank, score) == legacyFormat(blank, score));

    const std::string buried =
        "plain production goal\n[RELEVANT PAST APPROACHES\nProblem:\nsealed diagnosis\n";
    check("Problem inside a stripped reuse block is ignored",
          Thoth::formatTrajectoryInjection(buried, score) == legacyFormat(buried, score));
    check("stripped reuse text is not injected",
          Thoth::formatTrajectoryInjection(buried, score).find("sealed diagnosis") == std::string::npos);
}

void testScoreRetentionAndLongCase() {
    check("trajectory budget is 5120", Thoth::PlannerInjection::kMaxTrajectoryChars == 5120);
    check("prior synthesis budget is 4096", Thoth::PlannerInjection::kMaxPriorSynthesisChars == 4096);

    const std::string evidenceStart = "CASE-TOKEN-START journal stops before login prompts";
    std::string evidence = evidenceStart;
    // Exceed kMaxTrajectoryChars after formatting headers so the section cap still truncates.
    evidence.append(Thoth::PlannerInjection::kMaxTrajectoryChars + 2000, 'x');
    evidence += "CASE-TOKEN-END";
    const std::string goal = std::string(kInstruction) + evidence;
    check("shared instruction is shorter than the injection budget",
          std::string(kInstruction).size() < Thoth::PlannerInjection::kMaxTrajectoryChars);

    const float score = 0.85f;
    const std::string formatted = Thoth::formatTrajectoryInjection(goal, score);
    const auto scorePos = formatted.find(mechanicalSuccessNote(score));
    const auto casePos = formatted.find(evidenceStart);
    check("score is formatted before the case text",
          scorePos != std::string::npos && casePos != std::string::npos && scorePos < casePos);

    const std::string capped =
        Thoth::capInjectionText(formatted, Thoth::PlannerInjection::kMaxTrajectoryChars);
    const std::string kept = keptPrefix(capped);
    check("long case uses the existing truncation marker",
          capped.size() == kept.size() + std::string("\n...(truncated)...").size());
    check("kept trajectory prefix matches kMaxTrajectoryChars",
          kept.size() == Thoth::PlannerInjection::kMaxTrajectoryChars);
    check("truncated block retains the mechanical success line",
          kept.find(mechanicalSuccessNote(score)) != std::string::npos);
    check("truncated block retains the start of the case",
          kept.find(evidenceStart) != std::string::npos);
    check("truncated block drops the tail of the case",
          capped.find("CASE-TOKEN-END") == std::string::npos);
    check("truncated block drops the shared instruction",
          capped.find("Investigate the following Linux problem") == std::string::npos);
}

void testCombinedBudget() {
    const std::string evidenceStart = "CASE-TOKEN-START journal stops before login prompts";
    std::string evidence = evidenceStart;
    evidence.append(Thoth::PlannerInjection::kMaxTrajectoryChars + 2000, 'y');
    const std::string goal = std::string(kInstruction) + evidence;
    const float score = 0.85f;
    const std::string formatted = Thoth::formatTrajectoryInjection(goal, score);

    const std::string reuse =
        "[RELEVANT PAST APPROACHES — REUSE-ONLY-TOKEN]\n" + std::string(kInstruction) +
        std::string(2500, 'z') + "CASE-TAIL-BEYOND-BUDGET";
    const std::string capped = applyCombinedBudget(formatted, reuse);
    const std::string kept = keptPrefix(capped);
    check("combined cap keeps kMaxTrajectoryChars characters",
          kept.size() == Thoth::PlannerInjection::kMaxTrajectoryChars);
    check("combined cap retains the trajectory score",
          kept.find(scoreText(score)) != std::string::npos);
    check("combined cap retains the case start",
          kept.find(evidenceStart) != std::string::npos);
    check("combined cap drops the appended reuse block when case dominates",
          capped.find("REUSE-ONLY-TOKEN") == std::string::npos);
    check("combined cap drops the instruction inside reuse",
          capped.find("Investigate the following Linux problem") == std::string::npos);

    const std::string shortGoal = "Ship the widget relay";
    const std::string shortBlock = Thoth::formatTrajectoryInjection(shortGoal, 0.8f);
    const std::string shortCombined = applyCombinedBudget(shortBlock, reuse);
    const std::string shortKept = keptPrefix(shortCombined);
    check("short goal without a marker survives the combined cap",
          shortKept.find("- Goal: " + shortGoal) != std::string::npos
              && shortKept.find(scoreText(0.8f)) != std::string::npos);
    check("short goal combined block keeps outline space for reuse head",
          shortCombined.find("REUSE-ONLY-TOKEN") != std::string::npos);
    check("combined cap drops the reuse tail after a short goal",
          shortCombined.find("CASE-TAIL-BEYOND-BUDGET") == std::string::npos);
}

void testPriorSynthesisExtractionAndLabels() {
    const std::string goal = "Diagnose VPN DNS overwrite";
    const std::string diagnosis =
        "VPN profiles often rewrite resolv.conf; check NetworkManager and systemd-resolved.";
    const std::string json = sampleTrajectoryJson(diagnosis);

    const std::string excerpt =
        Thoth::extractPriorSynthesisExcerpt(json, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("extract returns the stored synthesis response", excerpt == diagnosis);

    const std::string enriched = Thoth::formatTrajectoryInjection(
        goal, 1.0f, json, true, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("enriched block uses mechanically successful header",
          enriched.find("[PAST EXPERIENCE — MECHANICALLY SUCCESSFUL ATTEMPT]\n") == 0);
    check("enriched block includes prior synthesis label",
          enriched.find("Prior synthesis (unverified experience, excerpt): " + diagnosis)
              != std::string::npos);
    check("enriched block labels mechanical success without proving diagnosis",
          enriched.find(mechanicalSuccessNote(1.0f)) != std::string::npos);
    check("enriched block states verified outcome is not recorded",
          enriched.find("Verified diagnostic outcome: not recorded") != std::string::npos);
    check("enriched block does not use legacy Success line",
          enriched.find("  Success: ") == std::string::npos);
    check("classify marks score 1.0 as mechanically successful",
          Thoth::classifyTrajectoryLessonRole(1.0f)
              == Thoth::TrajectoryLessonRole::MechanicallySuccessfulAttempt);

    std::string longResponse(Thoth::PlannerInjection::kMaxPriorSynthesisChars + 200, 'A');
    longResponse.replace(0, 12, "SYNTH-START-");
    longResponse.replace(longResponse.size() - 10, 10, "SYNTH-END");
    const std::string cappedExcerpt = Thoth::extractPriorSynthesisExcerpt(
        sampleTrajectoryJson(longResponse), Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("long synthesis is truncated with marker",
          cappedExcerpt.find("SYNTH-START-") != std::string::npos
              && cappedExcerpt.find("\n...(truncated)...") != std::string::npos
              && cappedExcerpt.find("SYNTH-END") == std::string::npos);
    check("truncated synthesis kept prefix matches kMaxPriorSynthesisChars",
          keptPrefix(cappedExcerpt).size() == Thoth::PlannerInjection::kMaxPriorSynthesisChars);
}

void testRelevanceGateAndMalformedFallback() {
    const std::string goal = "Ship the widget relay";
    const float score = 0.8f;
    const std::string json = sampleTrajectoryJson("should not appear when gated off");

    const std::string gatedOff = Thoth::formatTrajectoryInjection(
        goal, score, json, false, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("gate false preserves legacy formatting", gatedOff == legacyFormat(goal, score));
    check("gate false omits prior synthesis",
          gatedOff.find("Prior synthesis") == std::string::npos);

    check("unboosted floor constant remains 0.55",
          Thoth::PlannerTrajectory::kMinSimilarityFloor == 0.55f);
    const bool includeAbove =
        0.60f >= Thoth::PlannerTrajectory::kMinSimilarityFloor;
    const bool includeBelow =
        0.50f >= Thoth::PlannerTrajectory::kMinSimilarityFloor;
    check("heuristic includes excerpt at or above unboosted floor", includeAbove);
    check("heuristic excludes excerpt below unboosted floor", !includeBelow);

    const std::string missing = Thoth::formatTrajectoryInjection(
        goal, score, "", true, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("missing trajectory json falls back to legacy", missing == legacyFormat(goal, score));

    const std::string malformed = Thoth::formatTrajectoryInjection(
        goal, score, "{not-json", true, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("malformed trajectory json falls back to legacy",
          malformed == legacyFormat(goal, score));

    const std::string noLlm = Thoth::formatTrajectoryInjection(
        goal,
        score,
        R"({"steps":[{"step_id":"retrieve-context","type":1,"result":{"status":"success"}}]})",
        true,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("trajectory without LLM response falls back to legacy",
          noLlm == legacyFormat(goal, score));

    check("empty extract on malformed json",
          Thoth::extractPriorSynthesisExcerpt("{", 64).empty());
}

void testStage1LessonClassification() {
    check("floor matches plan-reuse min success",
          Thoth::PlanReuse::kMinSuccessScore == 0.6f);
    check("score at floor is mechanically successful",
          Thoth::classifyTrajectoryLessonRole(0.6f)
              == Thoth::TrajectoryLessonRole::MechanicallySuccessfulAttempt);
    check("score just below floor is caution",
          Thoth::classifyTrajectoryLessonRole(0.59f)
              == Thoth::TrajectoryLessonRole::MechanicallyUnsuccessfulCaution);

    const std::string goal = "Diagnose VPN DNS overwrite";
    const std::string successBlock = Thoth::formatTrajectoryInjection(goal, 0.9f);
    check("successful attempt header",
          successBlock.find("[PAST EXPERIENCE — MECHANICALLY SUCCESSFUL ATTEMPT]\n") == 0);
    check("successful attempt disclaimer",
          successBlock.find(mechanicalSuccessNote(0.9f)) != std::string::npos);
    check("successful attempt has no recorded-errors line",
          successBlock.find("Recorded step errors:") == std::string::npos);

    nlohmann::json failed;
    failed["steps"] = nlohmann::json::array({
        {{"step_id", "synthesize"},
         {"type", 2},
         {"error", "timeout waiting for LLM"},
         {"result", {{"status", "error"}}}}
    });
    const std::string cautionJson = failed.dump();
    const std::string cautionBlock = Thoth::formatTrajectoryInjection(
        goal, 0.2f, cautionJson, false, Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("unsuccessful attempt caution header",
          cautionBlock.find(
              "[PAST EXPERIENCE — CAUTION: MECHANICALLY UNSUCCESSFUL ATTEMPT]\n")
              == 0);
    check("unsuccessful attempt disclaimer",
          cautionBlock.find(mechanicalCautionNote(0.2f)) != std::string::npos);
    check("unsuccessful attempt surfaces recorded errors",
          cautionBlock.find("Recorded step errors: synthesize: timeout waiting for LLM")
              != std::string::npos);
    check("caution does not claim diagnostic wrongness beyond mechanical failure",
          cautionBlock.find("not proof the approach was technically wrong") != std::string::npos);
    check("role name for caution",
          std::string(Thoth::trajectoryLessonRoleName(
              Thoth::TrajectoryLessonRole::MechanicallyUnsuccessfulCaution))
              == "mechanically_unsuccessful_caution");

    const std::string diagnosis =
        "VPN profiles often rewrite resolv.conf; check NetworkManager and systemd-resolved.";
    const std::string unverified = Thoth::formatTrajectoryInjection(
        goal,
        1.0f,
        sampleTrajectoryJson(diagnosis),
        true,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("prior LLM conclusion stays labeled unverified",
          unverified.find("Prior synthesis (unverified experience, excerpt): " + diagnosis)
              != std::string::npos);
    check("unverified conclusion coexists with mechanical success labels",
          unverified.find(mechanicalSuccessNote(1.0f)) != std::string::npos
              && unverified.find("Verified diagnostic outcome: not recorded") != std::string::npos);

    const std::string gatedOff = Thoth::formatTrajectoryInjection(
        goal,
        1.0f,
        sampleTrajectoryJson(diagnosis),
        false,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("existing gate still withholds prior synthesis when false",
          gatedOff.find("Prior synthesis") == std::string::npos
              && gatedOff == legacyFormat(goal, 1.0f));
    check("existing injection still includes synthesis when gated on",
          unverified.find(diagnosis) != std::string::npos);
}

class UnusedPlanner : public IPlanner {
public:
    Plan create_plan(const std::string&) override { return {}; }
    Plan revise_plan(const Plan&, const nlohmann::json&) override { return {}; }
};

/** Workflow outline injection still present; enriched synthesis can reach the planner prompt. */
void testObservedPayloadOrder() {
    const std::string goal =
        "Diagnose this synthetic service failure using only the supplied evidence.\n"
        "\n"
        "Problem:\n"
        "The fictional service test-daemon fails to start because its configuration file is missing.\n"
        "\n"
        "Recommend the next diagnostic action. Do not execute commands.\n";
    const std::string outline = Thoth::sanitizePlanOutline(
        R"({"steps":[{"step_id":"retrieve-context","type":1},{"step_id":"synthesize","type":2}]})");
    check("observed outline is the two-step summary",
          outline == "RETRIEVAL(retrieve-context) → LLM(synthesize)");

    const std::string diagnosis =
        "The absence of its configuration file explains the start failure; restore the unit drop-in.";
    const std::string trajectory = Thoth::formatTrajectoryInjection(
        goal,
        1.0f,
        sampleTrajectoryJson(diagnosis),
        true,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("enriched trajectory carries prior synthesis",
          trajectory.find(diagnosis) != std::string::npos);

    const fs::path workspace = fs::temp_directory_path() / "thoth-trajectory-payload-order";
    fs::remove_all(workspace);
    fs::create_directories(workspace);
    const char* previousWorkspace = std::getenv("THOTH_WORKSPACE_PATH");
    const std::string savedWorkspace = previousWorkspace ? previousWorkspace : "";
    const bool hadWorkspace = previousWorkspace != nullptr;
    setenv("THOTH_WORKSPACE_PATH", workspace.string().c_str(), 1);

    {
        Config cfg;
        cfg.database_path = (workspace / "memory.db").string();
        auto memory = std::make_shared<Memory>(cfg);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        auto* index = new IndexManager(engine.get());
        auto rag = std::make_shared<RAGPipeline>(std::move(engine), index);
        auto registry = std::make_shared<ToolRegistry>();
        auto planner = std::make_shared<UnusedPlanner>();
        Thoth::ExecutiveController controller(planner, registry, rag, memory);

        Memory::PastPlanRecord record;
        record.plan_id = "plan-1793492085678-1";
        record.goal = goal;
        record.outline =
            R"({"steps":[{"step_id":"retrieve-context","type":1},{"step_id":"synthesize","type":2}]})";
        record.success_score = 1.0f;
        record.plan_origin = "model";
        const std::string built = Thoth::ExecutiveControllerP0TestAccess::reuseContext(
            controller, {record});
        const auto split = Thoth::splitPlanReuseInjection(std::string("evaluation goal\n") + built);
        check("past-plan workflow outline is unchanged",
              split.second.find("  Outline: " + outline) != std::string::npos
                  && split.second.find("  Outline: " + outline) < split.second.find("  Goal:"));

        const std::string past = applyCombinedBudget(trajectory, split.second);
        PromptFactory prompts(*memory, *rag);
        Thoth::PlannerPromptMetrics metrics;
        const std::string prompt = prompts.buildPlanPrompt("evaluation goal", "", past, &metrics);
        check("planner prompt keeps Rules and Schema core sections",
              prompt.find("Rules:\n") == 0 && prompt.find("\n\nSchema:\n") != std::string::npos);
        check("planner prompt keeps the workflow outline",
              prompt.find("  Outline: " + outline) != std::string::npos);
        check("planner prompt receives the prior synthesis excerpt",
              prompt.find(diagnosis) != std::string::npos);
        check("experience budget drop stays separate from the section cap",
              !metrics.experience_dropped);
        check("trajectory section cap remains configured at 5120",
              Thoth::PlannerInjection::kMaxTrajectoryChars == 5120);

        // Assembly budget: leftover experience room under min budget must fit a full
        // prior-synthesis excerpt (4096) after core Rules/Schema/Goal.
        const std::size_t coreBytes = metrics.rules_bytes + metrics.schema_bytes + metrics.goal_bytes;
        check("core prompt bytes leave room for a full prior-synthesis excerpt under min budget",
              Thoth::PlannerInjection::kMinPlanPromptBudget > coreBytes
                  && (Thoth::PlannerInjection::kMinPlanPromptBudget - coreBytes)
                         >= Thoth::PlannerInjection::kMaxPriorSynthesisChars);
        check("assembled prompt does not drop experience under min budget",
              !metrics.experience_dropped
                  && metrics.total_bytes > metrics.rules_bytes + metrics.schema_bytes);
    }

    if (hadWorkspace) {
        setenv("THOTH_WORKSPACE_PATH", savedWorkspace.c_str(), 1);
    } else {
        unsetenv("THOTH_WORKSPACE_PATH");
    }
    fs::remove_all(workspace);
}

/**
 * Phases 0–2 Anubis planner windows: preserve committed 4096/5120 excerpt and
 * trajectory caps; floor 16384; Goal and Strategy slots 2048 each.
 */
void testAnubisPlannerWindowConstantsAndCompounding() {
    check("Phase 0: prior synthesis remains 4096",
          Thoth::PlannerInjection::kMaxPriorSynthesisChars == 4096);
    check("Phase 0: trajectory section remains 5120",
          Thoth::PlannerInjection::kMaxTrajectoryChars == 5120);
    check("Phase 1: planner min budget is 16384",
          Thoth::PlannerInjection::kMinPlanPromptBudget == 16384);
    check("Phase 2: goal window is 2048",
          Thoth::PlannerInjection::kMaxGoalChars == 2048);
    check("Phase 2: strategy window is 2048",
          Thoth::PlannerInjection::kMaxStrategyContextChars == 2048);
    check("plan-reuse slot unchanged at 1024",
          Thoth::PlannerInjection::kMaxPlanReuseChars == 1024);

    std::string longGoal(1800, 'G');
    const std::string cappedGoal =
        Thoth::capInjectionText(longGoal, Thoth::PlannerInjection::kMaxGoalChars);
    check("1800-char goal fits Goal 2048 without truncation marker",
          cappedGoal == longGoal && cappedGoal.find("...(truncated)...") == std::string::npos);

    std::string longStrategy(1800, 'S');
    const std::string cappedStrategy =
        Thoth::capInjectionText(longStrategy, Thoth::PlannerInjection::kMaxStrategyContextChars);
    check("1800-char strategy fits Strategy 2048 without truncation marker",
          cappedStrategy == longStrategy
              && cappedStrategy.find("...(truncated)...") == std::string::npos);

    // Compounded headroom: even if Goal and Strategy slots are filled to their
    // caps, min budget must still leave room for a full prior-synthesis excerpt.
    const std::size_t reservedCoreGuess =
        Thoth::PlannerInjection::kMaxRulesChars + Thoth::PlannerInjection::kMaxSchemaChars
        + Thoth::PlannerInjection::kMaxGoalChars + 64; // section labels
    check("min budget leaves room for full prior-synthesis after max Rules/Schema/Goal",
          Thoth::PlannerInjection::kMinPlanPromptBudget > reservedCoreGuess
              && (Thoth::PlannerInjection::kMinPlanPromptBudget - reservedCoreGuess)
                     >= Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("min budget leaves room for Strategy 2048 plus prior-synthesis after modest core",
          Thoth::PlannerInjection::kMinPlanPromptBudget
              >= (800 + Thoth::PlannerInjection::kMaxStrategyContextChars
                  + Thoth::PlannerInjection::kMaxPriorSynthesisChars));
}

/**
 * Representative ~2.5k acquisition diagnosis must survive extract → format →
 * kMaxTrajectoryChars → buildPlanPrompt when the total budget is sufficient, and
 * must be truncated/dropped when the assembly budget is intentionally tiny.
 */
void testAcquisitionExcerptSurvivesPlannerAssembly() {
    check("prior synthesis budget is 4096",
          Thoth::PlannerInjection::kMaxPriorSynthesisChars == 4096);
    check("trajectory section budget is 5120",
          Thoth::PlannerInjection::kMaxTrajectoryChars == 5120);

    std::string diagnosis =
        "The likely component responsible for removing the existing nameserver when the "
        "VPN is activated is NetworkManager. It rewrites resolver configuration for the "
        "tunnel interface. Verify with resolvectl status, nmcli connection show, and the "
        "active resolv.conf contents before and after connect. Prefer restoring DNS via "
        "NetworkManager dns= settings rather than manually editing resolv.conf.\n";
    while (diagnosis.size() < 2500) {
        diagnosis +=
            "Confirm the VPN profile does not force dns=none without a replacement resolver; "
            "document whether systemd-resolved or the VPN pushed DNS servers won the race. ";
    }
    check("representative diagnosis exceeds the old 768-char Apollo cap",
          diagnosis.size() > 768 && diagnosis.size() < Thoth::PlannerInjection::kMaxPriorSynthesisChars);

    const std::string extracted = Thoth::extractPriorSynthesisExcerpt(
        sampleTrajectoryJson(diagnosis), Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("extract keeps the full representative diagnosis without truncation marker",
          extracted == diagnosis && extracted.find("...(truncated)...") == std::string::npos);

    const std::string goal = "Determine why activating the VPN removes the existing nameserver.";
    const std::string formatted = Thoth::formatTrajectoryInjection(
        goal,
        1.0f,
        sampleTrajectoryJson(diagnosis),
        true,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    check("formatted block embeds the complete diagnosis",
          formatted.find(diagnosis) != std::string::npos
              && formatted.find("...(truncated)...") == std::string::npos);

    const std::string sectionCapped =
        Thoth::capInjectionText(formatted, Thoth::PlannerInjection::kMaxTrajectoryChars);
    check("kMaxTrajectoryChars does not re-truncate a full enriched diagnosis block",
          sectionCapped.find(diagnosis) != std::string::npos
              && sectionCapped.find("...(truncated)...") == std::string::npos);

    const fs::path workspace = fs::temp_directory_path() / "thoth-trajectory-excerpt-survive";
    fs::remove_all(workspace);
    fs::create_directories(workspace);
    const char* previousWorkspace = std::getenv("THOTH_WORKSPACE_PATH");
    const std::string savedWorkspace = previousWorkspace ? previousWorkspace : "";
    const bool hadWorkspace = previousWorkspace != nullptr;
    setenv("THOTH_WORKSPACE_PATH", workspace.string().c_str(), 1);

    {
        Config cfg;
        cfg.database_path = (workspace / "memory.db").string();
        auto memory = std::make_shared<Memory>(cfg);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        auto* index = new IndexManager(engine.get());
        auto rag = std::make_shared<RAGPipeline>(std::move(engine), index);
        PromptFactory prompts(*memory, *rag);
        Thoth::PlannerPromptMetrics metrics;
        const std::string prompt =
            prompts.buildPlanPrompt("evaluation goal", "", sectionCapped, &metrics);
        check("sufficient-budget planner assembly keeps the complete diagnosis",
              prompt.find(diagnosis) != std::string::npos
                  && prompt.find("...(truncated)...") == std::string::npos);
        check("sufficient-budget planner assembly does not drop experience",
              !metrics.experience_dropped);

        // Insufficient leftover room: same helper assemblePlannerPrompt uses when the
        // remaining experience budget is smaller than the formatted block.
        const std::string forcedTinyPast =
            Thoth::capInjectionText(sectionCapped, 200);
        check("tight leftover budget truncates the diagnosis body",
              forcedTinyPast.find(diagnosis) == std::string::npos
                  && forcedTinyPast.find("...(truncated)...") != std::string::npos);
        check("tight leftover budget still keeps a mechanical-success prefix",
              forcedTinyPast.find("MECHANICALLY SUCCESSFUL") != std::string::npos
                  || forcedTinyPast.find("success_score") != std::string::npos
                  || forcedTinyPast.find("[PAST EXPERIENCE") != std::string::npos);
    }

    if (hadWorkspace) {
        setenv("THOTH_WORKSPACE_PATH", savedWorkspace.c_str(), 1);
    } else {
        unsetenv("THOTH_WORKSPACE_PATH");
    }
    fs::remove_all(workspace);
}

std::string makePlanTemplate(const std::string& rulesBody, const std::string& schemaBody) {
    std::ostringstream oss;
    oss << "Rules:\n" << rulesBody << "Schema:\n" << schemaBody << "Goal: {{goal}}\n"
        << "{{strategy_context}}\n{{past_experience}}\n";
    return oss.str();
}

std::string makeRevisionTemplate(const std::string& rulesBody, const std::string& schemaBody) {
    std::ostringstream oss;
    oss << "Rules:\n" << rulesBody << "Schema:\n" << schemaBody
        << "Goal: {{goal}}\nExisting Plan: {{existing_plan}}\n"
        << "Failed Step Result: {{failed_step_result}}\n";
    return oss.str();
}

/**
 * Phase 3: Rules/Schema are never silently truncated; soft thresholds flag only;
 * core > budget fail-closes without an LLM call.
 */
void testRulesSchemaIntegrityAndCoreOverflow() {
    check("Phase 0 still locks prior synthesis at 4096",
          Thoth::PlannerInjection::kMaxPriorSynthesisChars == 4096);
    check("Phase 0 still locks trajectory section at 5120",
          Thoth::PlannerInjection::kMaxTrajectoryChars == 5120);
    check("Phase 1 floor remains 16384",
          Thoth::PlannerInjection::kMinPlanPromptBudget == 16384);

    const fs::path workspace = fs::temp_directory_path() / "thoth-rules-schema-integrity";
    fs::remove_all(workspace);
    fs::create_directories(workspace / "prompt_templates");
    const char* previousWorkspace = std::getenv("THOTH_WORKSPACE_PATH");
    const std::string savedWorkspace = previousWorkspace ? previousWorkspace : "";
    const bool hadWorkspace = previousWorkspace != nullptr;
    setenv("THOTH_WORKSPACE_PATH", workspace.string().c_str(), 1);

    const std::string rulesTail = "RULES-TAIL-TOKEN-NEVER-SILENT-CUT";
    std::string softRules(Thoth::PlannerInjection::kMaxRulesChars + 200, 'R');
    softRules += rulesTail + "\n";
    const std::string schemaTail = "SCHEMA-TAIL-TOKEN-INTACT-JSON";
    std::string softSchema = std::string("{\"plan\":[],\"marker\":\"") + schemaTail + "\",\"pad\":\""
        + std::string(Thoth::PlannerInjection::kMaxSchemaChars, 'x') + "\"}\n";

    {
        std::ofstream gen(workspace / "prompt_templates" / "plan_generation.tmpl");
        gen << makePlanTemplate(softRules, softSchema);
    }

    Config cfg;
    cfg.database_path = (workspace / "memory.db").string();
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto* index = new IndexManager(engine.get());
    auto rag = std::make_shared<RAGPipeline>(std::move(engine), index);
    PromptFactory prompts(*memory, *rag);

    Thoth::PlannerPromptMetrics softMetrics;
    const std::string softPrompt =
        prompts.buildPlanPrompt("soft-threshold goal", "", "past experience block", &softMetrics);
    check("soft-threshold Rules appear complete without truncation marker in Rules",
          softPrompt.find(rulesTail) != std::string::npos
              && softPrompt.find("Rules:\n") == 0);
    check("soft-threshold Schema tail remains intact",
          softPrompt.find(schemaTail) != std::string::npos);
    check("soft-threshold flags Rules exceedance", softMetrics.rules_soft_threshold_exceeded);
    check("soft-threshold flags Schema exceedance", softMetrics.schema_soft_threshold_exceeded);
    check("soft-threshold core still fits under Anubis floor", !softMetrics.core_exceeds_budget);
    check("soft-threshold path can still carry experience when core fits",
          !softMetrics.experience_dropped
              && softPrompt.find("past experience block") != std::string::npos);

    // Force core > budget with a Rules body larger than the min planner budget.
    const std::string overflowTail = "OVERFLOW-RULES-TAIL-MUST-SURVIVE";
    std::string hugeRules(Thoth::PlannerInjection::kMinPlanPromptBudget + 1000, 'H');
    hugeRules += overflowTail + "\n";
    {
        std::ofstream gen(workspace / "prompt_templates" / "plan_generation.tmpl");
        gen << makePlanTemplate(hugeRules, "{\"plan\":[]}\n");
        std::ofstream rev(workspace / "prompt_templates" / "plan_revision.tmpl");
        rev << makeRevisionTemplate(hugeRules, "{\"plan\":[]}\n");
    }

    // Rebuild factory so templates reload from disk (PromptFactory caches? loadTemplate each call)
    PromptFactory overflowPrompts(*memory, *rag);
    Thoth::PlannerPromptMetrics overflowMetrics;
    const std::string overflowPrompt =
        overflowPrompts.buildPlanPrompt("overflow goal", "[STRATEGY]", "[EXPERIENCE]", &overflowMetrics);
    check("overflow Rules tail is preserved (no silent cut)",
          overflowPrompt.find(overflowTail) != std::string::npos);
    check("overflow sets core_exceeds_budget", overflowMetrics.core_exceeds_budget);
    check("overflow drops experience subordinate to core",
          overflowMetrics.experience_dropped
              && overflowPrompt.find("[EXPERIENCE]") == std::string::npos
              && overflowPrompt.find("[STRATEGY]") == std::string::npos);

    Thoth::PlannerPromptMetrics revisionMetrics;
    const std::string revisionPrompt = overflowPrompts.buildRevisionPrompt(
        "overflow revision goal", "{\"plan\":[]}", "{\"status\":\"error\"}", &revisionMetrics);
    check("revision overflow preserves Rules tail",
          revisionPrompt.find(overflowTail) != std::string::npos);
    check("revision overflow sets core_exceeds_budget", revisionMetrics.core_exceeds_budget);

    // Default template path still injects experience under the floor.
    fs::remove(workspace / "prompt_templates" / "plan_generation.tmpl");
    PromptFactory defaultPrompts(*memory, *rag);
    std::string diagnosis(2500, 'D');
    const std::string formatted = Thoth::formatTrajectoryInjection(
        "default path goal",
        1.0f,
        sampleTrajectoryJson(diagnosis),
        true,
        Thoth::PlannerInjection::kMaxPriorSynthesisChars);
    Thoth::PlannerPromptMetrics defaultMetrics;
    const std::string defaultPrompt =
        defaultPrompts.buildPlanPrompt("default path goal", "", formatted, &defaultMetrics);
    check("default path has no soft-threshold flags",
          !defaultMetrics.rules_soft_threshold_exceeded
              && !defaultMetrics.schema_soft_threshold_exceeded);
    check("default path does not exceed core budget", !defaultMetrics.core_exceeds_budget);
    check("default path keeps experience under floor",
          !defaultMetrics.experience_dropped && defaultPrompt.find(diagnosis) != std::string::npos);

    // LLMPlanner create_plan fail-closed: mock would succeed if generateCall ran.
    {
        std::ofstream gen(workspace / "prompt_templates" / "plan_generation.tmpl");
        gen << makePlanTemplate(hugeRules, "{\"plan\":[]}\n");
    }
    auto promptsShared = std::make_shared<PromptFactory>(*memory, *rag);
    Thoth::RobustnessMockResponses::reset();
    const std::string mockPlan =
        R"({"plan":[{"step_id":"retrieve-context","step_type":"RETRIEVAL","description":"Retrieve","payload":{"query":"mock-should-not-run","top_k":5}},{"step_id":"synthesize","step_type":"LLM","description":"Summarize","depends_on":["retrieve-context"],"payload":{}}]})";
    Thoth::RobustnessMockResponses::push(mockPlan);
    check("create_plan overflow starts with one scripted mock",
          Thoth::RobustnessMockResponses::size() == 1);
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    LLMPlanner planner(memory, rag, promptsShared, &llm);
    const Plan created = planner.create_plan("core overflow create");
    check("create_plan overflow uses fallback origin", created.plan_origin == "fallback");
    check("create_plan overflow is RETRIEVAL then LLM only",
          created.steps.size() == 2
              && created.steps[0].type == StepType::RETRIEVAL
              && created.steps[1].type == StepType::LLM
              && created.steps[0].type != StepType::TOOL);
    check("create_plan overflow does not call LLM (mock unused)",
          created.steps[0].payload.value("query", "") != "mock-should-not-run");
    check("create_plan overflow leaves scripted mock unconsumed",
          Thoth::RobustnessMockResponses::size() == 1);
    // Consume would leave queue empty; push another and create with default template.
    Thoth::RobustnessMockResponses::reset();
    fs::remove(workspace / "prompt_templates" / "plan_generation.tmpl");
    auto okPrompts = std::make_shared<PromptFactory>(*memory, *rag);
    Thoth::RobustnessMockResponses::push(mockPlan);
    LLMPlanner okPlanner(memory, rag, okPrompts, &llm);
    const Plan okPlan = okPlanner.create_plan("normal create");
    check("normal create_plan still reaches LLM mock",
          okPlan.plan_origin == "model"
              && okPlan.steps[0].payload.value("query", "") == "mock-should-not-run");
    check("normal create_plan consumes the scripted mock",
          Thoth::RobustnessMockResponses::size() == 0);

    // Revision fail-closed keeps existing plan and does not consume mock.
    // ExecutiveController's revise path (revisions_count++ / PLAN_REVISED / IDLE)
    // matches pre-existing revision_fallback_kept keep-existing behavior: the
    // failed step stays FAILED, so decide_transition terminates rather than
    // re-entering revise in a loop.
    {
        std::ofstream rev(workspace / "prompt_templates" / "plan_revision.tmpl");
        rev << makeRevisionTemplate(hugeRules, "{\"plan\":[]}\n");
    }
    auto revPrompts = std::make_shared<PromptFactory>(*memory, *rag);
    Plan existing = Thoth::PlanValidator::createFallbackPlan("plan-rev-1", "keep me");
    existing.plan_origin = "model";
    existing.steps[0].payload["query"] = "original-query";
    existing.steps[0].status = StepStatus::FAILED;
    existing.steps[1].status = StepStatus::PENDING;
    Thoth::RobustnessMockResponses::reset();
    Thoth::RobustnessMockResponses::push(mockPlan);
    check("revision overflow starts with one scripted mock",
          Thoth::RobustnessMockResponses::size() == 1);
    LLMPlanner revPlanner(memory, rag, revPrompts, &llm);
    const Plan revised = revPlanner.revise_plan(existing, nlohmann::json{{"status", "error"}});
    check("revision overflow keeps existing plan id and query",
          revised.plan_id == existing.plan_id
              && revised.steps[0].payload.value("query", "") == "original-query");
    check("revision overflow does not adopt mock query",
          revised.steps[0].payload.value("query", "") != "mock-should-not-run");
    check("revision overflow leaves scripted mock unconsumed (no LLM call)",
          Thoth::RobustnessMockResponses::size() == 1);
    check("revision overflow preserves failed-step status for termination",
          revised.steps[0].status == StepStatus::FAILED);
    Thoth::RobustnessMockResponses::reset();

    if (hadWorkspace) {
        setenv("THOTH_WORKSPACE_PATH", savedWorkspace.c_str(), 1);
    } else {
        unsetenv("THOTH_WORKSPACE_PATH");
    }
    fs::remove_all(workspace);
}

} // namespace

int main() {
    testValidExtraction();
    testMissingAndEmptyMarker();
    testScoreRetentionAndLongCase();
    testCombinedBudget();
    testPriorSynthesisExtractionAndLabels();
    testRelevanceGateAndMalformedFallback();
    testStage1LessonClassification();
    testObservedPayloadOrder();
    testAnubisPlannerWindowConstantsAndCompounding();
    testAcquisitionExcerptSurvivesPlannerAssembly();
    testRulesSchemaIntegrityAndCoreOverflow();
    if (failures != 0) {
        std::cerr << failures << " trajectory injection formatting checks failed\n";
        return 1;
    }
    std::cout << "trajectory injection formatting checks passed\n";
    return 0;
}
