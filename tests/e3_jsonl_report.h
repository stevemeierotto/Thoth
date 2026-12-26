/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — E3 v1.0 JSONL reporting and complete-triplet accounting.
 * CI rows are unofficial. No live generation or goal freeze.
 *
 * Locked rules: docs/E3_PROTOCOL.md §§12–15.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#pragma once

#include "e3_arm_runner.h"
#include "benchmark_context.h"
#include "file_handler.h"
#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace Thoth {
namespace E3 {

inline constexpr const char* kProtocolVersion = "E3 v1.0";
inline constexpr const char* kSchemaVersion = "e3-scr-1";
inline constexpr int kEvaluationGoalCount = 10;
inline constexpr int kMinCompleteTriplets = 8;
inline constexpr double kCoverageLiftMark = 0.15;
inline constexpr double kCoverageCeiling = 0.80;
inline constexpr double kMarkEpsilon = 1e-12;

inline bool atLeast(double value, double threshold) {
    return value + kMarkEpsilon >= threshold;
}

inline bool atMost(double value, double threshold) {
    return value - kMarkEpsilon <= threshold;
}
inline constexpr unsigned kScheduleSeed = 20261226;

struct ScheduledCase {
    std::string case_id;
    std::string goal_id;
    std::string goal;
    Arm arm = Arm::Off;
    int sequence = 0;
};

struct TripletRecord {
    std::string goal_id;
    bool complete = false;
    std::optional<double> coverage_off;
    std::optional<double> coverage_sham;
    std::optional<double> coverage_on;
    std::optional<double> scr_off;
    std::optional<double> scr_sham;
    std::optional<double> scr_on;
    std::optional<bool> exact_off;
    std::optional<bool> exact_sham;
    std::optional<bool> exact_on;
    std::optional<bool> task_off;
    std::optional<bool> task_sham;
    std::optional<bool> task_on;
    std::optional<double> coverage_lift;
    std::optional<double> scr_lift;
};

struct PilotReport {
    int scheduled_cases = 0;
    int recorded_cases = 0;
    int complete_triplets = 0;
    bool triplet_minimum_met = false;
    bool incomplete = true;
    bool official_scoring = false;
    std::string interpretation = "incomplete";
    std::optional<double> mean_coverage_lift;
    std::optional<double> mean_coverage_on_minus_off;
    std::optional<double> mean_coverage_on_minus_sham;
    std::optional<double> mean_scr_lift;
    std::optional<double> mean_control_coverage;
    std::optional<double> mean_wrapper_lift;
    bool ceiling_hit = false;
    bool harm_mark = false;
    bool wrapper_mark = false;
    bool meaningful_effect_mark = false;
    nlohmann::json tables = nlohmann::json::object();
};

inline nlohmann::json optionalNumber(const std::optional<double>& value) {
    return value.has_value() ? nlohmann::json(*value) : nlohmann::json(nullptr);
}

inline nlohmann::json optionalBool(const std::optional<bool>& value) {
    return value.has_value() ? nlohmann::json(*value) : nlohmann::json(nullptr);
}

inline std::string e3LogsPath() {
    FileHandler files;
    return files.getLogsPath("e3_scr.jsonl");
}

inline BenchmarkRun makeCiBenchmarkRun() {
    BenchmarkEnvironmentInputs inputs;
    inputs.tier = BenchmarkTier::MOCK;
    inputs.harness = "e3-ci";
    BenchmarkContextOptions options;
    FileHandler files;
    options.logs_directory = files.getLogsPath();
    return BenchmarkRun::create(inputs, options);
}

inline nlohmann::json caseRecord(const ScheduledCase& scheduled,
                                 const ArmCaseResult& result,
                                 const BenchmarkRun& run,
                                 const std::optional<bool>& task_success) {
    nlohmann::json row = {
        {"e3_protocol_version", kProtocolVersion},
        {"e3_schema_version", kSchemaVersion},
        {"benchmark_run_id", run.run_id()},
        {"env_hash", run.environment_hash()},
        {"session_id", result.session_id},
        {"plan_id", result.plan_id},
        {"case_id", scheduled.case_id},
        {"goal_id", scheduled.goal_id},
        {"arm", armName(scheduled.arm)},
        {"tier", "ci"},
        {"official_scoring", false},
        {"status", caseStatusName(result.status)},
        {"reason", result.reason},
        {"strategy_record_present", result.strategy_record_present},
        {"strategy_injection", result.strategy_injection},
        {"experience_dropped", result.experience_dropped},
        {"sham_delivered", result.sham_delivered},
        {"on_delivered", result.on_delivered},
        {"trajectory_injection", result.trajectory_injection},
        {"plan_reuse", result.plan_reuse},
        {"synthesis_injection", result.synthesis_injection_enabled},
        {"parse_failure", result.parse_failure || result.status == CaseStatus::ParseFailure},
        {"fallback", result.fallback || result.status == CaseStatus::Fallback},
        {"delivery_failure", result.status == CaseStatus::DeliveryFailure},
        {"isolation_breach", result.status == CaseStatus::IsolationBreach
            || result.status == CaseStatus::IsolationRejected},
        {"labels", result.score.plan_labels},
        {"pattern", result.score.pattern.empty()
            ? nlohmann::json::parse(kFrozenPatternJson)
            : nlohmann::json(result.score.pattern)},
        {"lcs_length", result.score.status == ScoreStatus::Scored
            ? nlohmann::json(result.score.lcs_length)
            : nlohmann::json(nullptr)},
        {"scr", optionalNumber(result.score.scr)},
        {"coverage", optionalNumber(result.score.coverage)},
        {"exact_sequence_match", optionalBool(result.score.exact_sequence_match)},
        {"task_success", optionalBool(task_success)},
        {"on_strategy_tokens", result.on_strategy_tokens},
        {"sham_tokens", result.sham_tokens},
        {"token_mismatch", result.token_mismatch},
        {"token_count_method", result.token_count_method},
    };
    if (result.status != CaseStatus::Complete) {
        row["scr"] = nullptr;
        row["coverage"] = nullptr;
        row["exact_sequence_match"] = nullptr;
        row["lcs_length"] = nullptr;
        row["included_in_primary"] = false;
    } else {
        row["included_in_primary"] = result.score.included_in_primary;
    }
    return row;
}

inline bool appendJsonl(const std::filesystem::path& path, const nlohmann::json& row) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::app);
    if (!out) {
        return false;
    }
    out << row.dump() << '\n';
    return static_cast<bool>(out);
}

