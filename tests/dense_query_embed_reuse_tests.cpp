/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — dense retrieval query-embedding reuse tests.
 *
 * Successful shared-engine dense retrieveRelevant calls reuse one accepted query
 * vector. That 3→1 / 2→1 reduction also removes the later calls' independent
 * failure opportunities. Invalid initial vectors still allow later attempts.
 * GRAG and requirement-directed calls keep their original embed sequence.
 *
 * A split-engine rig never reuses, so it runs the original call sequence. Both of
 * its engines share one counter, which makes it the reference for equivalence.
 *
 * Artifacts go to the CTest isolation root (thoth_isolate_test). Run through CTest.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "agent_context_retrieval.h"
#include "chunkers/code_chunk.h"
#include "config.h"
#include "embedding_engine.h"
#include "grag_scorer.h"
#include "index_manager.h"
#include "memory.h"
#include "memory_consolidation_config.h"
#include "memory_repository.h"
#include "mock_inference_client.h"
#include "rag.h"
#include "sqlite_memory_repository.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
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

void expectCount(int actual, int expected, const std::string& name) {
    expect(actual == expected, name + " (expected " + std::to_string(expected) + ", got " +
                                   std::to_string(actual) + ")");
}

/** Isolation root from thoth_isolate_test. Empty when not run under it. */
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

/** Hashed bag of words, so shared words mean higher cosine. */
std::vector<float> rawVec(const std::string& text, std::size_t dim) {
    std::vector<float> vec(dim, 0.0f);
    std::istringstream words(text);
    std::string word;
    while (words >> word) {
        vec[std::hash<std::string>{}(word) % dim] += 1.0f;
    }
    return vec;
}

std::vector<float> storedVec(const std::string& text) {
    std::vector<float> vec = rawVec(text, 768);
    float norm = 0.0f;
    for (float v : vec) {
        norm += v * v;
    }
    norm = std::sqrt(norm);
    if (norm > 1e-9f) {
        for (float& v : vec) {
            v /= norm;
        }
    }
    return vec;
}

/** Counts query embeds and injects failures by 1-based query-embed ordinal. */
struct QueryEmbedCounter {
    std::string query;
    int query_embeds = 0;
    int fail_first = 0;
    int fail_only_call = 0;
    std::size_t first_dim = 0;

    void reset() {
        query_embeds = 0;
        fail_first = 0;
        fail_only_call = 0;
        first_dim = 0;
    }

    Thoth::InferenceEmbedResult handle(const Thoth::InferenceEmbedRequest& req) {
        Thoth::InferenceEmbedResult result;
        bool is_query = false;
        for (const auto& input : req.inputs) {
            is_query = is_query || input == query;
        }
        std::size_t dim = 768;
        if (is_query) {
            ++query_embeds;
            if (query_embeds <= fail_first || query_embeds == fail_only_call) {
                result.ok = false;
                result.error = "mock_query_embed_fail";
                return result;
            }
            if (first_dim != 0 && query_embeds == 1) {
                dim = first_dim;
            }
        }
        result.ok = true;
        for (const auto& input : req.inputs) {
            result.embeddings.push_back(rawVec(input, dim));
        }
        return result;
    }
};

std::unique_ptr<EmbeddingEngine> makeEngine(Config& cfg, QueryEmbedCounter& counter) {
    auto client = std::make_unique<Thoth::MockInferenceClient>();
    client->on_embed = [&counter](const Thoth::InferenceEmbedRequest& req) {
        return counter.handle(req);
    };
    auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg);
    engine->setInferenceClientForTests(std::move(client));
    return engine;
}

struct Doc {
    std::string path;
    std::string text;
    std::string owner;
};

/** Index plus pipeline. split=true gives the index its own engine. */
struct Rig {
    std::unique_ptr<EmbeddingEngine> index_engine;
    std::unique_ptr<IndexManager> index;
    std::unique_ptr<RAGPipeline> rag;

    Rig(Config& cfg, QueryEmbedCounter& counter, const std::vector<Doc>& docs,
        const std::string& session, Memory* memory, bool split) {
        auto engine = makeEngine(cfg, counter);
        if (split) {
            index_engine = makeEngine(cfg, counter);
        }
        index = std::make_unique<IndexManager>(split ? index_engine.get() : engine.get());
        index->setSessionId(session);
        for (const auto& doc : docs) {
            index->registerAttachmentOwner(doc.path, doc.owner);
            CodeChunk chunk;
            chunk.fileName = doc.path;
            chunk.symbolName = "chunk";
            chunk.startLine = 1;
            chunk.endLine = 1;
            chunk.code = doc.text;
            chunk.embedding = storedVec(doc.text);
            index->addChunkToIndex(std::move(chunk));
        }
        expect(index->usesEngine(engine.get()) == !split,
               split ? "split rig: usesEngine is false for the RAG engine"
                     : "shared rig: usesEngine is true for the RAG engine");
        expect(!index->usesEngine(nullptr), "usesEngine rejects a null engine");
        rag = std::make_unique<RAGPipeline>(std::move(engine), index.get(), &cfg, memory);
    }
};

