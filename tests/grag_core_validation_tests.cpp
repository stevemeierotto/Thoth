/*
 * Copyright (c) 2025 Steve Meierotto
 *
 * Deterministic synthetic-vector verification for GRAG-CORE-VALIDATION-v1.
 * No embedding generation, LLM, or real corpus.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "chunkers/code_chunk.h"
#include "grag_core_validation.h"
#include "grag_core_validation_embed.h"
#include "grag_core_validation_runner.h"
#include "grag_diagnostics.h"
#include "grag_scorer.h"
#include "retrieval_config.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace Thoth::GragCoreValidation;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++g_failures;
    }
}

void expectNear(float a, float b, float eps, const std::string& msg) {
    if (!nearlyEqual(a, b, eps)) {
        std::cerr << "FAIL: " << msg << " got=" << a << " expected=" << b << '\n';
        ++g_failures;
    }
}

std::vector<float> vec2(float x, float y) { return {x, y}; }

/** Hand-calculated fixtures in R^2 with independently known cosines. */
struct SynthWorld {
    FrozenEmbeddingCache cache;
    CaseSpec spec;

    SynthWorld() {
        // Q=(1,0), G=(0,1). Unit (or signed) chunks with closed-form cosines:
        //  e1 (1,0)           cosQ=1,   cosG=0
        //  e2 (0,1)           cosQ=0,   cosG=1     essential
        //  e3 (1/√2,1/√2)     cosQ=√2/2, cosG=√2/2
        //  e4 (-1,0)          cosQ=-1,  cosG=0
        //  e5 (0.6,0.8)       cosQ=0.6, cosG=0.8   essential
        //  e6 (0.8,0.6)       cosQ=0.8, cosG=0.6
        //  e7 (0.5,-0.2)      cosQ≈0.928, cosG≈-0.371  (A0 filler; negative G)
        const float inv_sqrt2 = 1.0f / std::sqrt(2.0f);
        cache.put("Q", vec2(1.f, 0.f));
        cache.put("G", vec2(0.f, 1.f));
        cache.put("e1", vec2(1.f, 0.f));
        cache.put("e2", vec2(0.f, 1.f));
        cache.put("e3", vec2(inv_sqrt2, inv_sqrt2));
        cache.put("e4", vec2(-1.f, 0.f));
        cache.put("e5", vec2(0.6f, 0.8f));
        cache.put("e6", vec2(0.8f, 0.6f));
        cache.put("e7", vec2(0.5f, -0.2f));
        cache.embedding_version = "synthetic-v1";

        spec.case_id = "synth_01";
        spec.query_embedding_id = "Q";
        spec.goal_embedding_id = "G";
        for (const char* id : {"e1", "e2", "e3", "e4", "e5", "e6", "e7"}) {
            spec.corpus.push_back(ChunkRef{id, id});
        }
        spec.essential_chunk_ids = {"e2", "e5"};
        spec.evidence_groups = {
            EvidenceGroup{"g_goal", {"e2"}},
            EvidenceGroup{"g_mix", {"e5", "e3"}},
        };
        spec.category = "AMB";
    }
};

std::vector<std::string> topIds(const RankResult& r, int k) {
    std::vector<std::string> ids;
    for (int i = 0; i < k && i < static_cast<int>(r.ranked.size()); ++i) {
        ids.push_back(r.ranked[static_cast<size_t>(i)].chunk_id);
    }
    return ids;
}

void testQueryOnlyA0() {
    SynthWorld w;
    // Independent: cos(Q,e1)=1, cos(Q,e6)=0.8, cos(Q,e3)≈0.707, cos(Q,e5)=0.6, ...
    const float c_e1 = scoreA0(*w.cache.get("Q"), *w.cache.get("e1"));
    const float c_e6 = scoreA0(*w.cache.get("Q"), *w.cache.get("e6"));
    const float c_e3 = scoreA0(*w.cache.get("Q"), *w.cache.get("e3"));
    expectNear(c_e1, 1.f, 1e-5f, "A0 cos(Q,e1)");
    expectNear(c_e6, 0.8f, 1e-5f, "A0 cos(Q,e6)");
    expectNear(c_e3, 1.f / std::sqrt(2.f), 1e-5f, "A0 cos(Q,e3)");

    auto r = rankCase(w.cache, w.spec, Arm::A0, Regime::R_FULL, 5, 40);
    expect(r.isolation_ok, "A0 isolation");
    expect(r.ranked.size() >= 5, "A0 ranked size");
    expect(r.ranked[0].chunk_id == "e1", "A0 top1=e1");
    expectNear(r.ranked[0].score, 1.f, 1e-5f, "A0 top1 score");
    expectNear(r.ranked[0].effective_query_weight, 1.f, 1e-5f, "A0 eqw");
    expectNear(r.ranked[0].channels.keyword, 0.f, 0.f, "A0 keyword zero");
    expectNear(r.ranked[0].channels.graph, 0.f, 0.f, "A0 graph zero");
    expectNear(r.ranked[0].channels.trajectory, 0.f, 0.f, "A0 traj zero");
}

void testDirectionOnlyA1() {
    SynthWorld w;
    // |G|=1 → alpha=clamp(1/0.3,0,1)=1 → score = 0.4 * cos(G,chunk)
    float alpha = 0.f, eqw = 0.f, ds = 0.f, qs = 0.f;
    const float s2 = scoreA1(*w.cache.get("Q"), *w.cache.get("G"), *w.cache.get("e2"),
                             &alpha, &eqw, &ds, &qs);
    expectNear(alpha, 1.f, 1e-5f, "A1 alpha≈1 under |G|=1");
    expectNear(eqw, 0.f, 1e-5f, "A1 eqw≈0 when alpha=1");
    expectNear(ds, 1.f, 1e-5f, "A1 dir_sim(e2)");
    expectNear(s2, 0.4f * 1.f, 1e-5f, "A1 score e2 = 0.4*cos(G)");

    // Cross-check helpers match GragScorer directly.
    const auto D = GragScorer::compute_direction(*w.cache.get("G"), {});
    expectNear(GragScorer::compute_alpha(D, kDirectionThreshold), 1.f, 1e-5f,
               "GragScorer alpha");
    expectNear(GragScorer::cosine_similarity(D, *w.cache.get("e2")), 1.f, 1e-5f,
               "GragScorer cos(D,e2)");

    auto r = rankCase(w.cache, w.spec, Arm::A1, Regime::R_FULL, 5, 40);
    expect(r.isolation_ok, "A1 isolation");
    expectNear(r.alpha, 1.f, 1e-5f, "A1 case alpha");
    expect(r.ranked[0].chunk_id == "e2", "A1 top1=e2 (goal-aligned)");
    expectNear(r.ranked[0].score, 0.4f, 1e-5f, "A1 top1 score");
    // Ranking monotone in cos(G,·): e2 (1), e5(0.8), e3(~0.707), e6(0.6), ...
    expect(r.ranked[1].chunk_id == "e5", "A1 rank2=e5");
}

void testBalancedA2() {
    SynthWorld w;
    // Independent: score(e3)=0.5*√2/2*2 = √2/2 ≈ 0.707
    // score(e1)=0.5*1+0.5*0=0.5
    // score(e2)=0.5
    // score(e5)=0.5*0.6+0.5*0.8=0.7
    // score(e6)=0.5*0.8+0.5*0.6=0.7
    float qs = 0.f, gs = 0.f;
    const float s3 = scoreA2(*w.cache.get("Q"), *w.cache.get("G"), *w.cache.get("e3"), &qs, &gs);
    expectNear(s3, 1.f / std::sqrt(2.f), 1e-5f, "A2 e3 balanced");
    const float s5 = scoreA2(*w.cache.get("Q"), *w.cache.get("G"), *w.cache.get("e5"));
    expectNear(s5, 0.7f, 1e-5f, "A2 e5");
    const float s1 = scoreA2(*w.cache.get("Q"), *w.cache.get("G"), *w.cache.get("e1"));
    expectNear(s1, 0.5f, 1e-5f, "A2 e1");

    auto r = rankCase(w.cache, w.spec, Arm::A2, Regime::R_FULL, 5, 40);
    expect(r.isolation_ok, "A2 isolation");
    expect(r.ranked[0].chunk_id == "e3", "A2 top1=e3");
    // e5 and e6 tie at 0.7 — stable order by corpus index: e5 before e6
    expect(r.ranked[1].chunk_id == "e5", "A2 rank2=e5 (tie break)");
    expect(r.ranked[2].chunk_id == "e6", "A2 rank3=e6 (tie break)");
    expect(std::fabs(r.ranked[1].score - r.ranked[2].score) < kTieEpsilon, "A2 e5/e6 tie");
}

