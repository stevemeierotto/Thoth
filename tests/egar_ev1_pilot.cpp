/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — EV-1 experience-value pilot harness.
 * Conditions: C0 empty experience, C1 trajectory-only pool, C2 oracle singleton.
 * Disposable workspaces; trajectory-only snapshots; delivery + isolation audits;
 * LX fixed-evidence engine runner; blind grading packet emission.
 * Does not modify production EGAR thresholds or frozen R3 / Stage 2A artifacts.
 *
 * Default: --self-test (regression / verification; not the experimental pilot).
 * Pilot launch requires --pilot with acquisition library + owner authorization.
 *
 * SYNTH-BUDGET-1: optional --synthesis-num-predict {512|1024|2048} writes workspace
 * config.json (synthesis ceiling only; planner max_tokens stays 512). Does not
 * set THOTH_GENERATION_MAX_TOKENS; engine children clear that override if present.
 *
 * SYNTH-FOOTER-AB-1 (temporary): optional --synthesis-footer-variant {legacy|revised}
 * sets THOTH_SYNTHESIS_FOOTER_VARIANT in the engine child only. Remove this flag and
 * the engine env selector after the footer A/B experiment closes.
 *
 * FIXED-PLAN-1 (experimental): optional --fixed-plan PLAN.json freezes RETRIEVAL→LLM
 * across arms. With --synthesis-trajectory-injection off[,on[,sham]], the pilot sets
 * THOTH_SYNTHESIS_TRAJECTORY_INJECTION per arm, THOTH_MAX_REFLECTIONS=0, and passes the
 * same plan fixture + trajectory snapshot to every arm. Optional --seed-trajectory-ids
 * pins acquisition seeds; identical cleaned eval/seed goals fail closed before inference.
 * Synthesis-arm delivery uses synthesis_trajectory_injection_audit (not planner inject).
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "alp_sha256.h"
#include "config.h"
#include "embedding_engine.h"
#include "experience_provenance.h"
#include "fixed_plan_run.h"
#include "goal_text_utils.h"
#include "grag_scorer.h"
#include "json.hpp"
#include "memory.h"
#include "plan.h"
#include "plan_reuse_config.h"
#include "planner_injection_config.h"
#include "sqlite_memory_repository.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <poll.h>
#include <set>
#include <signal.h>
#include <sstream>
#include <sqlite3.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& name) {
    if (!cond) {
        std::cerr << "EV1 FAIL: " << name << "\n";
        ++g_failures;
    } else {
        std::cout << "EV1 PASS: " << name << "\n";
    }
}

std::string readTextFile(const fs::path& path) {
    std::ifstream in(path);
    if (!in) {
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeTextFile(const fs::path& path, const std::string& body) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << body;
}

/** Allowed SYNTH-BUDGET-1 ceilings (planner max_tokens is never taken from this). */
bool isAllowedSynthesisNumPredict(int value) {
    return value == 512 || value == 1024 || value == 2048;
}

/**
 * Write disposable-workspace config.json so BasicAgentPlugin loads
 * synthesis_num_predict without raising planner max_tokens (stays 512).
 * Minimal keys only — remaining Config fields keep compiled defaults.
 */
void writeWorkspaceSynthesisBudgetConfig(const fs::path& workspace, int synthesis_num_predict) {
    const json j = {{"synthesis_num_predict", synthesis_num_predict},
                    {"max_tokens", 512},
                    {"synth_budget1",
                     {{"protocol", "SYNTH-BUDGET-1"},
                      {"synthesis_num_predict", synthesis_num_predict},
                      {"planner_max_tokens", 512},
                      {"shared_generation_ceiling", "unset"}}}};
    writeTextFile(workspace / "config.json", j.dump(2) + "\n");
}

bool verifyWorkspaceSynthesisBudgetConfig(const fs::path& workspace, int expect_synthesis) {
    Config cfg;
    const fs::path path = workspace / "config.json";
    if (!cfg.loadFromJson(path.string())) {
        return false;
    }
    return cfg.synthesis_num_predict == expect_synthesis && cfg.max_tokens == 512;
}

/** SYNTH-FOOTER-AB-1 temporary — remove with engine env selector after A/B closes. */
bool isAllowedSynthesisFooterVariant(const std::string& value) {
    return value == "legacy" || value == "revised";
}

struct StoreCounts {
    int trajectories = 0;
    int past_plans = 0;
    int strategies = 0;
    int edges = 0;
};

StoreCounts countsOf(Memory& memory) {
    StoreCounts c;
    c.trajectories = static_cast<int>(memory.getAllTrajectories().size());
    c.past_plans = static_cast<int>(memory.getAllPastPlans().size());
    c.strategies = static_cast<int>(memory.getAllStrategies().size());
    if (auto* repo = memory.getSQLiteRepo()) {
        c.edges = static_cast<int>(repo->getAllEdges().size());
    }
    return c;
}

bool isolationTrajectoryOnly(const StoreCounts& c, int expect_traj) {
    return c.trajectories == expect_traj && c.past_plans == 0 && c.strategies == 0 && c.edges == 0;
}

bool isolationEmpty(const StoreCounts& c) {
    return isolationTrajectoryOnly(c, 0);
}

enum class DeliveryStatus {
    Injected,
    NoInject,
    WrongId,
    Unavailable
};

const char* deliveryStatusName(DeliveryStatus s) {
    switch (s) {
        case DeliveryStatus::Injected:
            return "INJECTED";
        case DeliveryStatus::NoInject:
            return "NO_INJECT";
        case DeliveryStatus::WrongId:
            return "WRONG_ID";
        case DeliveryStatus::Unavailable:
            return "UNAVAILABLE";
    }
    return "UNAVAILABLE";
}

DeliveryStatus classifyDelivery(const std::string& condition,
                                const std::string& expected_id,
                                bool injection_event_observed,
                                const std::string& injected_id,
                                bool instrumentation_available) {
    if (!instrumentation_available) {
        return DeliveryStatus::Unavailable;
    }
    if (condition == "C0") {
        return injection_event_observed ? DeliveryStatus::WrongId : DeliveryStatus::NoInject;
    }
    if (!injection_event_observed) {
        return DeliveryStatus::NoInject;
    }
    if (expected_id.empty() || injected_id.empty()) {
        return DeliveryStatus::Unavailable;
    }
    return (injected_id == expected_id) ? DeliveryStatus::Injected : DeliveryStatus::WrongId;
}

/**
 * FIXED-PLAN-1 synthesis delivery: classify from synthesis experience audit, not planner
 * TRAJECTORY_INJECTION. Intentional skips (experience_injected=false with audit) → NO_INJECT;
 * missing audit on on/sham → UNAVAILABLE.
 */
DeliveryStatus classifySynthesisDelivery(const std::string& mode,
                                         bool experience_injected,
                                         bool audit_present,
                                         const std::string& expected_id,
                                         const std::string& selected_id,
                                         bool instrumentation_available) {
    if (!instrumentation_available) {
        return DeliveryStatus::Unavailable;
    }
    if (mode == "off") {
        return experience_injected ? DeliveryStatus::WrongId : DeliveryStatus::NoInject;
    }
    if (mode != "on" && mode != "sham") {
        return DeliveryStatus::Unavailable;
    }
    if (!audit_present) {
        return DeliveryStatus::Unavailable;
    }
    if (!experience_injected) {
        return DeliveryStatus::NoInject;
    }
    if (expected_id.empty() || selected_id.empty()) {
        return DeliveryStatus::Unavailable;
    }
    return (selected_id == expected_id) ? DeliveryStatus::Injected : DeliveryStatus::WrongId;
}

bool synthesisAuditPresent(const json& audit) {
    return audit.is_object() && !audit.empty()
        && (audit.contains("experience_injected") || audit.contains("skip_reason")
            || audit.contains("mode"));
}

std::string cleanedGoalFingerprint(const std::string& goal) {
    return Thoth::sha256Hex(Thoth::cleanGoalForStorage(goal));
}

bool identicalCleanedGoals(const std::string& eval_goal, const std::string& seed_goal) {
    const std::string cleaned_eval = Thoth::cleanGoalForStorage(eval_goal);
    const std::string cleaned_seed = Thoth::cleanGoalForStorage(seed_goal);
    return !cleaned_eval.empty() && cleaned_eval == cleaned_seed;
}

std::vector<std::string> parseCsvList(const std::string& csv) {
    std::vector<std::string> items;
    std::stringstream ss(csv);
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (!item.empty()) {
            items.push_back(item);
        }
    }
    return items;
}

struct Ev1Task {
    std::string task_id;
    std::string eval_goal;
    std::string eval_goal_relpath;
    std::string evidence_relpath;
    std::string oracle_trajectory_id;
    std::vector<std::string> c1_pool_trajectory_ids;
    std::string evidence_bundle;
};

struct Ev1Manifest {
    std::string protocol;
    int repeats = 2;
    std::vector<std::string> conditions;
    std::string default_pilot_root;
    std::string retrieval_config_relpath = "config/retrieval_config.json";
    std::string c1_pool_mode;
    std::vector<Ev1Task> tasks;
};

std::string resolvePilotRoot(const Ev1Manifest& m, const fs::path& override_root) {
    if (!override_root.empty()) {
        return override_root.string();
    }
    if (const char* env = std::getenv("EGAR_PILOT_ROOT")) {
        if (env[0] != '\0') {
            return env;
        }
    }
    return m.default_pilot_root.empty() ? "/home/steve/egar_lx_r3_pilot_v121" : m.default_pilot_root;
}

Ev1Manifest loadManifest(const fs::path& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open manifest " + path.string());
    }
    json root;
    in >> root;
    Ev1Manifest m;
    m.protocol = root.value("protocol", "");
    m.repeats = root.value("repeats", 2);
    m.default_pilot_root = root.value("default_pilot_root", "");
    m.retrieval_config_relpath = root.value("retrieval_config_relpath", "config/retrieval_config.json");
    m.c1_pool_mode = root.value("c1_pool_mode", "");
    if (root.contains("conditions") && root["conditions"].is_array()) {
        for (const auto& c : root["conditions"]) {
            m.conditions.push_back(c.get<std::string>());
        }
    }
    for (const auto& t : root.at("tasks")) {
        Ev1Task task;
        task.task_id = t.at("task_id").get<std::string>();
        task.eval_goal = t.value("eval_goal", "");
        task.eval_goal_relpath = t.value("eval_goal_relpath", "");
        task.evidence_relpath = t.value("evidence_relpath", "");
        task.evidence_bundle = t.value("evidence_bundle", "");
        if (t.contains("oracle_trajectory_id") && !t["oracle_trajectory_id"].is_null()) {
            task.oracle_trajectory_id = t["oracle_trajectory_id"].get<std::string>();
        }
        if (t.contains("c1_pool_trajectory_ids") && t["c1_pool_trajectory_ids"].is_array()) {
            for (const auto& id : t["c1_pool_trajectory_ids"]) {
                if (!id.is_null()) {
                    task.c1_pool_trajectory_ids.push_back(id.get<std::string>());
                }
            }
        }
        m.tasks.push_back(std::move(task));
    }
    return m;
}

std::map<std::string, std::string> loadOracleMap(const fs::path& path) {
    std::map<std::string, std::string> out;
    if (path.empty() || !fs::exists(path)) {
        return out;
    }
    std::ifstream in(path);
    json root;
    in >> root;
    if (!root.contains("oracles") || !root["oracles"].is_object()) {
        throw std::runtime_error("oracle map missing oracles object: " + path.string());
    }
    for (auto it = root["oracles"].begin(); it != root["oracles"].end(); ++it) {
        if (it.value().is_null()) {
            continue;
        }
        const std::string id = it.value().get<std::string>();
        if (!id.empty()) {
            out[it.key()] = id;
        }
    }
    return out;
}

struct RunPlan {
    std::string run_id;
    std::string task_id;
    std::string condition;
    int repeat = 0;
    std::string eval_goal;
    std::string eval_goal_path;
    std::string evidence_path;
    std::string expected_trajectory_id;
    std::vector<std::string> seed_trajectory_ids;
};

