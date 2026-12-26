/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3.1 deterministic LCS scorer regressions
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "e3_scr_scorer.h"
#include "plan.h"
#include "plan_parser.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

bool nearlyEqual(double left, double right) {
    return std::fabs(left - right) < 1e-12;
}

PlanStep makeStep(const std::string& id, StepType type) {
    PlanStep step;
    step.step_id = id;
    step.description = id;
    step.type = type;
    step.payload = nlohmann::json::object();
    return step;
}

Plan makePlan(const std::string& origin, const std::vector<StepType>& types) {
    Plan plan;
    plan.plan_id = "e3-plan";
    plan.goal = "e3 goal";
    plan.plan_origin = origin;
    for (std::size_t i = 0; i < types.size(); ++i) {
        plan.steps.push_back(makeStep("s" + std::to_string(i), types[i]));
    }
    return plan;
}

const std::vector<std::string> kPattern = {
    "RETRIEVAL", "LLM", "RETRIEVAL", "LLM"};

void testExactFourStepMatch() {
    const auto score = Thoth::E3::scoreLabels(
        {"RETRIEVAL", "LLM", "RETRIEVAL", "LLM"}, kPattern);
    expect(score.status == Thoth::E3::ScoreStatus::Scored, "exact match scored");
    expect(score.lcs_length == 4, "exact match LCS 4");
    expect(score.scr.has_value() && nearlyEqual(*score.scr, 1.0), "exact match SCR 1");
    expect(score.coverage.has_value() && nearlyEqual(*score.coverage, 1.0),
           "exact match coverage 1");
    expect(score.exact_sequence_match.has_value() && *score.exact_sequence_match,
           "exact match true");
    expect(score.included_in_primary, "exact match included");
}

void testShortNaturalPlanKeepsScrAndCoverageDistinct() {
    const auto score = Thoth::E3::scoreLabels({"RETRIEVAL", "LLM"}, kPattern);
    expect(score.lcs_length == 2, "short plan LCS 2");
    expect(score.scr.has_value() && nearlyEqual(*score.scr, 1.0),
           "short plan SCR remains 1.0");
    expect(score.coverage.has_value() && nearlyEqual(*score.coverage, 0.5),
           "short plan coverage 0.5");
    expect(score.exact_sequence_match.has_value() && !*score.exact_sequence_match,
           "short plan is not an exact match");
}

void testRepeatedStepsRequired() {
    const auto missing_repeat = Thoth::E3::scoreLabels({"RETRIEVAL", "LLM"}, kPattern);
    expect(missing_repeat.lcs_length == 2, "missing repeat cannot invent second pair");

    const auto full = Thoth::E3::scoreLabels(
        {"RETRIEVAL", "LLM", "RETRIEVAL", "LLM"}, kPattern);
    expect(full.lcs_length == 4, "repeated tokens consume repeated steps");
}

void testOrderingPreserved() {
    const std::vector<std::string> two = {"RETRIEVAL", "LLM"};
    const auto reversed = Thoth::E3::scoreLabels({"LLM", "RETRIEVAL"}, two);
    expect(reversed.lcs_length == 1, "reversed order LCS 1");
    expect(reversed.scr.has_value() && nearlyEqual(*reversed.scr, 0.5),
           "reversed order SCR 0.5");
    expect(reversed.coverage.has_value() && nearlyEqual(*reversed.coverage, 0.5),
           "reversed order coverage 0.5");

    const auto interleaved = Thoth::E3::scoreLabels(
        {"LLM", "RETRIEVAL", "LLM", "RETRIEVAL"}, kPattern);
    expect(interleaved.lcs_length == 3, "order-violating four-step LCS 3");
    expect(interleaved.scr.has_value() && nearlyEqual(*interleaved.scr, 0.75),
           "order-violating SCR 0.75");
    expect(interleaved.coverage.has_value() && nearlyEqual(*interleaved.coverage, 0.75),
           "order-violating coverage 0.75");
}

void testExtraStepsIncreaseScrDenominator() {
    const std::vector<std::string> two = {"RETRIEVAL", "LLM"};
    const auto extra = Thoth::E3::scoreLabels({"RETRIEVAL", "RETRIEVAL", "LLM"}, two);
    expect(extra.lcs_length == 2, "extra step LCS 2");
    expect(extra.scr.has_value() && nearlyEqual(*extra.scr, 2.0 / 3.0),
           "extra step lowers SCR");
    expect(extra.coverage.has_value() && nearlyEqual(*extra.coverage, 1.0),
           "extra step can keep coverage 1");
    expect(extra.exact_sequence_match.has_value() && !*extra.exact_sequence_match,
           "extra step is not exact");

    const auto split = Thoth::E3::scoreLabels(
        {"RETRIEVAL", "RETRIEVAL", "LLM", "LLM"}, kPattern);
    expect(split.lcs_length == 3, "split repeats LCS 3");
    expect(split.scr.has_value() && nearlyEqual(*split.scr, 0.75), "split repeats SCR 0.75");
    expect(split.coverage.has_value() && nearlyEqual(*split.coverage, 0.75),
           "split repeats coverage 0.75");
}

