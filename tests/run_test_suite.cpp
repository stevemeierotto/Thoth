/*
 * Headless driver for docs/TEST_SUITE.md (TC-01–TC-07).
 * Uses BasicAgentPlugin — no GUI.
 *
 * Tiers:
 *   --dev   Fast path: TfIdf embeddings, mock LLM, tiny corpus, cached index (no live LLM).
 *   --full  Production regression: configured inference backend (default llama_cpp) +
 *           external embeddings (~40 min). Requires reachable chat + embed servers.
 */
#include "basic_agent_plugin.h"
#include "file_handler.h"
#include "inference_backend_probe.h"
#include "inference_endpoint.h"
#include "runtime_bootstrap.h"
#include "executive_controller.h"
#include "benchmark_context.h"
#include "corpus_create.h"
#include "retrieval_step_query.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <json.hpp>

namespace fs = std::filesystem;
using json = nlohmann::json;

enum class SuiteTier { Dev, Full };

static SuiteTier parseTier(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--dev") return SuiteTier::Dev;
        if (arg == "--full") return SuiteTier::Full;
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: run_test_suite [--dev|--full]\n"
                      << "  --dev   Fast mock path (default; no Ollama)\n"
                      << "  --full  Full Ollama regression\n";
            std::exit(0);
        }
    }
    return SuiteTier::Dev;
}

static void configureDevTier(const std::string& indexPath) {
    setenv("THOTH_TEST_SUITE_DEV", "1", 1);
    setenv("THOTH_MOCK_LLM", "true", 1);
    setenv("THOTH_TEST_SUITE_INDEX", indexPath.c_str(), 1);
}

static void configureFullTier() {
    unsetenv("THOTH_TEST_SUITE_DEV");
    unsetenv("THOTH_MOCK_LLM");
    unsetenv("THOTH_TEST_SUITE_INDEX");
}

static void truncateLog(const std::string& path) {
    std::ofstream out(path, std::ios::trunc);
}

static std::vector<json> loadJsonl(const std::string& path) {
    std::vector<json> entries;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            entries.push_back(json::parse(line));
        } catch (...) {
        }
    }
    return entries;
}

static json benchDiagnostics(const json& entry) {
    if (entry.contains("diagnostics") && entry["diagnostics"].is_object()) {
        return entry["diagnostics"];
    }
    return entry;
}

static double jsonDouble(const json& obj, const char* key, double fallback = 0.0) {
    if (!obj.is_object() || !obj.contains(key) || obj[key].is_null()) {
        return fallback;
    }
    try {
        return obj[key].get<double>();
    } catch (...) {
        return fallback;
    }
}

static bool isGragScoringType(const std::string& scoringType) {
    return scoringType == "grag" || scoringType == "grag_hybrid" ||
           scoringType == "rag_hybrid" || scoringType == "grag_blended_hybrid";
}

static bool chatRetrievalDiagnosticsPresent(const std::vector<json>& bench) {
    for (auto it = bench.rbegin(); it != bench.rend(); ++it) {
        const json d = benchDiagnostics(*it);
        const std::string st = d.contains("scoring_type") && d["scoring_type"].is_string()
            ? d["scoring_type"].get<std::string>() : "";
        if (!isGragScoringType(st)) {
            continue;
        }
        if (d.value("alpha", 0.0) <= 0.0) {
            continue;
        }
        if (!d.contains("breakdowns") || !d["breakdowns"].is_array() || d["breakdowns"].empty()) {
            continue;
        }
        for (const auto& row : d["breakdowns"]) {
            if (row.is_object() && row.value("final_score", 0.0) > 0.0) {
                return true;
            }
        }
    }
    return false;
}

static json metadataObject(const json& event) {
    if (event.contains("metadata") && event["metadata"].is_object()) {
        return event["metadata"];
    }
    return json::object();
}

static std::vector<json> routingDecisions(const std::vector<json>& applog) {
    std::vector<json> out;
    for (const auto& e : applog) {
        if (e.value("event_name", "") == "routing_decision") {
            out.push_back(e.value("metadata", json::object()));
        }
    }
    return out;
}