std::vector<RunPlan> buildRunMatrix(const Ev1Manifest& m) {
    std::vector<RunPlan> out;
    const auto& conditions =
        m.conditions.empty() ? std::vector<std::string>{"C0", "C1", "C2"} : m.conditions;
    for (const auto& task : m.tasks) {
        for (const auto& cond : conditions) {
            for (int r = 1; r <= m.repeats; ++r) {
                RunPlan plan;
                plan.task_id = task.task_id;
                plan.condition = cond;
                plan.repeat = r;
                plan.eval_goal = task.eval_goal;
                plan.eval_goal_path = task.eval_goal_relpath;
                plan.evidence_path = task.evidence_relpath.empty() ? task.evidence_bundle
                                                                  : task.evidence_relpath;
                plan.run_id = task.task_id + "-" + cond + "-r" + std::to_string(r);
                if (cond == "C0") {
                    plan.expected_trajectory_id.clear();
                } else if (cond == "C1") {
                    plan.expected_trajectory_id = task.oracle_trajectory_id;
                    plan.seed_trajectory_ids = task.c1_pool_trajectory_ids;
                } else if (cond == "C2") {
                    plan.expected_trajectory_id = task.oracle_trajectory_id;
                    plan.seed_trajectory_ids = {task.oracle_trajectory_id};
                }
                out.push_back(std::move(plan));
            }
        }
    }
    return out;
}

Memory::CognateTrajectoryRecord makeTrajectory(const std::string& id,
                                               const std::string& goal,
                                               float success,
                                               const std::vector<float>& embedding,
                                               const std::string& compat_id) {
    Memory::CognateTrajectoryRecord rec;
    rec.trajectory_id = id;
    rec.goal = goal;
    rec.success_score = success;
    rec.embedding = embedding;
    rec.embedding_compat_id = compat_id;
    rec.plan_origin = Thoth::kPlanOriginModel;
    rec.created_at = 1;
    rec.usage_count = 0;
    rec.tier = 0;
    json root;
    root["trajectory_id"] = id;
    root["goal"] = goal;
    root["success_score"] = success;
    root["steps"] = json::array(
        {{{"step_id", "retrieve-context"},
          {"type", 1},
          {"description", "synthetic retrieval"},
          {"error", ""},
          {"result", {{"data", {{"chunks", json::array()}}}}}}});
    rec.trajectory_json = root.dump();
    return rec;
}

void checkpointSqliteFile(const fs::path& db_path) {
    sqlite3* db = nullptr;
    if (sqlite3_open(db_path.string().c_str(), &db) != SQLITE_OK) {
        if (db) {
            sqlite3_close(db);
        }
        return;
    }
    sqlite3_exec(db, "PRAGMA wal_checkpoint(FULL);", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA journal_mode=DELETE;", nullptr, nullptr, nullptr);
    sqlite3_close(db);
    std::error_code ec;
    fs::remove(fs::path(db_path.string() + "-wal"), ec);
    fs::remove(fs::path(db_path.string() + "-shm"), ec);
}

void buildTrajectoryOnlySnapshot(const fs::path& db_path,
                                 const std::vector<Memory::CognateTrajectoryRecord>& rows) {
    if (fs::exists(db_path)) {
        fs::remove(db_path);
    }
    fs::create_directories(db_path.parent_path());
    {
        Config cfg;
        cfg.database_path = db_path.string();
        Memory memory(cfg);
        const auto empty = countsOf(memory);
        if (!isolationEmpty(empty)) {
            throw std::runtime_error("fresh DB not empty before trajectory seed: "
                                     + db_path.string());
        }
        for (const auto& row : rows) {
            if (!Thoth::learningEligibleOrigin(row.plan_origin)) {
                throw std::runtime_error("refusing non-model origin trajectory "
                                         + row.trajectory_id);
            }
            if (row.embedding.empty() || row.embedding_compat_id.empty()) {
                throw std::runtime_error("trajectory missing embedding/compat pin "
                                         + row.trajectory_id);
            }
            if (!memory.saveTrajectory(row)) {
                throw std::runtime_error("saveTrajectory failed for " + row.trajectory_id);
            }
        }
        const auto after = countsOf(memory);
        if (!isolationTrajectoryOnly(after, static_cast<int>(rows.size()))) {
            throw std::runtime_error("trajectory-only isolation violated after seed: "
                                     + db_path.string());
        }
    }
    checkpointSqliteFile(db_path);
}

struct TrajectoryExport {
    Memory::CognateTrajectoryRecord record;
    std::string source_case_id;
    std::string source_frozen_sha256;
};

json trajectoryExportToJson(const TrajectoryExport& exp) {
    json emb = json::array();
    for (float v : exp.record.embedding) {
        emb.push_back(v);
    }
    return json{{"trajectory_id", exp.record.trajectory_id},
                {"goal", exp.record.goal},
                {"success_score", exp.record.success_score},
                {"plan_origin", exp.record.plan_origin},
                {"created_at", exp.record.created_at},
                {"usage_count", exp.record.usage_count},
                {"tier", exp.record.tier},
                {"embedding_compat_id", exp.record.embedding_compat_id},
                {"embedding", emb},
                {"trajectory_json", exp.record.trajectory_json},
                {"source_case_id", exp.source_case_id},
                {"source_frozen_sha256", exp.source_frozen_sha256},
                {"memory_channels_omitted", json::array({"past_plans", "strategies", "graph_edges"})}};
}

TrajectoryExport trajectoryExportFromJson(const json& root) {
    TrajectoryExport exp;
    exp.record.trajectory_id = root.at("trajectory_id").get<std::string>();
    exp.record.goal = root.at("goal").get<std::string>();
    exp.record.success_score = root.at("success_score").get<float>();
    exp.record.plan_origin = root.value("plan_origin", Thoth::kPlanOriginModel);
    exp.record.created_at = root.value("created_at", 0);
    exp.record.usage_count = root.value("usage_count", 0);
    exp.record.tier = root.value("tier", 0);
    exp.record.embedding_compat_id = root.at("embedding_compat_id").get<std::string>();
    exp.record.trajectory_json = root.at("trajectory_json").get<std::string>();
    for (const auto& v : root.at("embedding")) {
        exp.record.embedding.push_back(v.get<float>());
    }
    exp.source_case_id = root.value("source_case_id", "");
    exp.source_frozen_sha256 = root.value("source_frozen_sha256", "");
    return exp;
}

std::map<std::string, TrajectoryExport> loadAcquisitionLibrary(const fs::path& lib_dir) {
    std::map<std::string, TrajectoryExport> out;
    const fs::path index = lib_dir / "index.json";
    if (!fs::exists(index)) {
        throw std::runtime_error("acquisition library missing index.json: " + lib_dir.string());
    }
    std::ifstream in(index);
    json root;
    in >> root;
    for (const auto& row : root.at("trajectories")) {
        const fs::path file = lib_dir / row.at("file").get<std::string>();
        std::ifstream tin(file);
        if (!tin) {
            throw std::runtime_error("cannot open trajectory export " + file.string());
        }
        json body;
        tin >> body;
        auto exp = trajectoryExportFromJson(body);
        out.emplace(exp.record.trajectory_id, std::move(exp));
    }
    return out;
}

std::string matchAcquisitionCase(const std::string& goal,
                                 const std::map<std::string, std::string>& case_goals) {
    const std::string g = [&]() {
        std::string s = goal;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
            s.pop_back();
        }
        return s;
    }();
    for (const auto& kv : case_goals) {
        std::string cg = kv.second;
        while (!cg.empty() && (cg.back() == '\n' || cg.back() == '\r' || cg.back() == ' ')) {
            cg.pop_back();
        }
        if (g == cg) {
            return kv.first;
        }
    }
    return {};
}

std::vector<float> embeddingFromBlobOrJson(const void* blob,
                                           int blob_bytes,
                                           const std::string& trajectory_json) {
    std::vector<float> out;
    if (blob && blob_bytes > 0 && (blob_bytes % static_cast<int>(sizeof(float))) == 0) {
        const int n = blob_bytes / static_cast<int>(sizeof(float));
        out.resize(static_cast<std::size_t>(n));
        std::memcpy(out.data(), blob, static_cast<std::size_t>(blob_bytes));
        return out;
    }
    if (trajectory_json.empty()) {
        return out;
    }
    try {
        const json tj = json::parse(trajectory_json);
        if (tj.contains("embedding") && tj["embedding"].is_array()) {
            for (const auto& v : tj["embedding"]) {
                out.push_back(v.get<float>());
            }
        }
    } catch (...) {
    }
    return out;
}

/**
 * Read-only sqlite export. Does not open frozen DB through Memory (no schema
 * migration / WAL rewrite). Stamps embedding_compat_id for live External-768.
 */
int exportAcquisitionLibrary(const fs::path& frozen_db,
                             const fs::path& acquisition_goals_dir,
                             const fs::path& out_lib,
                             const std::string& compat_pin) {
    if (!fs::is_regular_file(frozen_db)) {
        std::cerr << "egar-ev1-pilot FAIL: frozen db missing: " << frozen_db << "\n";
        return 1;
    }
    if (compat_pin.empty()) {
        std::cerr << "egar-ev1-pilot FAIL: --compat-pin is required for export "
                     "(frozen DBs predate embedding_compat_id)\n";
        return 1;
    }
    fs::create_directories(out_lib);
    const std::string frozen_sha = Thoth::sha256HexFile(frozen_db.string());

    std::map<std::string, std::string> case_goals;
    if (fs::is_directory(acquisition_goals_dir)) {
        for (const auto& ent : fs::directory_iterator(acquisition_goals_dir)) {
            if (!ent.is_regular_file()) {
                continue;
            }
            case_goals[ent.path().stem().string()] = readTextFile(ent.path());
        }
    }

    sqlite3* db = nullptr;
    const std::string uri = std::string("file:") + frozen_db.string() + "?mode=ro";
    if (sqlite3_open_v2(uri.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_URI, nullptr)
        != SQLITE_OK) {
        std::cerr << "egar-ev1-pilot FAIL: cannot open frozen db read-only: "
                  << (db ? sqlite3_errmsg(db) : "null") << "\n";
        if (db) {
            sqlite3_close(db);
        }
        return 1;
    }

    const char* sql =
        "SELECT trajectory_id, goal, trajectory_json, success_score, embedding, "
        "created_at, usage_count, tier, plan_origin FROM trajectories;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        std::cerr << "egar-ev1-pilot FAIL: prepare trajectories: " << sqlite3_errmsg(db) << "\n";
        sqlite3_close(db);
        return 1;
    }

    json index;
    index["protocol"] = "EV-1";
    index["source_frozen_db"] = frozen_db.string();
    index["source_frozen_sha256"] = frozen_sha;
    index["embedding_compat_id"] = compat_pin;
    index["memory_channels_exported"] = json::array({"trajectories"});
    index["memory_channels_omitted"] = json::array({"past_plans", "strategies", "graph_edges"});
    index["trajectories"] = json::array();

    int written = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        TrajectoryExport exp;
        exp.record.trajectory_id =
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        exp.record.goal = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        const unsigned char* tj = sqlite3_column_text(stmt, 2);
        exp.record.trajectory_json = tj ? reinterpret_cast<const char*>(tj) : "";
        exp.record.success_score = static_cast<float>(sqlite3_column_double(stmt, 3));
        const void* blob = sqlite3_column_blob(stmt, 4);
        const int blob_bytes = sqlite3_column_bytes(stmt, 4);
        exp.record.embedding = embeddingFromBlobOrJson(blob, blob_bytes, exp.record.trajectory_json);
        exp.record.created_at = sqlite3_column_int64(stmt, 5);
        exp.record.usage_count = sqlite3_column_int(stmt, 6);
        exp.record.tier = sqlite3_column_int(stmt, 7);
        const unsigned char* origin = sqlite3_column_text(stmt, 8);
        exp.record.plan_origin =
            origin ? reinterpret_cast<const char*>(origin) : Thoth::kPlanOriginModel;

        if (!Thoth::learningEligibleOrigin(exp.record.plan_origin)) {
            std::cerr << "egar-ev1-pilot FAIL: non-model trajectory " << exp.record.trajectory_id
                      << "\n";
            sqlite3_finalize(stmt);
            sqlite3_close(db);
            return 1;
        }
        // Allow TfIdf self-test exports (dim != 768) when pin is non-External.
        if (compat_pin.find("External") != std::string::npos
            && exp.record.embedding.size() != 768) {
            std::cerr << "egar-ev1-pilot FAIL: expected 768-d embedding for "
                      << exp.record.trajectory_id << " got " << exp.record.embedding.size()
                      << "\n";
            sqlite3_finalize(stmt);
            sqlite3_close(db);
            return 1;
        }
        if (exp.record.embedding.empty()) {
            std::cerr << "egar-ev1-pilot FAIL: empty embedding for " << exp.record.trajectory_id
                      << "\n";
            sqlite3_finalize(stmt);
            sqlite3_close(db);
            return 1;
        }
        exp.record.embedding_compat_id = compat_pin;
        exp.source_case_id = matchAcquisitionCase(exp.record.goal, case_goals);
        exp.source_frozen_sha256 = frozen_sha;
        const std::string file_name = exp.record.trajectory_id + ".json";
        writeTextFile(out_lib / file_name, trajectoryExportToJson(exp).dump(2));
        index["trajectories"].push_back({{"trajectory_id", exp.record.trajectory_id},
                                         {"source_case_id", exp.source_case_id},
                                         {"file", file_name}});
        ++written;
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);

    if (written == 0) {
        std::cerr << "egar-ev1-pilot FAIL: no trajectories in frozen db\n";
        return 1;
    }
    writeTextFile(out_lib / "index.json", index.dump(2));
    std::cout << "Exported " << written << " trajectory-only records to " << out_lib << "\n";
    std::cout << "source_frozen_sha256=" << frozen_sha << "\n";
    std::cout << "embedding_compat_id=" << compat_pin << "\n";
    return 0;
}

