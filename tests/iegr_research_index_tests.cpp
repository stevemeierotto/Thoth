/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Deterministic regressions for IEGR research TF-IDF index helper.
 * Uses Method::TfIdf dense embeds only (no live LLM / External embed).
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "iegr_research_index.h"

#include "chunkers/code_chunk.h"
#include "config.h"
#include "embedding_engine.h"
#include "grag_diagnostics.h"
#include "index_manager.h"
#include "memory.h"
#include "rag.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace RI = Thoth::IegrResearchIndex;

static int g_fails = 0;

static void expect(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_fails;
    }
}

static fs::path makeTempDir(const std::string& tag) {
    const auto base = fs::temp_directory_path() / ("thoth_iegr_ri_" + tag + "_" +
                                                   std::to_string(reinterpret_cast<uintptr_t>(&g_fails)));
    fs::create_directories(base);
    return base;
}

static void writeDoc(const fs::path& dir, const std::string& name, const std::string& body) {
    std::ofstream(dir / name) << body;
}

struct Harness {
    Config cfg;
    std::shared_ptr<Memory> memory;
    std::unique_ptr<EmbeddingEngine> engine;
    IndexManager* idx = nullptr;
    std::shared_ptr<RAGPipeline> rag;
    fs::path work;
    fs::path corpus;

    explicit Harness(const std::string& tag) {
        work = makeTempDir(tag);
        corpus = work / "corpus";
        fs::create_directories(corpus);
        cfg.database_path = (work / "mem.db").string();
        cfg.grag_directional = true;
        cfg.max_results = 5;
        cfg.wq = 0.4f;
        cfg.wd = 0.4f;
        cfg.wt = 0.0f;
        cfg.keyword_weight = 0.3f;
        memory = std::make_shared<Memory>(cfg);
        engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        idx = new IndexManager(engine.get());
    }

    ~Harness() {
        rag.reset();
        delete idx;
        std::error_code ec;
        fs::remove_all(work, ec);
    }

    void finishRag() {
        rag = std::make_shared<RAGPipeline>(std::move(engine), idx, &cfg, memory.get());
    }
};

static void testVocabularyAndKeywordSemantics() {
    Harness h("vocab");
    writeDoc(h.corpus, "alpha.txt", "alpha widget torque twelve newton unique_alpha_token");
    writeDoc(h.corpus, "beta.txt", "beta gasket inventory unrelated filler text");

    const auto res =
        RI::indexStandardIegrCorpus(h.idx, h.engine.get(), h.corpus, h.memory.get());
    expect(res.ok(), "index ok");
    expect(res.keyword_vocab_trained, "vocab trained flag");
    expect(res.n_docs == 2, "two docs");
    expect(res.keyword_mode == RI::KeywordMode::ProductionEquivalent, "standard hybrid mode");

    int kw_pos = 0;
    for (const auto& c : h.idx->snapshotChunks()) {
        if (c.keyword_score > 0.001f) ++kw_pos;
    }
    expect(kw_pos == 2, "stored keyword_score on both chunks");

    h.finishRag();
    const std::string goal = "find alpha widget torque";
    auto g = h.rag->engine->embed(goal);
    h.rag->engine->updateVocabulary(goal);
    g = h.rag->engine->embed(goal);
    h.rag->setGoalEmbedding(g);
    h.rag->setCurrentEmbedding(std::vector<float>(g.size(), 0.f));
    h.rag->getRetrievalConfig().wt = 0.f;

    const std::string query = "alpha widget unique_alpha_token";
    GragDiagnostics diag;
    std::vector<float> empty;
    auto out = h.rag->retrieveRelevant(
        query, {}, 5, "t1", "p", "s", empty, empty, empty, &diag, nullptr, nullptr, false,
        RetrievalRankingKind::GoalDirected);
    expect(!out.empty(), "retrieval nonempty");
    expect(static_cast<int>(out.size()) <= 5, "top_k cap");

    int nz = 0;
    for (const auto& b : diag.breakdowns) {
        if (std::fabs(b.keyword_score) > 1e-9f) ++nz;
    }
    expect(nz > 0, "nonzero keyword in breakdowns");

    const auto diag_kw = RI::diagnoseKeywordChannel(
        h.idx, RI::KeywordMode::ProductionEquivalent, query, &diag);
    expect(diag_kw.status == RI::KeywordChannelStatus::Active, "keyword channel active");
    expect(diag_kw.vocabulary_initialized, "vocab initialized");
    expect(diag_kw.lexical_overlap_present, "lexical overlap present");
    expect(diag_kw.max_abs_delta_vs_manual_cosine <= 1e-5f, "production cosine match");
}

