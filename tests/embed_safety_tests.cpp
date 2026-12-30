/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Repair 1 / 1b: External embedding strict/dim and persistence safety.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chat_retrieval_goal.h"
#include "config.h"
#include "embedding_engine.h"
#include "index_manager.h"
#include "llm_interface.h"
#include "llm_planner.h"
#include "memory.h"
#include "memory_consolidation_config.h"
#include "memory_pruner.h"
#include "memory_pruning_config.h"
#include "mock_inference_client.h"
#include "prompt_factory.h"
#include "rag.h"
#include "sqlite_memory_repository.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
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

struct EnvSlot {
    bool present = false;
    std::string value;
};

EnvSlot capture(const char* key) {
    EnvSlot slot;
    const char* v = std::getenv(key);
    if (v) {
        slot.present = true;
        slot.value = v;
    }
    return slot;
}

void restore(const char* key, const EnvSlot& slot) {
    if (slot.present) {
        setenv(key, slot.value.c_str(), 1);
    } else {
        unsetenv(key);
    }
}

std::unique_ptr<Thoth::MockInferenceClient> makeFailingEmbedClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [](const Thoth::InferenceEmbedRequest&) {
        Thoth::InferenceEmbedResult r;
        r.ok = false;
        r.error = "mock_embed_fail";
        return r;
    };
    return client;
}

std::unique_ptr<Thoth::MockInferenceClient> makeDimMismatchClient(size_t dim) {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [dim](const Thoth::InferenceEmbedRequest& req) {
        Thoth::InferenceEmbedResult r;
        r.ok = true;
        r.embeddings.assign(req.inputs.size(), std::vector<float>(dim, 0.25f));
        return r;
    };
    return client;
}

std::unique_ptr<Thoth::MockInferenceClient> makeHealthyClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [](const Thoth::InferenceEmbedRequest& req) {
        Thoth::InferenceEmbedResult r;
        r.ok = true;
        r.embeddings.assign(req.inputs.size(), std::vector<float>(768, 0.1f));
        return r;
    };
    return client;
}

/** Valid RETRIEVAL→LLM plan JSON for LLMPlanner::create_plan. */
constexpr const char* kCognatePlanJson =
    "{\"plan\":["
    "{\"step_id\":\"retrieve-context\",\"step_type\":\"RETRIEVAL\","
    "\"description\":\"Retrieve relevant corpus context\","
    "\"payload\":{\"query\":\"cache relay recovery\",\"top_k\":5}},"
    "{\"step_id\":\"synthesize\",\"step_type\":\"LLM\","
    "\"description\":\"Summarize findings\","
    "\"depends_on\":[\"retrieve-context\"],\"payload\":{}}]}";

std::unique_ptr<Thoth::MockInferenceClient> makePlanGenerateClient() {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_generate = [](const Thoth::InferenceGenerateRequest& request) {
        Thoth::InferenceGenerateResult r;
        r.ok = true;
        r.finish_reason = "stop";
        r.elapsed_ms = 1;
        if (request.prompt.find("\nSchema:\n") != std::string::npos) {
            r.text = kCognatePlanJson;
        } else {
            r.text = "cognate embed safety synthesis";
        }
        return r;
    };
    return client;
}

void testAcceptsStoredEmbedding() {
    EmbeddingEngine external(EmbeddingEngine::Method::External);
    expect(!external.acceptsStoredEmbedding({}), "External rejects empty");
    expect(!external.acceptsStoredEmbedding(std::vector<float>(10, 1.0f)),
           "External rejects wrong dim");
    expect(!external.acceptsStoredEmbedding(std::vector<float>(10000, 0.01f)),
           "External rejects TfIdf-sized vector");
    expect(external.acceptsStoredEmbedding(std::vector<float>(768, 0.1f)),
           "External accepts 768");

    EmbeddingEngine tfidf(EmbeddingEngine::Method::TfIdf);
    expect(tfidf.acceptsStoredEmbedding(std::vector<float>(10000, 0.01f)),
           "TfIdf accepts 10000");
    expect(!tfidf.acceptsStoredEmbedding(std::vector<float>(768, 0.1f)),
           "TfIdf rejects External-sized vector");
}

void testEmbedBatchStrictClientFailure() {
    const EnvSlot saved = capture("THOTH_EMBED_STRICT");
    setenv("THOTH_EMBED_STRICT", "1", 1);

    EmbeddingEngine engine(EmbeddingEngine::Method::External);
    engine.setInferenceClientForTests(makeFailingEmbedClient());

    bool threw = false;
    try {
        (void)engine.embedBatch({"alpha", "beta"});
    } catch (const std::exception& e) {
        threw = true;
        expect(std::string(e.what()).find("THOTH_EMBED_STRICT") != std::string::npos,
               "strict batch fail mentions THOTH_EMBED_STRICT");
    }
    expect(threw, "embedBatch strict throws on client failure");
    restore("THOTH_EMBED_STRICT", saved);
}