void testAppliedCoefficientsAndDisabledChannels() {
    SynthWorld w;
    // Small goal magnitude → alpha = |G|/0.3 < 1
    FrozenEmbeddingCache cache = w.cache;
    cache.put("G_small", vec2(0.f, 0.15f));  // |G|=0.15 → alpha=0.5
    CaseSpec spec = w.spec;
    spec.goal_embedding_id = "G_small";

    float alpha = 0.f, eqw = 0.f, ds = 0.f, qs = 0.f;
    const auto* q = cache.get("Q");
    const auto* g = cache.get("G_small");
    const auto* e1 = cache.get("e1");
    const float score = scoreA1(*q, *g, *e1, &alpha, &eqw, &ds, &qs);
    expectNear(alpha, 0.5f, 1e-5f, "partial alpha");
    expectNear(eqw, (1.f - 0.5f) * kWq, 1e-5f, "eqw=(1-a)*wq");
    // D = G_small (C empty); cos(D,e1)=0; cos(Q,e1)=1
    // score = 0.2 * 1 + 0.5 * 0.4 * 0 = 0.2
    expectNear(score, 0.2f, 1e-5f, "A1 blended score e1");

    auto r = rankCase(cache, spec, Arm::A1, Regime::R_FULL);
    for (const auto& c : r.ranked) {
        expectNear(c.channels.keyword, 0.f, 0.f, "kw isolation " + c.chunk_id);
        expectNear(c.channels.graph, 0.f, 0.f, "graph isolation " + c.chunk_id);
        expectNear(c.channels.trajectory, 0.f, 0.f, "traj isolation " + c.chunk_id);
    }
    expect(r.isolation_ok, "disabled-channel isolation");
}

void testFullVsPool() {
    SynthWorld w;
    // Build a corpus where goal-best e2 is weak under Q so it falls outside a tiny pool.
    // recall_k=3: dense Q order e1(1), e6(0.8), e3(~0.707) — e2(cosQ=0) excluded.
    auto full = rankCase(w.cache, w.spec, Arm::A1, Regime::R_FULL, 5, 3);
    auto pool = rankCase(w.cache, w.spec, Arm::A1, Regime::R_POOL, 5, 3);
    expect(full.candidate_pool_ids.size() == w.spec.corpus.size(), "R-FULL pool=all");
    expect(pool.candidate_pool_ids.size() == 3, "R-POOL size=3");
    expect(pool.candidate_pool_ids[0] == "e1", "pool top dense = e1");

    bool e2_in_full = false;
    bool e2_in_pool = false;
    for (const auto& c : full.ranked) {
        if (c.chunk_id == "e2") e2_in_full = true;
    }
    for (const auto& c : pool.ranked) {
        if (c.chunk_id == "e2") e2_in_pool = true;
    }
    expect(e2_in_full, "e2 present R-FULL A1");
    expect(!e2_in_pool, "e2 absent R-POOL when outside dense-Q pool");

    // Shared pool identity across arms
    auto pool_a0 = rankCase(w.cache, w.spec, Arm::A0, Regime::R_POOL, 5, 3);
    auto pool_a2 = rankCase(w.cache, w.spec, Arm::A2, Regime::R_POOL, 5, 3);
    expect(pool_a0.candidate_pool_ids == pool.candidate_pool_ids, "shared pool A0/A1");
    expect(pool_a2.candidate_pool_ids == pool.candidate_pool_ids, "shared pool A2/A1");
}

void testTiesAndBoundaries() {
    FrozenEmbeddingCache cache;
    cache.put("Q", vec2(1.f, 0.f));
    cache.put("G", vec2(0.f, 1.f));
    // Distinct cosines with Q (non-collinear). t1/t2 within tie epsilon.
    // cos(Q,(0.6,0.8))=0.6; cos(Q,(0.6005,0.8))≈0.6004; cos(Q,(0.8,0.6))=0.8
    cache.put("t1", vec2(0.6f, 0.8f));
    cache.put("t2", vec2(0.6005f, 0.8f));
    cache.put("t3", vec2(0.8f, 0.6f));
    CaseSpec spec;
    spec.query_embedding_id = "Q";
    spec.goal_embedding_id = "G";
    spec.corpus = {{"t1", "t1"}, {"t2", "t2"}, {"t3", "t3"}};
    spec.essential_chunk_ids = {"t1"};

    auto r = rankCase(cache, spec, Arm::A0, Regime::R_FULL);
    expect(r.ranked[0].chunk_id == "t3", "boundary: clear winner first");
    expectNear(r.ranked[0].score, 0.8f, 1e-4f, "boundary winner score");
    expect(std::fabs(r.ranked[1].score - r.ranked[2].score) < kTieEpsilon,
           "tie epsilon region");
    // Stable order among near-ties: earlier corpus index first when |Δ|<ε
    expect(r.ranked[1].chunk_id == "t1", "tie break keeps corpus order");

    // Zero vectors → cosine 0
    cache.put("z", std::vector<float>{0.f, 0.f});
    expectNear(scoreA0(*cache.get("Q"), *cache.get("z")), 0.f, 0.f, "zero chunk cosine");

    // Empty → 0
    expectNear(cosine({}, {1.f}), 0.f, 0.f, "empty vector cosine");
}

void testEssentialCoverageAndDisplacement() {
    SynthWorld w;
    auto a0 = rankCase(w.cache, w.spec, Arm::A0, Regime::R_FULL, 5, 40);
    auto a1 = rankCase(w.cache, w.spec, Arm::A1, Regime::R_FULL, 5, 40);
    auto top_a0 = topIds(a0, 5);
    auto top_a1 = topIds(a1, 5);

    auto cov0 = computeCoverage(top_a0, w.spec, 5);
    auto cov1 = computeCoverage(top_a1, w.spec, 5);

    // A0 top5 by Q: e1, e7, e6, e3, e5 — hits e5; misses e2
    expectNear(cov0.hit_at_k, 1.f, 0.f, "A0 hit@5");
    expectNear(cov0.essential_precision_at_k, 1.f / 5.f, 1e-5f, "A0 P@5");
    expect(cov0.complete_group_coverage < 1.f, "A0 incomplete groups (misses e2)");

    // A1 top: e2 first — both essentials likely in top5
    expectNear(cov1.hit_at_k, 1.f, 0.f, "A1 hit@5");
    expect(cov1.complete_group_coverage == 1.f, "A1 complete group coverage");

    auto dyn = computeDynamics(top_a0, top_a1, w.spec.essential_chunk_ids);
    // e2 gained under A1 if not in A0 top5
    bool e2_in_a0 = false;
    for (const auto& id : top_a0) {
        if (id == "e2") e2_in_a0 = true;
    }
    expect(!e2_in_a0, "e2 not in A0 top5");
    expect(std::find(dyn.gained.begin(), dyn.gained.end(), "e2") != dyn.gained.end(),
           "e2 gained under A1");
}

void testEvaluationMetrics() {
    CaseSpec spec;
    spec.essential_chunk_ids = {"a", "b"};
    spec.evidence_groups = {
        EvidenceGroup{"g1", {"a"}},
        EvidenceGroup{"g2", {"b", "c"}},
    };
    // Ideal ranking: a, b, x, y, z → DCG = 1/log2(2)+1/log2(3), IDCG same → nDCG=1
    std::vector<std::string> ideal = {"a", "b", "x", "y", "z"};
    auto m = computeCoverage(ideal, spec, 5);
    expectNear(m.essential_ndcg_at_k, 1.f, 1e-5f, "ideal nDCG=1");
    expectNear(m.essential_precision_at_k, 2.f / 5.f, 1e-5f, "P@5=2/5");
    expectNear(m.reciprocal_rank, 1.f, 1e-5f, "MRR=1");
    expectNear(m.partial_group_coverage, 1.f, 1e-5f, "partial=1");
    expectNear(m.complete_group_coverage, 1.f, 0.f, "complete=1");

    // No hits
    auto m0 = computeCoverage({"x", "y", "z", "u", "v"}, spec, 5);
    expectNear(m0.essential_ndcg_at_k, 0.f, 0.f, "zero nDCG");
    expectNear(m0.hit_at_k, 0.f, 0.f, "zero hit");
    expectNear(m0.reciprocal_rank, 0.f, 0.f, "zero MRR");

    // Single hit at rank 2: DCG = 1/log2(3), IDCG = 1/log2(2)+1/log2(3)
    auto m1 = computeCoverage({"x", "a", "y", "z", "u"}, spec, 5);
    const float dcg = 1.f / std::log2(3.f);
    const float idcg = 1.f / std::log2(2.f) + 1.f / std::log2(3.f);
    expectNear(m1.essential_ndcg_at_k, dcg / idcg, 1e-5f, "hand nDCG rank2");
    expectNear(m1.reciprocal_rank, 0.5f, 1e-5f, "MRR=1/2");
}