static std::vector<json> traceEvents(const std::vector<json>& trace) {
    std::vector<json> events;
    for (const auto& entry : trace) {
        if (entry.contains("event_type")) {
            events.push_back({
                {"name", entry.value("event_type", "")},
                {"metadata", entry.value("metadata", json::object())}
            });
        }
        if (entry.contains("stages") && entry["stages"].is_array()) {
            for (const auto& stage : entry["stages"]) {
                events.push_back({
                    {"name", stage.value("name", "")},
                    {"metadata", stage.value("metadata", json::object())}
                });
            }
        }
    }
    return events;
}

/** The plan RETRIEVAL step whose diagnostics TC-03 checks. */
struct ExecutedRetrievalStep {
    std::string plan_id;
    std::string step_id;
    json payload = json::object();
};

/**
 * Resolve the plan that the most recent PLAN_COMPLETED finished, its first
 * RETRIEVAL step, and that step's payload as of its last STEP_STARTED
 * (latest PLAN_CREATED / PLAN_REVISED snapshot for the same plan_id).
 */
static ExecutedRetrievalStep resolveExecutedRetrievalStep(const std::vector<json>& trace) {
    ExecutedRetrievalStep out;
    for (auto it = trace.rbegin(); it != trace.rend(); ++it) {
        if (it->value("event_type", "") == "PLAN_COMPLETED") {
            out.plan_id = it->value("plan_id", "");
            break;
        }
    }
    if (out.plan_id.empty()) {
        return out;
    }
    for (const auto& e : trace) {
        if (e.value("event_type", "") == "STEP_STARTED"
            && e.value("plan_id", "") == out.plan_id
            && metadataObject(e).value("step_type", -1) == 1) {
            out.step_id = e.value("step_id", "");
            break;
        }
    }
    if (out.step_id.empty()) {
        return out;
    }
    json snapshotPayload = json::object();
    for (const auto& e : trace) {
        const std::string type = e.value("event_type", "");
        if (e.value("plan_id", "") != out.plan_id) {
            continue;
        }
        if (type == "PLAN_CREATED" || type == "PLAN_REVISED") {
            const json meta = metadataObject(e);
            snapshotPayload = json::object();
            if (meta.contains("plan") && meta["plan"].is_object()
                && meta["plan"].contains("steps") && meta["plan"]["steps"].is_array()) {
                for (const auto& s : meta["plan"]["steps"]) {
                    if (s.is_object() && s.value("step_id", "") == out.step_id
                        && s.contains("payload") && s["payload"].is_object()) {
                        snapshotPayload = s["payload"];
                    }
                }
            }
        } else if (type == "STEP_STARTED" && e.value("step_id", "") == out.step_id) {
            out.payload = snapshotPayload;
        }
    }
    return out;
}

/** Latest grag_benchmark diagnostics row for exactly this plan_id + step_id. */
static json retrievalDiagnosticsFor(const std::vector<json>& bench,
                                    const ExecutedRetrievalStep& step) {
    for (auto it = bench.rbegin(); it != bench.rend(); ++it) {
        const json d = benchDiagnostics(*it);
        if (d.is_object() && d.value("plan_id", "") == step.plan_id
            && d.value("step_id", "") == step.step_id) {
            return d;
        }
    }
    return json();
}

static bool nearlyEqual(double a, double b) {
    return std::fabs(a - b) <= 1e-6;
}

struct RunFlags {
    std::atomic<bool> plan_completed{false};
    std::atomic<bool> executing{false};
    std::atomic<bool> retrieval_diagnostics{false};
};

static bool waitMs(int ms, const std::function<bool()>& done) {
    const int step = 100;
    for (int elapsed = 0; elapsed < ms; elapsed += step) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
    }
    return done();
}

