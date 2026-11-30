/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — bounded predecessor lineage digest regressions.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "assessment_continuation.h"
#include "config.h"
#include "embedding_engine.h"
#include "experience_capture.h"
#include "index_manager.h"
#include "json.hpp"
#include "memory.h"
#include "plan.h"
#include "planner_injection_config.h"
#include "predecessor_lineage.h"
#include "prompt_factory.h"
#include "rag.h"
#include "workflow_engine.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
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

std::string makeChunkContent(const std::string& tag) {
    return "EVIDENCE_CHUNK_" + tag + "_UNIQUE_PAYLOAD";
}

nlohmann::json makeRetrievalStep(const std::string& step_id,
                                 const std::string& file,
                                 const std::string& content,
                                 bool success = true,
                                 const std::string& error = "") {
    nlohmann::json step = {
        {"step_id", step_id},
        {"description", "Retrieve " + step_id},
        {"type", static_cast<int>(StepType::RETRIEVAL)},
        {"tool", {{"query", "q-" + step_id}}},
        {"error", error},
        {"timestamp", 1},
    };
    if (success) {
        step["result"] = {
            {"status", "success"},
            {"data",
             {{"query", "q-" + step_id},
              {"chunks",
               nlohmann::json::array({{{"file", file}, {"content", content}}})}}}};
    } else {
        step["result"] = {{"status", "error"}, {"error_message", error}};
    }
    return step;
}

nlohmann::json makeLlmStep(const std::string& step_id,
                           const std::string& response,
                           const nlohmann::json& included_evidence) {
    return {
        {"step_id", step_id},
        {"description", "Synthesize"},
        {"type", static_cast<int>(StepType::LLM)},
        {"tool", nlohmann::json::object()},
        {"error", ""},
        {"timestamp", 2},
        {"result",
         {{"status", "success"},
          {"included_evidence", included_evidence},
          {"data", {{"response", response}, {"prompt_chars", response.size()}}}}},
    };
}

nlohmann::json makeTrajJson(const std::string& traj_id,
                            const std::string& plan_id,
                            const std::vector<nlohmann::json>& steps,
                            const std::string& unresolved,
                            const std::string& next_action,
                            const std::string& pred_traj = "",
                            float mechanical_score = 1.0f) {
    nlohmann::json j;
    j["trajectory_id"] = traj_id;
    j["goal"] = "lineage test goal";
    j["plan_initial"] = {{"plan_id", plan_id}, {"goal", "lineage test goal"}};
    j["steps"] = steps;
    j["results"] = nlohmann::json::object();
    j["revisions"] = nlohmann::json::array();
    j["final_status"] = static_cast<int>(PlanStatus::COMPLETED);
    j["success_score"] = mechanical_score;
    j["created_at"] = 1;
    j["embedding"] = nlohmann::json::array();
    j["capture"] = {
        {"mechanical_completion",
         {{"kind", "mechanical"},
          {"final_status", "COMPLETED"},
          {"success_score", mechanical_score}}},
        {"evaluation",
         {{"goal_satisfaction",
           {{"polarity", "negative"}, {"confidence", 0.4}, {"status", "provisional"}}},
          {"goal_progress",
           {{"unresolved_reason", unresolved},
            {"next_capability", "retrieval"},
            {"next_action_or_blocker", next_action},
            {"further_reasoning_productive", "yes"}}}}},
    };
    if (!pred_traj.empty()) {
        j["capture"]["predecessor_trajectory_id"] = pred_traj;
        j["capture"]["predecessor_plan_id"] = "plan-of-" + pred_traj;
    }
    return j;
}

Thoth::PredecessorLineage::TrajectoryJsonLoader mapLoader(
    const std::unordered_map<std::string, std::string>& rows) {
    return [rows](const std::string& id) -> std::optional<std::string> {
        auto it = rows.find(id);
        if (it == rows.end()) return std::nullopt;
        return it->second;
    };
}

