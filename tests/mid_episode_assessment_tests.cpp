/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Mid-episode reasoning checkpoint (Option A) tests
 *
 * Licensed under the MIT License (see LICENSE in the project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "experience_evaluation.h"
#include "generation_call.h"
#include "information_requirement.h"
#include "json.hpp"
#include "mid_episode_assessment.h"
#include "trajectory.h"
#include "utf8_text.h"

#include <cstddef>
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
        expect(
            prompt.find("This checkpoint does not authorize another attempt or change the plan.") !=
                std::string::npos,
            "assessment instructions unchanged");
        expect(prompt.find("outcome_quality") == std::string::npos, "prompt omits Stage 2 OQ");
        expect(prompt.find("requirement_id") == std::string::npos, "prompt omits IRREC ids");
        const std::string expected =
            "You are recording a provisional mid-episode reasoning checkpoint for Thoth.\n"
            "The original goal is supplied below — do NOT restate or rewrite it.\n"
            "Answer from the episode evidence only. Be concise.\n"
            "This checkpoint does not authorize another attempt or change the plan.\n"
            "Respond with JSON ONLY:\n"
            "{\"discovered\":\"string\",\"goal_accomplished\":\"yes|no|unclear\","
            "\"unresolved\":\"string\",\"next_if_any\":\"string\","
            "\"next_capability\":\"retrieval|llm|tool|external|none\",\"next_tool\":\"string\"}\n"
            "Rules:\n"
            "- discovered: what has been learned or retrieved so far (may be empty).\n"
            "- goal_accomplished: whether the supplied goal is already satisfied.\n"
            "- unresolved: remaining information gap (empty if accomplished).\n"
            "- next_if_any: what should happen next, if anything (empty if none).\n"
            "- next_capability: closed identifier; empty string allowed if none.\n"
            "- next_tool: registered tool name only when next_capability is tool; else empty.\n"
            "Do not invent verification. Do not emit rationale/confidence/metadata fields.\n\n"
            "[Goal — supplied; do not restate]\n"
            "Original goal text\n\n"
            "[Episode so far]\n"
            "- step_id=s1 response=hello\n\n";
        expect(prompt == expected, "checkpoint prompt byte-for-byte unchanged");
        expect(prompt.find("satisfaction of the supplied objective") == std::string::npos,
               "checkpoint prompt omits information-gap accomplishment clarification");
        expect(prompt.find("Do not invent tools.") == std::string::npos,
               "checkpoint prompt omits information-gap tool clarification");
    }

    auto makeTraj = [](const nlohmann::json& steps) {
        return nlohmann::json{{"trajectory_id", "traj-pack"}, {"steps", steps}};
    };

    // Short body keeps all three protected sections and existing evidence fields.
    {
        const std::string kept = "retained-alpha-content";
        const std::string held = "retained-but-undelivered";
        const std::string keptSha = Thoth::sha256Hex(kept);
        const std::string heldSha = Thoth::sha256Hex(held);
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-1"},
             {"type", 1},
             {"description", "retrieve"},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array(
                                {{{"file", "/ws/evidence/alpha.txt"}, {"content", kept}},
                                 {{"file", "/ws/evidence/held.txt"}, {"content", held}}})}}}}}},
            {{"step_id", "llm-1"},
             {"type", 2},
             {"description", "synthesize"},
             {"result",
              {{"finish_reason", "stop"},
               {"included_evidence", nlohmann::json::array({{{"source_step_id", "ret-1"},
                                                             {"content_sha256", keptSha},
                                                             {"file", "/ws/evidence/alpha.txt"},
                                                             {"chunk_index", 0}}})},
               {"data", {{"response", "Provisional conclusion from delivered alpha."}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps));
        expect(body.size() <= Thoth::MidEpisodeAssessment::kDefaultPromptBodyChars,
               "short body within 4096");
        expect(body.find("[Retrieved Context]") != std::string::npos, "short: retrieved section");
        expect(body.find("[Delivered Evidence]") != std::string::npos, "short: delivered section");
        expect(body.find("[Prior Intermediate Conclusions]") != std::string::npos,
               "short: conclusions section");
        expect(body.find("alpha.txt") != std::string::npos, "short: retained filename");
        expect(body.find(keptSha) != std::string::npos, "short: retained hash");
        expect(body.find(kept) != std::string::npos, "short: retained content");
        expect(body.find(heldSha) != std::string::npos,
               "short: undelivered hash visible as retained");
        expect(body.find("consumer_step=llm-1") != std::string::npos, "short: delivered consumer");
        expect(body.find("source_step_id=ret-1") != std::string::npos, "short: delivered source");
        const auto delivered_pos = body.find("[Delivered Evidence]");
        const auto concl_pos = body.find("[Prior Intermediate Conclusions]");
        expect(delivered_pos != std::string::npos && concl_pos != std::string::npos &&
                   body.find(heldSha, delivered_pos) > concl_pos,
               "short: undelivered hash absent from delivered list");
        expect(body.find("Provisional conclusion from delivered alpha.") != std::string::npos,
               "short: conclusion text");
        expect(Thoth::Utf8::isWellFormed(body), "short: well-formed UTF-8");
    }

    // Long conclusions must not erase retrieved filenames/hashes or delivered refs.
    {
        const std::string content = "B22_RETAINED_EVIDENCE_TOKEN";
        const std::string sha = Thoth::sha256Hex(content);
        std::string longConclusion(5000, 'C');
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "retrieve-context"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array({{{"file", "/cells/b22_alarm_record.txt"},
                                                    {"content", content}}})}}}}}},
            {{"step_id", "analyze-findings"},
             {"type", 2},
             {"description", "analyze"},
             {"result",
              {{"finish_reason", "stop"},
               {"included_evidence",
                nlohmann::json::array({{{"source_step_id", "retrieve-context"},
                                        {"content_sha256", sha},
                                        {"file", "/cells/b22_alarm_record.txt"},
                                        {"chunk_index", 0}}})},
               {"data", {{"response", longConclusion}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps));
        expect(body.size() <= Thoth::MidEpisodeAssessment::kDefaultPromptBodyChars,
               "long-conclusion: body within 4096");
        expect(body.find("b22_alarm_record.txt") != std::string::npos,
               "long-conclusion: retained filename survives");
        expect(body.find(sha) != std::string::npos, "long-conclusion: retained hash survives");
        expect(body.find(content) != std::string::npos,
               "long-conclusion: retained content not displaced");
        expect(body.find("consumer_step=analyze-findings") != std::string::npos,
               "long-conclusion: delivered ref survives");
        expect(body.find("[Prior Intermediate Conclusions]") != std::string::npos,
               "long-conclusion: conclusion section still present");
        expect(body.find("[truncated section=prior_conclusions") != std::string::npos,
               "long-conclusion: conclusion truncation marked");
        expect(Thoth::Utf8::isWellFormed(body), "long-conclusion: well-formed UTF-8");
    }

    // Long retrieved content must not erase delivered refs or conclusions.
    {
        std::string longContent(5000, 'E');
        const std::string sha = Thoth::sha256Hex(longContent);
        const std::string conclusion = "SHORT_PROVISIONAL_CONCLUSION_TOKEN";
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-long"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array({{{"file", "/ws/evidence/long.txt"},
                                                    {"content", longContent}}})}}}}}},
            {{"step_id", "llm-long"},
             {"type", 2},
             {"result",
              {{"included_evidence", nlohmann::json::array({{{"source_step_id", "ret-long"},
                                                             {"content_sha256", sha},
                                                             {"file", "/ws/evidence/long.txt"},
                                                             {"chunk_index", 0}}})},
               {"data", {{"response", conclusion}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps));
        expect(body.size() <= Thoth::MidEpisodeAssessment::kDefaultPromptBodyChars,
               "long-evidence: body within 4096");
        expect(body.find("long.txt") != std::string::npos, "long-evidence: filename kept");
        expect(body.find(sha) != std::string::npos, "long-evidence: hash kept");
        expect(body.find("[truncated section=retrieved_context") != std::string::npos ||
                   body.find("[omitted section=retrieved_context]") != std::string::npos,
               "long-evidence: content truncation or omission marked");
        expect(body.find("consumer_step=llm-long") != std::string::npos,
               "long-evidence: delivered ref survives");
        expect(body.find(conclusion) != std::string::npos,
               "long-evidence: conclusion not displaced");
        expect(Thoth::Utf8::isWellFormed(body), "long-evidence: well-formed UTF-8");
    }

    // Unused allocation is redistributed to a section that still needs it.
    {
        const std::string tiny = "tiny";
        const std::string sha = Thoth::sha256Hex(tiny);
        std::string longContent(3000, 'R');
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-r"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array(
                                {{{"file", "redistribute.txt"}, {"content", longContent}}})}}}}}},
            {{"step_id", "llm-r"},
             {"type", 2},
             {"result",
              {{"included_evidence", nlohmann::json::array({{{"source_step_id", "ret-r"},
                                                             {"content_sha256", sha},
                                                             {"file", "redistribute.txt"},
                                                             {"chunk_index", 0}}})},
               {"data", {{"response", "short conclusion"}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps), 1200);
        expect(body.size() <= 1200, "redistribute: body within budget");
        expect(body.find("short conclusion") != std::string::npos,
               "redistribute: short conclusion kept in full");
        expect(body.find("consumer_step=llm-r") != std::string::npos,
               "redistribute: delivered refs kept");
        const std::string unlimited =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps), 0);
        const auto unlimited_delivered = unlimited.find("[Delivered Evidence]");
        const auto unlimited_conclusions = unlimited.find("[Prior Intermediate Conclusions]");
        expect(unlimited_delivered != std::string::npos &&
                   unlimited_conclusions != std::string::npos,
               "redistribute: unlimited body has protected sections");
        const std::size_t retrieved_demand = unlimited_delivered;
        const std::size_t delivered_demand = unlimited_conclusions - unlimited_delivered;
        const std::size_t conclusion_demand = unlimited.size() - unlimited_conclusions;
        const std::size_t initial = 1200 / 3;
        expect(retrieved_demand > initial, "redistribute: retrieved demand exceeds initial share");
        expect(delivered_demand < initial, "redistribute: delivered demand leaves unused share");
        expect(conclusion_demand < initial, "redistribute: conclusion demand leaves unused share");
        const auto packed_delivered = body.find("[Delivered Evidence]");
        expect(packed_delivered != std::string::npos, "redistribute: packed delivered section");
        expect(packed_delivered > initial,
               "redistribute: retrieved section grew beyond initial allocation");
    }

    // Evidence-only overflow keeps filenames/hashes and marks content truncation.
    {
        std::string c1(2500, 'A');
        std::string c2(2500, 'B');
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-only"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array({{{"file", "one.txt"}, {"content", c1}},
                                                   {{"file", "two.txt"}, {"content", c2}}})}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps));
        expect(body.size() <= Thoth::MidEpisodeAssessment::kDefaultPromptBodyChars,
               "evidence-overflow: body within 4096");
        expect(body.find("one.txt") != std::string::npos, "evidence-overflow: first filename");
        expect(body.find("two.txt") != std::string::npos, "evidence-overflow: second filename");
        expect(body.find(Thoth::sha256Hex(c1)) != std::string::npos,
               "evidence-overflow: first hash");
        expect(body.find(Thoth::sha256Hex(c2)) != std::string::npos,
               "evidence-overflow: second hash");
        expect(body.find("[truncated section=retrieved_context") != std::string::npos,
               "evidence-overflow: content truncation marked");
        expect(body.find("[Delivered Evidence]") != std::string::npos,
               "evidence-overflow: delivered section still present");
        expect(body.find("[Prior Intermediate Conclusions]") != std::string::npos,
               "evidence-overflow: conclusion section still present");
    }

    // UTF-8 truncation must not split a multibyte sequence.
    {
        std::string content;
        while (content.size() < 80)
            content += "€";
        const std::string sha = Thoth::sha256Hex(content);
        std::string conclusion;
        while (conclusion.size() < 200)
            conclusion += "λ";
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-u"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks",
                  nlohmann::json::array({{{"file", "utf8.txt"}, {"content", content}}})}}}}}},
            {{"step_id", "llm-u"},
             {"type", 2},
             {"result",
              {{"included_evidence", nlohmann::json::array({{{"source_step_id", "ret-u"},
                                                             {"content_sha256", sha},
                                                             {"file", "utf8.txt"},
                                                             {"chunk_index", 0}}})},
               {"data", {{"response", conclusion}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps), 220);
        expect(body.size() <= 220, "utf8: body within tight budget");
        expect(Thoth::Utf8::isWellFormed(body), "utf8: packed body well-formed");
        expect(body.find("[Retrieved Context]") != std::string::npos ||
                   body.find("[omitted section=retrieved_context]") != std::string::npos ||
                   body.find("[overflow budget=") != std::string::npos,
               "utf8: retrieved section present or explicitly omitted");
    }

    // Metadata overflow is explicit and stays within budget.
    {
        nlohmann::json steps = nlohmann::json::array({
            {{"step_id", "ret-o"},
             {"type", 1},
             {"result",
              {{"data",
                {{"chunks", nlohmann::json::array({{{"file", "overflow.txt"},
                                                    {"content", "overflow-content"}}})}}}}}},
            {{"step_id", "llm-o"},
             {"type", 2},
             {"result", {{"data", {{"response", "overflow-conclusion"}}}}}},
        });
        const std::string body =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps), 24);
        expect(body.size() <= 24, "overflow: stays within tiny budget");
        expect(Thoth::Utf8::isWellFormed(body), "overflow: well-formed");
        expect(body.find("[overflow budget=24]") != std::string::npos,
               "overflow: compact recognizable marker fits tested budget");
        const std::string tiny =
            Thoth::MidEpisodeAssessment::buildCompactTrajectoryBody(makeTraj(steps), 8);
        expect(tiny.size() <= 8, "overflow: extremely small budget stays bounded");
        expect(Thoth::Utf8::isWellFormed(tiny), "overflow: extremely small budget well-formed");
    }

    {
        Thoth::GenerationOutcome generated;
        generated.generation_id = "gen-mid-ok";
        generated.ok = true;
        generated.text = kValidJson;
        generated.finish_reason = "stop";
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(generated.text);
        Thoth::GenerationRecordFields fields;
        Thoth::MidEpisodeAssessment::fillCheckpointGenerationFields(
            fields, generated, "mid_episode_assess:traj:llm-1:1", true, &parsed);
        expect(fields.has_parse_ok && fields.parse_ok, "f42 fill: parsed success records parse_ok");
        expect(fields.has_validation_ok && fields.validation_ok,
               "f42 fill: parsed success records validation_ok");
        expect(fields.attempt_disposition == "accepted", "f42 fill: accepted disposition");
    }
    {
        Thoth::GenerationOutcome generated;
        generated.generation_id = "gen-mid-discard";
        generated.ok = true;
        generated.text = kValidJson;
        Thoth::GenerationRecordFields fields;
        Thoth::MidEpisodeAssessment::fillCheckpointGenerationFields(
            fields, generated, "mid_episode_assess:traj:llm-1:1", false, nullptr);
        expect(!fields.has_parse_ok, "f42 fill: discarded result leaves parse unmeasured");
        expect(!fields.has_validation_ok, "f42 fill: discarded result leaves validation unmeasured");
        expect(fields.failure_class.empty(), "f42 fill: discarded success is not a parse failure");
    }
    {
        Thoth::GenerationOutcome generated;
        generated.generation_id = "gen-mid-provider";
        generated.ok = false;
        generated.error = "provider down";
        Thoth::GenerationRecordFields fields;
        Thoth::MidEpisodeAssessment::fillCheckpointGenerationFields(
            fields, generated, "mid_episode_assess:traj:llm-1:1", false, nullptr);
        expect(fields.failure_class == "provider", "f42 fill: provider failure class");
        expect(!fields.has_parse_ok && !fields.has_validation_ok,
               "f42 fill: provider failure leaves parse and validation unmeasured");
    }
    {
        Thoth::GenerationOutcome generated;
        generated.generation_id = "gen-mid-schema";
        generated.ok = true;
        generated.text = "{\"discovered\":\"x\"}";
        generated.finish_reason = "stop";
        const auto parsed = Thoth::MidEpisodeAssessment::parseModelResponse(generated.text);
        Thoth::GenerationRecordFields fields;
        Thoth::MidEpisodeAssessment::fillCheckpointGenerationFields(
            fields, generated, "mid_episode_assess:traj:llm-1:1", true, &parsed);
        expect(fields.has_parse_ok && fields.parse_ok, "f42 fill: schema miss still parsed JSON");
        expect(fields.has_validation_ok && !fields.validation_ok, "f42 fill: schema miss fails validation");
        expect(fields.failure_class == "schema", "f42 fill: schema failure class");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All mid-episode assessment tests passed\n";
    return 0;
}