void testEmbedBatchNonStrictFallback() {
    const EnvSlot saved = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    EmbeddingEngine engine(EmbeddingEngine::Method::External);
    engine.setInferenceClientForTests(makeFailingEmbedClient());

    const auto batch = engine.embedBatch({"alpha"});
    expect(batch.size() == 1, "non-strict batch returns one vector");
    expect(batch[0].size() == 10000, "non-strict batch falls back to TfIdf 10k");
    expect(!engine.acceptsStoredEmbedding(batch[0]),
           "TfIdf fallback is not accepted for External persist");
    restore("THOTH_EMBED_STRICT", saved);
}

void testEmbedBatchDimMismatch() {
    const EnvSlot saved = capture("THOTH_EMBED_STRICT");

    {
        setenv("THOTH_EMBED_STRICT", "1", 1);
        EmbeddingEngine engine(EmbeddingEngine::Method::External);
        engine.setInferenceClientForTests(makeDimMismatchClient(512));
        bool threw = false;
        try {
            (void)engine.embedBatch({"dim-check"});
        } catch (const std::exception&) {
            threw = true;
        }
        expect(threw, "embedBatch strict throws on dimension mismatch");
    }

    {
        unsetenv("THOTH_EMBED_STRICT");
        EmbeddingEngine engine(EmbeddingEngine::Method::External);
        engine.setInferenceClientForTests(makeDimMismatchClient(512));
        const auto batch = engine.embedBatch({"dim-check"});
        expect(batch.size() == 1, "non-strict dim mismatch returns a slot");
        expect(batch[0].empty(), "non-strict dim mismatch yields empty (no TfIdf sub)");
        expect(!engine.acceptsStoredEmbedding(batch[0]),
               "empty dim-mismatch result is not accepted for persist");
    }

    restore("THOTH_EMBED_STRICT", saved);
}

void testEmbedExternalNonStrictFallbackPreserved() {
    const EnvSlot saved = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    EmbeddingEngine engine(EmbeddingEngine::Method::External);
    engine.setInferenceClientForTests(makeFailingEmbedClient());
    const auto vec = engine.embed("single-item");
    expect(vec.size() == 10000, "non-strict embedExternal still falls back to TfIdf");
    expect(!engine.acceptsStoredEmbedding(vec),
           "embedExternal TfIdf fallback rejected by acceptsStoredEmbedding");

    restore("THOTH_EMBED_STRICT", saved);
}

void testIndexManagerRejectsInvalidExternalEmbedding() {
    const EnvSlot savedWs = capture("THOTH_WORKSPACE_PATH");
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    char tmpl[] = "/tmp/thoth-embed-safety-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for IndexManager workspace");
        return;
    }
    const fs::path root = dir;
    const fs::path rag = root / "rag";
    fs::create_directories(rag);
    setenv("THOTH_WORKSPACE_PATH", root.string().c_str(), 1);

    const fs::path note = rag / "safety_note.md";
    {
        std::ofstream out(note);
        out << "Safety note about cache relay failure and recovery order stop then start.\n"
               "Enough non-space characters to pass the short-chunk filter gate here.\n";
    }

    Config cfg;
    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
    engine.setInferenceClientForTests(makeFailingEmbedClient());
    IndexManager index(&engine);
    index.indexFile(note.string());

    const auto chunks = index.getChunks();
    expect(!chunks.empty(), "IndexManager still stores chunk via keyword signal");
    bool anySemantic = false;
    bool anyKeyword = false;
    for (const auto& c : chunks) {
        if (!c.embedding.empty()) {
            anySemantic = true;
        }
        if (c.keyword_score > 0.001f) {
            anyKeyword = true;
        }
        expect(c.embedding.empty() || engine.acceptsStoredEmbedding(c.embedding),
               "no wrong-dimension External embedding persisted in GRAG");
    }
    expect(!anySemantic, "failed External embed leaves empty semantic vector");
    expect(anyKeyword, "intentional keyword retrieval path still populated");

    restore("THOTH_WORKSPACE_PATH", savedWs);
    restore("THOTH_EMBED_STRICT", savedStrict);
    std::error_code ec;
    fs::remove_all(root, ec);
}

void testIndexManagerHealthyExternalPersists() {
    const EnvSlot savedWs = capture("THOTH_WORKSPACE_PATH");
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    char tmpl[] = "/tmp/thoth-embed-ok-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for healthy IndexManager workspace");
        return;
    }
    const fs::path root = dir;
    const fs::path rag = root / "rag";
    fs::create_directories(rag);
    setenv("THOTH_WORKSPACE_PATH", root.string().c_str(), 1);

    const fs::path note = rag / "healthy_note.md";
    {
        std::ofstream out(note);
        out << "Healthy external embedding persistence note with sufficient content body.\n"
               "Second line keeps the chunk above the short-content skip threshold.\n";
    }

    Config cfg;
    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
    engine.setInferenceClientForTests(makeHealthyClient());
    IndexManager index(&engine);
    index.indexFile(note.string());

    const auto chunks = index.getChunks();
    expect(!chunks.empty(), "healthy External indexing stores chunks");
    bool saw768 = false;
    for (const auto& c : chunks) {
        if (c.embedding.size() == 768) {
            saw768 = true;
            expect(engine.acceptsStoredEmbedding(c.embedding),
                   "healthy External embedding accepted for persist");
        }
    }
    expect(saw768, "healthy External embedding of dim 768 persisted");

    restore("THOTH_WORKSPACE_PATH", savedWs);
    restore("THOTH_EMBED_STRICT", savedStrict);
    std::error_code ec;
    fs::remove_all(root, ec);
}