void testMultiHopEvidenceClassification() {
    const std::string shared = makeChunkContent("SHARED");
    const std::string newer = makeChunkContent("NEWER");
    const std::string shared_sha = Thoth::sha256Hex(shared);
    const std::string newer_sha = Thoth::sha256Hex(newer);

    auto hop0 = makeTrajJson(
        "traj-hop0",
        "p0",
        {makeRetrievalStep("r0", "a.txt", shared),
         makeLlmStep("s0",
                     "conclusion hop0 " + std::string(200, 'A'),
                     nlohmann::json::array({Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                         "r0", shared_sha, "a.txt", 0)}))},
        "need deeper sources",
        "retrieve alternate corpus");

    auto hop1 = makeTrajJson(
        "traj-hop1",
        "p1",
        {makeRetrievalStep("r1", "a.txt", shared),
         makeRetrievalStep("r_fail", "b.txt", "", false, "timeout"),
         makeLlmStep("s1",
                     "conclusion hop1 " + std::string(200, 'B'),
                     nlohmann::json::array(
                         {Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                              "r1", shared_sha, "a.txt", 0),
                          Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                              "r1", newer_sha, "c.txt", 0)}))},
        "still missing causal link",
        "query causal mechanism",
        "traj-hop0");
    // Fix newer chunk into hop1 retrieval so resolve works — add third retrieval.
    hop1["steps"] = nlohmann::json::array({
        makeRetrievalStep("r1", "a.txt", shared),
        makeRetrievalStep("r_new", "c.txt", newer),
        makeRetrievalStep("r_fail", "b.txt", "", false, "timeout"),
        makeLlmStep(
            "s1",
            "conclusion hop1 " + std::string(200, 'B'),
            nlohmann::json::array(
                {Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                     "r1", shared_sha, "a.txt", 0),
                 Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                     "r_new", newer_sha, "c.txt", 0)})),
    });

    std::unordered_map<std::string, std::string> rows{
        {"traj-hop0", hop0.dump()},
        {"traj-hop1", hop1.dump()},
    };

    auto digest = Thoth::PredecessorLineage::buildDigest(
        "traj-hop1", mapLoader(rows), Thoth::PredecessorLineage::kMaxLineageChars);

    expect(!digest.text.empty(), "multi-hop: digest non-empty");
    expect(digest.text.find(Thoth::PredecessorLineage::kSectionAcquiredEvidence)
               != std::string::npos,
           "multi-hop: acquired evidence section");
    expect(digest.text.find(Thoth::PredecessorLineage::kSectionApproaches)
               != std::string::npos,
           "multi-hop: approaches section");
    expect(digest.text.find(Thoth::PredecessorLineage::kSectionUnresolved)
               != std::string::npos,
           "multi-hop: unresolved section");
    expect(digest.text.find(Thoth::PredecessorLineage::kSectionConclusions)
               != std::string::npos,
           "multi-hop: conclusions section");
    expect(digest.text.find("traj-hop0") != std::string::npos
               && digest.text.find("traj-hop1") != std::string::npos,
           "multi-hop: both hops present");
    expect(digest.text.find("[repeated_evidence]") != std::string::npos,
           "multi-hop: repeated evidence labeled");
    expect(digest.text.find("[newly_acquired]") != std::string::npos,
           "multi-hop: newly acquired labeled");
    expect(digest.text.find("[retrieval_failure]") != std::string::npos,
           "multi-hop: retrieval failure labeled");
    expect(digest.text.find(newer) != std::string::npos,
           "multi-hop: resolved newer evidence excerpt present");
    expect(digest.text.find("still missing causal link") != std::string::npos,
           "multi-hop: unresolved reason present");
    expect(digest.text.find("mechanical_success_score=") != std::string::npos,
           "multi-hop: mechanical score labeled separately");
    expect(digest.provenance.value("delivery", "") == "full"
               || digest.provenance.value("delivery", "") == "partial",
           "multi-hop: provenance delivery set");
    expect(digest.provenance["hops"].is_array() && digest.provenance["hops"].size() == 2,
           "multi-hop: provenance lists two hops");
}