struct Outcome {
    std::vector<CodeChunk> chunks;
    GragDiagnostics diag;
    int embeds = 0;
};

struct Fault {
    int fail_first = 0;
    int fail_only_call = 0;
    std::size_t first_dim = 0;
};

Outcome retrieve(Rig& rig, QueryEmbedCounter& counter, const std::string& session, int topK,
                 RetrievalRankingKind kind, const Fault& fault = {},
                 const std::vector<float>& goal = {}, const std::vector<float>& current = {}) {
    counter.reset();
    counter.fail_first = fault.fail_first;
    counter.fail_only_call = fault.fail_only_call;
    counter.first_dim = fault.first_dim;
    const Thoth::RetrievalScope scope =
        Thoth::resolveAgentContextRetrievalScope(session, rig.index.get());
    Outcome out;
    out.chunks =
        rig.rag->retrieveRelevant(counter.query, {}, topK, "reuse", "plan-reuse", "s1", goal,
                                  current, {}, &out.diag, &scope, nullptr, false, kind);
    out.embeds = counter.query_embeds;
    return out;
}

/** Exact order, content, and scores. The mock is deterministic, so no tolerance. */
bool sameRanking(const Outcome& a, const Outcome& b) {
    if (a.chunks.size() != b.chunks.size() ||
        a.diag.final_scores.size() != b.diag.final_scores.size() ||
        a.diag.scoring_type != b.diag.scoring_type) {
        return false;
    }
    for (std::size_t i = 0; i < a.chunks.size(); ++i) {
        if (a.chunks[i].fileName != b.chunks[i].fileName || a.chunks[i].code != b.chunks[i].code) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.diag.final_scores.size(); ++i) {
        if (a.diag.final_scores[i] != b.diag.final_scores[i]) {
            return false;
        }
    }
    return true;
}

bool delivered(const Outcome& out, const std::string& text) {
    for (const auto& chunk : out.chunks) {
        if (chunk.code == text) {
            return true;
        }
    }
    return false;
}

bool mentions(const Outcome& out, const std::string& text) {
    for (const auto& b : out.diag.breakdowns) {
        if (b.code_text == text) {
            return true;
        }
    }
    return delivered(out, text);
}

bool scoreIs(const Outcome& out, const std::string& text, float expected) {
    for (const auto& b : out.diag.breakdowns) {
        if (b.code_text == text) {
            return std::fabs(b.final_score - expected) < 1e-4f;
        }
    }
    return false;
}

bool addWarm(Memory& memory, const std::string& compat_id, const std::string& session,
             const std::string& id, const std::string& text) {
    auto* repo = memory.getSQLiteRepo();
    if (!repo) {
        return false;
    }
    Thoth::MessageRecord msg;
    msg.role = "user";
    msg.content = "seed " + id;
    msg.timestamp_ms = 1'700'000'000'000LL;

    Thoth::MemoryRepository::WarmMemoryRecord warm;
    warm.id = id;
    warm.session_id = session;
    warm.scope = Thoth::MemoryScope::SESSION;
    warm.episodic_payload = "{}";
    warm.rendered_summary = text;
    warm.importance = 0.2f;
    warm.novelty = 0.5f;
    warm.confidence = 1.0f;
    warm.derived_from_hash = id + "-hash";
    warm.summary_version = 1;
    warm.created_at_ms = msg.timestamp_ms;
    warm.embedding = storedVec(text);
    warm.embedding_version = Thoth::MemoryConsolidation::kWarmMemoryEmbeddingVersion;
    warm.embedding_compat_id = compat_id;

    Thoth::MemoryRepository::MemoryConsolidationRequest req;
    req.session_id = session;
    req.messages_to_archive = {msg};
    req.warm = warm;
    return repo->consolidateSessionBatch(req);
}

} // namespace