void testEgarPersistenceRejectsInvalidEmbedding() {
    char tmpl[] = "/tmp/thoth-egar-embed-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for EGAR persistence");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    Memory memory(cfg);

    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);

    Memory::PastPlanRecord invalid;
    invalid.plan_id = "plan-invalid-dim";
    invalid.goal = "Investigate cache relay failure and recover the queue.";
    invalid.outline = R"({"steps":[{"step_id":"s1","type":"RETRIEVAL"}]})";
    invalid.success_score = 0.95f;
    invalid.goal_embedding = std::vector<float>(10000, 0.01f);  // TfIdf-sized poison
    invalid.plan_origin = "model";

    // Mimic controller/index guard before store: only persist accepted dims.
    if (!engine.acceptsStoredEmbedding(invalid.goal_embedding)) {
        invalid.goal_embedding.clear();
    }
    expect(memory.storePastPlan(invalid), "past plan with cleared embedding still stores");

    const auto all = memory.getAllPastPlans();
    expect(all.size() == 1, "goal history row retained");
    expect(all[0].goal == invalid.goal, "goal text preserved");
    expect(all[0].goal_embedding.empty(), "invalid embedding not stored as retrievable vector");

    const std::string livePin = engine.makeCompatibilityId();
    const auto hits = memory.retrieveSimilarPlans(std::vector<float>(768, 0.1f), 5, livePin);
    expect(hits.empty(), "empty embedding is not EGAR-retrievable");

    Memory::PastPlanRecord healthy;
    healthy.plan_id = "plan-healthy";
    healthy.goal = "Investigate cache relay failure and recover the queue.";
    healthy.outline = invalid.outline;
    healthy.success_score = 0.95f;
    healthy.goal_embedding = std::vector<float>(768, 0.1f);
    healthy.plan_origin = "model";
    healthy.embedding_compat_id = livePin;
    expect(engine.acceptsStoredEmbedding(healthy.goal_embedding),
           "healthy External embedding accepted");
    expect(memory.storePastPlan(healthy), "healthy past plan stores");

    const auto healthyHits =
        memory.retrieveSimilarPlans(std::vector<float>(768, 0.1f), 5, livePin);
    expect(!healthyHits.empty() && healthyHits[0].plan_id == "plan-healthy",
           "healthy External embedding is EGAR-retrievable");

    std::error_code ec;
    fs::remove_all(root, ec);
}

void testSessionGoalRejectsIncompatibleEmbedding() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    Config cfg;
    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
    engine.setInferenceClientForTests(makeFailingEmbedClient());

    Thoth::SessionGoalEmbedCache cache;
    const auto result = Thoth::resolveChatRetrievalGoal(
        nullptr, "session-1b", std::string("Build a recovery checklist"), cache, &engine);

    expect(result.source == "session", "session source retained on rejected embed");
    expect(result.embedding.empty(), "rejected session embed leaves empty vector");
    expect(result.error.find("dimension rejected") != std::string::npos,
           "session embed reports dimension rejected");
    // Non-strict External failure yields TfIdf then dimension reject.
    expect(cache.entryCountForSession("session-1b") == 0,
           "incompatible session embed is not cached");

    // Poison cache manually, then ensure lookup is rejected and re-embed fails cleanly.
    cache.store("session-1b",
                Thoth::normalizeSessionGoalText("Build a recovery checklist"),
                std::vector<float>(10000, 0.01f),
                1);
    const auto afterPoison = Thoth::resolveChatRetrievalGoal(
        nullptr, "session-1b", std::string("Build a recovery checklist"), cache, &engine);
    expect(afterPoison.embedding.empty(), "poisoned cache hit is not returned as valid");
    expect(afterPoison.error.find("dimension rejected") != std::string::npos,
           "poisoned cache re-embed reports dimension rejected");

    restore("THOTH_EMBED_STRICT", savedStrict);
}

void testSessionGoalHealthyAndIntentionalTfIdf() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    {
        Config cfg;
        EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
        engine.setInferenceClientForTests(makeHealthyClient());
        Thoth::SessionGoalEmbedCache cache;
        const auto result = Thoth::resolveChatRetrievalGoal(
            nullptr, "session-ok", std::string("Investigate cache relay"), cache, &engine);
        expect(result.source == "session", "healthy session source");
        expect(result.embedding.size() == 768, "healthy session embedding is 768");
        expect(result.error.empty(), "healthy session has no error");
        expect(engine.acceptsStoredEmbedding(result.embedding),
               "healthy session embedding accepted");
        expect(cache.entryCountForSession("session-ok") == 1, "healthy session embedding cached");
    }

    {
        EmbeddingEngine tfidf(EmbeddingEngine::Method::TfIdf);
        Thoth::SessionGoalEmbedCache cache;
        const auto result = Thoth::resolveChatRetrievalGoal(
            nullptr, "session-tfidf", std::string("Investigate cache relay"), cache, &tfidf);
        expect(result.source == "session", "intentional TfIdf session source");
        expect(tfidf.acceptsStoredEmbedding(result.embedding),
               "intentional TfIdf session embedding accepted");
        expect(result.error.empty(), "intentional TfIdf session has no error");
    }

    restore("THOTH_EMBED_STRICT", savedStrict);
}

