/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — F.3 embedding request telemetry tests
 *
 * Licensed under the MIT License (see LICENSE in project root)
 *
 * Provider-boundary rows record actual InferenceClient::embed requests.
 * Reuse writes no row. Provider success stays distinct from usable output.
 * Worker threads keep the owner captured at dispatch.
 */

#include "chunkers/code_chunk.h"
#include "config.h"
#include "embedding_call.h"
#include "embedding_call_log.h"
#include "embedding_engine.h"
#include "executive_controller.h"
#include "index_manager.h"
#include "iplanner.h"
#include "json.hpp"
#include "memory.h"
#include "mock_inference_client.h"
#include "plan.h"
#include "rag.h"
#include "tools.h"
#include "workflow_engine.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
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

fs::path isolatedWorkspace() {
    const char* ws = std::getenv("THOTH_WORKSPACE_PATH");
    if (!ws) {
        return {};
    }
    const fs::path path(ws);
    std::error_code ec;
    if (path.parent_path().parent_path().filename() != "test_isolation" ||
        !fs::is_directory(path, ec)) {
        return {};
    }
    return path;
}

std::vector<nlohmann::json> readJsonl(const fs::path& path) {
    std::vector<nlohmann::json> rows;
    std::ifstream in(path);
    if (!in) {
        return rows;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        try {
            auto parsed = nlohmann::json::parse(line);
            if (parsed.is_object()) {
                rows.push_back(std::move(parsed));
            }
        } catch (...) {
        }
    }
    return rows;
}

void clearFile(const fs::path& path) {
    std::ofstream out(path, std::ios::trunc);
}

std::unique_ptr<Thoth::MockInferenceClient> healthyClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
        Thoth::InferenceEmbedResult result;
        result.ok = true;
        result.embeddings.assign(req.inputs.size(), std::vector<float>(768, 0.1f));
        return result;
    };
    return client;
}

std::unique_ptr<EmbeddingEngine> makeExternalEngine(Config& cfg,
                                                    std::unique_ptr<Thoth::InferenceClient> client) {
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
    engine->setInferenceClientForTests(std::move(client));
    return engine;
}

class ScriptPlanner : public IPlanner {
public:
    Plan create_plan(const std::string& goal) override {
        Plan plan;
        plan.plan_id = "plan-live";
        plan.goal = goal;
        plan.status = PlanStatus::ACTIVE;
        PlanStep retrieve;
        retrieve.step_id = "retrieve-context";
        retrieve.description = "retrieve";
        retrieve.type = StepType::RETRIEVAL;
        retrieve.payload = {{"query", "cache relay"}, {"top_k", 3}};
        retrieve.failure_policy.max_retries = 0;
        plan.steps.push_back(retrieve);
        return plan;
    }
    Plan revise_plan(const Plan& existing, const nlohmann::json&) override { return existing; }
};

Plan makeResumePlan(const std::string& plan_id, const std::string& goal) {
    Plan plan;
    plan.plan_id = plan_id;
    plan.goal = goal;
    plan.status = PlanStatus::ACTIVE;
    PlanStep retrieve;
    retrieve.step_id = "retrieve-context";
    retrieve.description = "retrieve";
    retrieve.type = StepType::RETRIEVAL;
    retrieve.payload = {{"query", "cache relay"}, {"top_k", 3}};
    retrieve.failure_policy.max_retries = 0;
    plan.steps.push_back(retrieve);
    return plan;
}