static void testDenseOnlyRequiresExplicitReason() {
    Harness h("dense_reason");
    writeDoc(h.corpus, "a.txt", "shared token document one");

    RI::IndexOptions opt;
    opt.memory = h.memory.get();
    opt.keyword_mode = RI::KeywordMode::DenseOnlyAblation;
    // Empty reason must refuse indexing (accidental bypass guard).
    const auto refused = RI::indexTxtCorpusOneChunkPerFile(h.idx, h.engine.get(), h.corpus, opt);
    expect(!refused.ok(), "dense-only without reason refused");
    expect(refused.error == "dense_only_requires_explicit_ablation_reason",
           "refusal error code");

    const auto via_wrapper = RI::indexDenseOnlyAblationCorpus(
        h.idx, h.engine.get(), h.corpus, "", h.memory.get());
    expect(!via_wrapper.ok(), "wrapper also requires nonempty reason");
}

static void testDenseOnlyAblationAndInactiveDetection() {
    Harness h("dense_only");
    writeDoc(h.corpus, "a.txt", "shared token document one");
    writeDoc(h.corpus, "b.txt", "shared token document two");

    const auto res = RI::indexDenseOnlyAblationCorpus(
        h.idx, h.engine.get(), h.corpus, "unit_test_dense_ablation", h.memory.get());
    expect(res.ok(), "dense-only index ok");
    expect(!res.keyword_vocab_trained, "vocab not trained in ablation");

    for (const auto& c : h.idx->snapshotChunks()) {
        expect(c.keyword_score <= 0.001f, "no stored keyword_score in ablation");
    }

    const auto intentional = RI::diagnoseKeywordChannel(
        h.idx, RI::KeywordMode::DenseOnlyAblation, "shared token");
    expect(intentional.status == RI::KeywordChannelStatus::IntentionallyDisabled,
           "ablation marked intentional");

    // Same index state but diagnose as ProductionEquivalent → unintentional inactive.
    const auto bad = RI::diagnoseKeywordChannel(
        h.idx, RI::KeywordMode::ProductionEquivalent, "shared token");
    expect(bad.status == RI::KeywordChannelStatus::UnintentionallyInactive,
           "detect unintentionally inactive keyword scoring");
    expect(!bad.vocabulary_initialized, "uninit flagged");
}