inline std::vector<nlohmann::json> readJsonl(const std::filesystem::path& path) {
    std::vector<nlohmann::json> rows;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        rows.push_back(nlohmann::json::parse(line));
    }
    return rows;
}

inline std::vector<ScheduledCase> makeCiSchedule(const std::vector<std::string>& goals) {
    std::vector<ScheduledCase> schedule;
    std::mt19937 rng(kScheduleSeed);
    int sequence = 0;
    for (std::size_t i = 0; i < goals.size(); ++i) {
        std::vector<Arm> arms = {Arm::Off, Arm::Sham, Arm::On};
        std::shuffle(arms.begin(), arms.end(), rng);
        for (Arm arm : arms) {
            ScheduledCase scheduled;
            scheduled.goal_id = "CI-G" + std::to_string(i + 1);
            scheduled.goal = goals[i];
            scheduled.arm = arm;
            scheduled.sequence = sequence++;
            scheduled.case_id = scheduled.goal_id + "-" + armName(arm);
            schedule.push_back(std::move(scheduled));
        }
    }
    return schedule;
}

inline std::string stripArmExperience(const std::string& prompt) {
    auto cut = prompt.find(kOnStrategyMarker);
    const auto sham = prompt.find(kShamMarker);
    if (cut == std::string::npos || (sham != std::string::npos && sham < cut)) {
        cut = sham;
    }
    std::string core = cut == std::string::npos ? prompt : prompt.substr(0, cut);
    while (!core.empty() && (core.back() == '\n' || core.back() == ' ')) {
        core.pop_back();
    }
    return core;
}

