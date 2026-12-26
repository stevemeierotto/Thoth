/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3.4 JSONL reporting and integrated CI harness verification
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "e3_jsonl_report.h"
#include "e3_strategy_transfer.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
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
            "e3-4-" + std::to_string(i), "model", 1.0f, Thoth::E3::fourStepTrajectoryJson()));
    }
    return session.promote().strategy;
}

std::string fourStepPlanJson() {
    return R"({"plan":[{"step_id":"r1","step_type":"RETRIEVAL","description":"Retrieve first evidence","payload":{"query":"e3","top_k":5}},{"step_id":"l1","step_type":"LLM","description":"Reason over first evidence","depends_on":["r1"],"payload":{}},{"step_id":"r2","step_type":"RETRIEVAL","description":"Retrieve second evidence","depends_on":["l1"],"payload":{"query":"e3-2","top_k":5}},{"step_id":"l2","step_type":"LLM","description":"Reason over second evidence","depends_on":["r2"],"payload":{}}]})";
}

struct HarnessRun {
    std::vector<Thoth::E3::ScheduledCase> schedule;
    std::vector<nlohmann::json> rows;
    Thoth::E3::PilotReport report;
    fs::path jsonl_path;
};

HarnessRun runCiHarness(const fs::path& root,
                        const Memory::CognateStrategyRecord& strategy,
                        int fail_goal_count,
                        const std::string& tag) {
    HarnessRun out;
    std::vector<std::string> goals;
    for (int i = 0; i < Thoth::E3::kEvaluationGoalCount; ++i) {
        goals.push_back(strategy.description);
    }
    out.schedule = Thoth::E3::makeCiSchedule(goals);
    auto run = Thoth::E3::makeCiBenchmarkRun();
    out.jsonl_path = Thoth::E3::e3LogsPath();
    fs::remove(out.jsonl_path);

    std::map<std::string, std::string> on_blocks;
    for (int i = 0; i < Thoth::E3::kEvaluationGoalCount; ++i) {
        const std::string goal_id = "CI-G" + std::to_string(i + 1);
        const auto preflight = Thoth::E3::runOffOrOnCase(
            Thoth::E3::Arm::On,
            root / (tag + "-preflight-" + goal_id),
            strategy.description,
            strategy,
            {fourStepPlanJson()});
        on_blocks[goal_id] = Thoth::E3::extractOnStrategyBlock(preflight.first_prompt);
    }

    std::map<std::string, std::map<std::string, std::string>> prompts;
    for (const auto& scheduled : out.schedule) {
        const bool fail = std::stoi(scheduled.goal_id.substr(4)) <= fail_goal_count;
        const std::vector<std::string> responses = fail
            ? std::vector<std::string>{"{\"plan\": [,]}", "{\"plan\": [,]}"}
            : std::vector<std::string>{fourStepPlanJson()};
        Thoth::E3::ArmCaseResult result;
        const fs::path workspace = root / (tag + "-" + scheduled.case_id);
        if (scheduled.arm == Thoth::E3::Arm::Sham) {
            result = Thoth::E3::runShamCase(
                workspace, scheduled.goal, on_blocks[scheduled.goal_id], responses);
        } else if (scheduled.arm == Thoth::E3::Arm::On) {
            result = Thoth::E3::runOffOrOnCase(
                scheduled.arm, workspace, scheduled.goal, strategy, responses);
        } else {
            result = Thoth::E3::runOffOrOnCase(
                scheduled.arm, workspace, scheduled.goal, std::nullopt, responses);
        }
        result.session_id = tag + "-" + scheduled.case_id;
        const auto row = Thoth::E3::caseRecord(scheduled, result, run, std::nullopt);
        Thoth::E3::appendJsonl(out.jsonl_path, row);
        prompts[scheduled.goal_id][Thoth::E3::armName(scheduled.arm)] = result.first_prompt;
    }

    out.rows = Thoth::E3::readJsonl(out.jsonl_path);
    out.report = Thoth::E3::analyzeRows(out.rows);

    int audited = 0;
    int matched = 0;
    for (const auto& [goal_id, arms] : prompts) {
        if (arms.count("OFF") && arms.count("SHAM") && arms.count("ON")
            && !arms.at("OFF").empty() && !arms.at("SHAM").empty() && !arms.at("ON").empty()) {
            ++audited;
            if (Thoth::E3::promptsDifferOnlyByArmBlock(arms.at("OFF"), arms.at("SHAM"), arms.at("ON"))) {
                ++matched;
            }
        }
    }
    expect(audited == Thoth::E3::kEvaluationGoalCount, tag + " audited every goal prompt triplet");
    expect(matched == audited, tag + " prompts differ only by the intended arm block");
    std::map<std::string, int> recorded_ids;
    for (const auto& row : out.rows) {
        recorded_ids[row.value("case_id", "")] += 1;
    }
    for (const auto& scheduled : out.schedule) {
        expect(recorded_ids[scheduled.case_id] == 1,
               tag + " records scheduled case " + scheduled.case_id + " exactly once");
    }
    return out;
}