void testEmptyPlanYieldsNullMetrics() {
    const auto score = Thoth::E3::scoreLabels({}, kPattern);
    expect(score.status == Thoth::E3::ScoreStatus::EmptyPlan, "empty labels empty_plan");
    expect(!score.scr.has_value() && !score.coverage.has_value()
               && !score.exact_sequence_match.has_value(),
           "empty plan metrics are null, not zero");
    expect(!score.included_in_primary, "empty plan excluded from primary");

    Plan empty;
    empty.plan_origin = "model";
    const auto from_plan = Thoth::E3::scoreGeneratedPlan(empty, kPattern);
    expect(from_plan.status == Thoth::E3::ScoreStatus::EmptyPlan, "empty Plan empty_plan");
    expect(!from_plan.scr.has_value(), "empty Plan SCR null");
}

void testParseFailureYieldsNullMetrics() {
    const auto score = Thoth::E3::scoreParseFailure(kPattern);
    expect(score.status == Thoth::E3::ScoreStatus::ParseFailure, "parse failure status");
    expect(!score.scr.has_value() && !score.coverage.has_value()
               && !score.exact_sequence_match.has_value(),
           "parse failure metrics are null, not zero");
    expect(!score.included_in_primary, "parse failure excluded from primary");
}

void testFallbackExcludedFromPrimary() {
    Plan fallback = makePlan(
        "fallback", {StepType::RETRIEVAL, StepType::LLM});
    const auto score = Thoth::E3::scoreGeneratedPlan(fallback, kPattern);
    expect(score.status == Thoth::E3::ScoreStatus::FallbackExcluded,
           "fallback excluded");
    expect(!score.scr.has_value() && !score.coverage.has_value()
               && !score.exact_sequence_match.has_value(),
           "fallback metrics are null, not scored as natural RETRIEVAL-LLM");
    expect(!score.included_in_primary, "fallback excluded from primary");
    expect(score.plan_labels == std::vector<std::string>({"RETRIEVAL", "LLM"}),
           "fallback labels retained for reporting");
}

void testGeneratedPlanLabelingAndScoring() {
    Plan plan = makePlan(
        "model",
        {StepType::RETRIEVAL, StepType::LLM, StepType::RETRIEVAL, StepType::LLM});
    const auto parsed = Thoth::E3::parsePatternJson(Thoth::E3::kFrozenPatternJson);
    expect(parsed.has_value() && *parsed == kPattern, "frozen pattern parses");
    const auto score = Thoth::E3::scoreGeneratedPlan(plan, *parsed);
    expect(score.status == Thoth::E3::ScoreStatus::Scored, "model four-step scored");
    expect(score.plan_labels == kPattern, "generated labels match frozen pattern");
    expect(score.coverage.has_value() && nearlyEqual(*score.coverage, 1.0),
           "generated four-step coverage 1");
    expect(score.exact_sequence_match.has_value() && *score.exact_sequence_match,
           "generated four-step exact");
}

void testToolPayloadLabeling() {
    PlanStep tool = makeStep("eval", StepType::TOOL);
    tool.payload = {{"tool", "evaluate"}};
    expect(Thoth::E3::labelGeneratedStep(tool) == "TOOL:evaluate",
           "TOOL payload.tool labels TOOL:evaluate");

    PlanStep named = makeStep("eval2", StepType::TOOL);
    named.payload = {{"tool_name", "evaluate"}};
    expect(Thoth::E3::labelGeneratedStep(named) == "TOOL:evaluate",
           "TOOL payload.tool_name labels TOOL:evaluate");

    PlanStep unnamed = makeStep("tool-unnamed", StepType::TOOL);
    expect(Thoth::E3::labelGeneratedStep(unnamed) == "STEP_0",
           "unnamed TOOL uses StrategyEngine STEP_0 mapping");

    PlanStep node = makeStep("node", StepType::NODE);
    expect(Thoth::E3::labelGeneratedStep(node) == "NODE",
           "NODE labels NODE per E3 §5");
}