static void testZeroLexicalOverlapVsUninitialized() {
    // Trained vocab + query with no shared tokens → ActiveZeroLexicalOverlap.
    Harness h("zero_overlap");
    writeDoc(h.corpus, "a.txt", "alpha_widget_torque_unique_aaa");
    writeDoc(h.corpus, "b.txt", "beta_gasket_inventory_unique_bbb");
    expect(RI::indexStandardIegrCorpus(h.idx, h.engine.get(), h.corpus, h.memory.get()).ok(),
           "zero-overlap corpus indexed");

    h.finishRag();
    const std::string goal = "zzzz_unrelated_query_token";
    h.rag->engine->updateVocabulary(goal);
    auto g = h.rag->engine->embed(goal);
    h.rag->setGoalEmbedding(g);
    h.rag->setCurrentEmbedding(std::vector<float>(g.size(), 0.f));
    h.rag->getRetrievalConfig().wt = 0.f;

    const std::string query = "zzzz_unrelated_query_token";
    GragDiagnostics diag;
    std::vector<float> empty;
    h.rag->retrieveRelevant(query, {}, 5, "zo", "p", "s", empty, empty, empty, &diag, nullptr,
                            nullptr, false, RetrievalRankingKind::GoalDirected);

    const auto zero = RI::diagnoseKeywordChannel(
        h.idx, RI::KeywordMode::ProductionEquivalent, query, &diag);
    expect(zero.vocabulary_initialized, "zero-overlap still has trained vocab");
    expect(!zero.lexical_overlap_present, "no lexical overlap");
    expect(zero.status == RI::KeywordChannelStatus::ActiveZeroLexicalOverlap,
           "zero overlap distinct from uninit");

    // Uninitialized path: addChunk without IndexManager TF-IDF vocabulary (bypass helper).
    Harness h2("uninit");
    writeDoc(h2.corpus, "c.txt", "shared token document");
    {
        const fs::path abs = fs::absolute(h2.corpus / "c.txt").lexically_normal();
        h2.idx->setSessionId(h2.memory->getActiveSessionId());
        h2.idx->registerAttachmentOwner(abs.string(), h2.memory->getActiveSessionId());
        const std::string body = RI::readFileBytes(abs);
        // Dense vocab only — do not train IndexManager::getTfIdfEngine().
        h2.engine->updateVocabulary(body);
        CodeChunk chunk;
        chunk.fileName = abs.string();
        chunk.symbolName = "c";
        chunk.code = body;
        chunk.embedding = h2.engine->embed(body);
        chunk.keyword_score = 0.f;
        h2.idx->addChunkToIndex(std::move(chunk));
    }
    h2.finishRag();
    GragDiagnostics diag2;
    h2.rag->engine->updateVocabulary("shared token");
    auto g2 = h2.rag->engine->embed("shared token");
    h2.rag->setGoalEmbedding(g2);
    h2.rag->setCurrentEmbedding(std::vector<float>(g2.size(), 0.f));
    h2.rag->getRetrievalConfig().wt = 0.f;
    h2.rag->retrieveRelevant("shared token", {}, 5, "ui", "p", "s", empty, empty, empty, &diag2,
                             nullptr, nullptr, false, RetrievalRankingKind::GoalDirected);
    const auto uninit = RI::diagnoseKeywordChannel(
        h2.idx, RI::KeywordMode::ProductionEquivalent, "shared token", &diag2);
    expect(uninit.status == RI::KeywordChannelStatus::UnintentionallyInactive,
           "uninit remains UnintentionallyInactive");
    expect(uninit.status != RI::KeywordChannelStatus::ActiveZeroLexicalOverlap,
           "uninit not confused with zero overlap");
}