void testOutcomeBoundaries() {
    // §7.3 ordered rules with ε_null=0.01
    OutcomeInputs base;
    base.isolation_pass = true;
    base.freeze_ok = true;
    base.safeguards_pass = true;

    expect(classifyOutcome([&] {
               auto in = base;
               in.isolation_pass = false;
               return in;
           }()) == OutcomeClass::Fail,
           "step1 FAIL isolation");

    expect(classifyOutcome([&] {
               auto in = base;
               in.freeze_ok = false;
               return in;
           }()) == OutcomeClass::Inconclusive,
           "step2 INCONCLUSIVE freeze");

    // Positive tiny CI entirely in margin → NULL not SUPPORT
    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = 0.002f;
               in.ci_high = 0.008f;
               return in;
           }()) == OutcomeClass::Null,
           "tiny positive CI → NULL");

    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = 0.002f;
               in.ci_high = 0.008f;
               in.safeguards_pass = false;
               return in;
           }()) == OutcomeClass::Caution,
           "equiv region + safeguard fail → CAUTION");

    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = 0.005f;
               in.ci_high = 0.03f;
               return in;
           }()) == OutcomeClass::Support,
           "L>0 and U>ε → SUPPORT");

    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = 0.005f;
               in.ci_high = 0.03f;
               in.safeguards_pass = false;
               return in;
           }()) == OutcomeClass::Caution,
           "material positive + safeguard fail → CAUTION");

    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = -0.05f;
               in.ci_high = -0.02f;
               return in;
           }()) == OutcomeClass::Fail,
           "harm FAIL");

    // Entirely negative but inside margin → NULL
    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = -0.008f;
               in.ci_high = -0.002f;
               return in;
           }()) == OutcomeClass::Null,
           "tiny negative CI → NULL not FAIL");

    // Crossing zero / margin → INCONCLUSIVE
    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = -0.02f;
               in.ci_high = 0.02f;
               return in;
           }()) == OutcomeClass::Inconclusive,
           "crossing CI → INCONCLUSIVE");

    // L>0 but U ≤ ε_null and somehow not caught by step3 — with subset check,
    // [0.002, 0.01] is ⊆ [-0.01,0.01] → NULL
    expect(classifyOutcome([&] {
               auto in = base;
               in.ci_low = 0.002f;
               in.ci_high = 0.01f;
               return in;
           }()) == OutcomeClass::Null,
           "U==ε_null subset → NULL");
}

void testArtifactIntegrity() {
    SynthWorld w;
    const std::string fp1 = w.cache.contentFingerprint();
    const std::string fp2 = w.cache.contentFingerprint();
    expect(fp1 == fp2, "fingerprint stable");
    expect(fp1.size() == 64, "sha256 hex length");

    auto r = rankCase(w.cache, w.spec, Arm::A2, Regime::R_FULL);
    const auto j1 = rankResultToJson(r);
    const auto j2 = rankResultToJson(r);
    expect(artifactSha256(j1) == artifactSha256(j2), "artifact hash reproducible");

    // Mutate cache → fingerprint changes
    w.cache.put("e1", vec2(0.99f, 0.f));
    expect(w.cache.contentFingerprint() != fp1, "fingerprint detects mutation");

    // Shared frozen vectors: A0/A1/A2 do not require re-embed
    auto a0 = rankCase(w.cache, w.spec, Arm::A0, Regime::R_FULL);
    auto a1 = rankCase(w.cache, w.spec, Arm::A1, Regime::R_FULL);
    auto a2 = rankCase(w.cache, w.spec, Arm::A2, Regime::R_FULL);
    expect(a0.ranked.size() == a1.ranked.size() && a1.ranked.size() == a2.ranked.size(),
           "all arms score same corpus from cache");
}

/**
 * A1 ↔ GragScorer::rescore equivalence with non-core channels disabled.
 *
 * Contract under test:
 * - C empty, T empty, wt=wk=wg=0, no Memory, no TF-IDF engine.
 * - rag_results original_score = cos(Q, chunk) (rescore does not recompute Q).
 * - Compare alpha, applied query semantic weight, per-chunk scores, and ranking
 *   of distinct-score candidates within documented tolerances.
 *
 * Tolerances: score/coeff abs 1e-5; ranking identity when |Δscore| ≥ kTieEpsilon.
 * Note: rescore uses unstable std::sort; research path uses stable tie-ε order.
 * Equivalence asserts equal order only among pairs separated by ≥ kTieEpsilon.
 */
void testA1EquivalenceVsProductionRescore() {
    constexpr float kCoeffEps = 1e-5f;
    constexpr float kScoreEps = 1e-5f;

    SynthWorld w;
    auto research = rankCase(w.cache, w.spec, Arm::A1, Regime::R_FULL);

    RetrievalConfig cfg;
    cfg.wq = kWq;
    cfg.wd = kWd;
    cfg.wt = 0.f;
    cfg.keyword_weight = 0.f;
    cfg.graph_weight = 0.f;
    cfg.direction_threshold = kDirectionThreshold;
    cfg.grag_directional = true;

    const auto* q = w.cache.get("Q");
    const auto* g = w.cache.get("G");
    expect(q && g, "equivalence fixtures present");

    std::vector<std::pair<CodeChunk, float>> rag_results;
    rag_results.reserve(w.spec.corpus.size());
    for (const auto& cref : w.spec.corpus) {
        const auto* emb = w.cache.get(cref.embedding_id);
        expect(emb != nullptr, "chunk emb " + cref.id);
        CodeChunk ch;
        ch.fileName = cref.id;
        ch.symbolName = cref.id;
        ch.startLine = 0;
        ch.endLine = 0;
        ch.code = cref.id;
        ch.embedding = *emb;
        ch.keyword_score = 0.42f;  // must not affect final when keyword_weight=0
        const float qsim = GragScorer::cosine_similarity(*q, *emb);
        rag_results.push_back({std::move(ch), qsim});
    }

    GragDiagnostics diag;
    auto rescored = GragScorer::rescore(
        rag_results,
        *q,
        *g,
        /*current_embedding=*/{},
        /*trajectory_embedding=*/{},
        cfg,
        diag,
        /*graph_scores=*/{},
        /*tfidf_engine=*/nullptr,
        /*query_text=*/"",
        /*memory=*/nullptr);

    expectNear(diag.alpha, research.alpha, kCoeffEps, "rescore alpha == research alpha");
    expect(!research.ranked.empty(), "research ranked non-empty");
    expectNear(diag.query_semantic_weight_applied,
               research.ranked.front().effective_query_weight,
               kCoeffEps,
               "applied query semantic weight");
    expectNear(diag.effective_wt, 0.f, 0.f, "rescore effective_wt isolated");
    expectNear(diag.effective_keyword_weight, 0.f, 0.f, "rescore keyword weight isolated");
    expectNear(diag.effective_graph_weight, 0.f, 0.f, "rescore graph weight isolated");

    expect(rescored.size() == research.ranked.size(), "same candidate count");

    std::map<std::string, float> research_scores;
    for (const auto& c : research.ranked) {
        research_scores[c.chunk_id] = c.score;
        expectNear(c.channels.keyword, 0.f, 0.f, "research kw zero " + c.chunk_id);
        expectNear(c.channels.graph, 0.f, 0.f, "research graph zero " + c.chunk_id);
        expectNear(c.channels.trajectory, 0.f, 0.f, "research traj zero " + c.chunk_id);
    }

    for (const auto& [chunk, score] : rescored) {
        const auto it = research_scores.find(chunk.fileName);
        expect(it != research_scores.end(), "rescore id in research " + chunk.fileName);
        if (it == research_scores.end()) continue;
        expectNear(score, it->second, kScoreEps, "score match " + chunk.fileName);
    }

    // Ranking: consecutive pairs with |Δ| ≥ tie ε must agree on relative order.
    for (size_t i = 0; i + 1 < research.ranked.size() && i + 1 < rescored.size(); ++i) {
        const float rs = research.ranked[i].score;
        const float rs_next = research.ranked[i + 1].score;
        if (std::fabs(rs - rs_next) < kTieEpsilon) {
            continue;  // tie band: unstable production sort may differ
        }
        expect(rescored[i].first.fileName == research.ranked[i].chunk_id,
               "rank align @" + std::to_string(i) + " research=" + research.ranked[i].chunk_id +
                   " rescore=" + rescored[i].first.fileName);
    }

    // Partial-alpha path: |G|=0.15 → alpha=0.5
    FrozenEmbeddingCache cache = w.cache;
    cache.put("G_small", vec2(0.f, 0.15f));
    CaseSpec spec = w.spec;
    spec.goal_embedding_id = "G_small";
    auto research_partial = rankCase(cache, spec, Arm::A1, Regime::R_FULL);

    const auto* g_small = cache.get("G_small");
    std::vector<std::pair<CodeChunk, float>> rag_partial;
    for (const auto& cref : spec.corpus) {
        const auto* emb = cache.get(cref.embedding_id);
        CodeChunk ch;
        ch.fileName = cref.id;
        ch.symbolName = cref.id;
        ch.code = cref.id;
        ch.embedding = *emb;
        rag_partial.push_back({std::move(ch), GragScorer::cosine_similarity(*q, *emb)});
    }
    GragDiagnostics diag_p;
    auto rescored_p = GragScorer::rescore(
        rag_partial, *q, *g_small, {}, {}, cfg, diag_p, {}, nullptr, "", nullptr);

    expectNear(diag_p.alpha, 0.5f, kCoeffEps, "partial alpha rescore");
    expectNear(diag_p.alpha, research_partial.alpha, kCoeffEps, "partial alpha research");
    expectNear(diag_p.query_semantic_weight_applied, (1.f - 0.5f) * kWq, kCoeffEps,
               "partial eqw");
    for (const auto& [chunk, score] : rescored_p) {
        const auto it = std::find_if(
            research_partial.ranked.begin(), research_partial.ranked.end(),
            [&](const ScoredCandidate& c) { return c.chunk_id == chunk.fileName; });
        expect(it != research_partial.ranked.end(), "partial id " + chunk.fileName);
        if (it == research_partial.ranked.end()) continue;
        expectNear(score, it->score, kScoreEps, "partial score " + chunk.fileName);
    }
}