void testEvidencePreferredOverConclusions() {
    const std::string body = makeChunkContent("PRIORITY");
    const std::string sha = Thoth::sha256Hex(body);
    const std::string long_conclusion = "CONCLUSION_" + std::string(2500, 'Z');

    auto hop = makeTrajJson(
        "traj-prio",
        "pp",
        {makeRetrievalStep("r", "p.txt", body),
         makeLlmStep("s",
                     long_conclusion,
                     nlohmann::json::array({Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                         "r", sha, "p.txt", 0)}))},
        "unresolved priority case",
        "retrieve more");

    std::unordered_map<std::string, std::string> rows{{"traj-prio", hop.dump()}};
    // Tight budget: enough for header+evidence+approaches+unresolved, not full conclusion.
    const std::size_t tight = 900;
    auto digest =
        Thoth::PredecessorLineage::buildDigest("traj-prio", mapLoader(rows), tight);

    expect(digest.text.find(body) != std::string::npos,
           "priority: evidence excerpt retained under tight budget");
    expect(digest.text.find("unresolved priority case") != std::string::npos,
           "priority: unresolved retained when possible");
    expect(digest.truncated || digest.text.find(long_conclusion) == std::string::npos
               || digest.text.find(std::string(2500, 'Z')) == std::string::npos,
           "priority: long conclusion truncated or omitted before evidence");
    // Conclusions section may be partial/absent; evidence section must appear first.
    const auto ev_pos = digest.text.find(Thoth::PredecessorLineage::kSectionAcquiredEvidence);
    const auto conc_pos = digest.text.find(Thoth::PredecessorLineage::kSectionConclusions);
    expect(ev_pos != std::string::npos, "priority: evidence section present");
    expect(conc_pos == std::string::npos || ev_pos < conc_pos,
           "priority: evidence section precedes conclusions");
}

void testPlannerLineageTruncatablePreservesBrief() {
    const auto tmp = fs::temp_directory_path()
        / ("thoth_lineage_planner_" + std::to_string(::getpid()));
    fs::create_directories(tmp);
    Config cfg;
    cfg.database_path = (tmp / "memory.db").string();
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto* index = new IndexManager(engine.get());
    auto rag = std::make_shared<RAGPipeline>(
        std::move(engine), index, &cfg, memory.get());
    PromptFactory factory(*memory, *rag);
    factory.setConfig(PromptFactory::PromptConfig{});
    const std::string brief =
        "Assessment-guided continuation (provisional model assessments; "
        "confidence is not calibrated):\n"
        "- continuation_reason: assessment_guided\n"
        "- cycle: 1 / max 2\n"
        "- predecessor_plan_id: p0\n"
        "- predecessor_trajectory_id: traj-p0\n"
        "- goal_satisfaction.polarity: negative\n"
        "- goal_satisfaction.confidence (provisional): 0.4\n"
        "- unresolved_reason: need more evidence\n"
        "- next_capability: retrieval\n"
        "- next_tool: \n"
        "- next_action_or_blocker: retrieve alternate sources\n"
        "- further_reasoning_productive (soft): yes\n"
        "Preserve the original goal and constraints.";
    expect(Thoth::AssessmentContinuation::authorizingAssessmentBriefComplete(brief),
           "planner: authorizing brief complete");

    const std::string huge_lineage =
        std::string(Thoth::PredecessorLineage::kDigestHeader)
        + Thoth::PredecessorLineage::kSectionAcquiredEvidence
        + std::string(8000, 'L');

    Thoth::PlannerPromptMetrics metrics;
    const std::string prompt = factory.buildPlanPrompt(
        "lineage planner goal",
        "",
        "",
        &metrics,
        brief,
        huge_lineage);

    expect(prompt.find("Continuation Context:") != std::string::npos,
           "planner: continuation context present");
    expect(prompt.find("goal_satisfaction.polarity: negative") != std::string::npos,
           "planner: brief fields preserved");
    expect(!metrics.continuation_context_undeliverable,
           "planner: brief remains deliverable with large lineage");
    expect(prompt.find("Predecessor Lineage Context:") != std::string::npos,
           "planner: lineage context present");
    expect(metrics.lineage_truncated || prompt.size() < brief.size() + huge_lineage.size(),
           "planner: lineage truncated under budget");
    // Continuity brief must appear before lineage.
    expect(prompt.find("Continuation Context:") < prompt.find("Predecessor Lineage Context:"),
           "planner: brief precedes truncatable lineage");
    fs::remove_all(tmp);
}