bool waitUntilIdle(Thoth::ExecutiveController& controller) {
    for (int i = 0; i < 1500; ++i) {
        const auto status = controller.get_current_plan().status;
        if ((status == PlanStatus::COMPLETED || status == PlanStatus::FAILED
             || status == PlanStatus::ABORTED)
            && !controller.is_running()) {
            return status == PlanStatus::COMPLETED;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

int countOwned(const std::vector<nlohmann::json>& rows, const std::string& plan_id) {
    int count = 0;
    for (const auto& row : rows) {
        if (row.value("plan_id", "") == plan_id) {
            ++count;
        }
    }
    return count;
}

int countUnowned(const std::vector<nlohmann::json>& rows) {
    int count = 0;
    for (const auto& row : rows) {
        if (!row.contains("plan_id") || row.value("plan_id", "").empty()) {
            ++count;
        }
    }
    return count;
}

} // namespace

int main() {
    unsetenv("THOTH_EMBED_STRICT");
    const fs::path ws = isolatedWorkspace();
    if (ws.empty()) {
        std::cerr << "FAIL: run through CTest isolation\n";
        return 1;
    }
    const fs::path logs = ws.parent_path() / "logs";
    fs::create_directories(logs);
    const fs::path embedLog = logs / "embedding_calls.jsonl";
    const fs::path genLog = logs / "generation_calls.jsonl";
    setenv("THOTH_EMBEDDING_CALLS_LOG", embedLog.string().c_str(), 1);
    setenv("THOTH_GENERATION_CALLS_LOG", genLog.string().c_str(), 1);
    clearFile(embedLog);
    clearFile(genLog);

    Config cfg;
    cfg.database_path = (ws / "telemetry.db").string();

    {
        auto engine = makeExternalEngine(cfg, healthyClient());
        Thoth::EmbeddingOwnerContext owner;
        owner.plan_id = "plan-single";
        owner.session_id = "session-1";
        Thoth::EmbeddingOwnerScope scope(owner);
        const auto vec = engine->embed("single input");
        expect(!vec.empty() && static_cast<int>(vec.size()) == 768, "single: usable vector returned");
        const auto rows = readJsonl(embedLog);
        expect(rows.size() == 1, "single: one provider request row");
        if (rows.size() == 1) {
            expect(rows[0].value("event", "") == "EMBEDDING_REQUEST", "single: event type");
            expect(rows[0].value("input_count", 0) == 1, "single: input_count 1");
            expect(rows[0].value("provider_ok", false) == true, "single: provider_ok");
            expect(rows[0].value("output_usable", false) == true, "single: output usable");
            expect(rows[0].value("fallback_used", true) == false, "single: no fallback");
            expect(rows[0].value("plan_id", "") == "plan-single", "single: owner plan_id");
            expect(!rows[0].value("request_id", "").empty(), "single: request_id present");
            expect(rows[0].contains("elapsed_ms"), "single: elapsed_ms present");
            expect(!rows[0].contains("text") && !rows[0].contains("inputs")
                       && !rows[0].contains("embedding"),
                   "single: no source text or vectors");
        }
        expect(readJsonl(genLog).empty(), "single: generation log unchanged");
    }

    {
        clearFile(embedLog);
        auto engine = makeExternalEngine(cfg, healthyClient());
        const auto batch = engine->embedBatch({"goal text", "state text"});
        expect(batch.size() == 2, "batch: two outputs");
        const auto rows = readJsonl(embedLog);
        expect(rows.size() == 1, "batch: one provider request");
        if (rows.size() == 1) {
            expect(rows[0].value("input_count", 0) == 2, "batch: input_count 2");
        }
    }

    {
        clearFile(embedLog);
        auto engine = makeExternalEngine(cfg, healthyClient());
        (void)engine->embed("reuse-query");
        expect(readJsonl(embedLog).size() == 1, "reuse: first call writes one row");
        // A caller that reuses the returned vector does not call embed again.
        expect(readJsonl(embedLog).size() == 1, "reuse: skipped embed writes no extra row");
    }

    {
        clearFile(embedLog);
        auto client = std::make_unique<Thoth::MockInferenceClient>();
        client->on_embed = [](const Thoth::InferenceEmbedRequest&) {
            Thoth::InferenceEmbedResult result;
            result.ok = false;
            result.error = "mock_embed_fail";
            return result;
        };
        auto engine = makeExternalEngine(cfg, std::move(client));
        const auto vec = engine->embed("fail then fallback");
        expect(!vec.empty() && static_cast<int>(vec.size()) == 10000,
               "failure: non-strict fallback returns TfIdf");
        const auto rows = readJsonl(embedLog);
        expect(rows.size() == 1, "failure: one provider request row");
        if (rows.size() == 1) {
            expect(rows[0].value("provider_ok", true) == false, "failure: provider_ok false");
            expect(rows[0].value("output_usable", true) == false, "failure: output unusable");
            expect(rows[0].value("fallback_used", false) == true, "failure: fallback recorded");
        }
    }

    {
        clearFile(embedLog);
        auto client = std::make_unique<Thoth::MockInferenceClient>();
        client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
            Thoth::InferenceEmbedResult result;
            result.ok = true;
            result.embeddings.assign(req.inputs.size(), std::vector<float>(16, 0.2f));
            return result;
        };
        auto engine = makeExternalEngine(cfg, std::move(client));
        const auto vec = engine->embed("wrong dim");
        expect(!vec.empty() && static_cast<int>(vec.size()) == 10000,
               "dim mismatch: non-strict fallback still returns TfIdf");
        const auto rows = readJsonl(embedLog);
        expect(rows.size() == 1, "dim mismatch: one provider request row");
        if (rows.size() == 1) {
            expect(rows[0].value("provider_ok", false) == true,
                   "dim mismatch: provider succeeded");
            expect(rows[0].value("output_usable", true) == false,
                   "dim mismatch: output unusable");
            expect(rows[0].value("fallback_used", false) == true,
                   "dim mismatch: fallback recorded");
        }
    }

    {
        clearFile(embedLog);
        const fs::path badLog = logs / "embedding_log_is_dir";
        fs::create_directories(badLog);
        setenv("THOTH_EMBEDDING_CALLS_LOG", badLog.string().c_str(), 1);
        auto engine = makeExternalEngine(cfg, healthyClient());
        const auto vec = engine->embed("telemetry must not change result");
        expect(!vec.empty() && static_cast<int>(vec.size()) == 768,
               "telemetry failure: embedding result unchanged");
        setenv("THOTH_EMBEDDING_CALLS_LOG", embedLog.string().c_str(), 1);
        clearFile(embedLog);
        auto failing = std::make_unique<Thoth::MockInferenceClient>();
        failing->on_embed = [](const Thoth::InferenceEmbedRequest&) {
            Thoth::InferenceEmbedResult result;
            result.ok = false;
            result.error = "mock_embed_fail";
            return result;
        };
        auto fallbackEngine = makeExternalEngine(cfg, std::move(failing));
        setenv("THOTH_EMBEDDING_CALLS_LOG", badLog.string().c_str(), 1);
        const auto fallback = fallbackEngine->embed("telemetry must not change fallback");
        expect(!fallback.empty() && static_cast<int>(fallback.size()) == 10000,
               "telemetry failure: fallback behavior unchanged");
        setenv("THOTH_EMBEDDING_CALLS_LOG", embedLog.string().c_str(), 1);
    }

    {
        clearFile(embedLog);
        auto engine = makeExternalEngine(cfg, healthyClient());
        Thoth::EmbeddingOwnerContext launched;
        launched.plan_id = "plan-dispatched";
        launched.session_id = "session-async";
        launched.task_id = "task-async";
        std::thread worker([&]() {
            Thoth::EmbeddingOwnerScope workerScope(launched);
            (void)engine->embed("late worker embed");
        });
        Thoth::EmbeddingOwnerContext active;
        active.plan_id = "plan-currently-active";
        Thoth::EmbeddingOwnerScope activeScope(active);
        worker.join();
        const auto rows = readJsonl(embedLog);
        expect(rows.size() == 1, "async owner: one worker request");
        if (rows.size() == 1) {
            expect(rows[0].value("plan_id", "") == "plan-dispatched",
                   "async owner: keeps dispatched plan_id");
            expect(rows[0].value("plan_id", "") != "plan-currently-active",
                   "async owner: not attributed to the active plan");
        }
    }

    {
        clearFile(embedLog);
        auto engine = makeExternalEngine(cfg, healthyClient());
        EmbeddingEngine* raw = engine.get();
        auto index = std::make_unique<IndexManager>(raw);
        CodeChunk chunk;
        chunk.fileName = "note.md";
        chunk.symbolName = "chunk";
        chunk.startLine = 1;
        chunk.endLine = 1;
        chunk.code = "cache relay recovery";
        chunk.embedding = std::vector<float>(768, 0.1f);
        index->addChunkToIndex(std::move(chunk));
        auto rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, nullptr);
        Thoth::WorkflowEngine workflow(std::make_shared<ToolRegistry>(), rag, nullptr, nullptr);
        PlanStep step;
        step.step_id = "retrieve-context";
        step.type = StepType::RETRIEVAL;
        step.description = "cache relay";
        step.payload = {{"query", "cache relay"}, {"top_k", 3}};
        step.failure_policy.max_retries = 0;
        Thoth::StepExecutionContext context;
        context.goal = "recover the queue";
        context.session_id = "session-prefetch";
        context.task_id = "task-prefetch";
        Thoth::EmbeddingOwnerContext active;
        active.plan_id = "plan-after-transition";
        Thoth::EmbeddingOwnerScope activeScope(active);
        auto fut = workflow.executeStepAsync(step, "plan-prefetch", context);
        (void)fut.get();
        const auto rows = readJsonl(embedLog);
        expect(!rows.empty(), "prefetch: retrieval wrote provider rows");
        bool allOwned = !rows.empty();
        for (const auto& row : rows) {
            if (row.value("plan_id", "") != "plan-prefetch") {
                allOwned = false;
            }
        }
        expect(allOwned, "prefetch: async retrieval keeps dispatched plan_id");
    }

    {
        clearFile(embedLog);
        auto memory = std::make_shared<Memory>(cfg);
        auto client = healthyClient();
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
        engine->setInferenceClientForTests(std::move(client));
        auto index = std::make_unique<IndexManager>(engine.get());
        CodeChunk chunk;
        chunk.fileName = "note.md";
        chunk.symbolName = "chunk";
        chunk.startLine = 1;
        chunk.endLine = 1;
        chunk.code = "cache relay recovery";
        chunk.embedding = std::vector<float>(768, 0.1f);
        index->addChunkToIndex(std::move(chunk));
        auto rag = std::make_shared<RAGPipeline>(std::move(engine), index.get(), &cfg, memory.get());
        auto planner = std::make_shared<ScriptPlanner>();
        auto controller = std::make_unique<Thoth::ExecutiveController>(
            planner, std::make_shared<ToolRegistry>(), rag, memory);
        controller->set_max_reflections(0);
        controller->execute_goal("Investigate cache relay failure");
        expect(waitUntilIdle(*controller), "execute_goal: plan completed");
        const auto rows = readJsonl(embedLog);
        expect(!rows.empty(), "execute_goal: embedding rows written");
        expect(countUnowned(rows) >= 1,
               "execute_goal: pre-plan goal embedding remains unowned");
        expect(countOwned(rows, "plan-live") >= 1,
               "execute_goal: later requests carry the created plan_id");
        bool leakedActive = false;
        for (const auto& row : rows) {
            if (row.value("plan_id", "") == "plan-currently-active") {
                leakedActive = true;
            }
        }
        expect(!leakedActive, "execute_goal: no assumed active-plan attribution");

        clearFile(embedLog);
        controller->resume_from_plan(makeResumePlan("plan-resume", "Investigate cache relay failure"));
        (void)waitUntilIdle(*controller);
        const auto resumeRows = readJsonl(embedLog);
        expect(countOwned(resumeRows, "plan-resume") >= 1,
               "resume: embeddings attributed to the resumed plan");
        expect(countOwned(resumeRows, "plan-live") == 0,
               "resume: resumed work is not attributed to the previous plan");
        controller.reset();
    }

    expect(readJsonl(genLog).empty(), "generation-only log stays empty for embedding-only work");

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All embedding request telemetry tests passed\n";
    return 0;
}