void testCompleteCiHarnessAndReports() {
    const fs::path root = isolatedRoot();
    expect(!root.empty(), "isolated workspace env is set");
    if (root.empty()) {
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq-complete");
    expect(strategy.has_value(), "complete harness promotion succeeded");
    if (!strategy.has_value()) {
        return;
    }

    const auto harness = runCiHarness(root, *strategy, 0, "complete");
    expect(harness.schedule.size() == 30, "CI schedule has 30 cases");
    expect(harness.rows.size() == 30, "every scheduled case produced a JSONL record");
    expect(harness.report.complete_triplets == 10, "complete CI harness formed 10 triplets");
    expect(harness.report.triplet_minimum_met, "10 triplets meet the eight-triplet minimum");
    expect(!harness.report.incomplete, "complete CI harness is not incomplete");
    expect(!harness.report.official_scoring, "CI scoring remains unofficial");

    for (const auto& row : harness.rows) {
        expect(row.value("tier", "") == "ci", "CI row tier is ci");
        expect(row.value("official_scoring", true) == false, "CI row official_scoring is false");
        expect(row.contains("benchmark_run_id") && !row["benchmark_run_id"].get<std::string>().empty(),
               "row carries E1 benchmark_run_id");
        expect(row.contains("env_hash") && !row["env_hash"].get<std::string>().empty(),
               "row carries E1 env_hash");
        expect(row.contains("e3_protocol_version") && row.contains("e3_schema_version")
                   && row.contains("session_id") && row.contains("plan_id")
                   && row.contains("case_id") && row.contains("arm")
                   && row.contains("strategy_injection") && row.contains("sham_delivered")
                   && row.contains("on_delivered") && row.contains("trajectory_injection")
                   && row.contains("plan_reuse") && row.contains("synthesis_injection")
                   && row.contains("parse_failure") && row.contains("fallback")
                   && row.contains("labels") && row.contains("pattern")
                   && row.contains("lcs_length") && row.contains("scr")
                   && row.contains("coverage") && row.contains("exact_sequence_match")
                   && row.contains("task_success") && row.contains("on_strategy_tokens")
                   && row.contains("sham_tokens"),
               "row carries the locked E3 JSONL identity, delivery, scoring, and token fields");
        expect(row.contains("scr") && row.contains("coverage")
                   && row.contains("exact_sequence_match") && row.contains("task_success"),
               "row keeps SCR, coverage, exact match, and task_success separate");
        expect(row["task_success"].is_null(), "CI first-plan cases leave task_success null");
        if (row.value("status", "") != "complete") {
            expect(row["scr"].is_null() && row["coverage"].is_null(),
                   "unsuccessful complete-run rows still do not impute zero");
        }
    }

    expect(harness.report.tables.contains("delivery_and_isolation")
               && harness.report.tables.contains("parse_rates_by_arm")
               && harness.report.tables.contains("fallback_rates_by_arm")
               && harness.report.tables.contains("pattern_coverage")
               && harness.report.tables.contains("lcs_scr")
               && harness.report.tables.contains("exact_sequence_match")
               && harness.report.tables.contains("task_performance")
               && harness.report.tables.contains("incomplete_cases"),
           "report tables stay separate");
    expect(!harness.report.tables.contains("combined_success"),
           "report does not collapse metrics into one success flag");
}

void testEightTripletMinimumIsMet() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq-eight");
    expect(strategy.has_value(), "eight-triplet fixture promotion succeeded");
    if (!strategy.has_value()) {
        return;
    }

    const auto harness = runCiHarness(root, *strategy, 2, "eight");
    expect(harness.rows.size() == 30, "eight-triplet schedule still records all 30 cases");
    expect(harness.report.complete_triplets == 8, "two failed goals leave 8 complete triplets");
    expect(harness.report.triplet_minimum_met, "8 triplets meet the minimum requirement");
    expect(!harness.report.incomplete, "a pilot with 8 complete triplets is not incomplete");
}