inline bool promptsDifferOnlyByArmBlock(const std::string& off,
                                        const std::string& sham,
                                        const std::string& on) {
    return stripArmExperience(off) == stripArmExperience(sham)
        && stripArmExperience(off) == stripArmExperience(on);
}

inline std::optional<double> jsonNumber(const nlohmann::json& row, const char* key) {
    if (!row.contains(key) || row[key].is_null() || !row[key].is_number()) {
        return std::nullopt;
    }
    return row[key].get<double>();
}

inline std::optional<bool> jsonBool(const nlohmann::json& row, const char* key) {
    if (!row.contains(key) || row[key].is_null() || !row[key].is_boolean()) {
        return std::nullopt;
    }
    return row[key].get<bool>();
}

inline double mean(const std::vector<double>& values) {
    double sum = 0.0;
    for (double value : values) {
        sum += value;
    }
    return values.empty() ? 0.0 : sum / static_cast<double>(values.size());
}

inline PilotReport analyzeRows(const std::vector<nlohmann::json>& rows) {
    PilotReport report;
    report.scheduled_cases = static_cast<int>(rows.size());
    report.recorded_cases = static_cast<int>(rows.size());
    report.official_scoring = false;

    std::map<std::string, TripletRecord> triplets;
    std::map<std::string, int> parse_fail = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    std::map<std::string, int> fallback = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    std::map<std::string, int> delivery = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    std::map<std::string, int> isolation = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    std::map<std::string, int> incomplete = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    std::map<std::string, int> arm_n = {{"OFF", 0}, {"SHAM", 0}, {"ON", 0}};
    nlohmann::json incomplete_cases = nlohmann::json::array();

    for (const auto& row : rows) {
        const std::string arm = row.value("arm", "");
        const std::string goal_id = row.value("goal_id", "");
        arm_n[arm] += 1;
        auto& triplet = triplets[goal_id];
        triplet.goal_id = goal_id;
        const bool complete = row.value("status", "") == "complete";
        if (row.value("parse_failure", false)) {
            parse_fail[arm] += 1;
        }
        if (row.value("fallback", false)) {
            fallback[arm] += 1;
        }
        if (row.value("delivery_failure", false)) {
            delivery[arm] += 1;
        }
        if (row.value("isolation_breach", false)) {
            isolation[arm] += 1;
        }
        if (!complete) {
            incomplete[arm] += 1;
            incomplete_cases.push_back({
                {"case_id", row.value("case_id", "")},
                {"arm", arm},
                {"status", row.value("status", "")},
            });
        }
        const bool delivered = complete
            && !row.value("isolation_breach", false)
            && !row.value("delivery_failure", false)
            && ((arm == "OFF" && !row.value("strategy_record_present", false)
                    && !row.value("strategy_injection", false)
                    && !row.value("sham_delivered", false))
                || (arm == "SHAM" && row.value("sham_delivered", true)
                    && !row.value("strategy_record_present", false)
                    && !row.value("strategy_injection", false))
                || (arm == "ON" && row.value("on_delivered", true)
                    && row.value("strategy_record_present", true)));
        if (arm == "OFF") {
            triplet.coverage_off = delivered ? jsonNumber(row, "coverage") : std::nullopt;
            triplet.scr_off = delivered ? jsonNumber(row, "scr") : std::nullopt;
            triplet.exact_off = delivered ? jsonBool(row, "exact_sequence_match") : std::nullopt;
            triplet.task_off = jsonBool(row, "task_success");
        } else if (arm == "SHAM") {
            triplet.coverage_sham = delivered ? jsonNumber(row, "coverage") : std::nullopt;
            triplet.scr_sham = delivered ? jsonNumber(row, "scr") : std::nullopt;
            triplet.exact_sham = delivered ? jsonBool(row, "exact_sequence_match") : std::nullopt;
            triplet.task_sham = jsonBool(row, "task_success");
        } else if (arm == "ON") {
            triplet.coverage_on = delivered ? jsonNumber(row, "coverage") : std::nullopt;
            triplet.scr_on = delivered ? jsonNumber(row, "scr") : std::nullopt;
            triplet.exact_on = delivered ? jsonBool(row, "exact_sequence_match") : std::nullopt;
            triplet.task_on = jsonBool(row, "task_success");
        }
    }

    std::vector<double> lifts;
    std::vector<double> on_off;
    std::vector<double> on_sham;
    std::vector<double> scr_lifts;
    std::vector<double> controls;
    std::vector<double> wrappers;
    nlohmann::json failed_triplets = nlohmann::json::array();
    nlohmann::json coverage_rows = nlohmann::json::array();
    nlohmann::json scr_rows = nlohmann::json::array();
    nlohmann::json exact_rows = nlohmann::json::array();
    nlohmann::json task_rows = nlohmann::json::array();

    int exact_off = 0, exact_sham = 0, exact_on = 0;
    int exact_off_n = 0, exact_sham_n = 0, exact_on_n = 0;
    int task_off = 0, task_sham = 0, task_on = 0;
    int task_off_n = 0, task_sham_n = 0, task_on_n = 0;

    for (auto& [goal_id, triplet] : triplets) {
        const bool complete = triplet.coverage_off && triplet.coverage_sham && triplet.coverage_on
            && triplet.scr_off && triplet.scr_sham && triplet.scr_on;
        triplet.complete = complete;
        if (!complete) {
            failed_triplets.push_back(goal_id);
            continue;
        }
        const double control = std::max(*triplet.coverage_off, *triplet.coverage_sham);
        triplet.coverage_lift = *triplet.coverage_on - control;
        const double scr_control = std::max(*triplet.scr_off, *triplet.scr_sham);
        triplet.scr_lift = *triplet.scr_on - scr_control;
        lifts.push_back(*triplet.coverage_lift);
        on_off.push_back(*triplet.coverage_on - *triplet.coverage_off);
        on_sham.push_back(*triplet.coverage_on - *triplet.coverage_sham);
        scr_lifts.push_back(*triplet.scr_lift);
        controls.push_back(control);
        wrappers.push_back(*triplet.coverage_sham - *triplet.coverage_off);
        coverage_rows.push_back({
            {"goal_id", goal_id},
            {"coverage_off", *triplet.coverage_off},
            {"coverage_sham", *triplet.coverage_sham},
            {"coverage_on", *triplet.coverage_on},
            {"coverage_lift", *triplet.coverage_lift},
        });
        scr_rows.push_back({
            {"goal_id", goal_id},
            {"scr_off", *triplet.scr_off},
            {"scr_sham", *triplet.scr_sham},
            {"scr_on", *triplet.scr_on},
            {"scr_lift", *triplet.scr_lift},
        });
        auto tally = [](const std::optional<bool>& value, int& yes, int& n) {
            if (!value.has_value()) {
                return;
            }
            ++n;
            if (*value) {
                ++yes;
            }
        };
        tally(triplet.exact_off, exact_off, exact_off_n);
        tally(triplet.exact_sham, exact_sham, exact_sham_n);
        tally(triplet.exact_on, exact_on, exact_on_n);
        tally(triplet.task_off, task_off, task_off_n);
        tally(triplet.task_sham, task_sham, task_sham_n);
        tally(triplet.task_on, task_on, task_on_n);
        exact_rows.push_back({
            {"goal_id", goal_id},
            {"exact_off", optionalBool(triplet.exact_off)},
            {"exact_sham", optionalBool(triplet.exact_sham)},
            {"exact_on", optionalBool(triplet.exact_on)},
        });
        task_rows.push_back({
            {"goal_id", goal_id},
            {"task_off", optionalBool(triplet.task_off)},
            {"task_sham", optionalBool(triplet.task_sham)},
            {"task_on", optionalBool(triplet.task_on)},
        });
    }

    report.complete_triplets = static_cast<int>(lifts.size());
    report.triplet_minimum_met = report.complete_triplets >= kMinCompleteTriplets;
    report.incomplete = !report.triplet_minimum_met;
    if (!lifts.empty()) {
        report.mean_coverage_lift = mean(lifts);
        report.mean_coverage_on_minus_off = mean(on_off);
        report.mean_coverage_on_minus_sham = mean(on_sham);
        report.mean_scr_lift = mean(scr_lifts);
        report.mean_control_coverage = mean(controls);
        report.mean_wrapper_lift = mean(wrappers);
        report.ceiling_hit = atLeast(*report.mean_control_coverage, kCoverageCeiling);
        report.harm_mark = atMost(*report.mean_coverage_lift, -kCoverageLiftMark);
        report.wrapper_mark = atLeast(*report.mean_wrapper_lift, kCoverageLiftMark);
        report.meaningful_effect_mark = report.triplet_minimum_met && !report.ceiling_hit
            && atLeast(*report.mean_coverage_lift, kCoverageLiftMark);
    }

    if (report.incomplete) {
        report.interpretation = "incomplete";
    } else if (report.ceiling_hit) {
        report.interpretation = "benefit_not_assessable_ceiling";
    } else if (report.harm_mark) {
        report.interpretation = "harm_mark";
    } else if (report.meaningful_effect_mark) {
        report.interpretation = "coverage_lift_mark";
    } else {
        report.interpretation = "no_preregistered_mark";
    }

    auto rate = [&](const std::map<std::string, int>& counts) {
        nlohmann::json out = nlohmann::json::object();
        for (const auto& [arm, n] : arm_n) {
            out[arm] = n == 0 ? 0.0 : static_cast<double>(counts.at(arm)) / static_cast<double>(n);
        }
        return out;
    };

    report.tables = {
        {"delivery_and_isolation", {
            {"delivery_failure_rate_by_arm", rate(delivery)},
            {"isolation_breach_count_by_arm", isolation},
        }},
        {"parse_rates_by_arm", rate(parse_fail)},
        {"fallback_rates_by_arm", rate(fallback)},
        {"pattern_coverage", {
            {"complete_triplets", coverage_rows},
            {"mean_coverage_lift", optionalNumber(report.mean_coverage_lift)},
            {"mean_on_minus_off", optionalNumber(report.mean_coverage_on_minus_off)},
            {"mean_on_minus_sham", optionalNumber(report.mean_coverage_on_minus_sham)},
        }},
        {"lcs_scr", {
            {"complete_triplets", scr_rows},
            {"mean_scr_lift", optionalNumber(report.mean_scr_lift)},
        }},
        {"exact_sequence_match", {
            {"complete_triplets", exact_rows},
            {"rate_off", exact_off_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(exact_off) / exact_off_n)},
            {"rate_sham", exact_sham_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(exact_sham) / exact_sham_n)},
            {"rate_on", exact_on_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(exact_on) / exact_on_n)},
        }},
        {"task_performance", {
            {"complete_triplets", task_rows},
            {"rate_off", task_off_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(task_off) / task_off_n)},
            {"rate_sham", task_sham_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(task_sham) / task_sham_n)},
            {"rate_on", task_on_n == 0 ? nlohmann::json(nullptr)
                : nlohmann::json(static_cast<double>(task_on) / task_on_n)},
        }},
        {"incomplete_cases", incomplete_cases},
        {"failed_triplets", failed_triplets},
        {"incomplete_rate_by_arm", rate(incomplete)},
    };
    return report;
}

inline bool c6SummaryOmitsScr(const nlohmann::json& summary) {
    const std::string dumped = summary.dump();
    if (dumped.find("\"scr\"") != std::string::npos) {
        return false;
    }
    if (summary.contains("categories") && summary["categories"].contains("planning")
        && summary["categories"]["planning"].contains("scr")) {
        return false;
    }
    return true;
}

}  // namespace E3
}  // namespace Thoth