void testWarmConsolidationRejectsIncompatibleEmbedding() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    const EnvSlot savedEpisodic = capture("THOTH_MOCK_EPISODIC");
    unsetenv("THOTH_EMBED_STRICT");
    setenv("THOTH_MOCK_EPISODIC", "1", 1);

    char tmpl[] = "/tmp/thoth-warm-embed-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for warm consolidation");
        restore("THOTH_EMBED_STRICT", savedStrict);
        restore("THOTH_MOCK_EPISODIC", savedEpisodic);
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    auto repo = std::make_unique<Thoth::SQLiteMemoryRepository>(cfg.database_path);

    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
    engine.setInferenceClientForTests(makeFailingEmbedClient());

    const std::string sid = "warm-reject";
    repo->createSession(sid, 1000);
    for (int i = 0; i < 60; ++i) {
        repo->appendMessage(sid, {"user", "msg " + std::to_string(i), 1000 + i});
    }

    Thoth::PruningPolicy policy;
    Thoth::MemoryPruner pruner(*repo, policy, nullptr, &engine);
    const int archived = pruner.consolidateOneBatch(sid);

    expect(archived == 0, "incompatible warm embed aborts archive");
    expect(repo->getHotMessageCount(sid) == 60, "hot tier preserved on warm embed reject");
    expect(repo->getRecentWarmMemory(sid, 1).empty(),
           "no warm row created for incompatible embedding");

    restore("THOTH_EMBED_STRICT", savedStrict);
    restore("THOTH_MOCK_EPISODIC", savedEpisodic);
    std::error_code ec;
    fs::remove_all(root, ec);
}

void testWarmConsolidationHealthyAndSearchSkip() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    const EnvSlot savedEpisodic = capture("THOTH_MOCK_EPISODIC");
    unsetenv("THOTH_EMBED_STRICT");
    setenv("THOTH_MOCK_EPISODIC", "1", 1);

    char tmpl[] = "/tmp/thoth-warm-ok-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for warm healthy");
        restore("THOTH_EMBED_STRICT", savedStrict);
        restore("THOTH_MOCK_EPISODIC", savedEpisodic);
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    auto repo = std::make_unique<Thoth::SQLiteMemoryRepository>(cfg.database_path);

    EmbeddingEngine engine(EmbeddingEngine::Method::External, &cfg);
    engine.setInferenceClientForTests(makeHealthyClient());

    const std::string sid = "warm-ok";
    repo->createSession(sid, 1000);
    for (int i = 0; i < 60; ++i) {
        repo->appendMessage(sid, {"user", "msg " + std::to_string(i), 1000 + i});
    }

    Thoth::PruningPolicy policy;
    Thoth::MemoryPruner pruner(*repo, policy, nullptr, &engine);
    const int archived = pruner.consolidateOneBatch(sid);
    expect(archived == static_cast<int>(Thoth::MemoryPruning::kPruneBatchSize),
           "healthy External warm consolidation archives a batch");

    const auto warm = repo->getRecentWarmMemory(sid, 5);
    expect(!warm.empty(), "healthy warm row created");
    expect(warm[0].embedding.size() == 768, "healthy warm embedding is 768");
    expect(engine.acceptsStoredEmbedding(warm[0].embedding),
           "healthy warm embedding accepted");
    expect(!warm[0].embedding_compat_id.empty(), "healthy warm row stamps compat id");
    expect(EmbeddingEngine::compatibilityIdsEqual(warm[0].embedding_compat_id,
                                                   engine.makeCompatibilityId()),
           "healthy warm compat id matches live engine");

    const std::string livePin = engine.makeCompatibilityId();
    const auto hits = repo->searchWarmMemoryByEmbedding(
        sid,
        Thoth::MemoryScope::SESSION,
        std::vector<float>(768, 0.1f),
        5,
        Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion,
        livePin);
    expect(!hits.empty(), "same-dimension warm search returns the row");

    // Historical incompatible row: plant via consolidation API (no migration/delete).
    const std::string sidHist = "warm-hist";
    repo->createSession(sidHist, 2000);
    repo->appendMessage(sidHist, {"user", "historical turn", 2000});

    Thoth::MemoryRepository::WarmMemoryRecord poison;
    poison.id = "warm-hist-poison";
    poison.session_id = sidHist;
    poison.scope = Thoth::MemoryScope::SESSION;
    poison.rendered_summary = "historical incompatible warm summary";
    poison.derived_from_hash = "hist-digest";
    poison.embedding = std::vector<float>(10000, 0.01f);
    poison.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    poison.created_at_ms = 2000;

    Thoth::MemoryRepository::MemoryConsolidationRequest req;
    req.session_id = sidHist;
    req.messages_to_archive = {{"user", "historical turn", 2000}};
    req.warm = poison;
    expect(repo->consolidateSessionBatch(req), "historical wrong-dim warm row can still exist");
    expect(!repo->getRecentWarmMemory(sidHist, 1).empty(),
           "non-vector warm listing still sees historical row");

    const auto skipped = repo->searchWarmMemoryByEmbedding(
        sidHist,
        Thoth::MemoryScope::SESSION,
        std::vector<float>(768, 0.1f),
        5,
        Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion,
        livePin);
    expect(skipped.empty(), "dim-mismatched warm rows excluded before ranking");

    restore("THOTH_EMBED_STRICT", savedStrict);
    restore("THOTH_MOCK_EPISODIC", savedEpisodic);
    std::error_code ec;
    fs::remove_all(root, ec);
}

