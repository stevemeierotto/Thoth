/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3.2 isolated acquisition and strategy-record transfer regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "e3_strategy_transfer.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

namespace fs = std::filesystem;

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

fs::path isolatedRoot() {
    const char* workspace = std::getenv("THOTH_WORKSPACE_PATH");
    if (workspace == nullptr || workspace[0] == '\0') {
        return {};
    }
    return fs::path(workspace);
}

void seedUnrelatedAcquisitionMemory(Memory& memory) {
    Memory::PastPlanRecord plan;
    plan.plan_id = "acq-past-plan";
    plan.goal = "acquisition leftover plan";
    plan.outline = R"({"plan_origin":"model"})";
    plan.success_score = 1.0f;
    plan.goal_embedding = {1.0f, 0.0f, 0.0f};
    plan.plan_origin = "model";
    plan.duration_ms = 1;
    plan.failure_count = 0;
    memory.storePastPlan(plan);

    Memory::CognatePlanRecord cognate;
    cognate.plan_id = "acq-cognate-plan";
    cognate.goal = "acquisition leftover cognate plan";
    cognate.plan_json = R"({"plan":[]})";
    cognate.status = 1;
    cognate.success_score = 1.0f;
    cognate.created_at = 1;
    cognate.updated_at = 1;
    memory.saveCognatePlan(cognate);

    Memory::Node from;
    from.id = "acq-node-a";
    from.file_path = "acq.md";
    from.symbol = "a";
    from.type = "chunk";
    Memory::Node to = from;
    to.id = "acq-node-b";
    to.symbol = "b";
    memory.addNode(from);
    memory.addNode(to);
    Memory::Edge edge;
    edge.from_id = from.id;
    edge.to_id = to.id;
    edge.weight = 1.0f;
    edge.success_count = 1;
    edge.failure_count = 0;
    edge.last_used_ms = 1;
    memory.addEdge(edge);

    memory.saveTrajectory(Thoth::E3::makeAcquisitionTrajectory(
        "acq-unrelated-short", "model", 1.0f, Thoth::E3::twoStepTrajectoryJson()));
}

bool recordThreeQualifying(Thoth::E3::AcquisitionSession& session, const std::string& prefix) {
    for (int i = 0; i < 3; ++i) {
        if (!session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
                prefix + "-" + std::to_string(i),
                "model",
                1.0f,
                Thoth::E3::fourStepTrajectoryJson()))) {
            return false;
        }
    }
    return true;
}

void testHostWorkspaceRejected() {
    Thoth::E3::AcquisitionSession session(Thoth::E3::hostWorkspacePath());
    expect(!session.open(), "host agent_workspace is rejected");
    expect(session.status() == Thoth::E3::AcquisitionStatus::IsolationRejected,
           "host workspace status is isolation_rejected");
}

void testPromotionAndCopyOnlyTransfer() {
    const fs::path root = isolatedRoot();
    expect(!root.empty(), "isolated workspace env is set");
    if (root.empty()) {
        return;
    }

    Thoth::E3::AcquisitionSession session(root / "acquisition");
    expect(session.open(), "isolated acquisition workspace opens");
    seedUnrelatedAcquisitionMemory(session.memory());
    expect(recordThreeQualifying(session, "acq-four"), "three qualifying fixtures recorded");
    expect(session.readyToPromote(), "three qualifying trajectories ready to promote");
    expect(session.goalsAttempted() == 3, "promotion can occur before the six-goal cap");

    const auto promoted = session.promote();
    expect(promoted.status == Thoth::E3::AcquisitionStatus::Promoted, "frozen pattern promoted");
    expect(promoted.strategy.has_value(), "promoted strategy record present");
    if (!promoted.strategy.has_value()) {
        return;
    }
    expect(Thoth::E3::patternJsonMatchesFrozen(promoted.strategy->step_pattern_json),
           "promoted step_pattern_json is the frozen four-step pattern");
    expect(promoted.strategy->experience_origin == "model", "promoted origin is model");
    expect(promoted.strategy->success_rate >= 0.8f, "promoted success_rate meets 0.8");
    expect(promoted.strategy->description.find("Successful pattern detected:") != std::string::npos,
           "promoted description is the StrategyEngine text");
    expect(!promoted.strategy->strategy_id.empty(), "promoted strategy_id present");
    expect(promoted.strategy->created_at > 0, "promoted created_at present");

    const auto loaded = session.memory().loadStrategy(promoted.strategy->strategy_id);
    expect(loaded.has_value() && Thoth::E3::strategyRecordsEqual(*loaded, *promoted.strategy),
           "promoted record round-trips from acquisition persistence");

    auto destination = Thoth::E3::openIsolatedMemory(root / "on");
    expect(Thoth::E3::copyStrategyRecordOnly(*promoted.strategy, *destination),
           "strategy record copies into fresh ON workspace");
    expect(Thoth::E3::destinationContainsOnlyStrategy(*destination, *promoted.strategy),
           "destination contains only the copied strategy record");

    const auto copied = destination->loadStrategy(promoted.strategy->strategy_id);
    expect(copied.has_value() && Thoth::E3::strategyRecordsEqual(*copied, *promoted.strategy),
           "copied record preserves id, description, pattern, success, created_at, origin");

    expect(!session.memory().getAllTrajectories().empty(),
           "acquisition trajectories remain in the acquisition workspace");
    expect(!session.memory().getAllPastPlans().empty(),
           "acquisition past plans remain in the acquisition workspace");
    const auto acq_graph = session.memory().getGraphStatistics();
    expect(acq_graph.total_nodes >= 2 && acq_graph.total_edges >= 1,
           "acquisition graph remains in the acquisition workspace");

    EmbeddingEngine engine(EmbeddingEngine::Method::TfIdf);
    const std::string goal = promoted.strategy->description + " " + promoted.strategy->step_pattern_json;
    expect(Thoth::E3::transferredStrategyEligibleForPlannerSelection(*copied, engine, goal),
           "copied strategy remains eligible for normal planner selection");
    expect(!Thoth::E3::strategyEmbedText(*copied).empty(),
           "selection embedding source fields were transferred");
    engine.updateVocabulary(Thoth::E3::strategyEmbedText(*copied));
    const auto strategy_embedding = engine.embed(Thoth::E3::strategyEmbedText(*copied));
    expect(!strategy_embedding.empty(), "transferred strategy text is embeddable");

    Memory::CognateStrategyRecord blocked = *copied;
    blocked.experience_origin = "unknown";
    expect(!Thoth::E3::transferredStrategyEligibleForPlannerSelection(blocked, engine, goal),
           "unknown-origin copy is not planner-eligible");
}