static bool report(const char* tc, const char* name, bool pass, const char* reason = "") {
    std::cout << (pass ? "  PASS  " : "  FAIL  ") << tc << " | " << name;
    if (!pass && reason && *reason) {
        std::cout << "\n         -> " << reason;
    }
    std::cout << "\n";
    return pass;
}

/** RAII: emit TEST_SUITE_COMPLETE on normal exit, TEST_SUITE_ABORTED if scope exits early. */
class TestSuiteRunRecorder {
public:
    TestSuiteRunRecorder(Thoth::BenchmarkRun& run, bool devTier) : run_(run), devTier_(devTier) {}

    ~TestSuiteRunRecorder() {
        if (!finished_) {
            run_.emit("TEST_SUITE_ABORTED", payload());
        }
    }

    void complete(int failures) {
        failures_ = failures;
        run_.emit("TEST_SUITE_COMPLETE", payload());
        finished_ = true;
    }

private:
    nlohmann::json payload() const {
        return {{"failed", failures_}, {"tier", devTier_ ? "dev" : "full"}};
    }

    Thoth::BenchmarkRun& run_;
    bool devTier_;
    int failures_ = 0;
    bool finished_ = false;
};

static void writeTestCorpus() {
    FileHandler fh;
    const fs::path corpus = fs::path(fh.getAgentWorkspacePath("rag/test_suite_corpus"));
    fs::create_directories(corpus);
    auto write = [&](const char* name, const char* body) {
        std::ofstream out(corpus / name);
        out << body;
    };
    write("grag_overview.md",
          "GRAG (Goal-Relative Adaptive Graph Retrieval) uses goal embedding G and current state C. "
          "Direction D = G - C steers retrieval. Indexes include codebase_index and conversations_index. "
          "Adaptive alpha blends query similarity with directional scoring.\n");
    write("executive_controller.md",
          "ExecutiveController state machine: IDLE, PLANNING, EXECUTING_STEP, OBSERVING_RESULT, "
          "REVISING_PLAN, COMPLETED. Plans include RETRIEVAL steps before LLM steps.\n");
    write("indexes.md",
          "GRAG multi-index routing uses PLAN_AWARE, GOAL_ONLY, and CONVERSATIONAL modes. "
          "PLAN_AWARE scans codebase_index when a goal is active.\n");
}

static void resetPlanTemplatesForTestRun() {
    FileHandler fh;
    const fs::path dir = fs::path(fh.getAgentWorkspacePath("prompt_templates"));
    for (const char* name : {"plan_generation.tmpl", "plan_revision.tmpl"}) {
        std::error_code ec;
        fs::remove(dir / name, ec);
    }
}