struct DeliveryAuditRow {
    std::string run_id;
    std::string task_id;
    std::string condition;
    std::string expected_id;
    std::string injected_id;
    DeliveryStatus status = DeliveryStatus::Unavailable;
    float unboosted = 0.0f;
    bool preflight_floor_ok = false;
    bool isolation_ok = false;
    bool plan_reuse_observed = false;
    bool strategy_injection_observed = false;
    StoreCounts start_counts;
    std::string terminal_state;
    std::string response_sha256;
    std::string blind_item_id;
    std::string synthesis_trajectory_injection_mode;
    std::string fixed_plan_sha256;
    std::string fixed_retrieval_query;
    std::string fixed_synthesis_task;
    json synthesis_trajectory_injection_audit = json::object();
    std::string eval_goal_cleaned_sha256;
    json seed_goal_fingerprints = json::array();
};

json auditToJson(const DeliveryAuditRow& row) {
    return json{{"run_id", row.run_id},
                {"task_id", row.task_id},
                {"condition", row.condition},
                {"expected_trajectory_id", row.expected_id},
                {"injected_trajectory_id", row.injected_id},
                {"delivery_status", deliveryStatusName(row.status)},
                {"unboosted_similarity", row.unboosted},
                {"preflight_floor_ok", row.preflight_floor_ok},
                {"isolation_ok", row.isolation_ok},
                {"plan_reuse_observed", row.plan_reuse_observed},
                {"strategy_injection_observed", row.strategy_injection_observed},
                {"terminal_state", row.terminal_state},
                {"response_sha256", row.response_sha256},
                {"blind_item_id", row.blind_item_id},
                {"synthesis_trajectory_injection_mode", row.synthesis_trajectory_injection_mode},
                {"fixed_plan_sha256", row.fixed_plan_sha256},
                {"fixed_retrieval_query", row.fixed_retrieval_query},
                {"fixed_synthesis_task", row.fixed_synthesis_task},
                {"synthesis_trajectory_injection_audit", row.synthesis_trajectory_injection_audit},
                {"eval_goal_cleaned_sha256", row.eval_goal_cleaned_sha256},
                {"seed_goal_fingerprints", row.seed_goal_fingerprints},
                {"start_counts",
                 {{"trajectories", row.start_counts.trajectories},
                  {"past_plans", row.start_counts.past_plans},
                  {"strategies", row.start_counts.strategies},
                  {"edges", row.start_counts.edges}}},
                {"grading_note",
                 "independent sealed rubric; success_score is not primary"}};
}

struct StratumSummary {
    int all_runs = 0;
    int injected = 0;
    int no_inject = 0;
    int wrong_id = 0;
    int unavailable = 0;
};

StratumSummary summarize(const std::vector<DeliveryAuditRow>& rows) {
    StratumSummary s;
    s.all_runs = static_cast<int>(rows.size());
    for (const auto& r : rows) {
        switch (r.status) {
            case DeliveryStatus::Injected:
                ++s.injected;
                break;
            case DeliveryStatus::NoInject:
                ++s.no_inject;
                break;
            case DeliveryStatus::WrongId:
                ++s.wrong_id;
                break;
            case DeliveryStatus::Unavailable:
                ++s.unavailable;
                break;
        }
    }
    return s;
}

void printStratum(const char* label, const StratumSummary& s) {
    std::cout << label << " all_runs=" << s.all_runs << " INJECTED=" << s.injected
              << " NO_INJECT=" << s.no_inject << " WRONG_ID=" << s.wrong_id
              << " UNAVAILABLE=" << s.unavailable << "\n";
}

struct InjectionParse {
    bool instrumentation_available = false;
    bool trajectory_injection = false;
    std::string injected_id;
    float unboosted = 0.0f;
    bool plan_reuse = false;
    bool strategy_injection = false;
    bool fixed_plan_execution = false;
    std::string fixed_plan_sha256;
    std::string fixed_retrieval_query;
    std::string fixed_synthesis_task;
    json synthesis_trajectory_injection_audit = json::object();
};

InjectionParse parseInjectionLogs(const fs::path& app_log) {
    InjectionParse p;
    if (!fs::exists(app_log)) {
        return p;
    }
    p.instrumentation_available = true;
    std::ifstream in(app_log);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        try {
            const json row = json::parse(line);
            const std::string event = row.value("event_name", "");
            if (event == "TRAJECTORY_INJECTION") {
                p.trajectory_injection = true;
                const auto& meta = row.contains("metadata") ? row["metadata"] : json::object();
                p.injected_id = meta.value("trajectory_id", "");
                p.unboosted = meta.value("unboosted_similarity", 0.0f);
            } else if (event == "PLAN_REUSE_INJECTION") {
                p.plan_reuse = true;
            } else if (event == "STRATEGY_INJECTION") {
                p.strategy_injection = true;
            } else if (event == "FIXED_PLAN_EXECUTION") {
                p.fixed_plan_execution = true;
                const auto& meta = row.contains("metadata") ? row["metadata"] : json::object();
                p.fixed_plan_sha256 = meta.value("fixed_plan_sha256", "");
                p.fixed_retrieval_query = meta.value("retrieval_query", "");
                p.fixed_synthesis_task = meta.value("synthesis_task", "");
            } else if (event == "SYNTHESIS_TRAJECTORY_INJECTION") {
                const auto& meta = row.contains("metadata") ? row["metadata"] : json::object();
                p.synthesis_trajectory_injection_audit = meta;
                if (meta.contains("trajectory_id") && meta["trajectory_id"].is_string()
                    && p.injected_id.empty()) {
                    p.injected_id = meta.value("trajectory_id", "");
                }
                if (meta.contains("unboosted_similarity")) {
                    p.unboosted = meta.value("unboosted_similarity", 0.0f);
                }
            }
        } catch (...) {
        }
    }
    return p;
}

json extractSynthesisTrajectoryInjectionAudit(const fs::path& trace_path) {
    if (!fs::exists(trace_path)) {
        return json::object();
    }
    std::ifstream in(trace_path);
    std::string line;
    json last = json::object();
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        try {
            const json row = json::parse(line);
            if (row.value("event_type", "") != "STEP_COMPLETED") {
                continue;
            }
            const auto& meta = row.contains("metadata") ? row["metadata"] : json::object();
            if (!meta.contains("result") || !meta["result"].is_object()) {
                continue;
            }
            const auto& result = meta["result"];
            if (!result.contains("data") || !result["data"].is_object()) {
                continue;
            }
            if (result["data"].contains("synthesis_trajectory_injection")
                && result["data"]["synthesis_trajectory_injection"].is_object()) {
                last = result["data"]["synthesis_trajectory_injection"];
            }
        } catch (...) {
        }
    }
    return last;
}

bool isAllowedSynthesisTrajectoryInjectionMode(const std::string& mode) {
    return mode == "off" || mode == "on" || mode == "sham";
}

std::vector<std::string> parseSynthesisTrajectoryInjectionModes(const std::string& csv) {
    return parseCsvList(csv);
}

std::string extractResponseFromDecisionTrace(const fs::path& trace_path) {
    if (!fs::exists(trace_path)) {
        return {};
    }
    std::ifstream in(trace_path);
    std::string line;
    std::string last;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        try {
            const json row = json::parse(line);
            if (row.value("event_type", "") != "STEP_COMPLETED") {
                continue;
            }
            const auto& meta = row.contains("metadata") ? row["metadata"] : json::object();
            if (!meta.contains("result") || !meta["result"].is_object()) {
                continue;
            }
            const auto& result = meta["result"];
            if (!result.contains("data") || !result["data"].is_object()) {
                continue;
            }
            if (result["data"].contains("response") && result["data"]["response"].is_string()) {
                last = result["data"]["response"].get<std::string>();
            }
        } catch (...) {
        }
    }
    return last;
}

struct EngineRunResult {
    bool exited = false;
    bool timed_out = false;
    int exit_code = -1;
    std::string output;
};

EngineRunResult runEngineProcess(const fs::path& binary,
                                 const fs::path& workspace,
                                 const std::vector<std::string>& args,
                                 int timeout_seconds,
                                 bool live_inference,
                                 const std::string& synthesis_footer_variant = "revised",
                                 const std::string& synthesis_trajectory_injection = "",
                                 bool disable_reflection = false) {
    EngineRunResult result;
    int pipes[2];
    if (pipe(pipes) != 0) {
        result.output = "pipe failed";
        return result;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(pipes[0]);
        close(pipes[1]);
        result.output = "fork failed";
        return result;
    }
    if (pid == 0) {
        setenv("THOTH_WORKSPACE_PATH", workspace.c_str(), 1);
        setenv("THOTH_LOGS_PATH", (workspace / "logs").c_str(), 1);
        if (live_inference) {
            unsetenv("THOTH_TEST_SUITE_DEV");
            setenv("THOTH_LLM_TIMEOUT_SECONDS", "900", 1);
        } else {
            setenv("THOTH_TEST_SUITE_DEV", "1", 1);
        }
        // SYNTH-BUDGET-1: workspace config.json owns synthesis ceiling; never inherit
        // the shared MTCP-style override that would also raise planner max_tokens.
        unsetenv("THOTH_GENERATION_MAX_TOKENS");
        unsetenv("THOTH_LOG_CONFIG");
        unsetenv("THOTH_ALP_ENABLED");
        unsetenv("THOTH_ALP_TX_INDEX");
        // SYNTH-FOOTER-AB-1 temporary: pin footer in the child only (remove after A/B).
        if (synthesis_footer_variant == "legacy") {
            setenv("THOTH_SYNTHESIS_FOOTER_VARIANT", "legacy", 1);
        } else {
            setenv("THOTH_SYNTHESIS_FOOTER_VARIANT", "revised", 1);
        }
        if (!synthesis_trajectory_injection.empty()) {
            setenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION",
                   synthesis_trajectory_injection.c_str(),
                   1);
        } else {
            unsetenv("THOTH_SYNTHESIS_TRAJECTORY_INJECTION");
        }
        if (disable_reflection) {
            setenv("THOTH_MAX_REFLECTIONS", "0", 1);
        } else {
            unsetenv("THOTH_MAX_REFLECTIONS");
        }
        dup2(pipes[1], STDOUT_FILENO);
        dup2(pipes[1], STDERR_FILENO);
        close(pipes[0]);
        close(pipes[1]);
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>(binary.c_str()));
        for (const auto& arg : args) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        execv(binary.c_str(), argv.data());
        _exit(127);
    }
    close(pipes[1]);
    const int flags = fcntl(pipes[0], F_GETFL, 0);
    fcntl(pipes[0], F_SETFL, flags | O_NONBLOCK);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(timeout_seconds);
    bool exited = false;
    int status = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd fd{};
        fd.fd = pipes[0];
        fd.events = POLLIN;
        poll(&fd, 1, 100);
        char buf[1024];
        while (true) {
            const ssize_t n = read(pipes[0], buf, sizeof(buf));
            if (n > 0) {
                result.output.append(buf, static_cast<std::size_t>(n));
                if (result.output.size() > 65536) {
                    result.output.erase(0, result.output.size() - 65536);
                }
            } else {
                break;
            }
        }
        if (waitpid(pid, &status, WNOHANG) == pid) {
            exited = true;
            break;
        }
    }
    if (!exited) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        result.timed_out = true;
        result.exited = true;
        result.exit_code = -1;
    } else if (WIFEXITED(status)) {
        result.exited = true;
        result.exit_code = WEXITSTATUS(status);
    } else {
        result.exited = true;
        result.exit_code = -1;
    }
    close(pipes[0]);
    return result;
}