void testSynthesisLineageDeliveryAndFreshRetrievalPriority() {
    const auto tmp = fs::temp_directory_path()
        / ("thoth_lineage_synth_" + std::to_string(::getpid()));
    fs::create_directories(tmp);
    ::setenv("THOTH_WORKSPACE_PATH", tmp.string().c_str(), 1);
    ::setenv("THOTH_MOCK_LLM", "true", 1);
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");

    Config cfg;
    cfg.database_path = (tmp / "memory.db").string();
    cfg.synthesis_max_context_chars = 4096;
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto* index = new IndexManager(engine.get());
    auto rag = std::make_shared<RAGPipeline>(
        std::move(engine), index, &cfg, memory.get());

    Thoth::WorkflowEngine engine_wf(nullptr, rag, memory, nullptr, nullptr);
    engine_wf.setConfig(&cfg);

    const std::string fresh = "FRESH_RETRIEVED_CHUNK_MUST_SURVIVE";
    Thoth::StepExecutionContext ctx;
    ctx.goal = "synth lineage goal";
    ctx.prior_steps.push_back({
        "retrieve-fresh",
        static_cast<int>(StepType::RETRIEVAL),
        "Retrieve",
        {{"status", "success"},
         {"data",
          {{"chunks",
            nlohmann::json::array(
                {{{"file", "fresh.txt"}, {"content", fresh}}})}}}},
    });
    ctx.predecessor_lineage =
        std::string(Thoth::PredecessorLineage::kDigestHeader)
        + Thoth::PredecessorLineage::kSectionAcquiredEvidence
        + "- [newly_acquired] hop=traj-x file=old.txt sha=deadbeef\n"
          "  OLD_RESOLVED_EVIDENCE\n"
        + Thoth::PredecessorLineage::kSectionApproaches
        + "- hop=traj-x RETRIEVAL r0\n"
        + Thoth::PredecessorLineage::kSectionUnresolved
        + "- hop=traj-x unresolved_reason: prior gap\n"
        + Thoth::PredecessorLineage::kSectionConclusions
        + "- hop=traj-x (provisional / model-generated):\n"
          "  OLD_PROVISIONAL_CONCLUSION\n";
    ctx.predecessor_lineage_provenance = {{"delivery", "full"}, {"hops", nlohmann::json::array()}};

    PlanStep step;
    step.step_id = "synthesize";
    step.type = StepType::LLM;
    step.description = "Answer the goal";

    const auto result = engine_wf.executeStep(step, "lineage-synth", ctx);
    expect(result.success, "synth: execute succeeds");
    const std::string prompt =
        result.data.contains("data") ? result.data["data"].value("synthesis_prompt", "") : "";
    expect(prompt.find("[Retrieved Context]") != std::string::npos, "synth: retrieved section");
    expect(prompt.find(fresh) != std::string::npos, "synth: fresh retrieval retained");
    expect(prompt.find(Thoth::PredecessorLineage::kSectionAcquiredEvidence) != std::string::npos,
           "synth: lineage evidence section");
    expect(prompt.find("OLD_RESOLVED_EVIDENCE") != std::string::npos, "synth: lineage evidence body");
    expect(prompt.find("OLD_PROVISIONAL_CONCLUSION") != std::string::npos,
           "synth: lineage conclusions present under roomy budget");
    expect(prompt.find("[Retrieved Context]") < prompt.find(Thoth::PredecessorLineage::kDigestHeader),
           "synth: fresh retrieval precedes lineage");
    expect(result.data.contains("predecessor_lineage_provenance"),
           "synth: lineage provenance on result");
    expect(result.data["predecessor_lineage_provenance"].value("delivery", "") == "full",
           "synth: lineage delivery full");
    expect(result.data["predecessor_lineage_provenance"].value("synthesis_delivery", "") == "full",
           "synth: synthesis_delivery alias matches");
    {
        const int delivered =
            result.data["predecessor_lineage_provenance"].value("delivered_chars", -1);
        const int source =
            result.data["predecessor_lineage_provenance"].value("source_chars", -1);
        expect(source == static_cast<int>(ctx.predecessor_lineage.size()),
               "synth: source_chars records lineage source");
        expect(delivered == source || delivered == source + 1,
               "synth: delivered_chars matches source (+ optional trailing newline)");
    }

    fs::remove_all(tmp);
}