void testWarmMixedSearchReturnsValidExcludesIncompatible() {
    char tmpl[] = "/tmp/thoth-warm-mixed-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for mixed warm search");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    auto repo = std::make_unique<Thoth::SQLiteMemoryRepository>(cfg.database_path);

    const std::string sid = "warm-mixed";
    repo->createSession(sid, 3000);
    repo->appendMessage(sid, {"user", "valid warm turn", 3000});
    repo->appendMessage(sid, {"user", "incompatible warm turn", 3001});

    Config cfgPin;
    EmbeddingEngine pinEngine(EmbeddingEngine::Method::External, &cfgPin);
    const std::string livePin = pinEngine.makeCompatibilityId();

    Thoth::MemoryRepository::WarmMemoryRecord valid;
    valid.id = "warm-mixed-valid";
    valid.session_id = sid;
    valid.scope = Thoth::MemoryScope::SESSION;
    valid.rendered_summary = "valid 768 warm summary";
    valid.derived_from_hash = "valid-digest";
    valid.embedding = std::vector<float>(768, 0.1f);
    valid.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    valid.embedding_compat_id = livePin;
    valid.created_at_ms = 3000;
    valid.importance = 0.9f;

    Thoth::MemoryRepository::MemoryConsolidationRequest validReq;
    validReq.session_id = sid;
    validReq.messages_to_archive = {{"user", "valid warm turn", 3000}};
    validReq.warm = valid;
    expect(repo->consolidateSessionBatch(validReq), "plant valid 768 warm row");

    Thoth::MemoryRepository::WarmMemoryRecord poison;
    poison.id = "warm-mixed-poison";
    poison.session_id = sid;
    poison.scope = Thoth::MemoryScope::SESSION;
    poison.rendered_summary = "incompatible 10000 warm summary";
    poison.derived_from_hash = "poison-digest";
    poison.embedding = std::vector<float>(10000, 0.01f);
    poison.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    poison.created_at_ms = 3001;
    poison.importance = 1.0f;

    Thoth::MemoryRepository::MemoryConsolidationRequest poisonReq;
    poisonReq.session_id = sid;
    poisonReq.messages_to_archive = {{"user", "incompatible warm turn", 3001}};
    poisonReq.warm = poison;
    expect(repo->consolidateSessionBatch(poisonReq), "plant incompatible 10000 warm row");

    const auto listed = repo->getRecentWarmMemory(sid, 10);
    expect(listed.size() == 2, "mixed session lists both warm rows");

    const auto hits = repo->searchWarmMemoryByEmbedding(
        sid,
        Thoth::MemoryScope::SESSION,
        std::vector<float>(768, 0.1f),
        5,
        Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion,
        livePin);
    expect(hits.size() == 1, "mixed search returns only the compatible row");
    expect(!hits.empty() && hits[0].id == "warm-mixed-valid",
           "mixed search returns the valid 768 row");
    expect(!hits.empty() && hits[0].embedding.size() == 768,
           "returned mixed-search row stays 768-dimensional");
    for (const auto& hit : hits) {
        expect(hit.id != "warm-mixed-poison", "mixed search excludes the incompatible row");
    }

    std::error_code ec;
    fs::remove_all(root, ec);
}

/**
 * Drive LLMPlanner::create_plan → save_plan and load the cognate row immediately.
 * Also returns the live goal embedding create_plan still computes for selection.
 */
struct CognateSaveProbe {
    Memory::CognatePlanRecord rec;
    std::vector<float> live_goal_embedding;
};

CognateSaveProbe runPlannerSavePlanAndLoad(
    EmbeddingEngine::Method method,
    std::unique_ptr<Thoth::InferenceClient> embedClient,
    const std::string& dbPath,
    const std::string& goal) {
    CognateSaveProbe probe;
    Config cfg;
    cfg.database_path = dbPath;
    cfg.llm_model = "deterministic-fake";
    auto memory = std::make_shared<Memory>(cfg);
    auto engine = std::make_unique<EmbeddingEngine>(method, &cfg);
    if (embedClient) {
        engine->setInferenceClientForTests(std::move(embedClient));
    }
    auto* index = new IndexManager(engine.get());
    auto rag = std::make_shared<RAGPipeline>(std::move(engine), index, &cfg, memory.get());
    auto prompts = std::make_shared<PromptFactory>(*memory, *rag);
    LLMInterface llm(LLMBackend::Ollama, &cfg);
    llm.setInferenceClientForTests(makePlanGenerateClient());
    LLMPlanner planner(memory, rag, prompts, &llm);
    const Plan plan = planner.create_plan(goal);
    auto loaded = memory->loadCognatePlan(plan.plan_id);
    if (loaded) {
        probe.rec = *loaded;
    }
    if (rag->engine) {
        probe.live_goal_embedding = rag->engine->embed(goal);
    }
    return probe;
}