void testWrongPatternDoesNotPromoteFrozenStrategy() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    Thoth::E3::AcquisitionSession session(root / "wrong-pattern");
    expect(session.open(), "wrong-pattern workspace opens");
    for (int i = 0; i < 3; ++i) {
        session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
            "short-" + std::to_string(i), "model", 1.0f, Thoth::E3::twoStepTrajectoryJson()));
    }
    expect(session.qualifyingCount() == 0, "two-step trajectories are not E3 qualifying");
    const auto result = session.promote();
    expect(result.status == Thoth::E3::AcquisitionStatus::UnsuccessfulPromotion,
           "wrong-pattern acquisition is unsuccessful promotion");
    expect(!result.strategy.has_value(), "wrong-pattern acquisition yields no E3 strategy");
}

void testFallbackAndLowSuccessDoNotQualify() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    Thoth::E3::AcquisitionSession session(root / "ineligible");
    expect(session.open(), "ineligible workspace opens");
    session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
        "fallback-four", "fallback", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
        "low-four", "model", 0.5f, Thoth::E3::fourStepTrajectoryJson()));
    session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
        "model-four", "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    expect(session.qualifyingCount() == 1, "fallback and low-success rows do not qualify");
    const auto result = session.promote();
    expect(result.status == Thoth::E3::AcquisitionStatus::UnsuccessfulPromotion,
           "ineligible rows do not promote the frozen strategy");
}

void testAcquisitionCapAndSeventhGoalRejected() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    Thoth::E3::AcquisitionSession session(root / "cap");
    expect(session.open(), "cap workspace opens");
    for (int i = 0; i < Thoth::E3::kAcquisitionGoalCap; ++i) {
        expect(session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
                   "cap-" + std::to_string(i),
                   "model",
                   1.0f,
                   Thoth::E3::twoStepTrajectoryJson())),
               "cap fixture goal recorded");
    }
    expect(session.goalsAttempted() == 6, "six acquisition goals consumed");
    expect(!session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
               "cap-seventh", "model", 1.0f, Thoth::E3::fourStepTrajectoryJson())),
           "seventh acquisition goal is rejected");
    expect(session.status() == Thoth::E3::AcquisitionStatus::CapRejected,
           "seventh goal status is cap_rejected");
    const auto result = session.promote();
    expect(result.status == Thoth::E3::AcquisitionStatus::CapExhausted,
           "cap without qualifying trajectories is cap_exhausted");
    expect(!result.strategy.has_value(), "cap exhaustion does not copy a strategy");
}

void testUnsuccessfulPromotionBeforeCap() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    Thoth::E3::AcquisitionSession session(root / "too-few");
    expect(session.open(), "too-few workspace opens");
    session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
        "few-0", "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
        "few-1", "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    expect(!session.readyToPromote(), "two qualifying trajectories are not enough");
    const auto result = session.promote();
    expect(result.status == Thoth::E3::AcquisitionStatus::UnsuccessfulPromotion,
           "promotion before the cap with two qualifying rows is unsuccessful");
}

}  // namespace

int main() {
    testHostWorkspaceRejected();
    testPromotionAndCopyOnlyTransfer();
    testWrongPatternDoesNotPromoteFrozenStrategy();
    testFallbackAndLowSuccessDoNotQualify();
    testAcquisitionCapAndSeventhGoalRejected();
    testUnsuccessfulPromotionBeforeCap();

    if (g_failures != 0) {
        std::cerr << g_failures << " E3.2 acquisition/transfer checks failed\n";
        return 1;
    }
    std::cout << "E3.2 acquisition/transfer checks passed\n";
    return 0;
}