static void testDenseRecallSimilarityPreservedAcrossModes() {
    const auto work = makeTempDir("sim");
    const auto corpus = work / "corpus";
    fs::create_directories(corpus);
    writeDoc(corpus, "keep.txt", "primary evidence unique_keep_token newton meter");
    writeDoc(corpus, "noise.txt", "distractor warehouse inventory gasket");

    // Shared dense embeddings from one engine.
    Config cfgEmbed;
    cfgEmbed.database_path = (work / "e.db").string();
    auto embed_engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
    std::unordered_map<std::string, std::vector<float>> dense_map;
    for (const auto& ent : fs::directory_iterator(corpus)) {
        const auto abs = fs::absolute(ent.path()).lexically_normal().string();
        const std::string body = RI::readFileBytes(ent.path());
        embed_engine->updateVocabulary(body);
        dense_map[abs] = embed_engine->embed(body);
    }
    const std::string goal = "primary evidence unique_keep_token";
    embed_engine->updateVocabulary(goal);
    const auto goal_emb = embed_engine->embed(goal);
    const std::string query = "unique_keep_token newton";

    auto run_mode = [&](RI::KeywordMode mode, const std::string& tag) {
        Config cfg;
        cfg.database_path = (work / (tag + ".db")).string();
        cfg.grag_directional = true;
        cfg.max_results = 5;
        cfg.wt = 0.f;
        cfg.keyword_weight = 0.3f;
        auto memory = std::make_shared<Memory>(cfg);
        auto engine = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf);
        // Seed dense engine vocab so live query embed works even with precomputed docs.
        for (const auto& kv : dense_map) {
            engine->updateVocabulary(RI::readFileBytes(kv.first));
        }
        engine->updateVocabulary(goal);
        engine->updateVocabulary(query);
        auto* idx = new IndexManager(engine.get());
        RI::IndexOptions opt;
        opt.memory = memory.get();
        opt.keyword_mode = mode;
        opt.dense_embeddings = &dense_map;
        if (mode == RI::KeywordMode::DenseOnlyAblation) {
            opt.dense_only_ablation_reason = "dense_sim_preservation_ablation";
        }
        const auto res = RI::indexTxtCorpusOneChunkPerFile(idx, engine.get(), corpus, opt);
        expect(res.ok(), tag + " index ok");
        auto rag = std::make_shared<RAGPipeline>(std::move(engine), idx, &cfg, memory.get());
        rag->setGoalEmbedding(goal_emb);
        rag->setCurrentEmbedding(std::vector<float>(goal_emb.size(), 0.f));
        rag->getRetrievalConfig().wt = 0.f;
        GragDiagnostics diag;
        std::vector<float> empty;
        rag->retrieveRelevant(query, {}, 5, tag, "p", "s", empty, empty, empty, &diag, nullptr,
                              nullptr, false, RetrievalRankingKind::GoalDirected);
        std::map<std::string, std::pair<float, float>> sims;
        for (const auto& b : diag.breakdowns) {
            sims[RI::basenameOf(b.file_name)] = {b.query_sim, b.goal_sim};
        }
        rag.reset();
        delete idx;
        return sims;
    };

    const auto a = run_mode(RI::KeywordMode::DenseOnlyAblation, "A");
    const auto b = run_mode(RI::KeywordMode::ProductionEquivalent, "B");
    expect(a.size() == b.size() && !a.empty(), "same recall cardinality");
    for (const auto& [file, sim] : a) {
        expect(b.count(file) == 1, "file present in both: " + file);
        expect(std::fabs(sim.first - b.at(file).first) <= 1e-5f, "query_sim preserved " + file);
        expect(std::fabs(sim.second - b.at(file).second) <= 1e-5f, "goal_sim preserved " + file);
    }

    std::error_code ec;
    fs::remove_all(work, ec);
}

static void testTopKEnforcement() {
    Harness h("topk");
    for (int i = 0; i < 8; ++i) {
        writeDoc(h.corpus, "d" + std::to_string(i) + ".txt",
                 "document number " + std::to_string(i) + " shared_token evidence");
    }
    expect(RI::indexStandardIegrCorpus(h.idx, h.engine.get(), h.corpus, h.memory.get()).ok(),
           "index 8 docs");
    h.finishRag();
    const std::string goal = "shared_token evidence";
    h.rag->engine->updateVocabulary(goal);
    auto g = h.rag->engine->embed(goal);
    h.rag->setGoalEmbedding(g);
    h.rag->setCurrentEmbedding(std::vector<float>(g.size(), 0.f));
    h.rag->getRetrievalConfig().wt = 0.f;

    constexpr int kPinnedTopK = 3;
    GragDiagnostics diag;
    std::vector<float> empty;
    auto out = h.rag->retrieveRelevant(
        "shared_token evidence", {}, kPinnedTopK, "tk", "p", "s", empty, empty, empty, &diag,
        nullptr, nullptr, false, RetrievalRankingKind::GoalDirected);
    expect(static_cast<int>(out.size()) == kPinnedTopK, "returned size == pinned top_k");
    expect(static_cast<int>(diag.final_scores.size()) == kPinnedTopK ||
               static_cast<int>(out.size()) == kPinnedTopK,
           "top_k enforced on delivery");
}

int main() {
    testVocabularyAndKeywordSemantics();
    testDenseOnlyRequiresExplicitReason();
    testDenseOnlyAblationAndInactiveDetection();
    testZeroLexicalOverlapVsUninitialized();
    testDenseRecallSimilarityPreservedAcrossModes();
    testTopKEnforcement();
    if (g_fails) {
        std::cerr << g_fails << " failure(s)\n";
        return 1;
    }
    std::cout << "iegr_research_index_tests: OK\n";
    return 0;
}