void testMinimumTripletRequirementAndFailureRecords() {
    const fs::path root = isolatedRoot();
    if (root.empty()) {
        expect(false, "isolated workspace env is set");
        return;
    }
    const auto strategy = promoteFixtureStrategy(root / "acq-incomplete");
    expect(strategy.has_value(), "incomplete harness promotion succeeded");
    if (!strategy.has_value()) {
        return;
    }

    const auto harness = runCiHarness(root, *strategy, 3, "incomplete");
    expect(harness.rows.size() == 30, "incomplete schedule still records all 30 cases");
    expect(harness.report.complete_triplets == 7, "three failed goals leave 7 complete triplets");
    expect(!harness.report.triplet_minimum_met, "7 triplets miss the eight-triplet minimum");
    expect(harness.report.incomplete, "pilot is incomplete below 8 triplets");
    expect(harness.report.interpretation == "incomplete",
           "coverage lift is not interpreted as a pilot result");
    expect(harness.report.tables["incomplete_cases"].is_array()
               && harness.report.tables["incomplete_cases"].size() == 9,
           "nine unsuccessful cases remain reported");
    expect(harness.report.tables["parse_rates_by_arm"]["OFF"].get<double>() > 0.0,
           "parse rates are reported separately by arm");

    int unsuccessful = 0;
    for (const auto& row : harness.rows) {
        if (row.value("status", "") != "complete") {
            ++unsuccessful;
            expect(row["coverage"].is_null() && row["scr"].is_null(),
                   "unsuccessful rows keep null coverage and SCR");
        }
    }
    expect(unsuccessful == 9, "every unsuccessful scheduled case is recorded");
}

void testInterpretationMarksFromFixtureRows() {
    auto row = [](const std::string& goal, const std::string& arm, double coverage, double scr) {
        return nlohmann::json{
            {"goal_id", goal},
            {"arm", arm},
            {"status", "complete"},
            {"coverage", coverage},
            {"scr", scr},
            {"exact_sequence_match", coverage == 1.0},
            {"task_success", nullptr},
            {"parse_failure", false},
            {"fallback", false},
            {"delivery_failure", false},
            {"isolation_breach", false},
            {"strategy_record_present", arm == "ON"},
            {"strategy_injection", arm == "ON"},
            {"sham_delivered", arm == "SHAM"},
            {"on_delivered", arm == "ON"},
        };
    };

    std::vector<nlohmann::json> lift_rows;
    for (int i = 1; i <= 8; ++i) {
        const std::string goal = "FIX-" + std::to_string(i);
        lift_rows.push_back(row(goal, "OFF", 0.50, 1.0));
        lift_rows.push_back(row(goal, "SHAM", 0.50, 1.0));
        lift_rows.push_back(row(goal, "ON", 0.75, 1.0));
    }
    const auto lift = Thoth::E3::analyzeRows(lift_rows);
    expect(lift.triplet_minimum_met, "fixture lift rows meet the triplet minimum");
    expect(lift.mean_coverage_lift.has_value() && std::abs(*lift.mean_coverage_lift - 0.25) < 1e-12,
           "paired coverage lift uses ON minus max control");
    expect(lift.interpretation == "coverage_lift_mark", "lift mark is interpreted when complete");
    expect(lift.tables["lcs_scr"]["mean_scr_lift"].get<double>() == 0.0,
           "SCR lift is reported separately from coverage lift");
    expect(lift.tables["task_performance"]["rate_on"].is_null(),
           "null task_success does not become a task-performance rate");

    std::vector<nlohmann::json> ceiling_rows;
    for (int i = 1; i <= 8; ++i) {
        const std::string goal = "CEIL-" + std::to_string(i);
        ceiling_rows.push_back(row(goal, "OFF", 0.80, 1.0));
        ceiling_rows.push_back(row(goal, "SHAM", 0.80, 1.0));
        ceiling_rows.push_back(row(goal, "ON", 1.00, 1.0));
    }
    const auto ceiling = Thoth::E3::analyzeRows(ceiling_rows);
    expect(ceiling.ceiling_hit, "mean control coverage 0.80 hits the ceiling");
    expect(ceiling.interpretation == "benefit_not_assessable_ceiling",
           "ceiling leaves coverage benefit not assessable");
    expect(ceiling.mean_coverage_lift.has_value(), "ceiling still reports observed lift");

    std::vector<nlohmann::json> harm_rows;
    for (int i = 1; i <= 8; ++i) {
        const std::string goal = "HARM-" + std::to_string(i);
        harm_rows.push_back(row(goal, "OFF", 0.75, 1.0));
        harm_rows.push_back(row(goal, "SHAM", 0.75, 1.0));
        harm_rows.push_back(row(goal, "ON", 0.50, 1.0));
    }
    const auto harm = Thoth::E3::analyzeRows(harm_rows);
    expect(harm.harm_mark, "coverage lift of -0.25 hits the harm mark");
    expect(harm.interpretation == "harm_mark", "harm mark is interpreted separately");

    // Distinguishing fixture: ON is below the stronger control but above the
    // weaker control. Locked harm uses lift = ON - max(OFF, SHAM), so this is
    // harm. A rule that required ON to underperform both controls would not.
    std::vector<nlohmann::json> stronger_control_harm_rows;
    for (int i = 1; i <= 8; ++i) {
        const std::string goal = "HARM-MAX-" + std::to_string(i);
        stronger_control_harm_rows.push_back(row(goal, "OFF", 0.70, 1.0));
        stronger_control_harm_rows.push_back(row(goal, "SHAM", 0.30, 1.0));
        stronger_control_harm_rows.push_back(row(goal, "ON", 0.50, 1.0));
    }
    const auto stronger = Thoth::E3::analyzeRows(stronger_control_harm_rows);
    expect(stronger.mean_coverage_lift.has_value()
               && std::abs(*stronger.mean_coverage_lift + 0.20) < 1e-12,
           "harm lift is ON minus the stronger control, not the weaker control");
    expect(stronger.mean_coverage_on_minus_off.has_value()
               && std::abs(*stronger.mean_coverage_on_minus_off + 0.20) < 1e-12,
           "paired ON minus OFF is reported separately");
    expect(stronger.mean_coverage_on_minus_sham.has_value()
               && std::abs(*stronger.mean_coverage_on_minus_sham - 0.20) < 1e-12,
           "ON can beat the weaker control while still losing to the stronger control");
    expect(!stronger.ceiling_hit, "stronger-control harm fixture stays below the 0.80 ceiling");
    expect(stronger.harm_mark, "lift of -0.20 against the stronger control is harm");
    expect(stronger.interpretation == "harm_mark",
           "stronger-control harm is interpreted even when ON beats SHAM");

    // Opposite distinction: ON is below both controls, but the locked lift
    // against the stronger control is only -0.10, so the harm mark does not fire.
    std::vector<nlohmann::json> both_below_no_harm_rows;
    for (int i = 1; i <= 8; ++i) {
        const std::string goal = "BOTH-BELOW-" + std::to_string(i);
        both_below_no_harm_rows.push_back(row(goal, "OFF", 0.60, 1.0));
        both_below_no_harm_rows.push_back(row(goal, "SHAM", 0.55, 1.0));
        both_below_no_harm_rows.push_back(row(goal, "ON", 0.50, 1.0));
    }
    const auto both_below = Thoth::E3::analyzeRows(both_below_no_harm_rows);
    expect(both_below.mean_coverage_lift.has_value()
               && std::abs(*both_below.mean_coverage_lift + 0.10) < 1e-12,
           "ON below both controls still uses stronger-control lift");
    expect(!both_below.harm_mark,
           "underperforming both controls is not harm unless lift is <= -0.15");
    expect(both_below.interpretation == "no_preregistered_mark",
           "a -0.10 stronger-control lift does not take the harm mark");
}