bool engineSucceeded(const EngineRunResult& run, const char* marker, std::string& error) {
    if (run.timed_out) {
        error = "engine timed out";
        return false;
    }
    if (!run.exited || run.exit_code != 0) {
        error = "engine exit_code=" + std::to_string(run.exit_code);
        return false;
    }
    if (run.output.find(marker) == std::string::npos) {
        error = std::string("engine output missing marker ") + marker;
        return false;
    }
    return true;
}

void writeBlindResponsePacket(const fs::path& path,
                              const std::string& blind_id,
                              const std::string& goal,
                              const std::string& evidence,
                              const std::string& response) {
    std::ostringstream ss;
    ss << "# Blinded response " << blind_id << "\n\n"
       << "**Packet:** EV-1 experience-value pilot\n"
       << "**Item:** " << blind_id << "\n\n"
       << "Do not attempt to identify which experimental condition produced this answer.\n"
       << "Score only against the visible evidence, the goal, and the scoring criteria.\n"
       << "Do not use controller success_score.\n\n"
       << "---\n\n"
       << "## Goal\n\n"
       << goal << "\n\n"
       << "---\n\n"
       << "## Visible evidence\n\n"
       << evidence << "\n\n"
       << "---\n\n"
       << "## Model diagnostic output (verbatim)\n\n"
       << response << "\n\n"
       << "---\n\n"
       << "## Scores\n\n"
       << "(Independent sealed rubric; fill offline.)\n";
    writeTextFile(path, ss.str());
}

void materializeManifestPaths(Ev1Manifest& man,
                              const fs::path& pilot_root,
                              const std::map<std::string, std::string>& oracles,
                              const std::vector<std::string>& full_pool) {
    for (auto& task : man.tasks) {
        if (task.eval_goal.empty() && !task.eval_goal_relpath.empty()) {
            task.eval_goal = readTextFile(pilot_root / task.eval_goal_relpath);
        }
        if (task.evidence_bundle.empty() && !task.evidence_relpath.empty()) {
            task.evidence_bundle = (pilot_root / task.evidence_relpath).string();
        }
        const auto it = oracles.find(task.task_id);
        if (it != oracles.end()) {
            task.oracle_trajectory_id = it->second;
        }
        if (man.c1_pool_mode == "full_acquisition_library" || task.c1_pool_trajectory_ids.empty()) {
            task.c1_pool_trajectory_ids = full_pool;
        }
    }
}

