/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — F.4.3 read-only lifecycle assembly and --inspect-lifecycle tests
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "cognitive_metrics.h"
#include "embedding_call_log.h"
#include "file_handler.h"
#include "generation_call_log.h"
#include "json.hpp"
#include "lifecycle_assembly.h"
#include "lifecycle_observation.h"
#include "plan.h"
#include "sqlite_memory_repository.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Repo = Thoth::MemoryRepository;
namespace LA = Thoth::LifecycleAssembly;

namespace {

int g_failures = 0;
fs::path g_root;
fs::path g_tmp;

void expect(bool cond, const std::string& name) {
    if (!cond) {
        std::cerr << "FAIL: " << name << "\n";
        ++g_failures;
    } else {
        std::cout << "PASS: " << name << "\n";
    }
}

void writeFile(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

void appendRow(const fs::path& path, const Json& row) {
    std::ofstream(path, std::ios::app) << row.dump() << "\n";
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct Case {
    fs::path root, workspace, logs, db;
};

void point(const Case& c) {
    setenv("THOTH_WORKSPACE_PATH", c.workspace.c_str(), 1);
    setenv("THOTH_LOGS_PATH", c.logs.c_str(), 1);
}

Case makeCase(const std::string& name, bool create = true) {
    Case c;
    c.root = g_root / name;
    c.workspace = c.root / "ws";
    c.logs = c.root / "logs";
    c.db = c.workspace / "memory.db";
    if (create) {
        fs::create_directories(c.workspace);
        fs::create_directories(c.logs);
        { Thoth::SQLiteMemoryRepository repo(c.db.string()); }
        for (const char* f : {"cognitive_metrics.jsonl", "generation_calls.jsonl",
                              "embedding_calls.jsonl"}) {
            writeFile(c.logs / f, "");
        }
    }
    point(c);
    return c;
}

Json link(const std::string& pred) {
    return {{"predecessor_plan_id", pred}, {"predecessor_trajectory_id", "traj-" + pred}};
}

Json axis(const std::string& polarity) {
    return {{"status", "evaluated"}, {"polarity", polarity}, {"confidence", "medium"},
            {"verified", false}};
}

Json trajectory(const std::string& plan, const std::string& pred = "") {
    Json capture = pred.empty() ? Json::object() : link(pred);
    capture["evaluation"] = {{"outcome_quality", axis("positive")},
                             {"learning_value", axis("mixed")},
                             {"goal_satisfaction", axis("negative")},
                             {"history", Json::array()}};
    return {{"trajectory_id", "traj-" + plan},
            {"plan_initial", {{"plan_id", plan}}},
            {"steps", Json::array({{{"step_id", "r"},
                                    {"type", static_cast<int>(StepType::RETRIEVAL)},
                                    {"error", ""},
                                    {"result", {{"retrieved_chunk_count", 3}}}}})},
            {"final_status", static_cast<int>(PlanStatus::COMPLETED)},
            {"success_score", 1.0},
            {"capture", capture}};
}

Repo::CognateTrajectoryRecord trajRow(const std::string& id, const std::string& text,
                                      int64_t at = 1) {
    Repo::CognateTrajectoryRecord r{};
    r.trajectory_id = id;
    r.goal = "goal";
    r.trajectory_json = text;
    r.success_score = 1.0f;
    r.created_at = at;
    return r;
}

void addTraj(const Case& c, const std::string& plan, const std::string& pred = "",
             int64_t at = 1) {
    Thoth::SQLiteMemoryRepository repo(c.db.string());
    if (!repo.saveTrajectory(trajRow("traj-" + plan, trajectory(plan, pred).dump(), at))) {
        expect(false, "fixture trajectory " + plan);
    }
}

void addRawTraj(const Case& c, const std::string& id, const std::string& text) {
    Thoth::SQLiteMemoryRepository repo(c.db.string());
    repo.saveTrajectory(trajRow(id, text));
}

void addPlan(const Case& c, const std::string& plan, const std::string& text) {
    Repo::CognatePlanRecord r{};
    r.plan_id = plan;
    r.goal = "goal";
    r.plan_json = text;
    r.created_at = 1;
    r.updated_at = 1;
    Thoth::SQLiteMemoryRepository repo(c.db.string());
    if (!repo.saveCognatePlan(r)) expect(false, "fixture plan " + plan);
}

void addPlanLink(const Case& c, const std::string& plan, const std::string& pred) {
    addPlan(c, plan, Json{{"plan_id", plan}, {"experience_capture", link(pred)}}.dump());
}

void addCheckpoint(const Case& c, const std::string& plan, const std::string& pred,
                   int64_t at = 1) {
    Repo::ActivePlanRecord r{};
    r.plan_id = plan;
    r.session_id = "shared-session";
    r.goal = "goal";
    r.steps_json = Json{{"plan_id", plan}, {"working_trajectory", trajectory(plan, pred)}}.dump();
    r.controller_state = "IDLE";
    r.created_at_ms = at;
    r.updated_at_ms = at;
    Thoth::SQLiteMemoryRepository repo(c.db.string());
    if (!repo.storeActivePlan(r)) expect(false, "fixture checkpoint " + plan);
}

void addGen(const Case& c, const std::string& plan, const std::string& id) {
    Json row = {{"event", "GENERATION_CALL"}, {"generation_id", id}, {"call_type", "plan"},
                {"provider_ok", true}, {"provider_usage", "reported"}, {"total_tokens", 10}};
    if (!plan.empty()) row["plan_id"] = plan;
    appendRow(c.logs / "generation_calls.jsonl", row);
}

void addEmbed(const Case& c, const std::string& plan, const std::string& id) {
    Json row = {{"event", "EMBEDDING_REQUEST"}, {"request_id", id}, {"input_count", 1},
                {"provider_ok", true}, {"output_usable", true}, {"fallback_used", false},
                {"elapsed_ms", 5}};
    if (!plan.empty()) row["plan_id"] = plan;
    appendRow(c.logs / "embedding_calls.jsonl", row);
}

void addMetrics(const Case& c, const std::string& plan) {
    appendRow(c.logs / "cognitive_metrics.jsonl",
              {{"event", "GOAL_COGNITIVE_METRICS"}, {"metrics_id", plan}, {"plan_id", plan},
               {"outcome", "completed"}, {"final_success_score", 1.0},
               {"retrieved_chunk_count", 3}, {"total_tokens", 100}, {"metrics_partial", false}});
}

using Seal = std::map<std::string, std::string>;

Seal seal(const fs::path& root) {
    Seal out;
    auto one = [&](const fs::path& p) {
        struct stat st {};
        lstat(p.c_str(), &st);
        std::string v = std::to_string(st.st_mtim.tv_sec) + "." + std::to_string(st.st_mtim.tv_nsec)
            + ":" + std::to_string(st.st_mode);
        if (S_ISREG(st.st_mode)) v += ":" + Thoth::sha256Hex(readFile(p));
        out[p.string()] = v;
    };
    one(root);
    for (const auto& e : fs::recursive_directory_iterator(root)) one(e.path());
    return out;
}

bool tmpClean() { return fs::is_empty(g_tmp); }

/** Every in-process inspection also checks source immutability and cleanup. */
LA::Inspection inspect(const Case& c, const std::string& id) {
    point(c);
    const Seal before = seal(c.root);
    auto r = LA::inspectLifecycle(id);
    if (seal(c.root) != before) expect(false, "source changed inspecting " + id);
    if (!tmpClean()) expect(false, "temporary directory left after " + id);
    return r;
}

std::vector<std::string> attemptIds(const Json& doc) {
    std::vector<std::string> ids;
    for (const auto& a : doc["attempts"]) ids.push_back(a["plan_id"]);
    return ids;
}

bool has(const Json& list, const std::string& v) {
    for (const auto& e : list) if (e == v) return true;
    return false;
}

bool hasIssue(const Json& doc, const std::string& source, const std::string& issue) {
    for (const auto& e : doc["inspection_flags"]["source_issues"]) {
        if (e["source"] == source && e["issue"] == issue) return true;
    }
    return false;
}

std::string state(const Json& o) { return o.value("state", ""); }

void testSelection() {
    Case c = makeCase("selection");
    addTraj(c, "z-root", "", 1);
    addTraj(c, "m-mid", "z-root", 2);
    addTraj(c, "a-end", "m-mid", 3);
    addTraj(c, "other", "", 4);
    addGen(c, "z-root", "g1");
    addGen(c, "", "g2");
    addEmbed(c, "", "e1");
    addMetrics(c, "a-end");
    appendRow(c.workspace / "grag_benchmark.jsonl",
              {{"diagnostics", {{"plan_id", "diag-only"}, {"chunks_retrieved", 30}}}});
    const std::vector<std::string> chain = {"z-root", "m-mid", "a-end"};
    for (const char* id : {"z-root", "a-end", "traj-m-mid"}) {
        auto r = inspect(c, id);
        expect(r.exit_code == 0 && r.document["status"] == "found"
                   && attemptIds(r.document) == chain,
               std::string("select: chain order from ") + id);
    }
    const Json doc = inspect(c, "z-root").document;
    expect(doc["sources"]["trajectories"]["availability"] == "available"
               && doc["sources"]["trajectories"]["expected_rows"] == 4,
           "select: trajectory source available");
    expect(doc["sources"]["retrieval_diagnostics"]["availability"] == "not_provided"
               && doc["sources"]["retrieval_diagnostics"].contains("reason")
               && doc["inspection_flags"]["retrieval_diagnostics_excluded"]["excluded"] == true,
           "select: retrieval diagnostics excluded with reason");
    expect(inspect(c, "diag-only").exit_code == 2, "select: diagnostics create no attempt");
    expect(doc["unowned_scope"] == "whole_log"
               && doc["unowned_generation_calls"]["observed_call_count"]["value"] == 1
               && doc["unowned_embedding_requests"]["observed_request_count"]["value"] == 1,
           "select: unowned buckets cover the whole log");
    expect(doc["inspection_flags"]["source_issues"].empty(), "select: no source issues");
    expect(inspect(c, "absent").exit_code == 2, "select: unknown id is not_found");

    // Qualifications match the plain projection.
    const auto paths = LA::resolveInspectionPaths();
    auto plain = Thoth::LifecycleObservation::loadSourcesReadOnly(
        paths.cognitive_metrics, paths.generation_calls, "",
        {trajectory("z-root"), trajectory("m-mid", "z-root"), trajectory("a-end", "m-mid")},
        paths.embedding_calls);
    const Json base = Thoth::LifecycleObservation::project(plain);
    Json life = doc["lifecycle"];
    life.erase("lineage_issues");
    life.erase("member_plan_ids");
    expect(life == base["lifecycles"][0], "select: lifecycle qualifications unchanged");
    expect(life.contains("verified_satisfaction") && life.contains("verification_status")
               && life.contains("goal_progress") && life.contains("information_requirements")
               && life.contains("assessment_classification"),
           "select: inspection lifecycle carries F.5.1 fields");
    expect(life.contains("information_acquisition") && life.contains("information_delivery")
               && life.contains("information_omission") && life.contains("operation_records")
               && life.contains("semantic_reliance") && life.contains("actual_contribution"),
           "select: inspection lifecycle carries F.5.2 fields");
    expect(life.contains("correction_relationships")
               && life["correction_relationships"].value("terminal_attempt_only", true) == false
               && life["correction_relationships"].value("aggregate_correction_counts", true) == false
               && life["correction_relationships"].contains("attempts")
               && doc["attempts"][0].contains("correction_assessment")
               && doc["attempts"][0].contains("correction_initiation")
               && doc["attempts"][0].contains("correction_action_completion")
               && doc["attempts"][0].contains("substantive_change")
               && doc["attempts"][0].contains("verified_problem_resolution"),
           "select: inspection lifecycle carries F.5.3 correction relationships");
    expect(life.contains("intermediate_reasoning_observations")
               && life["intermediate_reasoning_observations"].value("terminal_attempt_only", true)
                      == false
               && life["intermediate_reasoning_observations"].value("aggregate_counts", true) == false
               && doc["attempts"][0].contains("generated_reasoning")
               && doc["attempts"][0].contains("intermediate_conclusion_delivery")
               && doc["attempts"][0].contains("checkpoint_assessment")
               && doc["attempts"][0].contains("verified_reasoning_correctness")
               && doc["attempts"][0]["generated_reasoning"].value(
                      "meaningful_or_correct_reasoning", true)
                      == false,
           "select: inspection lifecycle carries F.5.4 intermediate reasoning observations");
    expect(doc["measurement_limitations"] == base["measurement_limitations"],
           "select: limitations unchanged");
    for (Json a : base["attempts"]) {
        for (Json b : doc["attempts"]) {
            if (a["plan_id"] != b["plan_id"]) continue;
            b.erase("record_origin");
            expect(a == b, "select: attempt unchanged " + a["plan_id"].get<std::string>());
        }
    }
}

void testBranchesAndCycles() {
    Case c = makeCase("branches");
    addTraj(c, "root");
    addTraj(c, "b2", "root");
    addTraj(c, "b1", "root");
    addTraj(c, "b1x", "b1");
    addTraj(c, "c2", "c1");
    addTraj(c, "c1", "c2");
    addTraj(c, "d2", "d1");
    addTraj(c, "d1", "d2");
    addTraj(c, "d0", "d2");
    auto r = inspect(c, "b2");
    expect(attemptIds(r.document) == std::vector<std::string>{"root", "b1", "b1x", "b2"}
               && r.document["lifecycle"]["lineage_issue"] == "ambiguous_successors",
           "branches: all branches in stable order");
    for (const char* id : {"c1", "c2"}) {
        auto y = inspect(c, id);
        expect(y.exit_code == 0 && y.document["lifecycle"]["root_plan_id"] == "c1"
                   && y.document["lifecycle"]["lineage_issue"] == "cycle"
                   && y.document["attempts"].size() == 2,
               std::string("cycle: one stable lifecycle from ") + id);
    }
    for (const char* id : {"d0", "d1", "d2"}) {
        auto y = inspect(c, id);
        expect(y.exit_code == 0 && y.document["lifecycle"]["root_plan_id"] == "d1"
                   && y.document["lifecycle"]["lineage_complete"] == false
                   && y.document["attempts"].size() == 3,
               std::string("cycle: branch into a cycle joins it from ") + id);
    }
}

void testWal() {
    Case c = makeCase("wal");
    const fs::path scratch = g_root / "wal-scratch";
    fs::create_directories(scratch);
    {
        Thoth::SQLiteMemoryRepository repo((scratch / "memory.db").string());
        repo.saveTrajectory(trajRow("traj-w", trajectory("w").dump()));
        for (const char* suffix : {"", "-wal", "-shm"}) {
            const std::string from = (scratch / "memory.db").string() + suffix;
            if (fs::exists(from)) {
                fs::copy_file(from, c.db.string() + suffix, fs::copy_options::overwrite_existing);
            }
        }
    }
    expect(fs::exists(c.db.string() + "-wal") && fs::file_size(c.db.string() + "-wal") > 0,
           "wal: fixture has a WAL");
    expect(readFile(c.db).find("traj-w") == std::string::npos, "wal: row is not in main file");
    expect(inspect(c, "w").exit_code == 0, "wal: WAL-only trajectory found");
}

void testBadSources() {
    Case c = makeCase("bad");
    fs::remove(c.db);
    addGen(c, "logged", "g1");
    auto r = inspect(c, "absent");
    expect(r.exit_code == 3 && r.document["status"] == "indeterminate"
               && hasIssue(r.document, "trajectories", "unavailable"),
           "missing db: indeterminate");
    r = inspect(c, "logged");
    expect(r.exit_code == 0
               && r.document["lifecycle"]["lineage_issue"] == "trajectory_source_unavailable"
               && has(r.document["inspection_flags"]["log_only_attempts"], "logged"),
           "missing db: log-only attempt flagged with incomplete lineage");

    writeFile(c.db, std::string(8192, 'x'));
    r = inspect(c, "absent");
    expect(r.exit_code == 3 && !r.document["sources"]["trajectories"]["error"].get<std::string>().empty(),
           "corrupt db: indeterminate and cleaned up");

    Case m = makeCase("malformed");
    addTraj(m, "ok");
    addMetrics(m, "ok");
    addRawTraj(m, "traj-bad", "{not json");
    addRawTraj(m, "traj-noid", "{}");
    addPlan(m, "broken-plan", "nope");
    r = inspect(m, "ok");
    expect(r.exit_code == 0
               && r.document["lifecycle"]["lineage_issue"] == "trajectory_source_incomplete"
               && state(r.document["lifecycle"]["retrieved_chunk_count"]) == "unmeasured"
               && hasIssue(r.document, "trajectories", "malformed_rows")
               && hasIssue(r.document, "trajectories", "rows_missing_plan_id")
               && hasIssue(r.document, "plans", "malformed_rows"),
           "malformed rows: incomplete lineage and flags");
    expect(inspect(m, "absent").exit_code == 3, "malformed rows: absent id indeterminate");

    LA::MemoryRecords records;
    records.available = true;
    records.expected_trajectories = 2;
    records.trajectories.push_back(trajRow("traj-ok", trajectory("ok").dump()));
    r = LA::inspectLifecycleRecords("ok", LA::resolveInspectionPaths(), records);
    expect(r.document["lifecycle"]["lineage_complete"] == false
               && hasIssue(r.document, "trajectories", "row_count_mismatch"),
           "short read: incomplete lineage");
    expect(LA::inspectLifecycleRecords("absent", LA::resolveInspectionPaths(), records).exit_code
               == 3,
           "short read: absent id indeterminate");

    Case l = makeCase("logs");
    addTraj(l, "ok");
    fs::remove(l.logs / "cognitive_metrics.jsonl");
    fs::remove(l.logs / "embedding_calls.jsonl");
    fs::create_directory(l.logs / "embedding_calls.jsonl");
    writeFile(l.logs / "generation_calls.jsonl", "garbage\n");
    r = inspect(l, "ok");
    expect(r.exit_code == 0 && hasIssue(r.document, "cognitive_metrics", "unavailable")
               && hasIssue(r.document, "embedding_calls", "unavailable")
               && hasIssue(r.document, "generation_calls", "malformed_rows")
               && r.document["sources"]["embedding_calls"]["path"]
                      == (l.logs / "embedding_calls.jsonl").string(),
           "logs: missing, non-regular, and malformed logs flagged");
    expect(r.document["lifecycle"]["lineage_complete"] == true,
           "logs: log problems do not affect lineage");
}

void testUnrecorded() {
    Case c = makeCase("unrecorded");
    addTraj(c, "p1");
    addMetrics(c, "p1");
    addPlanLink(c, "s1", "p1");
    addTraj(c, "p2");
    addPlan(c, "s2", Json{{"plan_id", "s2"}}.dump()); // revised: link dropped
    addCheckpoint(c, "s2", "p2", 1);
    addCheckpoint(c, "newer", "", 9); // newer checkpoint in the same session
    addGen(c, "s2", "g1");
    addMetrics(c, "s2");
    addTraj(c, "p3");
    addPlanLink(c, "s3", "p3");
    addCheckpoint(c, "s3", "p3");
    addTraj(c, "p4");
    addTraj(c, "s4", "p4");
    addPlanLink(c, "s4", "p4");
    addTraj(c, "p5");
    addPlanLink(c, "s5a", "p5");
    addPlanLink(c, "s5b", "p5");
    addPlan(c, "plain", Json{{"plan_id", "plain"}}.dump());

    for (const char* n : {"1", "2", "3"}) {
        const std::string p = std::string("p") + n, s = std::string("s") + n;
        auto r = inspect(c, s);
        const Json& life = r.document["lifecycle"];
        expect(r.exit_code == 0 && attemptIds(r.document) == std::vector<std::string>{p, s}
                   && life["lineage_issue"] == "successor_trajectory_missing"
                   && life["lineage_complete"] == false,
               "unrecorded " + s + ": attached with incomplete lineage");
        expect(state(life["execution_success"]) == "unmeasured"
                   && state(life["objective_satisfaction"]) == "unmeasured"
                   && state(life["learning_value"]) == "unmeasured"
                   && state(life["verified_satisfaction"]) == "unmeasured"
                   && state(life["goal_progress"]) == "unmeasured"
                   && state(life["information_requirements"]) == "unmeasured"
                   && state(life["assessment_classification"]) == "unmeasured"
                   && state(life["information_acquisition"]) == "unmeasured"
                   && state(life["information_delivery"]) == "unmeasured"
                   && state(life["information_omission"]) == "unmeasured"
                   && state(life["operation_records"]) == "unmeasured"
                   && state(life["retrieved_chunk_count"]) == "unmeasured",
               "unrecorded " + s + ": lifecycle judgments and totals withheld");
        expect(life.contains("correction_relationships")
                   && life["correction_relationships"].value("predecessor_observations_preserved",
                                                             false)
                   && life["correction_relationships"]["attempts"].size() >= 1
                   && life["correction_relationships"]["attempts"][0]["plan_id"] == p,
               "unrecorded " + s + ": predecessor correction observations preserved");
        expect(life.contains("intermediate_reasoning_observations")
                   && life["intermediate_reasoning_observations"].value(
                          "predecessor_observations_preserved", false)
                   && life["intermediate_reasoning_observations"]["attempts"].size() >= 1
                   && life["intermediate_reasoning_observations"]["attempts"][0]["plan_id"] == p,
               "unrecorded " + s + ": predecessor reasoning observations preserved");
        const Json& a = r.document["attempts"][1];
        expect(a["record_origin"] == "unrecorded_successor" && a["joins"]["trajectory"] == false
                   && a["predecessor_plan_id"] == p
                   && has(r.document["inspection_flags"]["unrecorded_successors"], s)
                   && state(r.document["attempts"][0]["execution_success"]) == "measured",
               "unrecorded " + s + ": attempt has no trajectory");
    }
    auto r = inspect(c, "s2");
    expect(state(r.document["attempts"][1]["retrieval_delivery"]["retrieved_chunk_count"])
               == "unmeasured",
           "unrecorded: successor metrics are not treated as attempt-local");
    expect(inspect(c, "s4").document["lifecycle"]["lineage_complete"] == true,
           "unrecorded: recorded successors ignore plan links");
    r = inspect(c, "p5");
    expect(r.document["lifecycle"]["lineage_issue"] == "ambiguous_successors"
               && has(r.document["lifecycle"]["lineage_issues"], "successor_trajectory_missing")
               && state(r.document["lifecycle"]["execution_success"]) == "unmeasured",
           "unrecorded: existing issue keeps precedence");
    expect(inspect(c, "plain").exit_code == 2, "unrecorded: unlinked plan is not an attempt");
}

void testConflict() {
    Case c = makeCase("conflict");
    addTraj(c, "a");
    addTraj(c, "b");
    addMetrics(c, "a");
    addPlanLink(c, "s", "a");
    addCheckpoint(c, "s", "b");
    for (const char* id : {"a", "b", "s"}) {
        auto r = inspect(c, id);
        const Json& life = r.document["lifecycle"];
        expect(r.exit_code == 0 && attemptIds(r.document) == std::vector<std::string>{id}
                   && life["lineage_complete"] == false
                   && life["lineage_issue"] == "conflicting_predecessor_links"
                   && state(life["retrieved_chunk_count"]) == "unmeasured"
                   && state(life["execution_success"]) == "unmeasured"
                   && state(life["verified_satisfaction"]) == "unmeasured"
                   && state(life["information_omission"]) == "unmeasured"
                   && r.document["inspection_flags"]["predecessor_link_conflicts"].size() == 1
                   && life["predecessor_link_conflicts"][0]["predecessor_links"].size() == 2,
               std::string("conflict: ") + id + " incomplete and unattached");
    }
    expect(inspect(c, "s").document["attempts"][0]["predecessor_plan_id"] == "",
           "conflict: no predecessor chosen");

    addTraj(c, "d");
    addPlanLink(c, "t", "d");
    Repo::ActivePlanRecord row{};
    row.plan_id = "t";
    row.session_id = "x";
    row.steps_json = Json{{"working_trajectory",
                           {{"capture", {{"predecessor_plan_id", "d"},
                                         {"predecessor_trajectory_id", "traj-other"}}}}}}.dump();
    { Thoth::SQLiteMemoryRepository repo(c.db.string()); repo.storeActivePlan(row); }
    expect(inspect(c, "d").document["lifecycle"]["lineage_issue"] == "conflicting_predecessor_links",
           "conflict: differing trajectory ids conflict");
}

void testPaths() {
    Case c = makeCase("absent", false);
    auto r = LA::inspectLifecycle("x");
    expect(r.exit_code == 3 && !fs::exists(c.root) && tmpClean(),
           "paths: missing directories are not created");

    Case d = makeCase("paths");
    addTraj(d, "ok");
    FileHandler fh;
    expect(fh.resolveAgentWorkspacePath("f") == fh.getAgentWorkspacePath("f")
               && fh.resolveLogsPath("f") == fh.getLogsPath("f")
               && Thoth::CognitiveMetricsLogger::resolveLogFilePathReadOnly()
                      == Thoth::CognitiveMetricsLogger::resolveLogFilePath()
               && Thoth::GenerationCallLog::logFilePathReadOnly()
                      == Thoth::GenerationCallLog::logFilePath()
               && Thoth::EmbeddingCallLog::logFilePathReadOnly()
                      == Thoth::EmbeddingCallLog::logFilePath(),
           "paths: read-only resolvers match");
    setenv("THOTH_GENERATION_CALLS_LOG", "/override/g.jsonl", 1);
    setenv("THOTH_EMBEDDING_CALLS_LOG", "/override/e.jsonl", 1);
    setenv("THOTH_COGNITIVE_METRICS_LOG", "/override/m.jsonl", 1);
    auto p = LA::resolveInspectionPaths();
    expect(p.generation_calls == "/override/g.jsonl" && p.embedding_calls == "/override/e.jsonl"
               && p.cognitive_metrics == "/override/m.jsonl",
           "paths: overrides honored");
    for (const char* k : {"THOTH_GENERATION_CALLS_LOG", "THOTH_EMBEDDING_CALLS_LOG",
                          "THOTH_COGNITIVE_METRICS_LOG"}) {
        unsetenv(k);
    }

    for (const fs::path& inside : {d.workspace, d.logs}) {
        const Seal before = seal(d.root);
        setenv("TMPDIR", inside.c_str(), 1);
        r = LA::inspectLifecycle("ok");
        setenv("TMPDIR", g_tmp.c_str(), 1);
        expect(r.exit_code == 3 && seal(d.root) == before
                   && r.document["sources"]["trajectories"]["error"].get<std::string>().find(
                          "inside the workspace") != std::string::npos,
               "paths: temporary directory inside source refused");
    }
}

struct Child {
    int code = -1;
    std::string out, err;
};

Child runEngine(const std::string& binary, const std::vector<std::string>& args) {
    const fs::path out = g_root / "child.out", err = g_root / "child.err";
    std::vector<char*> argv{const_cast<char*>(binary.c_str())};
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        const int o = open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        const int e = open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        const int i = open("/dev/null", O_RDONLY);
        dup2(i, 0);
        dup2(o, 1);
        dup2(e, 2);
        execv(binary.c_str(), argv.data());
        _exit(127);
    }
    Child child;
    int status = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (waitpid(pid, &status, WNOHANG) == 0) {
        if (std::chrono::steady_clock::now() > deadline) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            break;
        }
        usleep(5000);
    }
    if (WIFEXITED(status)) child.code = WEXITSTATUS(status);
    child.out = readFile(out);
    child.err = readFile(err);
    return child;
}

void testCli(const std::string& binary) {
    const int listener = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(addr);
    const bool bound = bind(listener, reinterpret_cast<sockaddr*>(&addr), len) == 0
        && listen(listener, 8) == 0
        && getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len) == 0;
    expect(bound, "cli: listener ready");
    const std::string url = "http://127.0.0.1:" + std::to_string(ntohs(addr.sin_port));
    setenv("THOTH_INFERENCE_BACKEND", "llama_cpp", 1);
    setenv("THOTH_INFERENCE_BASE_URL", url.c_str(), 1);
    setenv("THOTH_EMBED_BASE_URL", url.c_str(), 1);
    setenv("THOTH_ENV_PATH", (g_root / "no.env").c_str(), 1);

