/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Mid-episode reasoning checkpoint (Option A) tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "config.h"
#include "experience_evaluation.h"
#include "information_requirement.h"
#include "mid_episode_assessment.h"
#include "trajectory.h"

#include <iostream>
#include <string>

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

const char* kValidJson =
    "{\"discovered\":\"ULK1 mentioned in corpus\","
    "\"goal_accomplished\":\"no\","
    "\"unresolved\":\"Need initiation mechanism under nutrient stress\","
    "\"next_if_any\":\"Retrieve mechanism-focused passages\","
    "\"next_capability\":\"retrieval\","
    "\"next_tool\":\"\"}";

}  // namespace

int main() {
    // Default config: feature OFF.
    {
        Config cfg;
        expect(!cfg.enable_mid_episode_reasoning_checkpoint, "default flag OFF");
        expect(cfg.max_mid_episode_assessment_attempts == 2, "default attempt bound 2");
        expect(cfg.mid_episode_assessment_delivery_chars == 768, "default delivery chars 768");
    }

    // Parse focused checkpoint JSON (no IRREC / OQ-LV metadata).
    {
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        expect(parsed.ok, "parse valid checkpoint");
        expect(parsed.discovered.find("ULK1") != std::string::npos, "discovered retained");
        expect(parsed.goal_accomplished == "no", "goal_accomplished no");
        expect(parsed.next_capability == "retrieval", "next_capability closed set");
        expect(parsed.next_tool.empty(), "next_tool empty for retrieval");
    }

    // Reject invented IRREC-style fields by requiring focused schema keys only —
    // extra keys are ignored; missing goal_accomplished fails.
    {
        const auto missing = Thoth::MidEpisodeAssessment::parseModelResponse(
            "{\"discovered\":\"x\",\"unresolved\":\"\",\"next_if_any\":\"\"}");
        expect(!missing.ok, "missing goal_accomplished fails");
        const auto badCap = Thoth::MidEpisodeAssessment::parseModelResponse(
            "{\"discovered\":\"x\",\"goal_accomplished\":\"no\",\"unresolved\":\"\","
            "\"next_if_any\":\"y\",\"next_capability\":\"invented\"}");
        expect(!badCap.ok, "invalid next_capability fails");
    }

    // Goal supplied from state into brief; model does not need to restate.
    {
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        const std::string goal = "Explain autophagy initiation under nutrient stress";
        const std::string brief = Thoth::MidEpisodeAssessment::formatBriefText(goal, parsed);
        expect(brief.find(goal) != std::string::npos, "brief includes state goal");
        expect(brief.find("Discovered:") != std::string::npos, "brief has discovered");
        expect(brief.find("justification") == std::string::npos, "brief has no IRREC justification");
        expect(brief.find("epistemic") == std::string::npos, "brief has no epistemic class");
    }

    // Append-only + derived latest; attempts bound includes failures.
    {
        nlohmann::json capture = nlohmann::json::object();
        int a1 = 0;
        expect(Thoth::MidEpisodeAssessment::beginAttempt(capture, 2, &a1), "attempt 1 reserved");
        expect(a1 == 1, "attempt index 1");
        expect(Thoth::MidEpisodeAssessment::attemptCount(capture) == 1, "attempts==1 after begin");
        // Failure path: no append, but attempt still counted.
        int a2 = 0;
        expect(Thoth::MidEpisodeAssessment::beginAttempt(capture, 2, &a2), "attempt 2 reserved");
        expect(Thoth::MidEpisodeAssessment::attemptCount(capture) == 2, "attempts==2");
        int a3 = 0;
        expect(!Thoth::MidEpisodeAssessment::beginAttempt(capture, 2, &a3),
               "attempt 3 blocked by bound");

        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        auto rec1 = Thoth::MidEpisodeAssessment::makeAcceptedRecord(
            "mid_episode_assess:traj-p:s1:1", 1000, "s1", "p", "traj-p", 1, "G", parsed);
        auto rec2 = Thoth::MidEpisodeAssessment::makeAcceptedRecord(
            "mid_episode_assess:traj-p:s2:2", 2000, "s2", "p", "traj-p", 2, "G", parsed);
        // Preserve full brief on record (longer than delivery).
        expect(rec1.value("brief_text", "").size() > 40, "full brief stored on record");
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(capture, std::move(rec1));
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(capture, std::move(rec2));
        expect(capture["mid_episode_assessment"]["records"].size() == 2, "two accepted records");
        const auto* latest = Thoth::MidEpisodeAssessment::latestAccepted(capture);
        expect(latest && latest->value("after_step_id", "") == "s2", "latest is last accepted");
        expect(Thoth::MidEpisodeAssessment::hasAcceptedForStep(capture, "s1"), "has s1");
        // Idempotent evidence key.
        auto dup = Thoth::MidEpisodeAssessment::makeAcceptedRecord(
            "mid_episode_assess:traj-p:s2:2", 3000, "s2", "p", "traj-p", 2, "G", parsed);
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(capture, std::move(dup));
        expect(capture["mid_episode_assessment"]["records"].size() == 2, "idempotent append");
    }

    // Delivery truncation only; full text remains on capture.
    {
        nlohmann::json capture = nlohmann::json::object();
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        std::string long_goal(500, 'G');
        auto rec = Thoth::MidEpisodeAssessment::makeAcceptedRecord(
            "k1", 1, "s1", "p", "t", 1, long_goal, parsed);
        const std::string full = rec.value("brief_text", "");
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(capture, std::move(rec));
        const std::string delivered =
            Thoth::MidEpisodeAssessment::truncateForDelivery(full, 64);
        expect(full.size() > delivered.size(), "delivery shorter than full");
        expect(Thoth::MidEpisodeAssessment::latestAcceptedBriefText(capture) == full,
               "capture retains full brief");
        expect(delivered.size() <= 64, "delivery respects cap");
    }

    // Tip identity stale protection helper.
    {
        Thoth::MidEpisodeAssessment::TipIdentity a{"p", "t", "s1", 3, 4};
        Thoth::MidEpisodeAssessment::TipIdentity b = a;
        std::string reason;
        expect(Thoth::MidEpisodeAssessment::tipIdentityMatches(a, b, &reason), "tip match");
        b.tip_step_count = 4;
        expect(!Thoth::MidEpisodeAssessment::tipIdentityMatches(a, b, &reason), "tip count stale");
        expect(reason == "tip_step_count_mismatch", "stale reason tip_step_count");
        b = a;
        b.plan_id = "other";
        expect(!Thoth::MidEpisodeAssessment::tipIdentityMatches(a, b, &reason), "plan stale");
    }

    // Sibling capture survives Stage 2 evaluation ensure / IR projection path.
    {
        nlohmann::json capture = nlohmann::json::object();
        int attempt = 0;
        expect(Thoth::MidEpisodeAssessment::beginAttempt(capture, 2, &attempt), "seed attempt");
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(
            capture,
            Thoth::MidEpisodeAssessment::makeAcceptedRecord(
                "mid_episode_assess:traj-x:s1:1", 1, "s1", "x", "traj-x", 1, "Goal X", parsed));
        capture = Thoth::ExperienceEvaluation::ensureEvaluationObject(std::move(capture));
        expect(capture.contains("mid_episode_assessment"), "sibling survives ensureEvaluation");
        expect(capture["mid_episode_assessment"]["records"].size() == 1,
               "records survive ensureEvaluation");
        const std::string stage2 =
            "{\"outcome_quality\":{\"polarity\":\"mixed\",\"confidence\":\"medium\","
            "\"rationale\":\"r\"},"
            "\"learning_value\":{\"polarity\":\"positive\",\"confidence\":\"medium\","
            "\"rationale\":\"r\"},"
            "\"goal_satisfaction\":{\"polarity\":\"negative\",\"confidence\":\"high\","
            "\"rationale\":\"r\"},"
            "\"unresolved_reason\":\"Need more\","
            "\"further_reasoning_productive\":\"yes\","
            "\"next_action_or_blocker\":\"Retrieve\","
            "\"next_capability\":\"retrieval\"}";
        expect(Thoth::ExperienceEvaluation::applyAutonomousInferResult(
                   capture, "traj-x", stage2, 1000),
               "Stage 2 apply succeeds with sibling present");
        expect(capture.contains("mid_episode_assessment")
                   && capture["mid_episode_assessment"]["records"].size() == 1,
               "sibling survives Stage 2 apply");
        expect(capture.contains("information_requirements"), "IR projection still runs");
        expect(capture["information_requirements"]["scope"]
                   == Thoth::InformationRequirement::kScopePostAttemptStage2,
               "IR remains post-attempt scope");
    }

    // Trajectory round-trip preserves mid-episode envelope.
    {
        Thoth::Trajectory traj;
        traj.trajectory_id = "traj-round";
        traj.goal = "G";
        traj.capture_present = true;
        traj.capture = nlohmann::json::object();
        int attempt = 0;
        Thoth::MidEpisodeAssessment::beginAttempt(traj.capture, 2, &attempt);
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(kValidJson);
        Thoth::MidEpisodeAssessment::appendAcceptedRecord(
            traj.capture,
            Thoth::MidEpisodeAssessment::makeAcceptedRecord(
                "mid_episode_assess:traj-round:s1:1", 9, "s1", "p", "traj-round", 1, "G",
                parsed));
        const auto restored = Thoth::Trajectory::from_json(traj.to_json());
        expect(restored.capture_present, "capture_present after round-trip");
        expect(Thoth::MidEpisodeAssessment::attemptCount(restored.capture) == 1,
               "attempts survive round-trip");
        expect(Thoth::MidEpisodeAssessment::latestAccepted(restored.capture) != nullptr,
               "latest survives round-trip");
    }

    // Prompt supplies goal and asks model not to restate it.
    {
        const std::string prompt = Thoth::MidEpisodeAssessment::buildCheckpointPrompt(
            "Original goal text", "- step_id=s1 response=hello\n");
        expect(prompt.find("Original goal text") != std::string::npos, "prompt has goal");
        expect(prompt.find("do NOT restate") != std::string::npos
                   || prompt.find("do not restate") != std::string::npos,
               "prompt forbids restating goal");
        expect(prompt.find("outcome_quality") == std::string::npos, "prompt omits Stage 2 OQ");
        expect(prompt.find("requirement_id") == std::string::npos, "prompt omits IRREC ids");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All mid-episode assessment tests passed\n";
    return 0;
}