void testInPlanIntermediatesBeatLineageUnderConstrainedBudget() {
    const auto tmp = fs::temp_directory_path()
        / ("thoth_lineage_budget_" + std::to_string(::getpid()));
    fs::create_directories(tmp);
    ::setenv("THOTH_WORKSPACE_PATH", tmp.string().c_str(), 1);
    ::setenv("THOTH_MOCK_LLM", "true", 1);
    ::unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");

    Config cfg;
    cfg.database_path = (tmp / "memory.db").string();
    // Room for fresh retrieval + one in-plan intermediate, but not a multi-KB lineage.
    cfg.synthesis_max_context_chars = 1400;
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    auto* index = new IndexManager(engine.get());
    auto rag = std::make_shared<RAGPipeline>(
        std::move(engine), index, &cfg, memory.get());
    Thoth::WorkflowEngine engine_wf(nullptr, rag, memory, nullptr, nullptr);
    engine_wf.setConfig(&cfg);

    const std::string fresh = "FRESH_SMALL";
    const std::string in_plan = "IN_PLAN_INTERMEDIATE_CONCLUSION_MARKER";
    const std::string lineage_marker = "LINEAGE_SHOULD_YIELD_TO_IN_PLAN";

    Thoth::StepExecutionContext ctx;
    ctx.goal = "budget priority goal";
    ctx.prior_steps.push_back({
        "retrieve-fresh",
        static_cast<int>(StepType::RETRIEVAL),
        "Retrieve",
        {{"status", "success"},
         {"data",
          {{"chunks",
            nlohmann::json::array(
                {{{"file", "fresh.txt"}, {"content", fresh}}})}}}},
    });
    ctx.prior_steps.push_back({
        "prior-llm",
        static_cast<int>(StepType::LLM),
        "Prior",
        {{"status", "success"},
         {"data", {{"response", in_plan}, {"prompt_chars", in_plan.size()}}}},
    });
    ctx.predecessor_lineage =
        std::string(Thoth::PredecessorLineage::kDigestHeader)
        + Thoth::PredecessorLineage::kSectionAcquiredEvidence
        + std::string(2000, 'L') + "\n" + lineage_marker + "\n";

    PlanStep step;
    step.step_id = "synthesize";
    step.type = StepType::LLM;
    step.description = "Answer";

    const auto result = engine_wf.executeStep(step, "lineage-budget", ctx);
    expect(result.success, "budget: execute succeeds");
    const std::string prompt =
        result.data.contains("data") ? result.data["data"].value("synthesis_prompt", "") : "";
    expect(prompt.find(fresh) != std::string::npos, "budget: fresh retrieval retained");
    expect(prompt.find(in_plan) != std::string::npos, "budget: in-plan intermediate retained");
    expect(prompt.find("[Prior Intermediate Conclusions") != std::string::npos,
           "budget: intermediate section present");
    expect(result.data.value("intermediate_conclusions_delivery", "") == "full"
               || result.data.value("intermediate_conclusions_delivery", "") == "partial",
           "budget: intermediate delivery not omitted");
    const auto& lp = result.data["predecessor_lineage_provenance"];
    const std::string lin_del = lp.value("delivery", "");
    expect(lin_del == "partial" || lin_del == "omitted",
           "budget: lineage yields (partial or omitted) under constrained leftover");
    if (lin_del == "omitted") {
        expect(prompt.find(lineage_marker) == std::string::npos,
               "budget: omitted lineage absent from prompt");
        expect(lp.value("delivered_chars", -1) == 0, "budget: omitted delivered_chars is 0");
    } else {
        expect(lp.value("truncated", false) == true, "budget: partial lineage marked truncated");
        expect(lp.value("delivered_chars", 0) > 0, "budget: partial delivered_chars positive");
        expect(lp.value("delivered_chars", 0) < lp.value("source_chars", 0),
               "budget: partial delivered_chars < source_chars");
    }
    expect(lp.value("source_chars", 0) == static_cast<int>(ctx.predecessor_lineage.size()),
           "budget: source_chars records full lineage source");
    // Ordering: intermediate section before lineage when both present.
    const auto inter_pos = prompt.find("[Prior Intermediate Conclusions");
    const auto lin_pos = prompt.find(Thoth::PredecessorLineage::kDigestHeader);
    if (inter_pos != std::string::npos && lin_pos != std::string::npos) {
        expect(inter_pos < lin_pos, "budget: in-plan intermediate precedes lineage in prompt");
    }

    fs::remove_all(tmp);
}