int runSelfTest() {
    std::cout << "\n=== EV-1 SELF-TEST (not experimental pilot) ===\n";
    const fs::path root =
        fs::temp_directory_path() / ("thoth-egar-ev1-" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root);

    {
        const fs::path db = root / "empty" / "memory.db";
        fs::create_directories(db.parent_path());
        Config cfg;
        cfg.database_path = db.string();
        Memory memory(cfg);
        const auto c = countsOf(memory);
        expect(isolationEmpty(c), "empty-DB init: traj/plans/strategies/edges all zero");
    }

    Config engCfg;
    engCfg.database_path = (root / "engine_dummy.db").string();
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &engCfg);
    const std::string goal_rel = "diagnose boot lv metadata after vgchange uniquebootlvtoken";
    const std::string goal_dist = "repair vpn dns after networkmanager reconnect uniquevpndnstoken";
    const std::string goal_unrelated = "explain abstract planning heuristics uniqueabstracttoken";
    engine->updateVocabulary(goal_rel);
    engine->updateVocabulary(goal_dist);
    engine->updateVocabulary(goal_unrelated);
    const auto emb_rel = engine->embed(goal_rel);
    const auto emb_dist = engine->embed(goal_dist);
    const auto emb_unrelated = engine->embed(goal_unrelated);
    const std::string pin = engine->makeCompatibilityId();
    expect(!emb_rel.empty() && !pin.empty(), "TfIdf embeddings and compat pin available");

    auto row_rel = makeTrajectory("traj-acq-relevant-t01", goal_rel, 1.0f, emb_rel, pin);
    auto row_dist = makeTrajectory("traj-acq-distractor-a", goal_dist, 1.0f, emb_dist, pin);

    const fs::path c1db = root / "c1" / "memory.db";
    buildTrajectoryOnlySnapshot(c1db, {row_rel, row_dist});
    {
        Config cfg;
        cfg.database_path = c1db.string();
        Memory memory(cfg);
        expect(isolationTrajectoryOnly(countsOf(memory), 2),
               "C1 snapshot: exactly 2 trajectories; no plans/strategies/edges");
    }

    const fs::path c2db = root / "c2" / "memory.db";
    buildTrajectoryOnlySnapshot(c2db, {row_rel});
    {
        Config cfg;
        cfg.database_path = c2db.string();
        Memory memory(cfg);
        expect(isolationTrajectoryOnly(countsOf(memory), 1),
               "C2 snapshot: exactly 1 trajectory; no plans/strategies/edges");
        const auto ranked = memory.retrieveSimilarTrajectories(
            emb_rel, Thoth::PlannerInjection::kMaxTrajectoryInject, pin);
        expect(!ranked.empty(), "C2 retrieve returns oracle when eval goal matches stored goal");
        if (!ranked.empty()) {
            expect(ranked.front().trajectory_id == "traj-acq-relevant-t01",
                   "C2 singleton delivers oracle id when eligible");
            const float unboosted =
                GragScorer::cosine_similarity(emb_rel, ranked.front().embedding);
            expect(unboosted >= Thoth::PlannerTrajectory::kMinSimilarityFloor,
                   "C2 matched-goal candidate meets unboosted similarity floor");
        }
        const auto miss = memory.retrieveSimilarTrajectories(
            emb_unrelated, Thoth::PlannerInjection::kMaxTrajectoryInject, pin);
        expect(miss.empty(), "C2 unrelated eval goal yields NO_INJECT (floor miss retained)");
    }

    {
        const fs::path bad = root / "bad_plan" / "memory.db";
        buildTrajectoryOnlySnapshot(bad, {row_rel});
        Config cfg;
        cfg.database_path = bad.string();
        Memory memory(cfg);
        Memory::PastPlanRecord plan;
        plan.plan_id = "plan-contaminant";
        plan.goal = goal_rel;
        plan.outline = "{\"steps\":[]}";
        plan.success_score = 1.0f;
        plan.goal_embedding = emb_rel;
        plan.embedding_compat_id = pin;
        plan.plan_origin = Thoth::kPlanOriginModel;
        expect(memory.storePastPlan(plan), "storePastPlan for contamination probe");
        const auto c = countsOf(memory);
        expect(c.past_plans == 1 && c.trajectories == 1, "contamination probe has a past plan");
        expect(!isolationTrajectoryOnly(c, 1), "isolation check rejects plan contamination");
    }

    expect(classifyDelivery("C0", "", false, "", true) == DeliveryStatus::NoInject,
           "C0 no injection → NO_INJECT");
    expect(classifyDelivery("C0", "", true, "x", true) == DeliveryStatus::WrongId,
           "C0 unexpected injection → WRONG_ID");
    expect(classifyDelivery("C2", "oracle", true, "oracle", true) == DeliveryStatus::Injected,
           "C2 matching id → INJECTED");
    expect(classifyDelivery("C2", "oracle", true, "other", true) == DeliveryStatus::WrongId,
           "C2 mismatched id → WRONG_ID");
    expect(classifyDelivery("C2", "oracle", false, "", true) == DeliveryStatus::NoInject,
           "C2 miss → NO_INJECT (retained, not excluded)");
    expect(classifyDelivery("C1", "oracle", false, "", false) == DeliveryStatus::Unavailable,
           "missing instrumentation → UNAVAILABLE");

    // FIXED-PLAN-1 synthesis delivery classification (ignores planner TRAJECTORY_INJECTION).
    expect(classifySynthesisDelivery("on", true, true, "traj-a", "traj-a", true)
               == DeliveryStatus::Injected,
           "synthesis on + experience_injected + matching id → INJECTED");
    expect(classifySynthesisDelivery("sham", true, true, "traj-a", "traj-a", true)
               == DeliveryStatus::Injected,
           "synthesis sham + experience_injected + matching id → INJECTED");
    expect(classifySynthesisDelivery("on", false, true, "traj-a", "traj-a", true)
               == DeliveryStatus::NoInject,
           "synthesis intentional skip (experience_injected=false) → NO_INJECT");
    expect(classifySynthesisDelivery("on", true, true, "traj-a", "traj-b", true)
               == DeliveryStatus::WrongId,
           "synthesis injected wrong id → WRONG_ID");
    expect(classifySynthesisDelivery("on", true, false, "traj-a", "", true)
               == DeliveryStatus::Unavailable,
           "synthesis on missing audit → UNAVAILABLE");
    expect(classifySynthesisDelivery("off", false, false, "", "", true) == DeliveryStatus::NoInject,
           "synthesis off without inject → NO_INJECT");
    expect(classifySynthesisDelivery("off", true, true, "traj-a", "traj-a", true)
               == DeliveryStatus::WrongId,
           "synthesis off with experience_injected → WRONG_ID");
    expect(classifySynthesisDelivery("on", true, true, "traj-a", "traj-a", false)
               == DeliveryStatus::Unavailable,
           "synthesis missing instrumentation → UNAVAILABLE");
    expect(classifyDelivery("C2", "oracle", false, "oracle", true) == DeliveryStatus::NoInject,
           "legacy classifier still ignores synthesis-only inject signal");
    expect(identicalCleanedGoals("goal A\n", "goal A\n"),
           "identical cleaned goals detected (matches production same_goal clean)");
    expect(!identicalCleanedGoals("eval goal distinct", "acquisition goal other"),
           "distinct cleaned goals accepted for FIXED-PLAN-1 pair");
    expect(cleanedGoalFingerprint("same text\n") == cleanedGoalFingerprint("same text\n"),
           "cleaned goal fingerprint stable for identical eval/seed text");
    expect(cleanedGoalFingerprint("eval A") != cleanedGoalFingerprint("seed B"),
           "cleaned goal fingerprints differ for distinct pair");
    {
        const json skip_audit = {{"experience_injected", false},
                                 {"skip_reason", "same_goal"},
                                 {"trajectory_id", "traj-a"},
                                 {"mode", "on"}};
        expect(synthesisAuditPresent(skip_audit), "skip audit counts as present");
        expect(skip_audit.value("skip_reason", "") == "same_goal",
               "skip_reason preserved on intentional skip audit");
        expect(classifySynthesisDelivery("on", skip_audit.value("experience_injected", false),
                                         synthesisAuditPresent(skip_audit), "traj-a",
                                         skip_audit.value("trajectory_id", ""), true)
                   == DeliveryStatus::NoInject,
               "same_goal skip audit → NO_INJECT not UNAVAILABLE");
        expect(!synthesisAuditPresent(json::object()), "empty audit is not present");
    }
    {
        const auto ids = parseCsvList("traj-a,traj-b");
        expect(ids.size() == 2 && ids[0] == "traj-a" && ids[1] == "traj-b",
               "seed-trajectory-ids CSV parses two ids");
        // Singleton expected-id fallback only when expected empty.
        std::string expected;
        std::vector<std::string> seeds = {"traj-only"};
        if (expected.empty() && seeds.size() == 1) {
            expected = seeds.front();
        }
        expect(expected == "traj-only", "singleton seed fills expected id when unset");
        expected = "already-set";
        seeds = {"traj-only"};
        if (expected.empty() && seeds.size() == 1) {
            expected = seeds.front();
        }
        expect(expected == "already-set", "singleton seed does not override existing expected id");
    }

    // Acquisition export round-trip (copy-first; never opens caller frozen path for write).
    {
        const fs::path src_db = root / "export_src" / "memory.db";
        buildTrajectoryOnlySnapshot(src_db, {row_rel, row_dist});
        const fs::path goals = root / "acq_goals";
        writeTextFile(goals / "LX-SYN.txt", goal_rel + "\n");
        const fs::path lib = root / "acq_lib";
        expect(exportAcquisitionLibrary(src_db, goals, lib, pin) == 0,
               "exportAcquisitionLibrary succeeds on trajectory-only source");
        const auto loaded = loadAcquisitionLibrary(lib);
        expect(loaded.size() == 2, "acquisition library loads 2 exports");
        expect(loaded.count("traj-acq-relevant-t01") == 1, "export retains relevant id");
        expect(loaded.at("traj-acq-relevant-t01").record.embedding_compat_id == pin,
               "export stamps compat pin");
    }

    // Injection + response parse helpers.
    {
        const fs::path logs = root / "parse_logs";
        writeTextFile(logs / "app_log.jsonl",
                      std::string("{\"event_name\":\"TRAJECTORY_INJECTION\",\"metadata\":{"
                                  "\"trajectory_id\":\"traj-acq-relevant-t01\","
                                  "\"unboosted_similarity\":0.91}}\n"
                                  "{\"event_name\":\"PLAN_REUSE_INJECTION\",\"metadata\":{}}\n"));
        writeTextFile(logs / "decision_trace.jsonl",
                      std::string("{\"event_type\":\"STEP_COMPLETED\",\"metadata\":{\"result\":{"
                                  "\"data\":{\"response\":\"diagnosis alpha\"}}}}\n"
                                  "{\"event_type\":\"STEP_COMPLETED\",\"metadata\":{\"result\":{"
                                  "\"data\":{\"response\":\"diagnosis final\"}}}}\n"));
        const auto inj = parseInjectionLogs(logs / "app_log.jsonl");
        expect(inj.instrumentation_available && inj.trajectory_injection
                   && inj.injected_id == "traj-acq-relevant-t01" && inj.plan_reuse,
               "parseInjectionLogs reads TRAJECTORY_INJECTION and PLAN_REUSE");
        expect(extractResponseFromDecisionTrace(logs / "decision_trace.jsonl") == "diagnosis final",
               "extractResponseFromDecisionTrace keeps last response");
        writeBlindResponsePacket(logs / "R01.md", "R01", "goal", "evidence", "diagnosis final");
        expect(readTextFile(logs / "R01.md").find("Model diagnostic output") != std::string::npos,
               "blind packet contains model output section");
        expect(readTextFile(logs / "R01.md").find("C2") == std::string::npos,
               "blind packet omits condition label");
    }

    // Mock engine execution glue: disposable workspace + audits.
    {
        const fs::path mock_bin = root / "mock_thoth_engine.sh";
        writeTextFile(
            mock_bin,
            "#!/bin/bash\n"
            "set -e\n"
            "ws=\"${THOTH_WORKSPACE_PATH}\"\n"
            "mkdir -p \"$ws/logs\"\n"
            "if [[ \"$*\" == *--index-directory* ]]; then\n"
            "  echo 'INDEX COMPLETED'\n"
            "  exit 0\n"
            "fi\n"
            "printf '%s\\n' "
            "'{\"event_name\":\"TRAJECTORY_INJECTION\",\"metadata\":{"
            "\"trajectory_id\":\"traj-acq-relevant-t01\",\"unboosted_similarity\":0.88}}' "
            "> \"$ws/app_log.jsonl\"\n"
            "printf '%s\\n' "
            "'{\"event_type\":\"STEP_COMPLETED\",\"metadata\":{\"result\":{\"data\":{"
            "\"response\":\"mock diagnosis text\"}}}}' "
            "> \"$ws/decision_trace.jsonl\"\n"
            "echo 'FIXED_EVIDENCE_GOAL COMPLETED'\n"
            "exit 0\n");
        fs::permissions(mock_bin,
                        fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec
                            | fs::perms::others_read | fs::perms::others_exec);

        const fs::path ws = root / "mock_run";
        fs::create_directories(ws / "evidence" / "LX-10");
        fs::create_directories(ws / "goals");
        writeTextFile(ws / "goals" / "LX-10.txt", goal_rel);
        writeTextFile(ws / "evidence" / "LX-10" / "evidence.md", "visible evidence mock\n");
        buildTrajectoryOnlySnapshot(ws / "memory.db", {row_rel});
        {
            Config cfg;
            cfg.database_path = (ws / "memory.db").string();
            Memory memory(cfg);
            expect(isolationTrajectoryOnly(countsOf(memory), 1),
                   "mock run workspace starts trajectory-only");
        }
        std::string err;
        const auto idx = runEngineProcess(mock_bin, ws, {"--index-directory",
                                                         (ws / "evidence" / "LX-10").string()},
                                          10, false);
        expect(engineSucceeded(idx, "INDEX COMPLETED", err), "mock index succeeds");
        const auto goal_run = runEngineProcess(
            mock_bin,
            ws,
            {"--fixed-evidence-goal",
             (ws / "goals" / "LX-10.txt").string(),
             "--evidence-directory",
             (ws / "evidence" / "LX-10").string()},
            10,
            false);
        expect(engineSucceeded(goal_run, "FIXED_EVIDENCE_GOAL COMPLETED", err),
               "mock fixed-evidence goal succeeds");
        const auto inj = parseInjectionLogs(ws / "app_log.jsonl");
        DeliveryAuditRow audit;
        audit.run_id = "LX-10-C2-r1";
        audit.condition = "C2";
        audit.expected_id = "traj-acq-relevant-t01";
        audit.injected_id = inj.injected_id;
        audit.status = classifyDelivery(audit.condition, audit.expected_id, inj.trajectory_injection,
                                        inj.injected_id, inj.instrumentation_available);
        audit.isolation_ok = true;
        expect(audit.status == DeliveryStatus::Injected, "mock C2 delivery audited as INJECTED");
        const std::string response = extractResponseFromDecisionTrace(ws / "decision_trace.jsonl");
        expect(response == "mock diagnosis text", "mock response captured for grading");
        expect(!inj.plan_reuse && !inj.strategy_injection,
               "mock traj-only path reports no plan/strategy injection events");
    }

    // Manifest matrix (example placeholders + LX held-out shape).
    {
        Ev1Manifest synth;
        synth.protocol = "EV-1";
        synth.repeats = 2;
        synth.conditions = {"C0", "C1", "C2"};
        for (int i = 1; i <= 4; ++i) {
            Ev1Task t;
            t.task_id = "ev1-t0" + std::to_string(i);
            t.eval_goal = "goal-" + std::to_string(i);
            t.oracle_trajectory_id = "traj-acq-relevant-t0" + std::to_string(i);
            t.c1_pool_trajectory_ids = {t.oracle_trajectory_id, "traj-acq-distractor-a"};
            synth.tasks.push_back(t);
        }
        expect(buildRunMatrix(synth).size() == 24, "synthesized run matrix size 4×3×2 = 24");
    }
    {
        const fs::path lx_manifest = fs::path("tests/fixtures/egar_ev1/pilot_manifest.lx_r3.json");
        fs::path path = lx_manifest;
        if (!fs::exists(path)) {
            path = fs::current_path() / lx_manifest;
        }
        if (fs::exists(path)) {
            auto man = loadManifest(path);
            expect(man.protocol == "EV-1", "LX manifest protocol=EV-1");
            expect(static_cast<int>(man.tasks.size()) == 4, "LX manifest has 4 held-out tasks");
            const std::vector<std::string> pool = {"t1", "t2", "t3", "t4"};
            std::map<std::string, std::string> oracles{{"LX-10", "t1"},
                                                      {"LX-13", "t2"},
                                                      {"LX-16", "t3"},
                                                      {"LX-20", "t4"}};
            materializeManifestPaths(man, "/tmp", oracles, pool);
            const auto matrix = buildRunMatrix(man);
            expect(matrix.size() == 24, "LX materialized matrix size 24");
            int c2 = 0;
            for (const auto& r : matrix) {
                if (r.condition == "C2") {
                    ++c2;
                    expect(r.seed_trajectory_ids.size() == 1, "C2 singleton after oracle map");
                }
                if (r.condition == "C1") {
                    expect(r.seed_trajectory_ids.size() == 4, "C1 uses full acquisition pool");
                }
            }
            expect(c2 == 8, "8 C2 runs in LX matrix");
        } else {
            expect(false, "LX manifest fixture present");
        }
    }

    std::vector<DeliveryAuditRow> demo;
    for (int i = 0; i < 8; ++i) {
        DeliveryAuditRow row;
        row.run_id = "demo-C2-r" + std::to_string(i);
        row.condition = "C2";
        row.expected_id = "oracle";
        row.isolation_ok = true;
        if (i < 5) {
            row.status = DeliveryStatus::Injected;
            row.injected_id = "oracle";
        } else {
            row.status = DeliveryStatus::NoInject;
        }
        demo.push_back(row);
    }
    const auto all = summarize(demo);
    std::vector<DeliveryAuditRow> injected_only;
    for (const auto& r : demo) {
        if (r.status == DeliveryStatus::Injected) {
            injected_only.push_back(r);
        }
    }
    const auto stratified = summarize(injected_only);
    expect(all.all_runs == 8 && all.no_inject == 3, "all-run summary keeps NO_INJECT");
    expect(stratified.all_runs == 5 && stratified.injected == 5,
           "delivery-stratified INJECTED subset size 5");
    expect(auditToJson(demo.front()).at("grading_note").get<std::string>().find("success_score")
               != std::string::npos,
           "audit JSON records independent grading note");
    printStratum("demo_all_runs", all);
    printStratum("demo_C2_INJECTED_only", stratified);
    std::cout << "NOTE: failed deliveries remain in all-run outcomes; never silently excluded.\n";
    std::cout << "NOTE: sealed grading is independent of success_score.\n";

    {
        expect(isAllowedSynthesisNumPredict(512) && isAllowedSynthesisNumPredict(1024)
                   && isAllowedSynthesisNumPredict(2048),
               "SYNTH-BUDGET-1 allows 512, 1024, and 2048");
        expect(!isAllowedSynthesisNumPredict(768) && !isAllowedSynthesisNumPredict(4096),
               "SYNTH-BUDGET-1 rejects non-stage ceilings");
        const fs::path ws512 = root / "synth_budget_cfg_512";
        const fs::path ws1024 = root / "synth_budget_cfg_1024";
        const fs::path ws2048 = root / "synth_budget_cfg_2048";
        fs::create_directories(ws512);
        fs::create_directories(ws1024);
        fs::create_directories(ws2048);
        writeWorkspaceSynthesisBudgetConfig(ws512, 512);
        writeWorkspaceSynthesisBudgetConfig(ws1024, 1024);
        writeWorkspaceSynthesisBudgetConfig(ws2048, 2048);
        expect(verifyWorkspaceSynthesisBudgetConfig(ws512, 512),
               "config.json loads synthesis_num_predict=512 with max_tokens=512");
        expect(verifyWorkspaceSynthesisBudgetConfig(ws1024, 1024),
               "config.json loads synthesis_num_predict=1024 with max_tokens=512");
        expect(verifyWorkspaceSynthesisBudgetConfig(ws2048, 2048),
               "config.json loads synthesis_num_predict=2048 with max_tokens=512");
        expect(!verifyWorkspaceSynthesisBudgetConfig(ws1024, 512),
               "verify rejects wrong expected synthesis ceiling");
        const std::string raw2048 = readTextFile(ws2048 / "config.json");
        expect(raw2048.find("\"synthesis_num_predict\": 2048") != std::string::npos
                   || raw2048.find("\"synthesis_num_predict\":2048") != std::string::npos,
               "written config.json contains synthesis_num_predict 2048");
        expect(raw2048.find("\"max_tokens\": 512") != std::string::npos
                   || raw2048.find("\"max_tokens\":512") != std::string::npos,
               "written config.json keeps planner max_tokens 512");
        expect(isAllowedSynthesisFooterVariant("legacy")
                   && isAllowedSynthesisFooterVariant("revised"),
               "SYNTH-FOOTER-AB-1 allows legacy and revised");
        expect(!isAllowedSynthesisFooterVariant("") && !isAllowedSynthesisFooterVariant("original"),
               "SYNTH-FOOTER-AB-1 rejects empty/unknown footer variants");
        expect(isAllowedSynthesisTrajectoryInjectionMode("off")
                   && isAllowedSynthesisTrajectoryInjectionMode("on")
                   && isAllowedSynthesisTrajectoryInjectionMode("sham"),
               "FIXED-PLAN-1 allows off/on/sham injection modes");
        expect(!isAllowedSynthesisTrajectoryInjectionMode("")
                   && !isAllowedSynthesisTrajectoryInjectionMode("maybe"),
               "FIXED-PLAN-1 rejects empty/unknown injection modes");
        const auto modes = parseSynthesisTrajectoryInjectionModes("off,on,sham");
        expect(modes.size() == 3 && modes[0] == "off" && modes[2] == "sham",
               "FIXED-PLAN-1 parses injection mode CSV");
        // Synthesis audit parse + classify path (planner inject absent).
        const fs::path synth_logs = root / "synth_parse_logs";
        writeTextFile(
            synth_logs / "app_log.jsonl",
            std::string("{\"event_name\":\"FIXED_PLAN_EXECUTION\",\"metadata\":{"
                        "\"fixed_plan\":true,\"fixed_plan_sha256\":\"abc\","
                        "\"retrieval_query\":\"q\",\"synthesis_task\":\"t\"}}\n"
                        "{\"event_name\":\"SYNTHESIS_TRAJECTORY_INJECTION\",\"metadata\":{"
                        "\"mode\":\"on\",\"experience_injected\":true,"
                        "\"trajectory_id\":\"traj-acq-relevant-t01\","
                        "\"skip_reason\":\"\",\"unboosted_similarity\":0.88}}\n"));
        const auto synth_inj = parseInjectionLogs(synth_logs / "app_log.jsonl");
        expect(synth_inj.fixed_plan_execution && !synth_inj.trajectory_injection
                   && synth_inj.synthesis_trajectory_injection_audit.value("experience_injected",
                                                                           false)
                   && synth_inj.injected_id == "traj-acq-relevant-t01",
               "parseInjectionLogs reads synthesis audit without planner TRAJECTORY_INJECTION");
        expect(classifySynthesisDelivery(
                   "on",
                   synth_inj.synthesis_trajectory_injection_audit.value("experience_injected",
                                                                        false),
                   synthesisAuditPresent(synth_inj.synthesis_trajectory_injection_audit),
                   "traj-acq-relevant-t01",
                   synth_inj.injected_id,
                   synth_inj.instrumentation_available)
                   == DeliveryStatus::Injected,
               "FIXED-PLAN-1 delivery uses synthesis experience_injected + selected id");
    }

    fs::remove_all(root);
    if (g_failures > 0) {
        std::cerr << "egar-ev1-pilot FAIL: " << g_failures << " self-test assertion(s)\n";
        return 1;
    }
    std::cout << "\nEV-1 self-test passed.\n";
    return 0;
}

