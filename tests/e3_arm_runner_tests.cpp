/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3.3 isolated OFF/SHAM/ON runner regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "e3_arm_runner.h"
#include "e3_strategy_transfer.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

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

std::optional<Memory::CognateStrategyRecord> promoteFixtureStrategy(const fs::path& workspace) {
    Thoth::E3::AcquisitionSession session(workspace);
    if (!session.open()) {
        return std::nullopt;
    }
    for (int i = 0; i < 3; ++i) {
        session.recordGoal(Thoth::E3::makeAcquisitionTrajectory(
            "e3-3-" + std::to_string(i), "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    }
    const auto promoted = session.promote();
    return promoted.strategy;
}

std::string matchingGoal(const Memory::CognateStrategyRecord& strategy) {
    // Overlaps the promoted description without placing the JSON pattern in Goal.
    return strategy.description;
}

void testThreeArmDeliveryAndIsolation() {
    const fs::path root = isolatedRoot();
    expect(!root.empty(), "isolated workspace env is set");
    if (root.empty()) {
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq");
    expect(strategy.has_value(), "fixture promotion produced a strategy");
    if (!strategy.has_value()) {
        return;
    }
    const std::string goal = matchingGoal(*strategy);
    const std::vector<std::string> ok = {Thoth::E3::validTwoStepPlanJson()};

    const auto on = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::On, root / "on", goal, strategy, ok);
    expect(on.status == Thoth::E3::CaseStatus::Complete, "ON case complete");
    expect(on.on_delivered, "ON delivered production strategy injection");
    expect(on.strategy_injection && !on.experience_dropped, "ON assembly kept strategy experience");
    expect(on.first_prompt.find(strategy->strategy_id) != std::string::npos,
           "ON prompt contains strategy id");
    expect(on.first_prompt.find(strategy->step_pattern_json) != std::string::npos,
           "ON prompt contains strategy pattern");
    expect(on.first_prompt.find(Thoth::E3::kOnStrategyMarker) != std::string::npos,
           "ON prompt contains production strategy header");
    expect(on.first_plan.has_value() && on.first_plan->plan_origin == "model",
           "ON first plan captured as a model plan");
    expect(!on.trajectory_injection && !on.plan_reuse && !on.synthesis_injection_enabled,
           "ON has no trajectory injection, plan reuse, or synthesis transfer");

    const std::string on_block = Thoth::E3::extractOnStrategyBlock(on.first_prompt);
    const auto sham = Thoth::E3::runShamCase(root / "sham", goal, on_block, ok);
    expect(sham.status == Thoth::E3::CaseStatus::Complete, "SHAM case complete");
    expect(sham.sham_delivered, "SHAM inert block delivered");
    expect(!sham.strategy_record_present, "SHAM workspace has no strategy record");
    expect(sham.first_prompt.find(Thoth::E3::kOnStrategyMarker) == std::string::npos,
           "SHAM prompt has no production strategy header");
    expect(sham.first_prompt.find(strategy->strategy_id) == std::string::npos,
           "SHAM prompt has no strategy id");
    const std::string sham_experience = Thoth::E3::extractAfterGoal(sham.first_prompt);
    expect(sham_experience.find("Successful pattern detected") == std::string::npos,
           "SHAM experience block has no promotion description");
    expect(sham_experience.find(Thoth::E3::kFrozenPatternJson) == std::string::npos,
           "SHAM experience block has no frozen pattern");
    const auto goal_pos = sham.first_prompt.find("Goal:");
    const auto sham_pos = sham.first_prompt.find(Thoth::E3::kShamMarker);
    expect(goal_pos != std::string::npos && sham_pos != std::string::npos && sham_pos > goal_pos,
           "SHAM block is placed after Goal, matching strategy placement");
    expect(sham.token_mismatch == 0, "CI SHAM token count matches ON strategy block");
    expect(!sham.trajectory_injection && !sham.plan_reuse && !sham.synthesis_injection_enabled,
           "SHAM has no trajectory injection, plan reuse, or synthesis transfer");

    const auto off = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::Off, root / "off", goal, std::nullopt, ok);
    expect(off.status == Thoth::E3::CaseStatus::Complete, "OFF case complete");
    expect(!off.strategy_record_present, "OFF workspace has no strategy record");
    expect(off.first_prompt.find(Thoth::E3::kOnStrategyMarker) == std::string::npos,
           "OFF prompt has no strategy block");
    expect(off.first_prompt.find(Thoth::E3::kShamMarker) == std::string::npos,
           "OFF prompt has no SHAM block");
    expect(!off.strategy_injection, "OFF did not inject a strategy");
    expect(off.first_plan.has_value(), "OFF first plan captured");
    expect(!off.trajectory_injection && !off.plan_reuse && !off.synthesis_injection_enabled,
           "OFF has no trajectory injection, plan reuse, or synthesis transfer");

    expect(off.first_prompt != sham.first_prompt && sham.first_prompt != on.first_prompt
               && off.first_prompt != on.first_prompt,
           "OFF, SHAM, and ON model-facing prompts differ");
}

void testOnBelowGateIsDeliveryFailure() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq-gate");
    expect(strategy.has_value(), "gate fixture promotion produced a strategy");
    if (!strategy.has_value()) {
        return;
    }
    const auto on = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::On,
        root / "on-gate",
        "unrelated zebra quartz nebula",
        strategy,
        {Thoth::E3::validTwoStepPlanJson()});
    expect(on.status == Thoth::E3::CaseStatus::DeliveryFailure,
           "ON below the 0.40 gate is a delivery failure");
    expect(on.strategy_record_present, "below-gate ON still has the strategy record");
    expect(!on.on_delivered, "below-gate ON is not reclassified as delivered");
}