fs::path projectRoot() {
    const char* root = std::getenv("THOTH_PROJECT_ROOT");
    if (root != nullptr && root[0] != '\0') {
        return fs::path(root);
    }
    return fs::current_path();
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

void testC6OmitsScrWhenE3JsonlAbsent() {
    const fs::path root = projectRoot();
    const std::string analyzer = readFile(root / "scripts" / "analyze_cognitive_longitudinal.py");
    expect(!analyzer.empty(), "C6 analyzer source is readable");
    expect(analyzer.find("e3_scr") == std::string::npos,
           "C6 analyzer does not consume E3 JSONL");
    expect(analyzer.find("\"planning\": {}") != std::string::npos,
           "C6 analyzer keeps planning empty when E3 JSONL is absent");

    const fs::path golden = root / "tests" / "fixtures" / "cognitive_longitudinal"
        / "analyzer_golden_official_longitudinal.json";
    const std::string golden_text = readFile(golden);
    expect(!golden_text.empty(), "C6 official golden summary is readable");
    const auto payload = nlohmann::json::parse(golden_text);
    expect(payload.contains("categories") && payload["categories"].contains("planning")
               && payload["categories"]["planning"].is_object()
               && payload["categories"]["planning"].empty(),
           "C6 golden planning category stays empty");
    expect(golden_text.find("\"scr\"") == std::string::npos,
           "C6 golden summary does not stub SCR as zero");
}

}  // namespace

int main() {
    testCompleteCiHarnessAndReports();
    testEightTripletMinimumIsMet();
    testMinimumTripletRequirementAndFailureRecords();
    testInterpretationMarksFromFixtureRows();
    testC6OmitsScrWhenE3JsonlAbsent();

    if (g_failures != 0) {
        std::cerr << g_failures << " E3.4 harness checks failed\n";
        return 1;
    }
    std::cout << "E3.4 harness checks passed\n";
    return 0;
}