void writeTemp(const std::string& path, const std::string& body) {
    std::ofstream out(path);
    out << body;
}

void testEligibilityAndUnscoredControl() {
    const std::string elig =
        "/tmp/gcv_elig.jsonl";
    const std::string key = "/tmp/gcv_key.jsonl";
    const std::string pkt = "/tmp/gcv_pkt.jsonl";

    writeTemp(elig,
              "{\"blind_id\":\"BLIND-001\",\"case_id\":\"PF-T1\",\"category\":\"REQ\","
              "\"match_group_id\":null,\"primary_eligible\":true,"
              "\"answerability\":\"full\",\"relevance_metrics\":\"score_supported_essential_groups\","
              "\"gce_member\":false,\"m_interf_safeguard_eligible\":false,\"n_essential_groups\":1}\n"
              "{\"blind_id\":\"BLIND-018\",\"case_id\":\"PF-DIST-04\",\"category\":\"DIST\","
              "\"match_group_id\":null,\"primary_eligible\":false,"
              "\"answerability\":\"none\",\"relevance_metrics\":\"undefined_unscored_control\","
              "\"gce_member\":false,\"m_interf_safeguard_eligible\":false,\"n_essential_groups\":0}\n");
    writeTemp(key,
              "{\"blind_id\":\"BLIND-001\",\"answerability\":\"full\","
              "\"essential_groups\":[{\"group_id\":\"E1\",\"acceptable_chunk_ids\":[\"c0\"]}],"
              "\"supporting_chunk_ids\":[\"c9\"],\"missing_requirements\":[]}\n"
              "{\"blind_id\":\"BLIND-018\",\"answerability\":\"none\","
              "\"essential_groups\":[],\"supporting_chunk_ids\":[],\"missing_requirements\":[\"n/a\"]}\n");
    writeTemp(pkt,
              "{\"blind_id\":\"BLIND-001\",\"query\":\"q1\",\"goal\":\"g1\"}\n"
              "{\"blind_id\":\"BLIND-018\",\"query\":\"q18\",\"goal\":\"g18\"}\n");

    std::vector<ChunkRef> corpus = {{"c0", "E:c0"}, {"c9", "E:c9"}};
    std::vector<RunnableCase> cases;
    std::string err;
    expect(loadPanelFCases(elig, key, pkt, corpus, &cases, &err), "loadPanelFCases " + err);
    expect(cases.size() == 2, "two cases loaded");
    expect(cases[0].metrics_defined, "001 metrics defined");
    expect(cases[0].spec.essential_chunk_ids.size() == 1, "001 essential from groups");
    expect(cases[0].spec.essential_chunk_ids[0] == "c0", "001 essential id");
    // Supporting must not enter CaseSpec essentials.
    expect(std::find(cases[0].spec.essential_chunk_ids.begin(),
                     cases[0].spec.essential_chunk_ids.end(),
                     "c9") == cases[0].spec.essential_chunk_ids.end(),
           "supporting excluded from essentials");
    expect(!cases[1].metrics_defined, "018 metrics undefined");
    expect(cases[1].spec.essential_chunk_ids.empty(), "018 no CaseSpec essentials");

    auto rows = evaluateCase(FrozenEmbeddingCache{}, cases[1]);
    expect(rows.size() == 6, "018 emits 6 unscored arm/regime rows");
    for (const auto& r : rows) {
        expect(!r.metrics_defined, "018 row undefined");
        expectNear(r.coverage.essential_ndcg_at_k, 0.f, 0.f, "018 no silent zero path used");
    }
}

void testBootstrapReproducibilityAndDenom() {
    // Build units mimicking AMB pair + UNA safeguard + GCE + REQ + DIST unscored.
    std::vector<RunnableCase> cases;
    auto add = [&](const std::string& id, const std::string& cat, const std::string& mg,
                   bool primary, bool metrics, bool gce, bool mi) {
        RunnableCase rc;
        rc.eligibility.blind_id = id;
        rc.eligibility.category = cat;
        rc.eligibility.match_group_id = mg;
        rc.eligibility.primary_eligible = primary;
        rc.eligibility.gce_member = gce;
        rc.eligibility.m_interf_safeguard_eligible = mi;
        rc.metrics_defined = metrics;
        cases.push_back(rc);
    };
    add("A1", "AMB", "M-DISAMB-1", true, true, false, false);
    add("A2", "AMB", "M-DISAMB-1", true, true, false, false);
    add("U1", "UNA", "M-INTERF-1", true, true, false, true);
    add("U2", "UNA", "M-INTERF-1", true, true, false, true);
    add("G1", "UNA", "M-INTERF-G", true, true, true, false);
    add("G2", "UNA", "M-INTERF-G", true, true, true, false);
    add("R1", "REQ", "", true, true, false, false);
    add("D018", "DIST", "", false, false, false, false);

    std::vector<BootstrapUnit> primary, mi;
    std::string err;
    expect(buildBootstrapUnits(cases, &primary, &mi, &err), "build units " + err);
    expect(primary.size() == 4, "4 primary units (2 UNA pairs + AMB + REQ)");
    expect(mi.size() == 1, "1 M-INTERF safeguard unit (GCE excluded)");
    expect(mi[0].unit_id == "M-INTERF-1", "safeguard unit id");

    // Case-weighted: mean of 7 primary-eligible deltas (018 absent).
    std::map<std::string, float> deltas = {
        {"A1", 0.1f}, {"A2", 0.2f}, {"U1", -0.05f}, {"U2", -0.05f},
        {"G1", 0.0f}, {"G2", 0.0f}, {"R1", 0.15f}, {"D018", 99.f},
    };
    float m1 = 0, lo1 = 0, hi1 = 0;
    float m2 = 0, lo2 = 0, hi2 = 0;
    bootstrapMeanDeltaCI(primary, deltas, 42, 500, &m1, &lo1, &hi1);
    bootstrapMeanDeltaCI(primary, deltas, 42, 500, &m2, &lo2, &hi2);
    expectNear(m1, m2, 1e-9f, "bootstrap mean reproducible");
    expectNear(lo1, lo2, 1e-9f, "bootstrap lo reproducible");
    expectNear(hi1, hi2, 1e-9f, "bootstrap hi reproducible");
    // Point mean excludes D018 (not in units).
    const float expect_mean = (0.1f + 0.2f - 0.05f - 0.05f + 0.f + 0.f + 0.15f) / 7.f;
    expectNear(m1, expect_mean, 1e-5f, "case-weighted point mean");

    float mi_m = 0, mi_lo = 0, mi_hi = 0;
    bootstrapMInterfMeanDeltaCI(mi, deltas, 7, 300, &mi_m, &mi_lo, &mi_hi);
    expectNear(mi_m, -0.05f, 1e-5f, "M-INTERF mean over 2 cases");
}