static bool ingestTestCorpus(BasicAgentPlugin& plugin, const std::string& corpusPath,
                             int timeoutMs) {
    for (const char* name : {"grag_overview.md", "executive_controller.md", "indexes.md"}) {
        try {
            std::ifstream in(fs::path(corpusPath) / name);
            if (!in) {
                std::cerr << "TEST_SUITE: cannot read fixture " << name << "\n";
                return false;
            }
            const std::string content((std::istreambuf_iterator<char>(in)), {});
            const auto accepted = plugin.createCorpusDocument(
                name, content, "test_suite_headless");
            std::string error;
            if (!Thoth::CorpusCreate::hasRequiredAcceptedFields(accepted, error)) {
                std::cerr << "TEST_SUITE: ingestion rejected for " << name << ": " << error << "\n";
                return false;
            }
            const std::string id = accepted.at("document").at("id").get<std::string>();
            bool indexed = false;
            const bool finished = waitMs(timeoutMs, [&] {
                const auto corpus = plugin.listCorpusDocuments();
                for (const auto& document : corpus.at("documents")) {
                    if (document.value("id", "") != id) continue;
                    const auto status = document.value("status", "");
                    indexed = status == "indexed";
                    return indexed || status == "failed";
                }
                return false;
            });
            if (!finished || !indexed) {
                std::cerr << "TEST_SUITE: fixture indexing failed or timed out: " << name << "\n";
                return false;
            }
        } catch (const std::exception& e) {
            std::cerr << "TEST_SUITE: fixture ingestion failed for " << name << ": " << e.what() << "\n";
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    const SuiteTier tier = parseTier(argc, argv);
    const bool devTier = tier == SuiteTier::Dev;

    writeTestCorpus();
    resetPlanTemplatesForTestRun();

    FileHandler fh;
    const std::string corpusPath = fh.getAgentWorkspacePath("rag/test_suite_corpus");
    // Keep pre-session-scope cached chunks from shadowing the owned fixtures by content.
    const std::string indexPath = (fs::path(corpusPath) / "test_suite_session_owned.rag_index.bin").string();

    if (devTier) {
        configureDevTier(indexPath);
        std::cout << "TEST_SUITE tier: dev (mock LLM, TfIdf, cached index)\n";
    } else {
        configureFullTier();
        const auto probe = Thoth::probeInferenceBackend();
        if (!probe.reachable) {
            std::cerr << "TEST_SUITE: inference backend not reachable"
                      << " (backend=" << (probe.backend_name.empty() ? "unknown" : probe.backend_name)
                      << " base=" << probe.base_url
                      << " embed=" << probe.embed_base_url << ")";
            if (!probe.error.empty()) {
                std::cerr << " — " << probe.error;
            }
            std::cerr << "\n"
                      << "  Start llama-server + llama-embed-server (Compose), or set "
                         "THOTH_INFERENCE_BACKEND=ollama with Ollama running.\n";
            return 2;
        }
        std::cout << "TEST_SUITE tier: full (backend=" << probe.backend_name
                  << " at " << probe.base_url << ")\n";
    }

    const std::string tracePath = fh.getAgentWorkspacePath("decision_trace.jsonl");
    const std::string benchPath = fh.getAgentWorkspacePath("grag_benchmark.jsonl");
    const std::string appPath = fh.getAgentWorkspacePath("app_log.jsonl");

    truncateLog(tracePath);
    truncateLog(benchPath);
    // Keep app_log history minimal — truncate for clean routing_decision reads
    truncateLog(appPath);

    const int goalWaitMs = devTier ? 120000 : 600000;
    const int chatWaitMs = devTier ? 30000 : 120000;
    const int execWaitMs = devTier ? 15000 : 60000;

    Thoth::bootstrapRuntimeEnvironment();

    RunFlags flags;
    BasicAgentPlugin plugin;
    plugin.setSessionId("test_suite_headless");
    if (!ingestTestCorpus(plugin, corpusPath, devTier ? 30000 : 120000)) return 2;
    // Ingestion owns indexing; only mark the command processor initialized here.
    plugin.setRagFiles({});

    Thoth::BenchmarkRun benchmarkRun = Thoth::BenchmarkRun::create(
        plugin.buildTestSuiteBenchmarkInputs(!devTier, corpusPath));
    benchmarkRun.bindIndex(plugin.benchmarkIndexEnvironment());
    const Thoth::BenchmarkAttribution suiteAttribution = benchmarkRun.attribution();

    std::cout << "BENCHMARK_ENV run_id=" << benchmarkRun.run_id()
              << " env_hash=" << benchmarkRun.environment_hash()
              << " index_hash=" << benchmarkRun.index_hash()
              << " tier=" << (devTier ? "dev" : "full") << "\n";

    TestSuiteRunRecorder suiteRecorder(benchmarkRun, devTier);

    if (const char* abortSmoke = std::getenv("THOTH_TEST_SUITE_BENCHMARK_ABORT_SMOKE");
        abortSmoke && (std::string(abortSmoke) == "1" || std::string(abortSmoke) == "true")) {
        std::cerr << "TEST_SUITE: benchmark abort smoke — exiting before complete()\n";
        return 2;
    }

    plugin.onEvent = [&](const ControllerEvent& ev) {
        if (ev.type == EventType::PLAN_COMPLETED) flags.plan_completed.store(true);
        if (ev.type == EventType::STEP_STARTED) flags.executing.store(true);
        if (ev.type == EventType::RETRIEVAL_DIAGNOSTICS) flags.retrieval_diagnostics.store(true);
    };

    int failures = 0;
    auto fail = [&](bool ok) { if (!ok) ++failures; };

    // ── TC-01: plain chat, no goal ─────────────────────────────────────────
    std::cout << "\nRunning TC-01 …\n";
    plugin.processInput("What is GRAG?");
    {
        auto routing = routingDecisions(loadJsonl(appPath));
        const json* last = routing.empty() ? nullptr : &routing.back();
        const bool ok = last && (*last).value("goal_active", true) == false
            && (*last).value("routing_mode", "") == "CONVERSATIONAL";
        fail(report("TC-01", "CONVERSATIONAL routing, goal_active=false", ok,
                    "Expected CONVERSATIONAL with no active goal"));
    }

    // ── TC-02 / TC-03: goal execution + GRAG math ──────────────────────────
    std::cout << "Running TC-02 / TC-03 …\n";
    flags.plan_completed.store(false);
    flags.executing.store(false);
    plugin.executeGoal("Analyze the ExecutiveController and summarize its state machine",
                       suiteAttribution);

    const bool goalFinished = waitMs(goalWaitMs, [&] {
        return flags.plan_completed.load();
    });

    const auto trace = loadJsonl(tracePath);
    const auto events = traceEvents(trace);
    std::vector<json> planCreates;
    for (const auto& e : events) {
        if (e.value("name", "") == "PLAN_CREATED") planCreates.push_back(e);
    }
    json chosenPlan;
    for (auto it = planCreates.rbegin(); it != planCreates.rend(); ++it) {
        const json meta = metadataObject(*it);
        if (!meta.contains("plan") || !meta["plan"].is_object()) {
            continue;
        }
        const json& planObj = meta["plan"];
        if (!planObj.contains("steps") || !planObj["steps"].is_array()) {
            continue;
        }
        if (planObj["steps"].size() >= 2) {
            chosenPlan = planObj;
            break;
        }
    }
    fail(report("TC-02", "goal run finished (PLAN_COMPLETED)", goalFinished,
                "Timed out waiting for plan completion (600s)"));
    fail(report("TC-02", "plan has >= 2 steps", chosenPlan.contains("steps") && chosenPlan["steps"].size() >= 2,
                "No PLAN_CREATED with >= 2 steps in trace"));

    int retStart = -1;
    int llmStart = -1;
    for (size_t i = 0; i < events.size(); ++i) {
        if (events[i].value("name", "") != "STEP_STARTED") continue;
        const json meta = metadataObject(events[i]);
        const int st = meta.value("step_type", -1);
        if (st == 1 && retStart < 0) retStart = static_cast<int>(i);
        if (st == 2) llmStart = static_cast<int>(i);
    }
    fail(report("TC-02", "RETRIEVAL STEP_STARTED before LLM", retStart >= 0 && llmStart >= 0 && retStart < llmStart,
                "RETRIEVAL/LLM step order wrong in trace"));

    // TC-03: the executed plan's RETRIEVAL step must rank in the mode its payload
    // selects. A missing retrieval_mode resolves through the pipeline config; the
    // plugin runtime never sets that config mode, so it stays AUTO and resolves to
    // dense_query. Config-GRAG precedence is covered by testDenseQueryBaseline.
    const auto bench = loadJsonl(benchPath);
    const ExecutedRetrievalStep executed = resolveExecutedRetrievalStep(trace);
    const json row = retrievalDiagnosticsFor(bench, executed);
    fail(report("TC-03", "executed plan RETRIEVAL step resolved",
                !executed.plan_id.empty() && !executed.step_id.empty(),
                "No PLAN_COMPLETED with a RETRIEVAL STEP_STARTED in trace"));
    fail(report("TC-03", "diagnostics row for executed plan_id + step_id", row.is_object(),
                "No grag_benchmark.jsonl row matches the executed plan's RETRIEVAL step"));

    std::string requestedMode;
    if (executed.payload.contains("retrieval_mode")
        && executed.payload["retrieval_mode"].is_string()) {
        requestedMode = Thoth::RetrievalStepQuery::trimCopy(
            executed.payload["retrieval_mode"].get<std::string>());
    }
    std::cout << "  INFO  TC-03 | plan_id=" << executed.plan_id
              << " step_id=" << executed.step_id << " retrieval_mode="
              << (requestedMode.empty() ? "(unspecified)" : requestedMode) << "\n";

    if (row.is_object()) {
        const std::string scoringType = row.value("scoring_type", "");
        const double alpha = jsonDouble(row, "alpha", -1.0);
        const double magnitude = jsonDouble(row, "direction_magnitude", -1.0);
        const json weights = row.value("effective_weights", json::object());
        const bool suppressed = row.value("suppress_directional", false);
        const bool directionalActive = row.value("directional_scoring_active", true);
        const bool trajectoryActive = row.value("trajectory_scoring_active", true);

        // goal_present marks plan or goal context (rag.cpp), not proof that a goal
        // embedding reached ranking; goal_source is only stamped on the chat path.
        fail(report("TC-03", "goal_present (plan/goal context)",
                    row.value("goal_present", false),
                    "Goal-run retrieval row lacks goal_present"));

        if (requestedMode.empty() || requestedMode == "dense_query") {
            fail(report("TC-03", "scoring_type == dense_query", scoringType == "dense_query",
                        "Default goal retrieval did not use dense query-only ranking"));
            fail(report("TC-03", "directional scoring inactive",
                        suppressed && !directionalActive
                            && row.value("directional_status", "") == "inactive"
                            && nearlyEqual(alpha, 0.0) && nearlyEqual(magnitude, 0.0),
                        "Dense row shows directional suppression off or nonzero alpha/magnitude"));
            fail(report("TC-03", "effective weights query=1, others 0",
                        nearlyEqual(jsonDouble(weights, "query", -1.0), 1.0)
                            && nearlyEqual(jsonDouble(weights, "direction", -1.0), 0.0)
                            && nearlyEqual(jsonDouble(weights, "keyword", -1.0), 0.0)
                            && nearlyEqual(jsonDouble(weights, "graph", -1.0), 0.0)
                            && nearlyEqual(jsonDouble(weights, "trajectory", -1.0), 0.0)
                            && !trajectoryActive,
                        "Dense row carries non-query contributions"));
        } else if (requestedMode == "goal_directed") {
            // GragScorer labels by alpha; >= 0.01 is required for a live blend.
            const std::string expected = alpha > 0.99 ? "grag_hybrid" : "grag_blended_hybrid";
            fail(report("TC-03", "goal_directed: alpha >= 0.01 and direction_magnitude > 0",
                        alpha >= 0.01 && magnitude > 0.0,
                        "Direction blend collapsed or goal and state embeddings identical"));
            fail(report("TC-03", "goal_directed: scoring_type matches alpha",
                        scoringType == expected,
                        "scoring_type does not match the GRAG label for the reported alpha"));
            fail(report("TC-03", "goal_directed: directional scoring active",
                        !suppressed && directionalActive,
                        "Explicit goal_directed row is suppressed or inactive"));
        } else if (requestedMode == "requirement_directed") {
            fail(report("TC-03", "requirement_directed: scoring_type == rag_hybrid",
                        scoringType == "rag_hybrid",
                        "Requirement-directed row is not query-focused hybrid"));
            fail(report("TC-03", "requirement_directed: directional and trajectory suppressed",
                        suppressed && !directionalActive && !trajectoryActive
                            && nearlyEqual(alpha, 0.0) && nearlyEqual(magnitude, 0.0),
                        "Requirement-directed row kept goal/state/trajectory signal"));
        } else {
            fail(report("TC-03", "known retrieval_mode", false,
                        "Executed RETRIEVAL payload has an unknown retrieval_mode"));
        }
    }

    // ── TC-04 / TC-05: chat during active goal ─────────────────────────────
    std::cout << "Running TC-04 / TC-05 …\n";
    flags.plan_completed.store(false);
    flags.executing.store(false);
    flags.retrieval_diagnostics.store(false);
    plugin.executeGoal("Review the GRAG retrieval implementation", suiteAttribution);
    waitMs(execWaitMs, [&] { return flags.executing.load(); });
    // processInput logs this turn's routing_decision synchronously; it is the
    // only routing_decision producer, so the turn owns exactly one new entry.
    const std::size_t routingBeforeTc04 = routingDecisions(loadJsonl(appPath)).size();
    plugin.processInput("What indexes does GRAG use?");
    {
        const auto routing = routingDecisions(loadJsonl(appPath));
        const bool ownTurn = routing.size() == routingBeforeTc04 + 1;
        const bool planAware = ownTurn
            && routing[routingBeforeTc04].value("routing_mode", "") == "PLAN_AWARE"
            && routing[routingBeforeTc04].value("goal_active", false) == true;
        fail(report("TC-04", "PLAN_AWARE while goal active", planAware,
                    ownTurn ? "TC-04 chat turn routing_decision is not PLAN_AWARE with goal_active=true"
                            : "TC-04 chat turn did not log exactly one routing_decision"));
    }
    waitMs(chatWaitMs, [] { return true; }); // allow retrieval + LLM to finish
    fail(report("TC-05", "retrieval diagnostics signal present",
                flags.retrieval_diagnostics.load() || chatRetrievalDiagnosticsPresent(loadJsonl(benchPath)),
                "No RETRIEVAL_DIAGNOSTICS callback and no scored GRAG rows in grag_benchmark.jsonl"));

    // ── TC-06: no tool hallucination ───────────────────────────────────────
    std::cout << "Running TC-06 …\n";
    const char* questions[] = {
        "Will the scientific reasoning mode work?",
        "What is the current state of the controller?",
        "How does GRAG calculate alpha?"
    };
    for (const char* q : questions) {
        plugin.processInput(q);
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    {
        std::ifstream in(tracePath);
        std::string content((std::istreambuf_iterator<char>(in)), {});
        const bool bad = content.find("gmail_read_labels") != std::string::npos
            || content.find("stock_quote") != std::string::npos;
        fail(report("TC-06", "no unexpected tool names in trace", !bad,
                    "Found suspicious tool invocation in decision_trace.jsonl"));
    }

    // ── TC-07: goal persists after completion ──────────────────────────────
    std::cout << "Running TC-07 …\n";
    flags.plan_completed.store(false);
    plugin.executeGoal("Summarize GRAG directional scoring in one paragraph", suiteAttribution);
    waitMs(goalWaitMs, [&] { return flags.plan_completed.load(); });
    plugin.processInput("What did you find?");
    {
        auto routing = routingDecisions(loadJsonl(appPath));
        bool found = false;
        for (auto it = routing.rbegin(); it != routing.rend(); ++it) {
            if ((*it).value("routing_mode", "") == "PLAN_AWARE"
                && (*it).value("goal_active", false) == true) {
                found = true;
                break;
            }
        }
        fail(report("TC-07", "PLAN_AWARE after PLAN_COMPLETED", found,
                    "goal_active cleared too early after plan completion"));
    }

    std::cout << "\n══════════════════════════════════════════════\n";
    if (failures == 0) {
        std::cout << "  TEST_SUITE: ALL 7 CASES PASSED";
        if (devTier) {
            std::cout << " (dev tier)";
        }
        std::cout << "\n";
    } else {
        std::cout << "  TEST_SUITE: " << failures << " CHECK(S) FAILED\n";
        std::cout << "  Logs: " << tracePath << "\n";
        std::cout << "        " << benchPath << "\n";
        std::cout << "        " << appPath << "\n";
    }
    std::cout << "══════════════════════════════════════════════\n\n";

    suiteRecorder.complete(failures);
    return failures == 0 ? 0 : 1;
}