void testDigestProvenanceMatchesDeliveredText() {
    const std::string body = makeChunkContent("PROV");
    const std::string sha = Thoth::sha256Hex(body);
    auto hop = makeTrajJson(
        "traj-prov",
        "pp",
        {makeRetrievalStep("r", "p.txt", body),
         makeLlmStep("s",
                     "conclusion " + std::string(800, 'C'),
                     nlohmann::json::array({Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                         "r", sha, "p.txt", 0)}))},
        "unresolved for provenance",
        "next action");

    std::unordered_map<std::string, std::string> rows{{"traj-prov", hop.dump()}};
    auto tight = Thoth::PredecessorLineage::buildDigest("traj-prov", mapLoader(rows), 350);
    expect(tight.provenance.value("delivery", "") == "partial"
               || tight.provenance.value("delivery", "") == "omitted",
           "digest-prov: tight budget is partial or omitted");
    expect(tight.provenance.contains("delivered_chars"),
           "digest-prov: delivered_chars present");
    expect(tight.provenance.value("delivered_chars", -1)
               == static_cast<int>(tight.text.size()),
           "digest-prov: delivered_chars equals text size");
    if (tight.provenance.contains("evidence") && tight.provenance["evidence"].is_array()) {
        for (const auto& e : tight.provenance["evidence"]) {
            const std::string d = e.value("delivery", "");
            expect(d == "full" || d == "partial" || d == "omitted",
                   "digest-prov: each evidence entry has delivery");
            if (d == "full") {
                expect(e.value("delivered_chars", 0) == e.value("source_chars", -1),
                       "digest-prov: full entry delivered_chars == source_chars");
                expect(tight.text.find(e.value("content_sha256", "___").substr(0, 12))
                           != std::string::npos
                           || e.value("content_sha256", "").empty(),
                       "digest-prov: full evidence sha appears in text when present");
            }
            if (d == "omitted") {
                expect(e.value("delivered_chars", -1) == 0,
                       "digest-prov: omitted entry delivered_chars is 0");
            }
        }
    }

    auto roomy = Thoth::PredecessorLineage::buildDigest(
        "traj-prov", mapLoader(rows), Thoth::PredecessorLineage::kMaxLineageChars);
    expect(roomy.provenance.value("delivery", "") == "full",
           "digest-prov: roomy budget delivery full");
    expect(roomy.provenance.value("delivered_chars", 0) == static_cast<int>(roomy.text.size()),
           "digest-prov: roomy delivered_chars matches text");
}

void testRestartRebuildFromLinks() {
    const std::string body = makeChunkContent("RESUME");
    const std::string sha = Thoth::sha256Hex(body);
    auto hop0 = makeTrajJson(
        "traj-resume0",
        "pr0",
        {makeRetrievalStep("r", "r.txt", body),
         makeLlmStep("s",
                     "resume conclusion",
                     nlohmann::json::array({Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                         "r", sha, "r.txt", 0)}))},
        "resume unresolved",
        "try again");
    auto hop1 = makeTrajJson(
        "traj-resume1",
        "pr1",
        {makeRetrievalStep("r1", "r.txt", body),
         makeLlmStep("s1",
                     "second conclusion",
                     nlohmann::json::array({Thoth::ExperienceCapture::makeIncludedEvidenceRef(
                         "r1", sha, "r.txt", 0)}))},
        "still unresolved",
        "third attempt",
        "traj-resume0");

    std::unordered_map<std::string, std::string> rows{
        {"traj-resume0", hop0.dump()},
        {"traj-resume1", hop1.dump()},
    };

    auto first = Thoth::PredecessorLineage::buildDigest(
        "traj-resume1", mapLoader(rows), Thoth::PredecessorLineage::kMaxLineageChars);
    auto second = Thoth::PredecessorLineage::buildDigest(
        "traj-resume1", mapLoader(rows), Thoth::PredecessorLineage::kMaxLineageChars);
    expect(first.text == second.text, "restart: digest rebuilt identically from links");
    expect(first.text.find("traj-resume0") != std::string::npos, "restart: older hop retained");
    expect(first.text.find("[repeated_evidence]") != std::string::npos,
           "restart: repeated evidence across hops");
}

void testNoPredecessorPreservesEmpty() {
    auto digest = Thoth::PredecessorLineage::buildDigest(
        "",
        [](const std::string&) -> std::optional<std::string> { return std::nullopt; },
        Thoth::PredecessorLineage::kMaxLineageChars);
    expect(digest.text.empty(), "empty: no predecessor yields empty digest");
    expect(digest.provenance.value("delivery", "") == "none", "empty: delivery none");
}

} // namespace

int main() {
    testMultiHopEvidenceClassification();
    testEvidencePreferredOverConclusions();
    testPlannerLineageTruncatablePreservesBrief();
    testSynthesisLineageDeliveryAndFreshRetrievalPriority();
    testInPlanIntermediatesBeatLineageUnderConstrainedBudget();
    testDigestProvenanceMatchesDeliveredText();
    testRestartRebuildFromLinks();
    testNoPredecessorPreservesEmpty();

    if (g_failures > 0) {
        std::cerr << g_failures << " predecessor lineage test(s) failed\n";
        return 1;
    }
    std::cout << "All predecessor lineage tests passed\n";
    return 0;
}