void testOffWithStrategyIsDeliveryFailure() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq-off");
    expect(strategy.has_value(), "OFF-breach fixture promotion produced a strategy");
    if (!strategy.has_value()) {
        return;
    }
    const auto off = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::Off,
        root / "off-breach",
        matchingGoal(*strategy),
        strategy,
        {Thoth::E3::validTwoStepPlanJson()});
    expect(off.status == Thoth::E3::CaseStatus::DeliveryFailure,
           "OFF with a strategy record or delivery fails");
}

void testShamMissingBlockAndStrategyRecord() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    const auto missing = Thoth::E3::runShamCase(
        root / "sham-missing",
        "e3 sham missing block",
        "[RELEVANT STRATEGY — similarity 1.00]\n",
        {Thoth::E3::validTwoStepPlanJson()},
        true);
    expect(missing.status == Thoth::E3::CaseStatus::DeliveryFailure,
           "SHAM without the inert block is a delivery failure");

    const auto strategy = promoteFixtureStrategy(root / "acq-sham");
    expect(strategy.has_value(), "SHAM-breach fixture promotion produced a strategy");
    if (!strategy.has_value()) {
        return;
    }
    Thoth::E3::ArmRuntime runtime(root / "sham-record", {Thoth::E3::validTwoStepPlanJson()});
    expect(runtime.open(), "SHAM-record workspace opens");
    Thoth::E3::copyStrategyRecordOnly(*strategy, runtime.memory());
    auto sham = Thoth::E3::runShamCase(
        root / "sham-record-run",
        matchingGoal(*strategy),
        "[RELEVANT STRATEGY — similarity 1.00]\n- Strategy ID: dummy\n",
        {Thoth::E3::validTwoStepPlanJson()});
    expect(sham.status == Thoth::E3::CaseStatus::Complete,
           "fresh SHAM workspace without a strategy remains valid");

    runtime.memory();
    Thoth::E3::ArmCaseResult contaminated;
    contaminated.arm = Thoth::E3::Arm::Sham;
    contaminated.first_prompt = std::string("Goal: x\n\n") + Thoth::E3::kShamMarker;
    contaminated.strategy_record_present = true;
    contaminated.first_plan = Plan{};
    contaminated.first_plan->steps.push_back(PlanStep{});
    contaminated.first_plan->steps.back().type = StepType::LLM;
    contaminated.first_plan->steps.back().description = "x";
    expect(Thoth::E3::classifyArm(contaminated) == Thoth::E3::CaseStatus::IsolationBreach,
           "SHAM with a strategy record is an isolation breach");
}

void testTrajectoryIsolationBreachAndParseFailure() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    Thoth::E3::ArmRuntime runtime(root / "traj", {Thoth::E3::validTwoStepPlanJson()});
    expect(runtime.open(), "trajectory workspace opens");
    runtime.memory().saveTrajectory(Thoth::E3::makeAcquisitionTrajectory(
        "traj-breach", "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    const Plan planned = runtime.planner().create_plan("trajectory isolation goal");
    Thoth::E3::ArmCaseResult breach;
    breach.arm = Thoth::E3::Arm::Off;
    breach.first_prompt = runtime.client().prompts.empty() ? "" : runtime.client().prompts.front();
    Thoth::E3::fillIsolationFlags(breach, runtime.memory(), breach.first_prompt);
    expect(breach.trajectory_injection, "seeded trajectory is detected at plan time");
    expect(Thoth::E3::classifyArm(breach) == Thoth::E3::CaseStatus::IsolationBreach,
           "trajectory presence is an isolation breach");
    (void)planned;

    const auto parsed = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::Off,
        root / "parse-fail",
        "parse failure goal",
        std::nullopt,
        {"{\"plan\": [,]}", Thoth::E3::validTwoStepPlanJson()});
    expect(parsed.status == Thoth::E3::CaseStatus::ParseFailure,
           "first-response parse failure is recorded");
    expect(!parsed.score.scr.has_value() && !parsed.score.coverage.has_value(),
           "parse failure metrics stay null");
}

void testHostWorkspaceRejected() {
    const auto rejected = Thoth::E3::runOffOrOnCase(
        Thoth::E3::Arm::Off,
        Thoth::E3::hostWorkspacePath(),
        "host goal",
        std::nullopt,
        {Thoth::E3::validTwoStepPlanJson()});
    expect(rejected.status == Thoth::E3::CaseStatus::IsolationRejected,
           "host workspace is rejected");
}

}  // namespace

int main() {
    testThreeArmDeliveryAndIsolation();
    testOnBelowGateIsDeliveryFailure();
    testOffWithStrategyIsDeliveryFailure();
    testShamMissingBlockAndStrategyRecord();
    testTrajectoryIsolationBreachAndParseFailure();
    testHostWorkspaceRejected();

    if (g_failures != 0) {
        std::cerr << g_failures << " E3.3 runner checks failed\n";
        return 1;
    }
    std::cout << "E3.3 runner checks passed\n";
    return 0;
}
