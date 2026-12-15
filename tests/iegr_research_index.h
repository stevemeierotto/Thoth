/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — IEGR research corpus indexing helper (tests / research probes only).
 * One-file-one-chunk boundaries preserved. Standard path initializes
 * IndexManager::getTfIdfEngine() vocabulary and stored keyword_score magnitude
 * to match production hybrid keyword rescoring (file-ingest side effects).
 * Dense-only ablation requires an explicit nonempty reason. Not production
 * GRAG / planner code.
 *
 * Prior IEGR conclusions measured under untrained TF-IDF are indexing-conditioned;
 * see sealed iegr_index_tfidf_ab_v0_20261215.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */
#pragma once

#include "chunkers/code_chunk.h"
#include "embedding_engine.h"
#include "grag_diagnostics.h"
#include "grag_scorer.h"
#include "index_manager.h"
#include "memory.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace Thoth {
namespace IegrResearchIndex {

namespace fs = std::filesystem;

/**
 * Keyword channel policy for research corpora.
 * ProductionEquivalent is the standard IEGR hybrid path.
 * DenseOnlyAblation requires IndexOptions::dense_only_ablation_reason.
 */
enum class KeywordMode {
    ProductionEquivalent = 0,
    DenseOnlyAblation = 1,
};

struct IndexOptions {
    KeywordMode keyword_mode = KeywordMode::ProductionEquivalent;
    /**
     * Required nonempty when keyword_mode == DenseOnlyAblation.
     * Prevents accidental untrained-TF-IDF indexing.
     */
    std::string dense_only_ablation_reason;
    /** When set, registers attachment owners and IndexManager session id. */
    Memory* memory = nullptr;
    /**
     * Optional precomputed dense embeddings keyed by absolute lexically_normal
     * path. When absent, dense_engine->embed(body) is used per file.
     */
    const std::unordered_map<std::string, std::vector<float>>* dense_embeddings = nullptr;
    std::string extension = ".txt";
};

struct IndexResult {
    int n_docs = 0;
    bool keyword_vocab_trained = false;
    KeywordMode keyword_mode = KeywordMode::ProductionEquivalent;
    std::string error;
    bool ok() const { return error.empty() && n_docs > 0; }
};

enum class KeywordChannelStatus {
    /** Vocab trained; keyword channel usable (overlap may or may not be present). */
    Active = 0,
    /** Vocab trained; query–doc TF-IDF cosines all ~0 (legitimate zero lexical overlap). */
    ActiveZeroLexicalOverlap = 1,
    /** Explicit DenseOnlyAblation. */
    IntentionallyDisabled = 2,
    /** ProductionEquivalent requested but vocab/scores never initialized. */
    UnintentionallyInactive = 3,
    Unavailable = 4,
};

struct KeywordChannelDiagnosis {
    KeywordChannelStatus status = KeywordChannelStatus::Unavailable;
    int chunks_checked = 0;
    int chunks_with_stored_keyword_score = 0;
    float probe_query_tfidf_norm = 0.f;
    float max_abs_delta_vs_manual_cosine = 0.f;
    float max_breakdown_keyword_score = 0.f;
    int breakdowns_compared = 0;
    bool vocabulary_initialized = false;
    bool lexical_overlap_present = false;
    std::string detail;
};

inline std::string readFileBytes(const fs::path& p) {
    std::ifstream in(p);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

inline float l2Norm(const std::vector<float>& v) {
    float s = 0.f;
    for (float x : v) s += x * x;
    return std::sqrt(s);
}

inline std::string basenameOf(const std::string& path) {
    return fs::path(path).filename().string();
}

/**
 * Index all matching files under corpus_dir as one chunk per file.
 * Default / ProductionEquivalent: train IndexManager local TF-IDF vocabulary.
 * DenseOnlyAblation: requires nonempty dense_only_ablation_reason.
 */
inline IndexResult indexTxtCorpusOneChunkPerFile(IndexManager* idx,
                                                 EmbeddingEngine* dense_engine,
                                                 const fs::path& corpus_dir,
                                                 const IndexOptions& opt = {}) {
    IndexResult out;
    out.keyword_mode = opt.keyword_mode;
    if (!idx || !dense_engine) {
        out.error = "null_index_or_dense_engine";
        return out;
    }
    if (opt.keyword_mode == KeywordMode::DenseOnlyAblation &&
        opt.dense_only_ablation_reason.empty()) {
        out.error = "dense_only_requires_explicit_ablation_reason";
        return out;
    }
    if (!fs::is_directory(corpus_dir)) {
        out.error = "corpus_not_directory";
        return out;
    }

    std::string session;
    if (opt.memory) {
        session = opt.memory->getActiveSessionId();
        idx->setSessionId(session);
    }

    EmbeddingEngine* tf = idx->getTfIdfEngine();
    std::vector<fs::path> files;
    for (const auto& ent : fs::directory_iterator(corpus_dir)) {
        if (!ent.is_regular_file()) continue;
        if (ent.path().extension() != opt.extension) continue;
        files.push_back(ent.path());
    }
    std::sort(files.begin(), files.end());

    for (const auto& path : files) {
        const std::string body = readFileBytes(path);
        if (body.empty()) continue;
        if (!opt.dense_embeddings) {
            dense_engine->updateVocabulary(body);
        }
        if (opt.keyword_mode == KeywordMode::ProductionEquivalent && tf) {
            tf->updateVocabulary(body);
            out.keyword_vocab_trained = true;
        }
    }

    for (const auto& path : files) {
        const fs::path abs = fs::absolute(path).lexically_normal();
        const std::string body = readFileBytes(path);
        if (body.empty()) continue;

        if (opt.memory && !session.empty()) {
            idx->registerAttachmentOwner(abs.string(), session);
        }

        CodeChunk chunk;
        chunk.fileName = abs.string();
        chunk.symbolName = abs.stem().string();
        chunk.code = body;

        if (opt.dense_embeddings) {
            const auto it = opt.dense_embeddings->find(abs.string());
            if (it != opt.dense_embeddings->end()) {
                chunk.embedding = it->second;
            }
        }
        if (chunk.embedding.empty()) {
            chunk.embedding = dense_engine->embed(body);
        }
        if (chunk.embedding.empty()) {
            out.error = "dense_embed_failed:" + abs.string();
            return out;
        }

        if (opt.keyword_mode == KeywordMode::ProductionEquivalent && tf) {
            chunk.keyword_score = l2Norm(tf->embed(chunk.code));
        }

        idx->addChunkToIndex(std::move(chunk));
        ++out.n_docs;
    }

    if (out.n_docs == 0 && out.error.empty()) {
        out.error = "no_docs_indexed";
    }
    return out;
}

/** Standard IEGR hybrid path — always ProductionEquivalent. */
inline IndexResult indexStandardIegrCorpus(IndexManager* idx,
                                           EmbeddingEngine* dense_engine,
                                           const fs::path& corpus_dir,
                                           Memory* memory = nullptr,
                                           const std::unordered_map<std::string, std::vector<float>>*
                                               dense_embeddings = nullptr) {
    IndexOptions opt;
    opt.keyword_mode = KeywordMode::ProductionEquivalent;
    opt.memory = memory;
    opt.dense_embeddings = dense_embeddings;
    return indexTxtCorpusOneChunkPerFile(idx, dense_engine, corpus_dir, opt);
}

/** Explicit dense-only ablation — reason required. */
inline IndexResult indexDenseOnlyAblationCorpus(
    IndexManager* idx,
    EmbeddingEngine* dense_engine,
    const fs::path& corpus_dir,
    const std::string& ablation_reason,
    Memory* memory = nullptr,
    const std::unordered_map<std::string, std::vector<float>>* dense_embeddings = nullptr) {
    IndexOptions opt;
    opt.keyword_mode = KeywordMode::DenseOnlyAblation;
    opt.dense_only_ablation_reason = ablation_reason;
    opt.memory = memory;
    opt.dense_embeddings = dense_embeddings;
    return indexTxtCorpusOneChunkPerFile(idx, dense_engine, corpus_dir, opt);
}

/**
 * Diagnose keyword-channel health.
 * Distinguishes uninitialized vocab from trained vocab with zero lexical overlap.
 */
inline KeywordChannelDiagnosis diagnoseKeywordChannel(
    IndexManager* idx,
    KeywordMode mode,
    const std::string& probe_query,
    const GragDiagnostics* diagnostics_opt = nullptr,
    float cosine_tol = 1e-5f,
    float overlap_eps = 1e-9f) {
    KeywordChannelDiagnosis d;
    if (!idx) {
        d.status = KeywordChannelStatus::Unavailable;
        d.detail = "null_index";
        return d;
    }
    EmbeddingEngine* tf = idx->getTfIdfEngine();
    if (!tf) {
        d.status = KeywordChannelStatus::Unavailable;
        d.detail = "null_tfidf_engine";
        return d;
    }

    const auto chunks = idx->snapshotChunks();
    d.chunks_checked = static_cast<int>(chunks.size());
    for (const auto& c : chunks) {
        if (c.keyword_score > 0.001f) {
            ++d.chunks_with_stored_keyword_score;
        }
    }

    const auto qv = tf->embed(probe_query);
    d.probe_query_tfidf_norm = l2Norm(qv);

    if (diagnostics_opt) {
        float max_delta = 0.f;
        float max_kw = 0.f;
        for (const auto& b : diagnostics_opt->breakdowns) {
            const float cos = GragScorer::cosine_similarity(qv, tf->embed(b.code_text));
            max_delta = std::max(max_delta, std::fabs(cos - b.keyword_score));
            max_kw = std::max(max_kw, std::fabs(b.keyword_score));
            ++d.breakdowns_compared;
        }
        d.max_abs_delta_vs_manual_cosine = max_delta;
        d.max_breakdown_keyword_score = max_kw;
        d.lexical_overlap_present = max_kw > overlap_eps;
    }

    if (mode == KeywordMode::DenseOnlyAblation) {
        d.status = KeywordChannelStatus::IntentionallyDisabled;
        d.detail = "dense_only_ablation";
        return d;
    }

    // Vocabulary initialized iff documents carry stored TF-IDF magnitudes.
    // Query-norm alone is insufficient (empty vocab can still yield sparse vectors).
    d.vocabulary_initialized = d.chunks_with_stored_keyword_score > 0;

    if (!d.vocabulary_initialized) {
        d.status = KeywordChannelStatus::UnintentionallyInactive;
        d.detail = "production_equivalent_requested_but_keyword_vocabulary_uninitialized";
        return d;
    }

    if (diagnostics_opt) {
        if (d.breakdowns_compared > 0 &&
            d.max_abs_delta_vs_manual_cosine > cosine_tol) {
            d.status = KeywordChannelStatus::UnintentionallyInactive;
            d.detail = "keyword_score_mismatch_vs_manual_tfidf_cosine";
            return d;
        }
        if (d.breakdowns_compared > 0 && !d.lexical_overlap_present) {
            d.status = KeywordChannelStatus::ActiveZeroLexicalOverlap;
            d.detail = "vocabulary_initialized_zero_query_document_lexical_overlap";
            return d;
        }
    }

    d.status = KeywordChannelStatus::Active;
    d.detail = "production_equivalent_keyword_channel_active";
    if (!diagnostics_opt) {
        d.detail += "_no_breakdown_overlap_check";
    }
    return d;
}

}  // namespace IegrResearchIndex
}  // namespace Thoth