void printLaunchHelp() {
    std::cout
        << "Usage:\n"
        << "  thoth-egar-ev1-pilot --self-test\n"
        << "  thoth-egar-ev1-pilot --export-acquisition --frozen-db <db> "
           "--acquisition-goals-dir <dir> --out <lib> --compat-pin <pin>\n"
        << "  thoth-egar-ev1-pilot --pilot --manifest <path> --acquisition-lib <dir> "
           "--engine <thoth-engine> [--oracle-map <path>] [--pilot-root <dir>] [--out <dir>]\n"
        << "      [--conditions C0,C1,C2] [--limit N] [--run-id ID] [--timeout-seconds N]\n"
        << "      [--synthesis-num-predict 512|1024|2048] "
           "[--synthesis-footer-variant legacy|revised]\n"
        << "      [--fixed-plan PLAN.json] "
           "[--synthesis-trajectory-injection off,on,sham]\n"
        << "      [--seed-trajectory-ids id[,id...]] "
           "[--execution live|mock] [--require-external-768]\n"
        << "\n"
        << "EV-1 conditions: C0 empty | C1 trajectory-only pool | C2 oracle singleton.\n"
        << "C2 requires a filled --oracle-map (null oracles refuse C2).\n"
        << "SYNTH-BUDGET-1: --synthesis-num-predict writes workspace config.json "
           "(default 512);\n"
        << "  planner max_tokens stays 512; THOTH_GENERATION_MAX_TOKENS is cleared in "
           "engine children.\n"
        << "SYNTH-FOOTER-AB-1 (temporary): --synthesis-footer-variant sets "
           "THOTH_SYNTHESIS_FOOTER_VARIANT\n"
        << "  in the engine child (default revised). Remove after the footer A/B closes.\n"
        << "FIXED-PLAN-1: --fixed-plan freezes RETRIEVAL→LLM; "
           "--synthesis-trajectory-injection\n"
        << "  sets THOTH_SYNTHESIS_TRAJECTORY_INJECTION per arm (default off,on,sham when "
           "fixed-plan is set).\n"
        << "  Reflection is disabled (THOTH_MAX_REFLECTIONS=0) for fixed-plan arms.\n"
        << "  Delivery for synthesis arms uses experience_injected + selected trajectory id.\n"
        << "  Identical cleaned eval/seed goals fail closed before inference.\n"
        << "  --seed-trajectory-ids requires --fixed-plan; missing ids refuse without "
           "fallback.\n"
        << "  Singleton seed fills expected id only when expected id is unset.\n"
        << "Experimental pilot requires owner authorization; --self-test does not run it.\n";
}

struct PilotOptions {
    fs::path manifest;
    fs::path acquisition_lib;
    fs::path oracle_map;
    fs::path engine;
    fs::path pilot_root;
    fs::path out_dir = "ev1_out";
    fs::path retrieval_config;
    fs::path fixed_plan;
    std::set<std::string> condition_filter;
    std::vector<std::string> synthesis_trajectory_injection_modes;
    std::vector<std::string> seed_trajectory_id_override;
    std::string run_id_filter;
    int limit = 0;
    int timeout_seconds = 900;
    int synthesis_num_predict = 512;
    std::string synthesis_footer_variant = "revised";
    bool live = true;
    bool require_external_768 = false;
    bool dry_structure_only = false;
};

