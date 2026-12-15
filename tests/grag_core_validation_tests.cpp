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
#include "grag_diagnostics.h"
#include "grag_scorer.h"
#include "retrieval_config.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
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

    if (g_failures != 0) {
        std::cerr << g_failures << " assertion(s) failed\n";
        return 1;
    }
    std::cout << "grag_core_validation_tests: OK\n";
    return 0;
}