int main() {
    const fs::path root = isolatedWorkspace();
    if (root.empty()) {
        std::cerr << "FAIL: THOTH_WORKSPACE_PATH is not a test_isolation root; run via ctest\n";
        return 1;
    }
    unsetenv("THOTH_EMBED_STRICT");

    const std::string query = "reuse query embedding vector isolation";
    const std::string good = "reuse query embedding vector isolation stored document";
    const std::string other = "unrelated kiln pottery glaze firing notes";
    const std::string warm_text =
        "reuse query embedding vector isolation warm summary of earlier session";
    const std::string foreign = "reuse query embedding vector isolation foreign";

    Config cfg;
    cfg.database_path = (root / "reuse.db").string();
    auto memory = std::make_shared<Memory>(cfg);
    const std::string session = memory->getActiveSessionId();
    const std::string foreign_session = session + "-other";

    QueryEmbedCounter counter;
    counter.query = query;

    const std::vector<Doc> docs = {
        {(root / "good.txt").string(), good, session},
        {(root / "other.txt").string(), other, session},
        {(root / "foreign.txt").string(), foreign, foreign_session},
    };
    expect(addWarm(*memory, makeEngine(cfg, counter)->makeCompatibilityId(), session,
                   session + "-warm-reuse", warm_text),
           "warm row stored for reuse fixture");

    Rig shared(cfg, counter, docs, session, memory.get(), false);
    Rig split(cfg, counter, docs, session, memory.get(), true);
    Rig sharedNoMem(cfg, counter, docs, session, nullptr, false);
    Rig splitNoMem(cfg, counter, docs, session, nullptr, true);

    const std::vector<float> q_stored = storedVec(query);
    const float good_cos = GragScorer::cosine_similarity(q_stored, storedVec(good));
    const float other_cos = GragScorer::cosine_similarity(q_stored, storedVec(other));
    const float warm_cos = GragScorer::cosine_similarity(q_stored, storedVec(warm_text));
    const float foreign_cos = GragScorer::cosine_similarity(q_stored, storedVec(foreign));
    expect(good_cos > other_cos + 1e-4f, "fixture: good document cosine beats distractor");
    expect(foreign_cos > good_cos + 1e-4f,
           "fixture: foreign document would rank first if it leaked");

    const auto kDense = RetrievalRankingKind::DenseQuery;
    const auto kGrag = RetrievalRankingKind::GoalDirected;
    const auto kRequirement = RetrievalRankingKind::RequirementDirected;

    // --- Dense, healthy: call reduction and ranking equivalence ---
    {
        const Outcome reused = retrieve(shared, counter, session, 3, kDense);
        const Outcome reference = retrieve(split, counter, session, 3, kDense);
        expectCount(reused.embeds, 1, "dense with memory: shared engine embeds query once");
        expectCount(reference.embeds, 3, "dense with memory: split engines keep three embeds");
        expect(reused.diag.scoring_type == "dense_query", "dense with memory: dense scoring");
        expect(reused.chunks.size() == 3, "dense with memory: both documents and warm row return");
        expect(delivered(reused, warm_text), "dense with memory: warm row is delivered");
        expect(scoreIs(reused, warm_text, warm_cos),
               "dense with memory: warm score is pure query cosine");
        expect(scoreIs(reused, good, good_cos), "dense with memory: good score is query cosine");
        expect(scoreIs(reused, other, other_cos),
               "dense with memory: distractor score is query cosine");
        expect(sameRanking(reused, reference),
               "dense with memory: ranking and scores equal the original call sequence");
        expect(!mentions(reused, foreign),
               "dense with memory: foreign document stays out of scope");
        expect(sameRanking(reused, retrieve(shared, counter, session, 3, kDense)),
               "dense with memory: repeat call is stable");

        const Outcome foreignScope = retrieve(shared, counter, foreign_session, 3, kDense);
        expectCount(foreignScope.embeds, 1, "foreign scope: shared engine embeds query once");
        expect(delivered(foreignScope, foreign) && !mentions(foreignScope, good) &&
                   !mentions(foreignScope, other),
               "foreign scope: only the foreign document is admitted from the index");
    }
    {
        const Outcome reused = retrieve(sharedNoMem, counter, session, 2, kDense);
        const Outcome reference = retrieve(splitNoMem, counter, session, 2, kDense);
        expectCount(reused.embeds, 1, "dense without memory: shared engine embeds query once");
        expectCount(reference.embeds, 2, "dense without memory: split engines keep two embeds");
        expect(!reused.chunks.empty() && reused.chunks.front().code == good,
               "dense without memory: query-aligned document ranks first");
        expect(sameRanking(reused, reference),
               "dense without memory: ranking and scores equal the original call sequence");
        expect(!mentions(reused, foreign), "dense without memory: foreign document stays out");
    }

    // --- Dense, invalid initial vector: later stages still embed ---
    const auto expectFallback = [&](const Fault& fault, const std::string& name,
                                    int expected_embeds = 3) {
        const Outcome reused = retrieve(shared, counter, session, 3, kDense, fault);
        const Outcome reference = retrieve(split, counter, session, 3, kDense, fault);
        expectCount(reused.embeds, expected_embeds, name + ": later stages embed again");
        expectCount(reference.embeds, expected_embeds, name + ": reference embed count");
        expect(sameRanking(reused, reference), name + ": outcome equals the original sequence");
        return reused;
    };
    Fault firstFails;
    firstFails.fail_first = 1;
    Fault allFail;
    allFail.fail_first = 1000;
    Fault wrongDimension;
    wrongDimension.first_dim = 10000;

    setenv("THOTH_EMBED_STRICT", "1", 1);
    {
        const Outcome out = expectFallback(firstFails, "strict initial failure");
        expect(delivered(out, warm_text) && scoreIs(out, warm_text, warm_cos),
               "strict initial failure: later embed still admits the warm row");
        expect(!delivered(out, good), "strict initial failure: empty vector gives no index recall");
        // No candidates survive, so retrieval returns before the ranking embed.
        expect(expectFallback(allFail, "strict total failure", 2).chunks.empty(),
               "strict total failure: nothing is returned");
        expect(delivered(expectFallback(wrongDimension, "strict wrong dimension"), warm_text),
               "strict wrong dimension: later embed still admits the warm row");
    }
    unsetenv("THOTH_EMBED_STRICT");
    {
        const Outcome out = expectFallback(firstFails, "TfIdf fallback");
        expect(delivered(out, warm_text) && scoreIs(out, good, good_cos),
               "TfIdf fallback: later embeds restore warm admission and cosine ranking");
        expect(!mentions(out, foreign), "TfIdf fallback: foreign document stays out of scope");
        const Outcome total = expectFallback(allFail, "TfIdf total failure");
        expect(!total.chunks.empty() && !mentions(total, warm_text),
               "TfIdf total failure: index recall survives and warm rows are rejected");
        expect(!mentions(total, foreign), "TfIdf total failure: foreign document stays out");
        expectFallback(wrongDimension, "wrong dimension");
    }

    // Documented trade: after a valid first vector there is no second call to fail.
    {
        Fault secondFails;
        secondFails.fail_only_call = 2;
        const Outcome reused = retrieve(shared, counter, session, 3, kDense, secondFails);
        const Outcome reference = retrieve(split, counter, session, 3, kDense, secondFails);
        expectCount(reused.embeds, 1, "second-call failure: reuse makes no second call");
        expect(delivered(reused, warm_text), "second-call failure: reuse keeps the warm row");
        expect(!mentions(reference, warm_text),
               "second-call failure: original sequence dropped the warm row");
    }

    // --- Standalone string API still embeds ---
    {
        counter.reset();
        const Thoth::RetrievalScope scope =
            Thoth::resolveAgentContextRetrievalScope(session, shared.index.get());
        const auto byText = shared.index->retrieveChunks(query, 3, &scope);
        expectCount(counter.query_embeds, 1, "standalone retrieveChunks(query) embeds once");
        const auto byVector = shared.index->retrieveChunks(q_stored, 3, &scope);
        expectCount(counter.query_embeds, 1, "retrieveChunks(vector) does not embed");
        expect(!byText.empty() && byText == byVector,
               "standalone text and vector recall return identical hits");
        expect(shared.index->retrieveChunks(std::vector<float>{}, 3, &scope).empty(),
               "retrieveChunks(empty vector) returns no hits");
    }

    // --- GRAG and requirement-directed keep their original embed sequence ---
    const std::vector<float> goal = storedVec("goal directed compatibility embed");
    const std::vector<float> current = storedVec("current state somewhere else entirely");
    const auto expectUnchanged = [&](RetrievalRankingKind kind, int with_memory, int without_memory,
                                     const std::string& name) {
        const Outcome mem = retrieve(shared, counter, session, 3, kind, {}, goal, current);
        const Outcome memRef = retrieve(split, counter, session, 3, kind, {}, goal, current);
        expectCount(mem.embeds, with_memory, name + " with memory: embed count unchanged");
        expect(!mem.chunks.empty() && mem.diag.scoring_type != "dense_query",
               name + " with memory: non-dense scoring returns chunks");
        expect(sameRanking(mem, memRef), name + " with memory: ranking equals split reference");
        expect(!mentions(mem, foreign), name + " with memory: foreign document stays out");
        const Outcome bare = retrieve(sharedNoMem, counter, session, 3, kind, {}, goal, current);
        expectCount(bare.embeds, without_memory, name + " without memory: embed count unchanged");
    };
    expectUnchanged(kGrag, 3, 2, "GRAG");
    expectUnchanged(kRequirement, 2, 1, "requirement-directed");

    if (g_failures > 0) {
        std::cerr << g_failures << " dense query-embed reuse assertion(s) failed\n";
        return 1;
    }
    std::cout << "All dense query-embed reuse tests passed\n";
    return 0;
}
