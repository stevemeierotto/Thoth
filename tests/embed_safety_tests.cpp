/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Repair 1: External embedding strict/dim and persistence safety.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "embedding_engine.h"
#include "index_manager.h"
#include "memory.h"
#include "mock_inference_client.h"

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

    const auto hits = memory.retrieveSimilarPlans(std::vector<float>(768, 0.1f), 5);
    expect(hits.empty(), "empty embedding is not EGAR-retrievable");

    Memory::PastPlanRecord healthy;
    healthy.plan_id = "plan-healthy";
    healthy.goal = "Investigate cache relay failure and recover the queue.";
    healthy.outline = invalid.outline;
    healthy.success_score = 0.95f;
    healthy.goal_embedding = std::vector<float>(768, 0.1f);
    healthy.plan_origin = "model";
    expect(engine.acceptsStoredEmbedding(healthy.goal_embedding),
           "healthy External embedding accepted");
    expect(memory.storePastPlan(healthy), "healthy past plan stores");

    const auto healthyHits =
        memory.retrieveSimilarPlans(std::vector<float>(768, 0.1f), 5);
    expect(!healthyHits.empty() && healthyHits[0].plan_id == "plan-healthy",
           "healthy External embedding is EGAR-retrievable");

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

    if (g_failures > 0) {
        std::cerr << g_failures << " embed-safety assertion(s) failed\n";
        return 1;
    }
    std::cout << "All embed-safety tests passed\n";
    return 0;
}