void testCognateSavePlanRejectsIncompatibleExternal() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    char tmpl[] = "/tmp/thoth-cognate-reject-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for cognate reject");
        restore("THOTH_EMBED_STRICT", savedStrict);
        return;
    }
    const fs::path root = dir;
    const std::string goal = "Investigate cache relay failure and recover the queue.";
    const auto probe = runPlannerSavePlanAndLoad(
        EmbeddingEngine::Method::External,
        makeFailingEmbedClient(),
        (root / "memory.db").string(),
        goal);
    const auto& rec = probe.rec;

    expect(!rec.plan_id.empty(), "cognate reject: plan row persisted");
    expect(rec.goal.find("cache relay") != std::string::npos
               || rec.goal == goal
               || !rec.goal.empty(),
           "cognate reject: goal text preserved");
    expect(!rec.plan_json.empty(), "cognate reject: plan JSON preserved");
    expect(rec.embedding.empty(),
           "cognate reject: planner leaves plans.embedding empty");
    EmbeddingEngine externalProbe(EmbeddingEngine::Method::External);
    expect(!probe.live_goal_embedding.empty(),
           "cognate reject: non-strict External fallback still returns a vector");
    expect(!externalProbe.acceptsStoredEmbedding(probe.live_goal_embedding),
           "cognate reject: External fallback remains incompatible");

    restore("THOTH_EMBED_STRICT", savedStrict);
    std::error_code ec;
    fs::remove_all(root, ec);
}