void testEmbeddingCacheIntegrityAndLabelIsolation() {
    std::vector<std::pair<std::string, std::string>> texts = {
        {"Q:1", "query text only"},
        {"G:1", "goal text only"},
        {"E:c0", "chunk zero"},
        {"E:c1", "chunk one"},
    };
    EmbeddingCacheDocument doc;
    std::string err;
    expect(synthesizeEmbeddingCache(texts, 4, "synth_test", &doc, &err), "synth cache " + err);
    expect(!doc.content_fingerprint.empty(), "fingerprint set");
    expect(validateEmbeddingCacheIntegrity(doc, &err), "validate clean " + err);

    // Round-trip
    auto j = embeddingCacheToJson(doc);
    EmbeddingCacheDocument doc2;
    expect(embeddingCacheFromJson(j, &doc2, &err), "cache from json " + err);
    expect(doc2.content_fingerprint == doc.content_fingerprint, "fingerprint roundtrip");

    // Vector corruption must fail integrity (fingerprint seals vector payload).
    EmbeddingCacheDocument corrupted = doc;
    corrupted.cache.vectors["Q:1"][0] += 0.5f;
    expect(!validateEmbeddingCacheIntegrity(corrupted, &err), "corrupt vector rejected");
    auto j_bad = embeddingCacheToJson(corrupted);
    // Claimed fingerprint still old while vectors changed → fromJson must reject.
    j_bad["content_fingerprint"] = doc.content_fingerprint;
    EmbeddingCacheDocument rejected;
    expect(!embeddingCacheFromJson(j_bad, &rejected, &err), "fromJson rejects mismatch");

    // Fingerprint claim tampering rejected.
    EmbeddingCacheDocument claim = doc;
    claim.content_fingerprint = "0";
    expect(!validateEmbeddingCacheIntegrity(claim, &err), "bad claim rejected");

    // Relevance labels never enter embed inputs: adding label-only text outside
    // id_to_text cannot change ranking. Supporting chunk not in corpus ranking path.
    CaseSpec spec;
    spec.case_id = "t";
    spec.query_embedding_id = "Q:1";
    spec.goal_embedding_id = "G:1";
    spec.corpus = {{"c0", "E:c0"}, {"c1", "E:c1"}};
    spec.essential_chunk_ids = {"c0"};
    spec.evidence_groups = {{"E1", {"c0"}}};
    auto r0 = rankCase(doc.cache, spec, Arm::A0, Regime::R_FULL);
    auto r1 = rankCase(doc.cache, spec, Arm::A1, Regime::R_FULL);
    // Inject a "label" embedding id that is absent from corpus — must not appear in pool.
    doc.cache.put("LABEL:essential_secret", (*doc.cache.get("E:c0")));
    auto r0b = rankCase(doc.cache, spec, Arm::A0, Regime::R_FULL);
    expect(r0.ranked.size() == r0b.ranked.size(), "label id not added to candidates");
    for (size_t i = 0; i < r0.ranked.size(); ++i) {
        expect(r0.ranked[i].chunk_id == r0b.ranked[i].chunk_id, "rank id stable vs label inject");
        expectNear(r0.ranked[i].score, r0b.ranked[i].score, 1e-6f, "rank score stable");
    }
    expect(r1.isolation_ok, "A1 isolation");
}

void testIndependentBootstrapReference() {
    // Independently computed (Python SplitMix64 + same expansion/percentile) reference.
    std::vector<BootstrapUnit> units;
    units.push_back(BootstrapUnit{"AMB-0", "AMB", {"A1", "A2"}, false, false});
    units.push_back(BootstrapUnit{"AMB-1", "AMB", {"A3", "A4"}, false, false});
    units.push_back(BootstrapUnit{"REQ-0", "REQ", {"R1"}, false, false});
    units.push_back(BootstrapUnit{"REQ-1", "REQ", {"R2"}, false, false});

    std::map<std::string, float> d1 = {
        {"A1", 0.10f}, {"A2", 0.20f}, {"A3", -0.10f}, {"A4", 0.00f}, {"R1", 0.05f}, {"R2", -0.05f},
    };
    std::map<std::string, float> d2;
    for (const auto& [k, v] : d1) d2[k] = 0.5f * v;

    const uint64_t seed = kOfficialBootstrapSeed;
    constexpr int B = 20;
    auto plan = planStratifiedCaseWeightedDraws(units, seed, B);
    expect(static_cast<int>(plan.replicate_case_ids.size()) == B, "plan B");

    // Independent expansion references (Python):
    expect(plan.replicate_case_ids[0] == std::vector<std::string>({"A1", "A2", "A3", "A4", "R1", "R2"}),
           "exp0");
    expect(plan.replicate_case_ids[1] == std::vector<std::string>({"A1", "A2", "A3", "A4", "R2", "R2"}),
           "exp1");
    expect(plan.replicate_case_ids[2] == std::vector<std::string>({"A1", "A2", "A3", "A4", "R1", "R1"}),
           "exp2");

    float mean = 0, lo = 0, hi = 0;
    bootstrapMeanDeltaCI(units, d1, seed, B, &mean, &lo, &hi);
    expectNear(mean, 0.0333333333f, 1e-6f, "independent point mean");
    expectNear(lo, -0.05f, 1e-6f, "independent CI lo");
    expectNear(hi, 0.1166666667f, 1e-6f, "independent CI hi");

    float mean2 = 0, lo2 = 0, hi2 = 0;
    meanDeltaCIFromPlan(plan, d2, &mean2, &lo2, &hi2);
    // Shared draws: CI endpoints for half-deltas are half of independent boots' percentile.
    expectNear(lo2, -0.025f, 1e-6f, "shared-draw P2 lo");
    expectNear(hi2, 0.0583333333f, 1e-6f, "shared-draw P2 hi");

    // M-INTERF independent reference
    std::vector<BootstrapUnit> mi = {
        BootstrapUnit{"MI-1", "UNA", {"U1", "U2"}, false, true},
        BootstrapUnit{"MI-2", "UNA", {"U3", "U4"}, false, true},
    };
    std::map<std::string, float> mi_d = {
        {"U1", -0.01f}, {"U2", -0.02f}, {"U3", 0.03f}, {"U4", 0.04f},
    };
    float mi_m = 0, mi_lo = 0, mi_hi = 0;
    bootstrapMInterfMeanDeltaCI(mi, mi_d, seed ^ kMInterfBootstrapSeedSalt, 10, &mi_m, &mi_lo,
                                &mi_hi);
    expectNear(mi_m, 0.01f, 1e-6f, "mi point");
    expectNear(mi_lo, -0.015f, 1e-6f, "mi lo");
    expectNear(mi_hi, 0.035f, 1e-6f, "mi hi");
}