void testParserFixturesScoreWithoutLiveInference() {
    const auto parsed = Thoth::E3::parsePatternJson(Thoth::E3::kFrozenPatternJson);
    expect(parsed.has_value(), "frozen pattern available for parser fixtures");
    if (!parsed.has_value()) {
        return;
    }

    const std::string four_step = R"({
        "plan": [
            {"step_type": "RETRIEVAL", "description": "Retrieve first evidence"},
            {"step_type": "LLM", "description": "Reason over first evidence"},
            {"step_type": "RETRIEVAL", "description": "Retrieve second evidence"},
            {"step_type": "LLM", "description": "Reason over second evidence"}
        ]
    })";
    auto four = Thoth::PlanParser::parse(four_step, "e3-four");
    expect(four.has_value(), "frozen four-step JSON parses");
    if (four.has_value()) {
        four->plan_origin = "model";
        const auto score = Thoth::E3::scoreParsedFirstPlan(four, *parsed);
        expect(score.status == Thoth::E3::ScoreStatus::Scored, "parsed four-step scored");
        expect(score.plan_labels == *parsed, "parsed labels match frozen pattern");
        expect(score.coverage.has_value() && nearlyEqual(*score.coverage, 1.0),
               "parsed four-step coverage 1");
        expect(score.exact_sequence_match.has_value() && *score.exact_sequence_match,
               "parsed four-step exact match");
    }

    const std::string tool_plan = R"({
        "plan": [{"step_type": "TOOL", "description": "Evaluate", "payload": {"tool": "evaluate"}}]
    })";
    auto tool = Thoth::PlanParser::parse(tool_plan, "e3-tool");
    expect(tool.has_value() && tool->steps.size() == 1, "TOOL payload plan parses");
    if (tool.has_value() && !tool->steps.empty()) {
        expect(Thoth::E3::labelGeneratedStep(tool->steps.front()) == "TOOL:evaluate",
               "parsed TOOL payload.tool labels TOOL:evaluate");
    }

    const auto malformed = Thoth::PlanParser::parse("{\"plan\": [,]}", "e3-malformed");
    const auto malformed_score = Thoth::E3::scoreParsedFirstPlan(malformed, *parsed);
    expect(!malformed.has_value(), "malformed JSON fails PlanParser");
    expect(malformed_score.status == Thoth::E3::ScoreStatus::ParseFailure,
           "malformed JSON is parse_failure");
    expect(!malformed_score.scr.has_value() && !malformed_score.coverage.has_value()
               && !malformed_score.exact_sequence_match.has_value(),
           "malformed JSON metrics are null, not zero");

    const auto empty_array = Thoth::PlanParser::parse("{\"plan\": []}", "e3-empty");
    const auto empty_score = Thoth::E3::scoreParsedFirstPlan(empty_array, *parsed);
    expect(!empty_array.has_value(), "empty plan array fails PlanParser");
    expect(empty_score.status == Thoth::E3::ScoreStatus::ParseFailure,
           "parser-rejected empty array is parse_failure");
    expect(!empty_score.coverage.has_value(), "parser-rejected empty array coverage null");
}

void testDeterministicRepeatScoring() {
    const std::vector<std::string> labels = {
        "RETRIEVAL", "LLM", "RETRIEVAL", "LLM"};
    const auto first = Thoth::E3::scoreLabels(labels, kPattern);
    const auto second = Thoth::E3::scoreLabels(labels, kPattern);
    expect(first.lcs_length == second.lcs_length
               && first.scr == second.scr
               && first.coverage == second.coverage
               && first.exact_sequence_match == second.exact_sequence_match,
           "identical inputs produce identical scores");
}

void testInvalidPatternUnscorable() {
    expect(!Thoth::E3::parsePatternJson("not-json").has_value(),
           "invalid pattern JSON rejected");
    const auto score = Thoth::E3::scoreLabels({"RETRIEVAL", "LLM"}, {});
    expect(score.status == Thoth::E3::ScoreStatus::Unscorable, "empty pattern unscorable");
    expect(!score.coverage.has_value(), "empty pattern coverage null");
}

}  // namespace

int main() {
    testExactFourStepMatch();
    testShortNaturalPlanKeepsScrAndCoverageDistinct();
    testRepeatedStepsRequired();
    testOrderingPreserved();
    testExtraStepsIncreaseScrDenominator();
    testEmptyPlanYieldsNullMetrics();
    testParseFailureYieldsNullMetrics();
    testFallbackExcludedFromPrimary();
    testGeneratedPlanLabelingAndScoring();
    testToolPayloadLabeling();
    testParserFixturesScoreWithoutLiveInference();
    testDeterministicRepeatScoring();
    testInvalidPatternUnscorable();

    if (g_failures != 0) {
        std::cerr << g_failures << " E3.1 scorer checks failed\n";
        return 1;
    }
    std::cout << "E3.1 scorer checks passed\n";
    return 0;
}