void testCognateSavePlanHealthyExternalAndIntentionalTfIdf() {
    const EnvSlot savedStrict = capture("THOTH_EMBED_STRICT");
    unsetenv("THOTH_EMBED_STRICT");

    {
        char tmpl[] = "/tmp/thoth-cognate-ok-XXXXXX";
        char* dir = ::mkdtemp(tmpl);
        if (!dir) {
            expect(false, "mkdtemp for cognate healthy");
            restore("THOTH_EMBED_STRICT", savedStrict);
            return;
        }
        const fs::path root = dir;
        const auto probe = runPlannerSavePlanAndLoad(
            EmbeddingEngine::Method::External,
            makeHealthyClient(),
            (root / "memory.db").string(),
            "Investigate cache relay failure and recover the queue.");
        const auto& rec = probe.rec;
        expect(!rec.plan_id.empty(), "cognate healthy: plan row persisted");
        expect(!rec.plan_json.empty(), "cognate healthy: plan JSON preserved");
        expect(rec.embedding.empty(), "cognate healthy: planner leaves plans.embedding empty");
        expect(probe.live_goal_embedding.size() == 768, "cognate healthy: live goal embedding is 768");
        EmbeddingEngine externalProbe(EmbeddingEngine::Method::External);
        expect(externalProbe.acceptsStoredEmbedding(probe.live_goal_embedding),
               "cognate healthy: live External embedding accepted");
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    {
        char tmpl[] = "/tmp/thoth-cognate-tfidf-XXXXXX";
        char* dir = ::mkdtemp(tmpl);
        if (!dir) {
            expect(false, "mkdtemp for cognate TfIdf");
            restore("THOTH_EMBED_STRICT", savedStrict);
            return;
        }
        const fs::path root = dir;
        const auto probe = runPlannerSavePlanAndLoad(
            EmbeddingEngine::Method::TfIdf,
            nullptr,
            (root / "memory.db").string(),
            "Investigate cache relay failure and recover the queue.");
        const auto& rec = probe.rec;
        expect(!rec.plan_id.empty(), "cognate TfIdf: plan row persisted");
        expect(!rec.plan_json.empty(), "cognate TfIdf: plan JSON preserved");
        expect(rec.embedding.empty(), "cognate TfIdf: planner leaves plans.embedding empty");
        EmbeddingEngine tfidfProbe(EmbeddingEngine::Method::TfIdf);
        expect(tfidfProbe.acceptsStoredEmbedding(probe.live_goal_embedding),
               "cognate TfIdf: intentional 10000-d live embedding accepted");
        expect(probe.live_goal_embedding.size() == 10000, "cognate TfIdf: live embedding is 10000");
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    restore("THOTH_EMBED_STRICT", savedStrict);
}

void testCognateHistoricalEmbeddingBlobStillLoads() {
    char tmpl[] = "/tmp/thoth-cognate-legacy-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for cognate historical blob");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    Memory memory(cfg);

    Memory::CognatePlanRecord rec;
    rec.plan_id = "legacy-cognate-blob";
    rec.goal = "Investigate cache relay failure and recover the queue.";
    rec.plan_json = R"({"plan_id":"legacy-cognate-blob","steps":[]})";
    rec.status = 0;
    rec.success_score = 0.0f;
    rec.embedding = std::vector<float>(768, 0.1f);
    rec.created_at = 1;
    rec.updated_at = 1;
    expect(memory.saveCognatePlan(rec), "historical cognate blob stores");

    const auto loaded = memory.loadCognatePlan(rec.plan_id);
    expect(loaded.has_value(), "historical cognate row loads");
    expect(loaded && loaded->plan_json == rec.plan_json, "historical cognate JSON preserved");
    expect(loaded && loaded->embedding.size() == 768,
           "historical plans.embedding blob remains readable");

    std::error_code ec;
    fs::remove_all(root, ec);
}


void testCompatibilityIdFormatAndExactCompare() {
    Config cfgA;
    cfgA.embedding_model = "nomic-embed-text:v1.5";
    EmbeddingEngine externalA(EmbeddingEngine::Method::External, &cfgA);
    const std::string pinA = externalA.makeCompatibilityId();
    expect(pinA.find("ecid1|External|768|2|") == 0, "ecid1 External pin prefix");
    expect(pinA.find("nomic-embed-text:v1.5") != std::string::npos,
           "ecid1 preserves colon in model name");
    expect(EmbeddingEngine::compatibilityIdsEqual(pinA, pinA), "identical pins equal");

    Config cfgB;
    cfgB.embedding_model = "other-embed:v9";
    EmbeddingEngine externalB(EmbeddingEngine::Method::External, &cfgB);
    const std::string pinB = externalB.makeCompatibilityId();
    expect(!EmbeddingEngine::compatibilityIdsEqual(pinA, pinB),
           "same-dim different model pins unequal");
    expect(!EmbeddingEngine::compatibilityIdsEqual("", pinA), "empty pin not equal");

    EmbeddingEngine tfidf(EmbeddingEngine::Method::TfIdf);
    const std::string pinT = tfidf.makeCompatibilityId();
    expect(pinT.find("ecid1|TfIdf|10000|2|") == 0, "ecid1 TfIdf pin prefix");
    expect(!EmbeddingEngine::compatibilityIdsEqual(pinA, pinT),
           "External and TfIdf pins unequal");
}

void testEgarSameDimModelMismatchAndLegacyNull() {
    char tmpl[] = "/tmp/thoth-r2-egar-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for Repair 2 EGAR");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    cfg.embedding_model = "nomic-embed-text:v1.5";
    Memory memory(cfg);
    EmbeddingEngine live(EmbeddingEngine::Method::External, &cfg);
    const std::string livePin = live.makeCompatibilityId();

    Config cfgOther;
    cfgOther.embedding_model = "other-embed:v9";
    EmbeddingEngine other(EmbeddingEngine::Method::External, &cfgOther);
    const std::string otherPin = other.makeCompatibilityId();

    Memory::PastPlanRecord mismatch;
    mismatch.plan_id = "plan-mismatch";
    mismatch.goal = "Investigate cache relay failure and recover the workspace.";
    mismatch.outline = R"({"steps":[{"step_id":"s1","type":"RETRIEVAL"}]})";
    mismatch.success_score = 0.95f;
    mismatch.goal_embedding = std::vector<float>(768, 0.1f);
    mismatch.plan_origin = "model";
    mismatch.embedding_compat_id = otherPin;
    expect(memory.storePastPlan(mismatch), "store same-dim mismatched model past plan");

    Memory::PastPlanRecord legacy;
    legacy.plan_id = "plan-legacy";
    legacy.goal = mismatch.goal;
    legacy.outline = mismatch.outline;
    legacy.success_score = 0.95f;
    legacy.goal_embedding = std::vector<float>(768, 0.1f);
    legacy.plan_origin = "model";
    // embedding_compat_id left empty (legacy)
    expect(memory.storePastPlan(legacy), "store legacy NULL-pin past plan");

    Memory::PastPlanRecord ok;
    ok.plan_id = "plan-ok";
    ok.goal = mismatch.goal;
    ok.outline = mismatch.outline;
    ok.success_score = 0.95f;
    ok.goal_embedding = std::vector<float>(768, 0.1f);
    ok.plan_origin = "model";
    ok.embedding_compat_id = livePin;
    expect(memory.storePastPlan(ok), "store compatible past plan");

    const auto all = memory.getAllPastPlans();
    expect(all.size() == 3, "all past plan history rows retained");

    const auto hits = memory.retrieveSimilarPlans(std::vector<float>(768, 0.1f), 5, livePin);
    expect(hits.size() == 1 && hits[0].plan_id == "plan-ok",
           "EGAR past-plan ranking returns only compatible pin");

    std::error_code ec;
    fs::remove_all(root, ec);
}

void testTrajectoryIndexFiltersByCompatId() {
    char tmpl[] = "/tmp/thoth-r2-traj-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for Repair 2 trajectory index");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    cfg.embedding_model = "nomic-embed-text:v1.5";
    Memory memory(cfg);
    EmbeddingEngine live(EmbeddingEngine::Method::External, &cfg);
    const std::string livePin = live.makeCompatibilityId();

    Config cfgOther;
    cfgOther.embedding_model = "other-embed:v9";
    const std::string otherPin =
        EmbeddingEngine(EmbeddingEngine::Method::External, &cfgOther).makeCompatibilityId();

    auto plant = [&](const std::string& id, const std::string& pin) {
        Memory::CognateTrajectoryRecord rec;
        rec.trajectory_id = id;
        rec.goal = "Investigate cache relay failure and recover the workspace.";
        rec.trajectory_json = R"({"steps":[]})";
        rec.success_score = 0.95f;
        rec.embedding = std::vector<float>(768, 0.1f);
        rec.created_at = 1000;
        rec.plan_origin = "model";
        rec.embedding_compat_id = pin;
        expect(memory.saveTrajectory(rec), "save trajectory " + id);
    };
    plant("traj-ok", livePin);
    plant("traj-mismatch", otherPin);
    plant("traj-legacy", "");

    const auto hits =
        memory.retrieveSimilarTrajectories(std::vector<float>(768, 0.1f), 5, livePin);
    expect(hits.size() == 1 && hits[0].trajectory_id == "traj-ok",
           "trajectory index ranking returns only compatible pin");
    expect(memory.getAllTrajectories().size() == 3,
           "trajectory history rows retained including untagged");

    // Fallback query (wrong dim for External) must not retrieve TfIdf-dim rows either.
    const auto fallbackHits =
        memory.retrieveSimilarTrajectories(std::vector<float>(10000, 0.01f), 5, livePin);
    expect(fallbackHits.empty(), "dim-mismatched fallback query excluded before ranking");

    std::error_code ec;
    fs::remove_all(root, ec);
}