void testSharedPairedDrawsAcrossContrasts() {
    std::vector<BootstrapUnit> units = {
        BootstrapUnit{"AMB-0", "AMB", {"A1", "A2"}, false, false},
        BootstrapUnit{"REQ-0", "REQ", {"R1"}, false, false},
    };
    std::map<std::string, float> p1 = {{"A1", 0.1f}, {"A2", 0.2f}, {"R1", 0.0f}};
    std::map<std::string, float> p2 = {{"A1", -0.1f}, {"A2", 0.0f}, {"R1", 0.05f}};
    std::vector<RunnableCase> cases(3);
    cases[0].eligibility.blind_id = "A1";
    cases[0].eligibility.category = "AMB";
    cases[0].metrics_defined = true;
    cases[1].eligibility.blind_id = "A2";
    cases[1].eligibility.category = "AMB";
    cases[1].metrics_defined = true;
    cases[2].eligibility.blind_id = "R1";
    cases[2].eligibility.category = "REQ";
    cases[2].metrics_defined = true;

    auto plan = planStratifiedCaseWeightedDraws(units, kOfficialBootstrapSeed, 50);
    auto a = classifyContrastsSharedDraws(Regime::R_FULL, cases, p1, p2, units, {}, true, true,
                                          kOfficialBootstrapSeed, 50);
    expect(a.size() == 2, "P1 and P2");
    // Same seed+B ⇒ same primary plan embedded: CI width may differ but draw identity
    // is guaranteed by classifyContrastsSharedDraws using one plan — spot-check plan reuse
    // by equality of replicate expansions under two meanDeltaCIFromPlan calls.
    float l1 = 0, h1 = 0, l2 = 0, h2 = 0;
    meanDeltaCIFromPlan(plan, p1, nullptr, &l1, &h1);
    meanDeltaCIFromPlan(plan, p1, nullptr, &l2, &h2);
    expectNear(l1, l2, 0.f, "identical CI from identical plan");
    expectNear(a[0].ci_low, l1, 1e-6f, "shared classify uses same primary draws");
}

void testSection7ClassificationGates() {
    OutcomeInputs support;
    support.ci_low = 0.02f;
    support.ci_high = 0.05f;
    support.safeguards_pass = true;
    support.isolation_pass = true;
    support.freeze_ok = true;
    expect(std::string(outcomeName(classifyOutcome(support))) == "SUPPORT", "SUPPORT rule");

    OutcomeInputs null_eq;
    null_eq.ci_low = -0.005f;
    null_eq.ci_high = 0.005f;
    null_eq.safeguards_pass = true;
    null_eq.isolation_pass = true;
    null_eq.freeze_ok = true;
    expect(std::string(outcomeName(classifyOutcome(null_eq))) == "NULL", "NULL equivalence");

    OutcomeInputs tiny_pos = null_eq;
    tiny_pos.ci_low = 0.002f;
    tiny_pos.ci_high = 0.008f;
    expect(std::string(outcomeName(classifyOutcome(tiny_pos))) == "NULL",
           "tiny positive CI is NULL not SUPPORT");

    // §7.3 order 4: equivalence-region CAUTION (CI ⊆ ±ε_null, safeguards fail).
    OutcomeInputs caution_equiv = null_eq;
    caution_equiv.safeguards_pass = false;
    expect(std::string(outcomeName(classifyOutcome(caution_equiv))) == "CAUTION",
           "CAUTION equivalence-region + safeguard fail");

    // §7.3 order 6: material-positive CAUTION (L>0, U>ε_null, safeguards fail).
    OutcomeInputs caution_material = support;
    caution_material.safeguards_pass = false;
    expect(std::string(outcomeName(classifyOutcome(caution_material))) == "CAUTION",
           "CAUTION material-positive + safeguard fail");

    OutcomeInputs fail_iso = support;
    fail_iso.isolation_pass = false;
    expect(std::string(outcomeName(classifyOutcome(fail_iso))) == "FAIL", "isolation FAIL");

    OutcomeInputs incon_freeze = support;
    incon_freeze.freeze_ok = false;
    expect(std::string(outcomeName(classifyOutcome(incon_freeze))) == "INCONCLUSIVE",
           "freeze INCONCLUSIVE");
}

void testScoreFromCacheSyntheticOfficialPipeline() {
    ScoreFromCacheConfig cfg;
    cfg.synthetic_panel_fixture = true;
    cfg.require_official_stats = true;
    cfg.bootstrap_seed = kOfficialBootstrapSeed;
    cfg.bootstrap_replicates = kOfficialBootstrapReplicates;
    cfg.output_dir = "/tmp/gcv_score_from_cache_test_a";
    cfg.enforce_corpus_sha_pin = false;

    ScoreFromCacheResult a;
    std::string err;
    expect(runScoreFromCache(cfg, &a, &err), "runScoreFromCache A " + err);
    expect(a.official_statistical_config, "official stats");
    expect(!a.official_benchmark_result, "not official benchmark");
    expect(a.cases.size() == 100, "100 cases");
    expect(static_cast<int>(a.primary_units.size()) == kBootstrapUnitCount, "79 units");
    expect(static_cast<int>(a.m_interf_units.size()) == kMInterfSafeguardPairCount, "9 mi");
    expect(a.primary_draw_plan.replicates == kOfficialBootstrapReplicates, "B=20000");
    expect(a.m_interf_draw_plan.replicates == kOfficialBootstrapReplicates, "mi B");
    expect(a.aggregates.size() == 4, "4 aggregates");

    int unscored_rows = 0;
    bool found_018 = false;
    for (const auto& row : a.per_case) {
        if (row.blind_id == "BLIND-018") {
            found_018 = true;
            if (!row.metrics_defined) ++unscored_rows;
            expect(!row.metrics_defined, "018 undefined");
        }
    }
    expect(found_018 && unscored_rows == 6, "018 six arm/regime unscored rows");

    int gce_cases = 0;
    for (const auto& rc : a.cases) {
        if (rc.eligibility.gce_member) ++gce_cases;
    }
    expect(gce_cases == 2, "GCE pair size 2");

    // Sensitivity: 12 partials planted in fixture (8 REQ + 4 CMP).
    int partial_n = -1;
    int full_n = -1;
    for (const auto& s : a.sensitivity) {
        if (s.slice_id == "partial_only") partial_n = s.n_cases;
        if (s.slice_id == "full_only") full_n = s.n_cases;
    }
    expect(partial_n == 12, "12 partial sensitivity");
    expect(full_n == 87, "87 full sensitivity");

    // Planted REQ A1 lift: category REQ mean Δ for P1 R-FULL should be > 0.
    auto it = a.category_mean_delta_p1_rfull.find("REQ");
    expect(it != a.category_mean_delta_p1_rfull.end(), "REQ category present");
    if (it != a.category_mean_delta_p1_rfull.end()) {
        expect(it->second > 0.05f, "planted REQ A1 lift");
    }

    expect(writeScoreFromCachePackage(a, cfg.output_dir, &err), "write package A " + err);

    ScoreFromCacheResult b;
    expect(runScoreFromCache(cfg, &b, &err), "runScoreFromCache B " + err);
    expect(a.package_content_fingerprint == b.package_content_fingerprint,
           "reproducible package fingerprint");
    expect(bootstrapDrawPlanContentSha(a.primary_draw_plan) ==
               bootstrapDrawPlanContentSha(b.primary_draw_plan),
           "identical primary draw plans");
    expect(bootstrapDrawPlanContentSha(a.m_interf_draw_plan) ==
               bootstrapDrawPlanContentSha(b.m_interf_draw_plan),
           "identical m-interf draw plans");

    // Fail-closed: non-official B rejected when required.
    ScoreFromCacheConfig bad = cfg;
    bad.bootstrap_replicates = kSyntheticSelfTestReplicates;
    ScoreFromCacheResult rejected;
    expect(!runScoreFromCache(bad, &rejected, &err), "reject synthetic B for official path");
}

void testCorpusLoadFailClosed() {
    std::string err;
    CorpusLoadResult corpus;
    expect(!loadCorpusChunksJsonl("/tmp/gcv_does_not_exist_chunks.jsonl", &corpus, &err),
           "missing corpus fails");
}

static std::string p1RfullOutcome(const ScoreFromCacheResult& r) {
    for (const auto& a : r.aggregates) {
        if (a.contrast_id == "P1" && a.regime == Regime::R_FULL) return outcomeName(a.outcome);
    }
    return "MISSING";
}