    Case c = makeCase("cli");
    addTraj(c, "ok");
    addGen(c, "ok", "g1");
    const Seal before = seal(c.root);
    auto parse = [](const Child& ch) { return Json::parse(ch.out, nullptr, false); };

    Child ch = runEngine(binary, {"--inspect-lifecycle", "traj-ok"});
    Json doc = parse(ch);
    expect(ch.code == 0 && doc.is_object() && doc["status"] == "found", "cli: found exits 0");
    ch = runEngine(binary, {"--inspect-lifecycle", "absent"});
    doc = parse(ch);
    expect(ch.code == 2 && doc.is_object() && doc["status"] == "not_found",
           "cli: not_found exits 2");
    ch = runEngine(binary, {"--inspect-lifecycle", std::string("bad\xff\xfe")});
    doc = parse(ch);
    expect(ch.code == 2 && doc.is_object()
               && doc["requested_id"].get<std::string>().find("\xef\xbf\xbd") != std::string::npos,
           "cli: invalid UTF-8 replaced");
    for (const auto& args : std::vector<std::vector<std::string>>{
             {"--inspect-lifecycle"},
             {"--inspect-lifecycle", ""},
             {"--inspect-lifecycle", "ok", "--serve"},
             {"--execute", "hi", "--inspect-lifecycle", "ok"},
             {"--inspect-lifecycle", "ok", "--index-directory", "."},
             {"--inspect-lifecycle", "ok", "--inspect-lifecycle", "ok"}}) {
        ch = runEngine(binary, args);
        expect(ch.code == 1 && ch.out.empty() && !ch.err.empty(),
               "cli: usage error exits 1 (" + std::to_string(args.size()) + " " + args.back() + ")");
    }
    expect(seal(c.root) == before, "cli: sources unchanged");