int runPilot(const PilotOptions& opt) {
    std::cout << "\n=== EV-1 PILOT ORCHESTRATION ===\n";
    if (!isAllowedSynthesisNumPredict(opt.synthesis_num_predict)) {
        std::cerr << "egar-ev1-pilot FAIL: --synthesis-num-predict must be 512, 1024, or 2048 (got "
                  << opt.synthesis_num_predict << ")\n";
        return 1;
    }
    if (!isAllowedSynthesisFooterVariant(opt.synthesis_footer_variant)) {
        std::cerr << "egar-ev1-pilot FAIL: --synthesis-footer-variant must be legacy or revised (got "
                  << opt.synthesis_footer_variant << ")\n";
        return 1;
    }
    std::vector<std::string> injection_modes = opt.synthesis_trajectory_injection_modes;
    if (!opt.seed_trajectory_id_override.empty() && opt.fixed_plan.empty()) {
        std::cerr << "egar-ev1-pilot FAIL: --seed-trajectory-ids requires --fixed-plan\n";
        return 1;
    }
    if (!opt.fixed_plan.empty()) {
        if (!fs::exists(opt.fixed_plan)) {
            std::cerr << "egar-ev1-pilot FAIL: fixed plan not found: " << opt.fixed_plan << "\n";
            return 1;
        }
        if (injection_modes.empty()) {
            injection_modes = {"off", "on", "sham"};
        }
        for (const auto& mode : injection_modes) {
            if (!isAllowedSynthesisTrajectoryInjectionMode(mode)) {
                std::cerr << "egar-ev1-pilot FAIL: --synthesis-trajectory-injection modes must be "
                             "off, on, or sham (got "
                          << mode << ")\n";
                return 1;
            }
        }
    } else if (!injection_modes.empty()) {
        std::cerr << "egar-ev1-pilot FAIL: --synthesis-trajectory-injection requires --fixed-plan\n";
        return 1;
    }
    if (!fs::exists(opt.manifest)) {
        std::cerr << "egar-ev1-pilot FAIL: manifest not found: " << opt.manifest << "\n";
        return 1;
    }
    if (!fs::exists(opt.acquisition_lib)) {
        std::cerr << "egar-ev1-pilot FAIL: acquisition library not found: " << opt.acquisition_lib
                  << "\n";
        return 2;
    }
    if (!opt.dry_structure_only && !fs::exists(opt.engine)) {
        std::cerr << "egar-ev1-pilot FAIL: engine binary not found: " << opt.engine << "\n";
        return 1;
    }

    auto man = loadManifest(opt.manifest);
    const fs::path pilot_root = resolvePilotRoot(man, opt.pilot_root);
    auto lib = loadAcquisitionLibrary(opt.acquisition_lib);
    std::vector<std::string> full_pool;
    for (const auto& kv : lib) {
        full_pool.push_back(kv.first);
    }
    std::sort(full_pool.begin(), full_pool.end());
    const auto oracles = loadOracleMap(opt.oracle_map);
    materializeManifestPaths(man, pilot_root, oracles, full_pool);

    auto matrix = buildRunMatrix(man);
    std::vector<RunPlan> selected;
    for (auto& r : matrix) {
        if (!opt.condition_filter.empty() && !opt.condition_filter.count(r.condition)) {
            continue;
        }
        if (!opt.run_id_filter.empty() && r.run_id != opt.run_id_filter) {
            continue;
        }
        // Resolve absolute goal/evidence for LX manifests.
        if (!r.eval_goal_path.empty() && r.eval_goal.empty()) {
            r.eval_goal = readTextFile(pilot_root / r.eval_goal_path);
        }
        if (!r.evidence_path.empty() && r.evidence_path.find('/') != std::string::npos
            && r.evidence_path.front() != '/') {
            r.evidence_path = (pilot_root / r.evidence_path).string();
        }
        if (r.condition == "C2" && r.expected_trajectory_id.empty()) {
            std::cerr << "egar-ev1-pilot FAIL: C2 run " << r.run_id
                      << " lacks oracle_trajectory_id (fill --oracle-map)\n";
            return 3;
        }
        if (r.condition == "C1" && r.seed_trajectory_ids.empty()) {
            std::cerr << "egar-ev1-pilot FAIL: C1 run " << r.run_id << " has empty seed pool\n";
            return 3;
        }
        for (const auto& id : r.seed_trajectory_ids) {
            if (!id.empty() && !lib.count(id)) {
                std::cerr << "egar-ev1-pilot FAIL: seed id missing from acquisition lib: " << id
                          << "\n";
                return 3;
            }
        }
        selected.push_back(r);
    }
    if (opt.limit > 0 && static_cast<int>(selected.size()) > opt.limit) {
        selected.resize(static_cast<std::size_t>(opt.limit));
    }
    if (selected.empty()) {
        std::cerr << "egar-ev1-pilot FAIL: no runs selected\n";
        return 1;
    }
    if (!opt.seed_trajectory_id_override.empty()) {
        for (const auto& id : opt.seed_trajectory_id_override) {
            if (id.empty() || !lib.count(id)) {
                std::cerr << "egar-ev1-pilot FAIL: --seed-trajectory-ids requested id missing "
                             "from acquisition lib (no fallback): "
                          << id << "\n";
                return 3;
            }
        }
        for (auto& r : selected) {
            r.seed_trajectory_ids = opt.seed_trajectory_id_override;
            if (r.expected_trajectory_id.empty() && r.seed_trajectory_ids.size() == 1) {
                r.expected_trajectory_id = r.seed_trajectory_ids.front();
            }
        }
    }
    // FIXED-PLAN-1: refuse identical cleaned eval/seed goals before any inference.
    if (!opt.fixed_plan.empty() && !injection_modes.empty()) {
        for (const auto& r : selected) {
            for (const auto& id : r.seed_trajectory_ids) {
                if (id.empty()) {
                    continue;
                }
                const auto& seed_goal = lib.at(id).record.goal;
                if (identicalCleanedGoals(r.eval_goal, seed_goal)) {
                    std::cerr << "egar-ev1-pilot FAIL: FIXED-PLAN-1 identical cleaned "
                                 "acquisition/evaluation goals (run="
                              << r.run_id << " seed=" << id << ")\n";
                    return 3;
                }
            }
        }
    }

    fs::create_directories(opt.out_dir);
    const fs::path runs_root = opt.out_dir / "runs";
    const fs::path blind_dir = opt.out_dir / "reviewer_packet" / "responses";
    const fs::path operator_dir = opt.out_dir / "operator_only_DO_NOT_SHARE";
    fs::create_directories(blind_dir);
    fs::create_directories(operator_dir);

    fs::path retrieval = opt.retrieval_config;
    if (retrieval.empty()) {
        retrieval = pilot_root / man.retrieval_config_relpath;
    }

    json matrix_json = json::array();
    for (const auto& r : selected) {
        matrix_json.push_back({{"run_id", r.run_id},
                               {"task_id", r.task_id},
                               {"condition", r.condition},
                               {"repeat", r.repeat},
                               {"expected_trajectory_id", r.expected_trajectory_id},
                               {"seed_trajectory_ids", r.seed_trajectory_ids},
                               {"eval_goal", r.eval_goal},
                               {"evidence_path", r.evidence_path}});
    }
    writeTextFile(opt.out_dir / "ev1_run_matrix.json", matrix_json.dump(2));

    const json synth_budget_record = {
        {"protocol", "SYNTH-BUDGET-1"},
        {"synthesis_num_predict", opt.synthesis_num_predict},
        {"planner_max_tokens", 512},
        {"shared_generation_ceiling", "unset"},
        {"config_injection", "workspace/config.json before engine start"},
        {"engine_child_clears", json::array({"THOTH_GENERATION_MAX_TOKENS"})},
        {"selected_runs", static_cast<int>(selected.size())},
        {"manifest", opt.manifest.string()},
        {"acquisition_lib", opt.acquisition_lib.string()},
        {"out_dir", opt.out_dir.string()}};
    writeTextFile(opt.out_dir / "SYNTH_BUDGET1_CONFIG.json", synth_budget_record.dump(2) + "\n");
    std::cout << "SYNTH-BUDGET-1 synthesis_num_predict=" << opt.synthesis_num_predict
              << " planner_max_tokens=512 (workspace config.json per run)\n";

    const json footer_ab_record = {
        {"protocol", "SYNTH-FOOTER-AB-1"},
        {"temporary", true},
        {"remove_after_experiment", true},
        {"synthesis_footer_variant", opt.synthesis_footer_variant},
        {"engine_child_env", "THOTH_SYNTHESIS_FOOTER_VARIANT"},
        {"default_when_unset", "revised"},
        {"synthesis_num_predict", opt.synthesis_num_predict},
        {"planner_max_tokens", 512},
        {"n_ctx_expected", 8192},
        {"note", "n_ctx is a server setting; pilot does not change it"},
        {"selected_runs", static_cast<int>(selected.size())},
        {"manifest", opt.manifest.string()},
        {"out_dir", opt.out_dir.string()}};
    writeTextFile(opt.out_dir / "SYNTH_FOOTER_AB_CONFIG.json", footer_ab_record.dump(2) + "\n");
    std::cout << "SYNTH-FOOTER-AB-1 synthesis_footer_variant=" << opt.synthesis_footer_variant
              << " (engine child THOTH_SYNTHESIS_FOOTER_VARIANT; temporary)\n";

    std::string fixed_plan_sha256;
    std::string fixed_retrieval_query;
    std::string fixed_synthesis_task;
    if (!opt.fixed_plan.empty()) {
        // Probe identity against the first selected goal; engine still validates per run.
        Plan probe;
        std::string probe_error;
        if (!Thoth::loadFixedExperimentalPlanFile(
                opt.fixed_plan.string(), selected.front().eval_goal, probe, probe_error)) {
            std::cerr << "egar-ev1-pilot FAIL: fixed plan validation failed for first selected goal: "
                      << probe_error << "\n";
            return 1;
        }
        fixed_plan_sha256 = Thoth::fixedExperimentalPlanSha256(probe);
        fixed_retrieval_query = Thoth::fixedExperimentalRetrievalQuery(probe);
        fixed_synthesis_task = Thoth::fixedExperimentalSynthesisTask(probe);
        json run_goal_fingerprints = json::array();
        for (const auto& r : selected) {
            json seeds_fp = json::array();
            for (const auto& id : r.seed_trajectory_ids) {
                if (id.empty() || !lib.count(id)) {
                    continue;
                }
                seeds_fp.push_back(
                    {{"trajectory_id", id},
                     {"goal_cleaned_sha256", cleanedGoalFingerprint(lib.at(id).record.goal)}});
            }
            run_goal_fingerprints.push_back(
                {{"run_id", r.run_id},
                 {"task_id", r.task_id},
                 {"eval_goal_cleaned_sha256", cleanedGoalFingerprint(r.eval_goal)},
                 {"expected_trajectory_id", r.expected_trajectory_id},
                 {"seed_trajectory_ids", r.seed_trajectory_ids},
                 {"seeds", seeds_fp}});
        }
        const json fixed_plan_record = {
            {"protocol", "FIXED-PLAN-1"},
            {"fixed_plan", opt.fixed_plan.string()},
            {"fixed_plan_sha256", fixed_plan_sha256},
            {"retrieval_query", fixed_retrieval_query},
            {"synthesis_task", fixed_synthesis_task},
            {"synthesis_trajectory_injection_modes", injection_modes},
            {"seed_trajectory_id_override", opt.seed_trajectory_id_override},
            {"run_goal_fingerprints", run_goal_fingerprints},
            {"reflection", "THOTH_MAX_REFLECTIONS=0"},
            {"selected_base_runs", static_cast<int>(selected.size())},
            {"expanded_arms",
             static_cast<int>(selected.size() * injection_modes.size())}};
        writeTextFile(opt.out_dir / "FIXED_PLAN1_CONFIG.json", fixed_plan_record.dump(2) + "\n");
        std::cout << "FIXED-PLAN-1 plan=" << opt.fixed_plan
                  << " sha256=" << fixed_plan_sha256.substr(0, 12)
                  << " arms=" << injection_modes.size() << "\n";
    }

    if (opt.dry_structure_only) {
        // Prove injection path without live inference: one disposable workspace config.
        const fs::path dry_ws = opt.out_dir / "dry_structure_workspace_probe";
        fs::remove_all(dry_ws);
        fs::create_directories(dry_ws);
        writeWorkspaceSynthesisBudgetConfig(dry_ws, opt.synthesis_num_predict);
        if (!verifyWorkspaceSynthesisBudgetConfig(dry_ws, opt.synthesis_num_predict)) {
            std::cerr << "egar-ev1-pilot FAIL: dry-structure config injection verification failed\n";
            return 1;
        }
        writeTextFile(dry_ws / "SYNTH_FOOTER_VARIANT.txt", opt.synthesis_footer_variant + "\n");
        const std::string dry_footer = readTextFile(dry_ws / "SYNTH_FOOTER_VARIANT.txt");
        if (dry_footer.find(opt.synthesis_footer_variant) == std::string::npos) {
            std::cerr << "egar-ev1-pilot FAIL: dry-structure footer variant probe mismatch\n";
            return 1;
        }
        std::cout << "Wrote structured run matrix (" << selected.size()
                  << " runs). Live engine execution skipped (--dry-structure).\n";
        std::cout << "Dry config probe OK: " << (dry_ws / "config.json") << "\n";
        std::cout << "Dry footer variant probe OK: " << opt.synthesis_footer_variant << "\n";
        return 0;
    }

    if (opt.require_external_768) {
        Config probeCfg;
        probeCfg.database_path = (opt.out_dir / "embed_probe.db").string();
        EmbeddingEngine probe(EmbeddingEngine::Method::External, &probeCfg);
        const auto pin = probe.makeCompatibilityId();
        const auto sample = lib.begin()->second.record.embedding_compat_id;
        if (pin.empty() || sample.empty() || pin != sample) {
            std::cerr << "egar-ev1-pilot FAIL: External-768 compat pin mismatch live='" << pin
                      << "' lib='" << sample << "'\n";
            return 4;
        }
        if (lib.begin()->second.record.embedding.size() != 768) {
            std::cerr << "egar-ev1-pilot FAIL: acquisition embedding dim != 768\n";
            return 4;
        }
        std::cout << "External-768 compat pin OK: " << pin << "\n";
    }

    std::vector<DeliveryAuditRow> audits;
    json blinding_map = json::object();
    int blind_serial = 1;

    struct ArmPlan {
        RunPlan base;
        std::string arm_run_id;
        std::string injection_mode;
    };
    std::vector<ArmPlan> arms;
    for (const auto& plan : selected) {
        if (injection_modes.empty()) {
            arms.push_back({plan, plan.run_id, ""});
            continue;
        }
        for (const auto& mode : injection_modes) {
            ArmPlan arm;
            arm.base = plan;
            arm.injection_mode = mode;
            arm.arm_run_id = plan.run_id + "-inj-" + mode;
            arms.push_back(std::move(arm));
        }
    }

    for (const auto& arm : arms) {
        const auto& plan = arm.base;
        const fs::path ws = runs_root / arm.arm_run_id;
        fs::remove_all(ws);
        fs::create_directories(ws / "logs");
        fs::create_directories(ws / "evidence" / plan.task_id);
        fs::create_directories(ws / "goals");

        if (fs::exists(retrieval)) {
            fs::copy_file(retrieval, ws / "retrieval_config.json",
                          fs::copy_options::overwrite_existing);
        }

        writeWorkspaceSynthesisBudgetConfig(ws, opt.synthesis_num_predict);
        if (!verifyWorkspaceSynthesisBudgetConfig(ws, opt.synthesis_num_predict)) {
            std::cerr << "egar-ev1-pilot FAIL: workspace config.json synthesis budget mismatch for "
                      << arm.arm_run_id << "\n";
            return 5;
        }

        const fs::path goal_file = ws / "goals" / (plan.task_id + ".txt");
        writeTextFile(goal_file, plan.eval_goal);
        const fs::path evidence_file = ws / "evidence" / plan.task_id / "evidence.md";
        if (!plan.evidence_path.empty() && fs::exists(plan.evidence_path)) {
            fs::copy_file(plan.evidence_path, evidence_file, fs::copy_options::overwrite_existing);
        } else {
            writeTextFile(evidence_file, plan.evidence_path);
        }

        std::vector<Memory::CognateTrajectoryRecord> seeds;
        json seed_fps = json::array();
        for (const auto& id : plan.seed_trajectory_ids) {
            if (id.empty()) {
                continue;
            }
            seeds.push_back(lib.at(id).record);
            seed_fps.push_back({{"trajectory_id", id},
                                {"goal_cleaned_sha256",
                                 cleanedGoalFingerprint(lib.at(id).record.goal)}});
        }
        // Same frozen trajectory snapshot for every fixed-plan arm (including off).
        buildTrajectoryOnlySnapshot(ws / "memory.db", seeds);

        DeliveryAuditRow audit;
        audit.run_id = arm.arm_run_id;
        audit.task_id = plan.task_id;
        audit.condition = plan.condition;
        audit.expected_id = plan.expected_trajectory_id;
        audit.synthesis_trajectory_injection_mode = arm.injection_mode;
        audit.fixed_plan_sha256 = fixed_plan_sha256;
        audit.fixed_retrieval_query = fixed_retrieval_query;
        audit.fixed_synthesis_task = fixed_synthesis_task;
        audit.eval_goal_cleaned_sha256 = cleanedGoalFingerprint(plan.eval_goal);
        audit.seed_goal_fingerprints = seed_fps;
        {
            Config cfg;
            cfg.database_path = (ws / "memory.db").string();
            Memory memory(cfg);
            audit.start_counts = countsOf(memory);
            audit.isolation_ok =
                isolationTrajectoryOnly(audit.start_counts, static_cast<int>(seeds.size()));
        }
        if (!audit.isolation_ok) {
            std::cerr << "egar-ev1-pilot FAIL: isolation violated before run " << arm.arm_run_id
                      << "\n";
            return 5;
        }

        writeTextFile(ws / "SYNTH_FOOTER_VARIANT.txt", opt.synthesis_footer_variant + "\n");
        if (!arm.injection_mode.empty()) {
            writeTextFile(ws / "SYNTH_TRAJECTORY_INJECTION.txt", arm.injection_mode + "\n");
        }

        const bool fixed_plan_arm = !opt.fixed_plan.empty();
        const auto idx = runEngineProcess(
            opt.engine, ws, {"--index-directory", (ws / "evidence" / plan.task_id).string()},
            std::min(opt.timeout_seconds, 120), opt.live, opt.synthesis_footer_variant,
            arm.injection_mode, fixed_plan_arm);
        if (idx.timed_out || !idx.exited || idx.exit_code != 0) {
            std::cerr << "egar-ev1-pilot FAIL: index failed for " << arm.arm_run_id
                      << " exit=" << idx.exit_code << " timed_out=" << idx.timed_out << "\n"
                      << idx.output << "\n";
            return 6;
        }

        std::vector<std::string> goal_args = {
            "--fixed-evidence-goal", goal_file.string(), "--evidence-directory",
            (ws / "evidence" / plan.task_id).string()};
        if (fixed_plan_arm) {
            goal_args.push_back("--fixed-plan");
            goal_args.push_back(opt.fixed_plan.string());
        }
        const auto goal_run = runEngineProcess(
            opt.engine,
            ws,
            goal_args,
            opt.timeout_seconds,
            opt.live,
            opt.synthesis_footer_variant,
            arm.injection_mode,
            fixed_plan_arm);
        writeTextFile(ws / "engine_stdout.txt", goal_run.output);
        if (goal_run.output.find("FIXED_EVIDENCE_GOAL") != std::string::npos) {
            const auto pos = goal_run.output.find("FIXED_EVIDENCE_GOAL");
            audit.terminal_state = goal_run.output.substr(pos);
            if (audit.terminal_state.size() > 80) {
                audit.terminal_state.resize(80);
            }
        } else if (goal_run.timed_out) {
            audit.terminal_state = "TIMEOUT";
        } else {
            audit.terminal_state = "EXIT_" + std::to_string(goal_run.exit_code);
        }

        // Prefer workspace-root logs (thoth-engine / LX convention); fall back to logs/.
        fs::path app_log = ws / "app_log.jsonl";
        if (!fs::exists(app_log)) {
            app_log = ws / "logs" / "app_log.jsonl";
        }
        fs::path decision_trace = ws / "decision_trace.jsonl";
        if (!fs::exists(decision_trace)) {
            decision_trace = ws / "logs" / "decision_trace.jsonl";
        }

        const auto inj = parseInjectionLogs(app_log);
        audit.injected_id = inj.injected_id;
        audit.unboosted = inj.unboosted;
        audit.plan_reuse_observed = inj.plan_reuse;
        audit.strategy_injection_observed = inj.strategy_injection;
        if (!inj.fixed_plan_sha256.empty()) {
            audit.fixed_plan_sha256 = inj.fixed_plan_sha256;
        }
        if (!inj.fixed_retrieval_query.empty()) {
            audit.fixed_retrieval_query = inj.fixed_retrieval_query;
        }
        if (!inj.fixed_synthesis_task.empty()) {
            audit.fixed_synthesis_task = inj.fixed_synthesis_task;
        }
        audit.synthesis_trajectory_injection_audit = inj.synthesis_trajectory_injection_audit;
        const json trace_synth = extractSynthesisTrajectoryInjectionAudit(decision_trace);
        if (!trace_synth.empty()) {
            audit.synthesis_trajectory_injection_audit = trace_synth;
            if (audit.injected_id.empty() && trace_synth.contains("trajectory_id")) {
                audit.injected_id = trace_synth.value("trajectory_id", "");
            }
        }
        if (fixed_plan_arm && !inj.fixed_plan_execution) {
            std::cerr << "EV1 WARN: FIXED_PLAN_EXECUTION not observed for " << arm.arm_run_id
                      << "\n";
        }
        if (!arm.injection_mode.empty()) {
            const json& sa = audit.synthesis_trajectory_injection_audit;
            const bool audit_present = synthesisAuditPresent(sa);
            const bool experience_injected = sa.value("experience_injected", false);
            std::string selected_id = sa.value("trajectory_id", "");
            if (!selected_id.empty()) {
                audit.injected_id = selected_id;
            } else {
                selected_id = audit.injected_id;
            }
            // Preserve full synthesis audit (including skip_reason) as recorded above.
            audit.status = classifySynthesisDelivery(
                arm.injection_mode, experience_injected, audit_present,
                plan.expected_trajectory_id, selected_id, inj.instrumentation_available);
        } else {
            audit.status = classifyDelivery(plan.condition, plan.expected_trajectory_id,
                                            inj.trajectory_injection, inj.injected_id,
                                            inj.instrumentation_available);
        }
        // Contamination soft-fail flag: traj-only snapshots should not emit plan/strategy inject.
        if ((inj.plan_reuse || inj.strategy_injection) && audit.isolation_ok) {
            std::cerr << "EV1 WARN: plan/strategy injection observed on traj-only snapshot for "
                      << arm.arm_run_id << "\n";
        }

        const std::string response = extractResponseFromDecisionTrace(decision_trace);
        audit.response_sha256 = response.empty() ? "" : Thoth::sha256Hex(response);
        audit.blind_item_id = "R" + std::string(blind_serial < 10 ? "0" : "")
            + std::to_string(blind_serial);
        ++blind_serial;

        writeBlindResponsePacket(blind_dir / (audit.blind_item_id + ".md"), audit.blind_item_id,
                                 plan.eval_goal, readTextFile(evidence_file),
                                 response.empty() ? "[NO_RESPONSE_EXTRACTED]" : response);
        writeTextFile(ws / "response.txt", response);
        writeTextFile(ws / "delivery_audit.json", auditToJson(audit).dump(2));

        blinding_map[audit.blind_item_id] = {{"run_id", arm.arm_run_id},
                                             {"base_run_id", plan.run_id},
                                             {"task_id", plan.task_id},
                                             {"condition", plan.condition},
                                             {"repeat", plan.repeat},
                                             {"synthesis_trajectory_injection_mode",
                                              arm.injection_mode},
                                             {"delivery_status", deliveryStatusName(audit.status)}};
        audits.push_back(audit);

        std::cout << "RUN " << arm.arm_run_id << " delivery=" << deliveryStatusName(audit.status)
                  << " isolation_ok=" << audit.isolation_ok
                  << " inj=" << (arm.injection_mode.empty() ? "-" : arm.injection_mode)
                  << " terminal=" << audit.terminal_state << "\n";
    }

    writeTextFile(operator_dir / "BLINDING_MAP.json", blinding_map.dump(2));
    json audit_all = json::array();
    for (const auto& a : audits) {
        audit_all.push_back(auditToJson(a));
    }
    writeTextFile(opt.out_dir / "delivery_audits.json", audit_all.dump(2));

    printStratum("all_runs", summarize(audits));
    std::vector<DeliveryAuditRow> injected_only;
    for (const auto& a : audits) {
        if (a.status == DeliveryStatus::Injected) {
            injected_only.push_back(a);
        }
    }
    printStratum("delivery_stratified_INJECTED_only", summarize(injected_only));
    std::cout << "Blind packets: " << blind_dir << "\n";
    std::cout << "Operator blinding map: " << (operator_dir / "BLINDING_MAP.json") << "\n";
    std::cout << "Grading remains independent sealed rubric; success_score is not primary.\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    bool self_test = false;
    bool pilot = false;
    bool export_acq = false;
    bool require_external_768 = false;
    bool dry_structure = false;
    fs::path manifest;
    fs::path acquisition_lib;
    fs::path out_dir = "ev1_out";
    fs::path frozen_db;
    fs::path acquisition_goals_dir;
    fs::path oracle_map;
    fs::path engine;
    fs::path pilot_root;
    fs::path retrieval_config;
    fs::path fixed_plan;
    std::string compat_pin;
    std::string conditions_csv;
    std::string synthesis_trajectory_injection_csv;
    std::string seed_trajectory_ids_csv;
    std::string run_id;
    std::string execution = "live";
    int limit = 0;
    int timeout_seconds = 900;
    int synthesis_num_predict = 512;
    std::string synthesis_footer_variant = "revised";

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string(name) + " requires a value");
            }
            return argv[++i];
        };
        try {
            if (arg == "--self-test") {
                self_test = true;
            } else if (arg == "--pilot") {
                pilot = true;
            } else if (arg == "--export-acquisition") {
                export_acq = true;
            } else if (arg == "--dry-structure") {
                dry_structure = true;
            } else if (arg == "--require-external-768") {
                require_external_768 = true;
            } else if (arg == "--manifest") {
                manifest = need("--manifest");
            } else if (arg == "--acquisition-lib") {
                acquisition_lib = need("--acquisition-lib");
            } else if (arg == "--out") {
                out_dir = need("--out");
            } else if (arg == "--frozen-db") {
                frozen_db = need("--frozen-db");
            } else if (arg == "--acquisition-goals-dir") {
                acquisition_goals_dir = need("--acquisition-goals-dir");
            } else if (arg == "--compat-pin") {
                compat_pin = need("--compat-pin");
            } else if (arg == "--oracle-map") {
                oracle_map = need("--oracle-map");
            } else if (arg == "--engine") {
                engine = need("--engine");
            } else if (arg == "--pilot-root") {
                pilot_root = need("--pilot-root");
            } else if (arg == "--retrieval-config") {
                retrieval_config = need("--retrieval-config");
            } else if (arg == "--fixed-plan") {
                fixed_plan = need("--fixed-plan");
            } else if (arg == "--synthesis-trajectory-injection") {
                synthesis_trajectory_injection_csv =
                    need("--synthesis-trajectory-injection");
            } else if (arg == "--seed-trajectory-ids") {
                seed_trajectory_ids_csv = need("--seed-trajectory-ids");
            } else if (arg == "--conditions") {
                conditions_csv = need("--conditions");
            } else if (arg == "--run-id") {
                run_id = need("--run-id");
            } else if (arg == "--limit") {
                limit = std::stoi(need("--limit"));
            } else if (arg == "--timeout-seconds") {
                timeout_seconds = std::stoi(need("--timeout-seconds"));
            } else if (arg == "--synthesis-num-predict") {
                synthesis_num_predict = std::stoi(need("--synthesis-num-predict"));
            } else if (arg == "--synthesis-footer-variant") {
                synthesis_footer_variant = need("--synthesis-footer-variant");
            } else if (arg == "--execution") {
                execution = need("--execution");
            } else if (arg == "--help" || arg == "-h") {
                printLaunchHelp();
                return 0;
            } else {
                std::cerr << "unknown argument: " << arg << "\n";
                printLaunchHelp();
                return 1;
            }
        } catch (const std::exception& ex) {
            std::cerr << "egar-ev1-pilot FAIL: " << ex.what() << "\n";
            return 1;
        }
    }

    const int mode_count = (self_test ? 1 : 0) + (pilot ? 1 : 0) + (export_acq ? 1 : 0);
    if (mode_count == 0) {
        self_test = true;
    }
    if (mode_count > 1) {
        std::cerr << "choose one of --self-test, --export-acquisition, or --pilot\n";
        return 1;
    }

    try {
        if (self_test) {
            return runSelfTest();
        }
        if (export_acq) {
            if (frozen_db.empty() || out_dir.empty()) {
                std::cerr << "--export-acquisition requires --frozen-db and --out\n";
                return 1;
            }
            return exportAcquisitionLibrary(frozen_db, acquisition_goals_dir, out_dir, compat_pin);
        }

        PilotOptions opt;
        opt.manifest = manifest;
        opt.acquisition_lib = acquisition_lib;
        opt.oracle_map = oracle_map;
        opt.engine = engine;
        opt.pilot_root = pilot_root;
        opt.out_dir = out_dir;
        opt.retrieval_config = retrieval_config;
        opt.fixed_plan = fixed_plan;
        opt.run_id_filter = run_id;
        opt.limit = limit;
        opt.timeout_seconds = timeout_seconds;
        opt.synthesis_num_predict = synthesis_num_predict;
        opt.synthesis_footer_variant = synthesis_footer_variant;
        opt.live = (execution != "mock");
        opt.require_external_768 = require_external_768;
        opt.dry_structure_only = dry_structure;
        if (!synthesis_trajectory_injection_csv.empty()) {
            opt.synthesis_trajectory_injection_modes =
                parseSynthesisTrajectoryInjectionModes(synthesis_trajectory_injection_csv);
        }
        if (!seed_trajectory_ids_csv.empty()) {
            opt.seed_trajectory_id_override = parseCsvList(seed_trajectory_ids_csv);
            if (opt.seed_trajectory_id_override.empty()) {
                std::cerr << "egar-ev1-pilot FAIL: --seed-trajectory-ids requires at least one id\n";
                return 1;
            }
        }
        if (!conditions_csv.empty()) {
            std::stringstream ss(conditions_csv);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) {
                    opt.condition_filter.insert(item);
                }
            }
        }
        if (opt.manifest.empty() || opt.acquisition_lib.empty()) {
            std::cerr << "--pilot requires --manifest and --acquisition-lib\n";
            printLaunchHelp();
            return 1;
        }
        if (!opt.dry_structure_only && opt.engine.empty()) {
            std::cerr << "--pilot requires --engine <thoth-engine> (or --dry-structure)\n";
            return 1;
        }
        return runPilot(opt);
    } catch (const std::exception& ex) {
        std::cerr << "egar-ev1-pilot FAIL: " << ex.what() << "\n";
        return 1;
    }
}