void testPlantedAggregateOutcomesViaScorePath() {
    std::string err;
    ScoreFromCacheResult support;
    expect(runPlantedAggregateOutcomeFixture(PlantedAggregateKind::Support, &support, &err),
           "plant SUPPORT " + err);
    expect(p1RfullOutcome(support) == "SUPPORT", "aggregate SUPPORT via scoreLoadedCases");
    expect(!support.official_benchmark_result, "planted never official benchmark");

    ScoreFromCacheResult nullish;
    expect(runPlantedAggregateOutcomeFixture(PlantedAggregateKind::NullEquivalent, &nullish, &err),
           "plant NULL " + err);
    expect(p1RfullOutcome(nullish) == "NULL", "aggregate NULL equivalence via score path");

    ScoreFromCacheResult fail;
    expect(runPlantedAggregateOutcomeFixture(PlantedAggregateKind::FailHarm, &fail, &err),
           "plant FAIL " + err);
    expect(p1RfullOutcome(fail) == "FAIL", "aggregate FAIL harm via score path");

    ScoreFromCacheResult incon;
    expect(runPlantedAggregateOutcomeFixture(PlantedAggregateKind::InconclusiveFreeze, &incon, &err),
           "plant INCONCLUSIVE " + err);
    expect(p1RfullOutcome(incon) == "INCONCLUSIVE", "aggregate INCONCLUSIVE freeze via score path");
}

void testCacheIdentityAndBindingRejection() {
    std::string err;
    std::vector<std::pair<std::string, std::string>> texts = {
        {"Q:1", "query one"}, {"G:1", "goal one"}, {"E:c0", "chunk zero"}};
    EmbeddingCacheDocument doc;
    expect(synthesizeEmbeddingCache(texts, 4, "v_cache", &doc, &err, "backend_a"),
           "synth " + err);

    EmbeddingCacheExpectations ex;
    ex.embedding_version = "v_cache";
    ex.backend_id = "backend_a";
    ex.dim = 4;
    expect(requireCacheMatchesExpectations(doc, ex, &err), "expect ok");

    ex.backend_id = "other_backend";
    expect(!requireCacheMatchesExpectations(doc, ex, &err), "backend reject");
    ex.backend_id = "backend_a";
    ex.embedding_version = "wrong";
    expect(!requireCacheMatchesExpectations(doc, ex, &err), "version reject");
    ex.embedding_version = "v_cache";
    ex.dim = 8;
    expect(!requireCacheMatchesExpectations(doc, ex, &err), "dim reject");

    CorpusLoadResult corpus;
    corpus.chunk_texts["c0"] = "chunk zero";
    corpus.refs = {{"c0", "E:c0"}};
    RunnableCase rc;
    rc.eligibility.blind_id = "1";
    rc.metrics_defined = true;
    rc.prompt = BlindPrompt{"1", "query one", "goal one"};
    rc.spec.query_embedding_id = "Q:1";
    rc.spec.goal_embedding_id = "G:1";
    rc.spec.corpus = corpus.refs;
    expect(requireCacheContentBinding(doc, corpus, {rc}, &err), "binding ok");

    corpus.chunk_texts["c0"] = "CHUNK ZERO ALTERED";
    expect(!requireCacheContentBinding(doc, corpus, {rc}, &err), "corpus text reject");
    corpus.chunk_texts["c0"] = "chunk zero";
    rc.prompt.query = "query ALTERED";
    expect(!requireCacheContentBinding(doc, corpus, {rc}, &err), "query text reject");
    rc.prompt.query = "query one";
    rc.prompt.goal = "goal ALTERED";
    expect(!requireCacheContentBinding(doc, corpus, {rc}, &err), "goal text reject");

    // Missing vector
    EmbeddingCacheDocument missing = doc;
    missing.cache.vectors.erase("Q:1");
    missing.content_fingerprint = recomputeEmbeddingCacheFingerprint(missing);
    expect(!validateEmbeddingCacheIntegrity(missing, &err), "missing vector integrity");

    // Corrupt vector with stale fingerprint claim
    EmbeddingCacheDocument corrupt = doc;
    corrupt.cache.vectors["Q:1"][0] += 0.25f;
    expect(!validateEmbeddingCacheIntegrity(corrupt, &err), "corrupt reject");
}

void testOfficialDesignationGate() {
    expect(!designateOfficialBenchmarkResult(true, true, true, true, true),
           "synthetic cannot be official");
    expect(!designateOfficialBenchmarkResult(false, true, true, false, true),
           "unverified provenance cannot be official");
    expect(!designateOfficialBenchmarkResult(false, false, true, true, true),
           "pin mismatch cannot be official");
    expect(designateOfficialBenchmarkResult(false, true, true, true, true),
           "all gates allow designation");
}

void testPoolExclusionRfullVsRpool() {
    RankResult full, pool;
    std::string err;
    expect(runPoolExclusionFixture(&full, &pool, &err), "pool fixture " + err);
    expect(pool.candidate_pool_ids.size() == 40, "pool size 40");
    bool pool_has = false;
    for (const auto& id : pool.candidate_pool_ids) {
        if (id == "x50") pool_has = true;
    }
    expect(!pool_has, "essential outside R_POOL");
    bool full_top = false;
    for (size_t i = 0; i < std::min<size_t>(5, full.ranked.size()); ++i) {
        if (full.ranked[i].chunk_id == "x50") full_top = true;
    }
    expect(full_top, "R_FULL A1 ranks essential in top-k");
    // R_POOL A1 top-k must not include essential
    bool pool_top = false;
    for (size_t i = 0; i < std::min<size_t>(5, pool.ranked.size()); ++i) {
        if (pool.ranked[i].chunk_id == "x50") pool_top = true;
    }
    expect(!pool_top, "R_POOL A1 cannot surface out-of-pool essential");
}

void testOfficialStatisticalConfigGuard() {
    expect(isOfficialStatisticalConfig(kOfficialBootstrapSeed, kOfficialBootstrapReplicates),
           "official config accepted");
    expect(!isOfficialStatisticalConfig(kOfficialBootstrapSeed, kSyntheticSelfTestReplicates),
           "synthetic B=200 is not official");
    expect(!isOfficialStatisticalConfig(kOfficialBootstrapSeed, 19999), "B=19999 rejected");
    expect(!isOfficialStatisticalConfig(0, kOfficialBootstrapReplicates), "wrong seed rejected");
    std::string err;
    expect(requireOfficialStatisticalConfig(kOfficialBootstrapSeed, kOfficialBootstrapReplicates,
                                            &err),
           "require official ok");
    expect(!requireOfficialStatisticalConfig(kOfficialBootstrapSeed, kSyntheticSelfTestReplicates,
                                             &err),
           "require rejects synthetic B");
    expect(err.find("self-test only") != std::string::npos, "error names self-test");
}

void testPanelHDocumentHit() {
    PanelHCase hc;
    hc.expected_source_doc = "paperA.pdf";
    hc.chunk_to_doc = {{"c0", "paperB.pdf"}, {"c1", "paperA.pdf"}, {"c2", "paperA.pdf"}};
    expectNear(panelHDocumentHitAtK({"c0", "c3", "c4", "c5", "c6"}, hc), 0.f, 0.f, "miss");
    expectNear(panelHDocumentHitAtK({"c0", "c1", "c4", "c5", "c6"}, hc), 1.f, 0.f, "hit");
}

void testSyntheticPanelFFixture() {
    const auto a =
        runSyntheticPanelFFixture(kOfficialBootstrapSeed, kSyntheticSelfTestReplicates);
    const auto b =
        runSyntheticPanelFFixture(kOfficialBootstrapSeed, kSyntheticSelfTestReplicates);
    expect(a.primary_units.size() == 4, "synth primary units");
    expect(a.m_interf_safeguard_units.size() == 1, "synth m-interf units");
    expect(a.aggregates.size() == 4, "P1/P2 x R-FULL/R-POOL");
    expect(a.cache_fingerprint == b.cache_fingerprint, "fixture cache fingerprint stable");
    expectNear(a.aggregates[0].mean_delta_ndcg, b.aggregates[0].mean_delta_ndcg, 1e-6f,
               "fixture aggregate reproducible");
    expectNear(a.aggregates[0].ci_low, b.aggregates[0].ci_low, 1e-6f, "fixture CI lo repro");
    expectNear(a.aggregates[0].ci_high, b.aggregates[0].ci_high, 1e-6f, "fixture CI hi repro");

    bool unscored_ok = false;
    for (const auto& row : a.per_case) {
        if (row.blind_id == "S-DIST-018") {
            unscored_ok = !row.metrics_defined;
        }
    }
    expect(unscored_ok, "fixture unscored control");

    // Partial supported-only: REQ group with two acceptables still scores.
    int scored = 0;
    for (const auto& row : a.per_case) {
        if (row.metrics_defined && row.arm == Arm::A0 && row.regime == Regime::R_FULL) ++scored;
    }
    expect(scored == 7, "seven primary-eligible scored A0/R-FULL rows");
}