    Case missing = makeCase("cli-absent", false);
    ch = runEngine(binary, {"--inspect-lifecycle", "ok"});
    doc = parse(ch);
    expect(ch.code == 3 && doc.is_object() && doc["status"] == "indeterminate"
               && !fs::exists(missing.root),
           "cli: indeterminate exits 3 without creating directories");
    expect(tmpClean(), "cli: temporary directory removed");

    pollfd fd{listener, POLLIN, 0};
    expect(poll(&fd, 1, 100) == 0, "cli: no inference connections");
    close(listener);
}

} // namespace

int main(int argc, char** argv) {
    const char* workspace = std::getenv("THOTH_WORKSPACE_PATH");
    if (!workspace || argc < 2) {
        std::cerr << "run through ctest: needs isolated THOTH_WORKSPACE_PATH and engine path\n";
        return 1;
    }
    for (const char* k : {"THOTH_GENERATION_CALLS_LOG", "THOTH_EMBEDDING_CALLS_LOG",
                          "THOTH_COGNITIVE_METRICS_LOG"}) {
        unsetenv(k);
    }
    g_root = fs::canonical(workspace) / "cases";
    g_tmp = g_root / "tmp";
    fs::remove_all(g_root);
    fs::create_directories(g_tmp);
    setenv("TMPDIR", g_tmp.c_str(), 1);

    try {
        testSelection();
        testBranchesAndCycles();
        testWal();
        testBadSources();
        testUnrecorded();
        testConflict();
        testPaths();
        testCli(argv[1]);
    } catch (const std::exception& ex) {
        expect(false, std::string("unexpected exception: ") + ex.what());
    }
    fs::remove_all(g_root);
    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All lifecycle assembly tests passed\n";
    return 0;
}