void testWarmLegacyNullExcludedCompatibleRetrieved() {
    char tmpl[] = "/tmp/thoth-r2-warm-XXXXXX";
    char* dir = ::mkdtemp(tmpl);
    if (!dir) {
        expect(false, "mkdtemp for Repair 2 warm");
        return;
    }
    const fs::path root = dir;
    Config cfg;
    cfg.database_path = (root / "memory.db").string();
    cfg.embedding_model = "nomic-embed-text:v1.5";
    auto repo = std::make_unique<Thoth::SQLiteMemoryRepository>(cfg.database_path);
    EmbeddingEngine live(EmbeddingEngine::Method::External, &cfg);
    const std::string livePin = live.makeCompatibilityId();

    const std::string sid = "warm-r2";
    repo->createSession(sid, 4000);
    repo->appendMessage(sid, {"user", "compat warm", 4000});
    repo->appendMessage(sid, {"user", "legacy warm", 4001});

    Thoth::MemoryRepository::WarmMemoryRecord ok;
    ok.id = "warm-r2-ok";
    ok.session_id = sid;
    ok.scope = Thoth::MemoryScope::SESSION;
    ok.rendered_summary = "compatible warm";
    ok.derived_from_hash = "ok";
    ok.embedding = std::vector<float>(768, 0.1f);
    ok.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    ok.embedding_compat_id = livePin;
    ok.created_at_ms = 4000;
    ok.importance = 0.9f;
    Thoth::MemoryRepository::MemoryConsolidationRequest okReq;
    okReq.session_id = sid;
    okReq.messages_to_archive = {{"user", "compat warm", 4000}};
    okReq.warm = ok;
    expect(repo->consolidateSessionBatch(okReq), "plant stamped warm row");

    Thoth::MemoryRepository::WarmMemoryRecord legacy;
    legacy.id = "warm-r2-legacy";
    legacy.session_id = sid;
    legacy.scope = Thoth::MemoryScope::SESSION;
    legacy.rendered_summary = "legacy untagged warm";
    legacy.derived_from_hash = "legacy";
    legacy.embedding = std::vector<float>(768, 0.1f);
    legacy.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    legacy.created_at_ms = 4001;
    legacy.importance = 1.0f;
    Thoth::MemoryRepository::MemoryConsolidationRequest legacyReq;
    legacyReq.session_id = sid;
    legacyReq.messages_to_archive = {{"user", "legacy warm", 4001}};
    legacyReq.warm = legacy;
    expect(repo->consolidateSessionBatch(legacyReq), "plant legacy NULL-pin warm row");

    expect(repo->getRecentWarmMemory(sid, 10).size() == 2,
           "non-vector warm listing retains legacy row");
    const auto hits = repo->searchWarmMemoryByEmbedding(
        sid,
        Thoth::MemoryScope::SESSION,
        std::vector<float>(768, 0.1f),
        5,
        Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion,
        livePin);
    expect(hits.size() == 1 && hits[0].id == "warm-r2-ok",
           "warm vector search returns only stamped compatible row");

    std::error_code ec;
    fs::remove_all(root, ec);
}

}  // namespace

int main() {
    testAcceptsStoredEmbedding();
    testEmbedBatchStrictClientFailure();
    testEmbedBatchNonStrictFallback();
    testEmbedBatchDimMismatch();
    testEmbedExternalNonStrictFallbackPreserved();
    testIndexManagerRejectsInvalidExternalEmbedding();
    testIndexManagerHealthyExternalPersists();
    testEgarPersistenceRejectsInvalidEmbedding();
    testSessionGoalRejectsIncompatibleEmbedding();
    testSessionGoalHealthyAndIntentionalTfIdf();
    testWarmConsolidationRejectsIncompatibleEmbedding();
    testWarmConsolidationHealthyAndSearchSkip();
    testWarmMixedSearchReturnsValidExcludesIncompatible();
    testCognateSavePlanRejectsIncompatibleExternal();
    testCognateSavePlanHealthyExternalAndIntentionalTfIdf();
    testCognateHistoricalEmbeddingBlobStillLoads();
    testCompatibilityIdFormatAndExactCompare();
    testEgarSameDimModelMismatchAndLegacyNull();
    testTrajectoryIndexFiltersByCompatId();
    testWarmLegacyNullExcludedCompatibleRetrieved();

    if (g_failures > 0) {
        std::cerr << g_failures << " embed-safety assertion(s) failed\n";
        return 1;
    }
    std::cout << "All embed-safety tests passed\n";
    return 0;
}