void testSealedEligibilityBootstrapIfPresent() {
    const char* seal = std::getenv("THOTH_PANEL_F_LABEL_SEAL");
    const std::string seal_dir =
        seal ? seal
             : "/home/steve/egar_research_sealed/grag_core_validation_v1_20261216_panel_f_labels";
    const std::string elig = seal_dir + "/eligibility/case_eligibility.jsonl";
    const std::string key = seal_dir + "/frozen_key/panel_f_proposed_key_v2.jsonl";
    const std::string pkt = seal_dir + "/cases/adjudication_packet.jsonl";
    {
        std::ifstream probe(elig);
        if (!probe) {
            std::cerr << "SKIP: sealed eligibility not present at " << elig << '\n';
            return;
        }
    }
    std::vector<ChunkRef> empty_corpus;  // corpus ids not required for eligibility/bootstrap
    std::vector<RunnableCase> cases;
    std::string err;
    expect(loadPanelFCases(elig, key, pkt, empty_corpus, &cases, &err),
           "sealed loadPanelFCases " + err);
    expect(cases.size() == 100, "sealed n_cases=100");
    int primary = 0;
    int unscored = 0;
    for (const auto& rc : cases) {
        if (rc.eligibility.primary_eligible) ++primary;
        if (!rc.metrics_defined) ++unscored;
        // Supporting labels must never enter essentials.
        for (const auto& sid : rc.key.supporting_chunk_ids) {
            expect(std::find(rc.spec.essential_chunk_ids.begin(), rc.spec.essential_chunk_ids.end(),
                             sid) == rc.spec.essential_chunk_ids.end(),
                   "supporting not in essentials " + rc.eligibility.blind_id);
        }
    }
    expect(primary == kPrimaryCaseCount, "primary n=99");
    expect(unscored == 1, "one unscored control");

    std::vector<BootstrapUnit> units, mi;
    expect(buildBootstrapUnits(cases, &units, &mi, &err), "sealed buildBootstrapUnits " + err);
    expect(static_cast<int>(units.size()) == kBootstrapUnitCount, "79 bootstrap units");
    expect(static_cast<int>(mi.size()) == kMInterfSafeguardPairCount, "9 M-INTERF pairs");

    SealPins pins;
    expect(verifyLabelSealLayout(seal_dir, "", &pins, &err), "sealed verify " + err);
    expect(pins.evidence_key_sha256 == kEvidenceKeySha256, "evidence key pin");
}

void testOutcomeClassificationViaRunner() {
    std::vector<RunnableCase> cases(1);
    cases[0].eligibility.blind_id = "X";
    cases[0].eligibility.category = "REQ";
    cases[0].eligibility.primary_eligible = true;
    cases[0].metrics_defined = true;
    BootstrapUnit u;
    u.unit_id = "X";
    u.stratum_category = "REQ";
    u.case_ids = {"X"};
    std::map<std::string, float> d = {{"X", 0.0f}};
    auto agg = classifyContrast("P1", Regime::R_FULL, cases, d, {u}, {}, true, true, 1, 50);
    expect(std::string(outcomeName(agg.outcome)) == "NULL" ||
               std::string(outcomeName(agg.outcome)) == "INCONCLUSIVE",
           "near-zero CI classifies NULL or INCONCLUSIVE depending on width");
}

void testMockEmbedFreezeCompatibility() {
    std::string err;
    expect(runMockEmbedFreezeCompatibilityFixture(&err),
           "mock embed freeze compatibility: " + err);
}

void testMockEmbedProgressIdentity() {
    std::string err;
    expect(runMockEmbedProgressIdentityFixture(&err),
           "mock embed progress identity: " + err);
}

void testResearchEmbedEndpointIsolation() {
    std::string err;
    expect(runResearchEmbedEndpointIsolationFixture(&err),
           "research embed endpoint isolation: " + err);
}

void testMockEmbedFromPlanRehydrate() {
    std::string err;
    expect(runMockEmbedFromPlanRehydrateFixture(&err),
           "mock embed-from-plan rehydrate: " + err);
}

void testValidateEmbedVectorRejects() {
    std::string err;
    expect(!validateEmbedVector({}, 768, &err), "empty vector rejected");
    expect(!validateEmbedVector(std::vector<float>(768, 0.f), 768, &err), "zero-norm rejected");
    std::vector<float> bad(768, 1.f);
    bad[0] = std::numeric_limits<float>::quiet_NaN();
    expect(!validateEmbedVector(bad, 768, &err), "NaN rejected");
    std::vector<float> wrong(64, 0.1f);
    expect(!validateEmbedVector(wrong, 768, &err), "dim mismatch rejected");
    auto ok = mockEmbedVector("probe", 32);
    expect(validateEmbedVector(ok, 32, &err), "mock unit vector accepted");
}

void testPrepareSealedEmbedPlanIfPresent() {
    const char* corpus_env = std::getenv("GCV_CORPUS_CHUNKS");
    const char* packet_env = std::getenv("GCV_ADJUDICATION_PACKET");
    const std::string corpus =
        corpus_env ? corpus_env
                   : "/home/steve/egar_research_sealed/grag_core_validation_v1_20261215/"
                     "panel_f_corpus/chunks.jsonl";
    const std::string packet =
        packet_env ? packet_env
                   : "/home/steve/egar_research_sealed/grag_core_validation_v1_20261216_panel_f_labels/"
                     "cases/adjudication_packet.jsonl";
    std::ifstream c(corpus);
    std::ifstream p(packet);
    if (!c || !p) {
        std::cerr << "SKIP testPrepareSealedEmbedPlanIfPresent (sealed paths absent)\n";
        return;
    }
    EmbedModelIdentity model;
    model.model_file_sha256 = kObservedNomicGgufSha256;
    model.apply_nomic_task_prefixes = false;
    EmbedGenerationPlan plan;
    std::string err;
    expect(buildPanelFEmbedGenerationPlan(corpus, packet, model, &plan, &err),
           "build sealed embed plan: " + err);
    expect(plan.n_chunk_inputs == 882, "882 chunks");
    expect(plan.n_query_inputs == 100 && plan.n_goal_inputs == 100, "100 Q/G");
    expect(plan.inputs.size() == 1082u, "1082 materialized ids");
    expect(plan.n_unique_generation_calls > 0 &&
               plan.n_unique_generation_calls <= static_cast<int>(plan.inputs.size()),
           "unique calls <= materialized");
    expect(!plan.model.apply_nomic_task_prefixes, "prefixes off (production semantics)");
    const auto est = estimateEmbedWorkload(plan);
    expect(est.batches_at_10 == (est.unique_calls + 9) / 10, "batch estimate");
    expect(est.vector_payload_mb > 0.0, "payload estimate positive");
}

}  // namespace

int main() {
    testQueryOnlyA0();
    testDirectionOnlyA1();
    testBalancedA2();
    testAppliedCoefficientsAndDisabledChannels();
    testFullVsPool();
    testTiesAndBoundaries();
    testEssentialCoverageAndDisplacement();
    testEvaluationMetrics();
    testOutcomeBoundaries();
    testArtifactIntegrity();
    testA1EquivalenceVsProductionRescore();
    testEligibilityAndUnscoredControl();
    testBootstrapReproducibilityAndDenom();
    testEmbeddingCacheIntegrityAndLabelIsolation();
    testIndependentBootstrapReference();
    testSharedPairedDrawsAcrossContrasts();
    testSection7ClassificationGates();
    testOfficialStatisticalConfigGuard();
    testScoreFromCacheSyntheticOfficialPipeline();
    testCorpusLoadFailClosed();
    testPlantedAggregateOutcomesViaScorePath();
    testCacheIdentityAndBindingRejection();
    testOfficialDesignationGate();
    testPoolExclusionRfullVsRpool();
    testPanelHDocumentHit();
    testSyntheticPanelFFixture();
    testSealedEligibilityBootstrapIfPresent();
    testOutcomeClassificationViaRunner();
    testMockEmbedFreezeCompatibility();
    testMockEmbedProgressIdentity();
    testResearchEmbedEndpointIsolation();
    testMockEmbedFromPlanRehydrate();
    testValidateEmbedVectorRejects();
    testPrepareSealedEmbedPlanIfPresent();

    if (g_failures != 0) {
        std::cerr << g_failures << " assertion(s) failed\n";
        return 1;
    }
    std::cout << "grag_core_validation_tests: OK\n";
    return 0;
}
