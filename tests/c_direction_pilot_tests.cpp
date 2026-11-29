/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — GRAG C-direction pilot harness correctness regressions (protocol v1.0)
 * Does not embed or run the offline experiment.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "c_direction_pilot.h"
#include "c_direction_pilot_execute.h"
#include "grag_scorer.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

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

std::string fixtureDir() {
    return "tests/fixtures/grag_c_direction";
}

void testManifestIntegrity() {
    std::string err;
    expect(Thoth::CDirectionPilot::verifyManifestIntegrity(fixtureDir(), &err),
           "manifest integrity against frozen SHA-256 digests");
    if (!err.empty() && g_failures) {
        std::cerr << "  detail: " << err << "\n";
    }
    const auto m = Thoth::CDirectionPilot::loadManifest(fixtureDir(), &err);
    expect(m.protocol_id == Thoth::CDirectionPilot::kProtocolId,
           "manifest protocol_id matches locked id");
    expect(m.problem_count == 8 && m.problems.size() == 8,
           "manifest lists eight problems");
}

void testStageTransitionsAndTerminalExclusion() {
    std::string err;
    const auto m = Thoth::CDirectionPilot::loadManifest(fixtureDir(), &err);
    int h1_total = 0;
    int terminal_excluded = 0;
    for (const auto& e : m.problems) {
        err.clear();
        const auto p = Thoth::CDirectionPilot::loadProblemFile(
            fixtureDir() + "/" + e.file, &err);
        expect(err.empty() && !p.problem_id.empty(),
               "load problem " + e.problem_id);
        expect(Thoth::CDirectionPilot::validateStageTransitions(p, &err),
               "stage transitions " + e.problem_id);
        if (!err.empty()) {
            std::cerr << "  detail: " << err << "\n";
        }
        const auto h1 = Thoth::CDirectionPilot::h1EligibleStages(p);
        h1_total += static_cast<int>(h1.size());
        for (const auto& st : p.stages) {
            int n_miss = 0;
            for (const auto& kv : st.labels) {
                if (kv.second == Thoth::CDirectionPilot::Label::Missing) {
                    ++n_miss;
                }
            }
            if (n_miss == 0 && st.stage_id > 0) {
                expect(st.h3_geometry_only,
                       "terminal stage is geometry-only " + e.problem_id);
                expect(!st.h1_eligible,
                       "terminal stage not h1_eligible " + e.problem_id);
                ++terminal_excluded;
                // Missing-only nDCG must not be treated as quality: idcg==0 path.
                const float mscore = Thoth::CDirectionPilot::missingOnlyNdcgAtK(
                    {p.chunks.front().id}, st.labels, 5);
                expect(mscore == 0.0f,
                       "terminal missing-nDCG vacuous zero " + e.problem_id);
            }
        }
        // Stage 0: acquisition ids MISSING; after full acquisition all KNOWN.
        expect(p.stages.front().c_repr == "zero_vector",
               "C(0) is zero_vector " + e.problem_id);
        for (const auto& id : p.acquisition_order) {
            expect(p.stages.front().labels.at(id)
                       == Thoth::CDirectionPilot::Label::Missing,
                   "acq MISSING at stage0 " + id);
            expect(p.stages.back().labels.at(id)
                       == Thoth::CDirectionPilot::Label::Known,
                   "acq KNOWN at terminal " + id);
        }
    }
    expect(h1_total > 0, "pack has H1-eligible stages");
    expect(terminal_excluded == 8, "each problem excludes one terminal stage");
}

void testFixedAlphaRescalePreservesCosine() {
    std::vector<float> D = {0.3f, -0.4f, 0.5f, 0.1f};
    std::vector<float> x = {0.2f, 0.2f, -0.1f, 0.7f};
    bool degenerate = false;
    const auto Ds = Thoth::CDirectionPilot::rescaleDirectionFixedAlpha(
        D, Thoth::CDirectionPilot::kDirectionThreshold,
        Thoth::CDirectionPilot::kFixedAlpha, &degenerate);
    expect(!degenerate && !Ds.empty(), "rescale produces non-degenerate D'");
    const float n = Thoth::CDirectionPilot::vectorL2Norm(Ds);
    const float want = Thoth::CDirectionPilot::kFixedAlpha
        * Thoth::CDirectionPilot::kDirectionThreshold;
    expect(std::fabs(n - want) < 1e-5f, "rescaled |D'| == alpha * tau");
    const float c0 = GragScorer::cosine_similarity(D, x);
    const float c1 = GragScorer::cosine_similarity(Ds, x);
    expect(std::fabs(c0 - c1) < 1e-5f,
           "fixed-alpha rescale preserves directional cosine");

    // Alpha from scorer on rescaled D equals 0.5
    const float alpha = GragScorer::compute_alpha(
        Ds, Thoth::CDirectionPilot::kDirectionThreshold);
    expect(std::fabs(alpha - 0.5f) < 1e-5f,
           "compute_alpha(D') == fixed alpha 0.5");

    bool deg2 = false;
    const auto empty = Thoth::CDirectionPilot::rescaleDirectionFixedAlpha(
        {}, 0.3f, 0.5f, &deg2);
    expect(deg2 && empty.empty(), "zero direction is degenerate");
}

void testMatchedPrimaryWeights() {
    const auto a = Thoth::CDirectionPilot::makePhase1Config();
    const auto b = Thoth::CDirectionPilot::makePhase1Config();
    expect(Thoth::CDirectionPilot::primaryWeightsMatched(a, b),
           "P1/P2 phase-1 configs share identical weights");
    expect(std::fabs(a.wq - 0.4f) < 1e-6f && std::fabs(a.wd - 0.4f) < 1e-6f
               && std::fabs(a.wt - 0.0f) < 1e-6f
               && std::fabs(a.keyword_weight - 0.3f) < 1e-6f,
           "phase-1 weights match protocol lock");
    auto c = a;
    c.wt = -0.05f;
    expect(!Thoth::CDirectionPilot::primaryWeightsMatched(a, c),
           "weight mismatch detected when wt differs");
}

void testDeterministicRandomControls() {
    constexpr std::size_t dim = 8;
    const auto& seeds = Thoth::CDirectionPilot::kRandomSeeds;
    expect(std::size(seeds) == 5, "five predetermined random seeds");
    const auto u0 = Thoth::CDirectionPilot::randomUnitDirection(dim, seeds[0]);
    const auto u0b = Thoth::CDirectionPilot::randomUnitDirection(dim, seeds[0]);
    expect(u0.size() == dim && u0 == u0b, "same seed yields identical unit D");
    const auto u1 = Thoth::CDirectionPilot::randomUnitDirection(dim, seeds[1]);
    expect(u0 != u1, "different seeds differ");
    expect(std::fabs(Thoth::CDirectionPilot::vectorL2Norm(u0) - 1.0f) < 1e-5f,
           "random direction is unit length");

    std::vector<float> ref = {0.6f, -0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    const auto matched = Thoth::CDirectionPilot::matchDirectionNorm(ref, u0);
    expect(std::fabs(Thoth::CDirectionPilot::vectorL2Norm(matched)
                     - Thoth::CDirectionPilot::vectorL2Norm(ref))
               < 1e-5f,
           "norm-matched random D has |D| equal to reference");
}

void testMissingNdcgAndStats() {
    using Lab = Thoth::CDirectionPilot::Label;
    std::unordered_map<std::string, Lab> labels = {
        {"m1", Lab::Missing},
        {"m2", Lab::Missing},
        {"k1", Lab::Known},
        {"d1", Lab::Distractor},
    };
    // Ideal ranking: both MISSING first
    const float ideal = Thoth::CDirectionPilot::missingOnlyNdcgAtK(
        {"m1", "m2", "k1", "d1"}, labels, 5);
    expect(std::fabs(ideal - 1.0f) < 1e-5f, "ideal missing ranking nDCG@5 == 1");
    const float worse = Thoth::CDirectionPilot::missingOnlyNdcgAtK(
        {"d1", "k1", "m1", "m2"}, labels, 5);
    expect(worse < ideal, "distractors-first lowers missing-nDCG");

    // Statistical reporting: encouraging when strong positive deltas
    const std::vector<float> good(8, 0.10f);
    const auto agg_good = Thoth::CDirectionPilot::summarizeH1(good);
    expect(agg_good.decision == "encouraging",
           "strong positive deltas → encouraging");
    expect(agg_good.signs.n_plus == 8 && agg_good.signs.n_zero == 0,
           "sign counts record all positives");
    expect(agg_good.ci_low > 0.0f, "bootstrap CI lower bound > 0");

    const std::vector<float> mixed = {0.02f, 0.01f, -0.01f, 0.015f,
                                      0.0f, 0.02f, -0.005f, 0.01f};
    const auto agg_mix = Thoth::CDirectionPilot::summarizeH1(mixed);
    expect(agg_mix.decision == "inconclusive" || agg_mix.decision == "discouraging"
               || agg_mix.decision == "encouraging",
           "mixed deltas produce a protocol decision label");
    expect(agg_mix.signs.n_plus + agg_mix.signs.n_zero + agg_mix.signs.n_minus
               == static_cast<int>(mixed.size()),
           "tie accounting covers all problems");

    const std::vector<float> bad(8, -0.08f);
    const auto agg_bad = Thoth::CDirectionPilot::summarizeH1(bad);
    expect(agg_bad.decision == "discouraging", "negative deltas → discouraging");
}

void testBootstrapCiDoesNotCollapseForPowerOfTwoN() {
    // n=4 (power of two): unequal deltas must yield a non-degenerate CI.
    const std::vector<float> n4 = {0.20f, -0.10f, 0.05f, -0.02f};
    const auto a4 = Thoth::CDirectionPilot::summarizeH1(
        n4, Thoth::CDirectionPilot::kDeltaMin, Thoth::CDirectionPilot::kEpsilon,
        Thoth::CDirectionPilot::kBootstrapReplicates, 42u);
    expect(a4.ci_low < a4.mean_delta && a4.mean_delta < a4.ci_high,
           "n=4 bootstrap CI brackets the mean");
    expect(a4.ci_high - a4.ci_low > 1e-4f, "n=4 bootstrap CI has positive width");

    // n=8 (power of two): synthetic unequal sample.
    const std::vector<float> n8 = {0.12f, -0.05f, 0.0f, -0.20f,
                                   0.03f, -0.01f, 0.08f, -0.15f};
    const auto a8 = Thoth::CDirectionPilot::summarizeH1(
        n8, Thoth::CDirectionPilot::kDeltaMin, Thoth::CDirectionPilot::kEpsilon,
        Thoth::CDirectionPilot::kBootstrapReplicates, 42u);
    expect(a8.ci_low < a8.mean_delta && a8.mean_delta < a8.ci_high,
           "n=8 bootstrap CI brackets the mean");
    expect(a8.ci_high - a8.ci_low > 1e-4f, "n=8 bootstrap CI has positive width");

    // Recorded pilot v1.0 per-problem mean deltas (from preserved JSONL;
    // do not require the log file at unit-test time).
    const std::vector<float> pilot = {
        0.13092977f,  0.0f,         0.0f,        -0.3868528f,
        -0.06932342f, 0.0f,         -0.36907023f, -0.04382378f,
    };
    const auto ap = Thoth::CDirectionPilot::summarizeH1(
        pilot, Thoth::CDirectionPilot::kDeltaMin, Thoth::CDirectionPilot::kEpsilon,
        Thoth::CDirectionPilot::kBootstrapReplicates, 42u);
    expect(std::fabs(ap.mean_delta - (-0.0922676f)) < 1e-5f,
           "pilot deltas reproduce recorded mean");
    expect(ap.signs.n_plus == 1 && ap.signs.n_zero == 3 && ap.signs.n_minus == 4,
           "pilot deltas reproduce recorded sign counts");
    expect(ap.ci_low < ap.mean_delta && ap.mean_delta < ap.ci_high,
           "pilot n=8 bootstrap CI brackets the mean (not collapsed)");
    expect(ap.ci_high - ap.ci_low > 0.05f,
           "pilot bootstrap CI width is practically non-degenerate");
    expect(ap.decision == "discouraging",
           "pilot mean<=0 remains discouraging after CI repair");
}

void testEmptyCurrentInjectionContract() {
    // Document harness injection: empty C ⇒ D = G in GragScorer.
    std::vector<float> G = {0.1f, 0.2f, 0.3f};
    const auto D = GragScorer::compute_direction(
        G, Thoth::CDirectionPilot::emptyCurrentEmbedding());
    expect(D == G, "empty C yields D=G for fixed-alpha injection");
}

Thoth::CDirectionPilot::ProblemFixture makeSyntheticProblem() {
    using Lab = Thoth::CDirectionPilot::Label;
    Thoth::CDirectionPilot::ProblemFixture p;
    p.problem_id = "syn_p0";
    p.domain = "synthetic";
    p.goal = "Locate the missing alpha widget fastener procedure.";
    p.query = "alpha widget fastener missing";
    p.chunks = {{"m1", "Alpha widget uses a left-hand fastener torque of 12 Nm."},
                {"m2", "The fastener kit is stored in drawer B7 of the tool crib."},
                {"k0", "Operators already know the widget fails only after reassembly."},
                {"d1", "Beta widget uses adhesive and has no fastener torque step."}};
    p.acquisition_order = {"m1", "m2"};
    p.initial_known_ids = {"k0"};
    p.distractor_ids = {"d1"};
    p.unrelated_c_text = "Acquired: unrelated gamma pump seal was replaced last week.";
    p.contamination.stage_id_ref = 1;
    p.contamination.c_text =
        "Acquired: Alpha widget uses a left-hand fastener torque of 12 Nm.\n"
        "Also known: The fastener kit is stored in drawer B7 of the tool crib.";

    auto labels0 = std::unordered_map<std::string, Lab>{
        {"m1", Lab::Missing},
        {"m2", Lab::Missing},
        {"k0", Lab::Known},
        {"d1", Lab::Distractor},
    };
    auto labels1 = labels0;
    labels1["m1"] = Lab::Known;
    auto labels2 = labels1;
    labels2["m2"] = Lab::Known;

    Thoth::CDirectionPilot::StageFixture s0;
    s0.stage_id = 0;
    s0.c_repr = "zero_vector";
    s0.labels = labels0;
    s0.h1_eligible = true;

    Thoth::CDirectionPilot::StageFixture s1;
    s1.stage_id = 1;
    s1.c_repr = "text";
    s1.c_text = "Acquired: Alpha widget uses a left-hand fastener torque of 12 Nm.";
    s1.acquired_chunk_ids = {"m1"};
    s1.labels = labels1;
    s1.h1_eligible = true;

    Thoth::CDirectionPilot::StageFixture s2;
    s2.stage_id = 2;
    s2.c_repr = "text";
    s2.c_text =
        "Acquired: Alpha widget fastener torque 12 Nm. Fastener kit in drawer B7.";
    s2.acquired_chunk_ids = {"m1", "m2"};
    s2.labels = labels2;
    s2.h1_eligible = false;
    s2.h3_geometry_only = true;

    p.stages = {s0, s1, s2};
    return p;
}

void testHashEmbedCacheAndProductionJson() {
    Thoth::CDirectionPilot::HashEmbedProvider provider(16);
    expect(provider.backendName() == "hash_mock", "hash provider name");
    expect(provider.dimension() == 16, "hash provider dim");
    const auto a = provider.embed("same text");
    const auto b = provider.embed("same text");
    expect(a == b && a.size() == 16, "hash embed deterministic");
    const auto c = provider.embed("different text");
    expect(a != c, "hash embed differs by content");

    Thoth::CDirectionPilot::EmbeddingCache cache(&provider);
    const auto e1 = cache.getOrEmbed("cache me");
    expect(cache.size() == 1, "cache stores first embed");
    const auto e2 = cache.getOrEmbed("cache me");
    expect(e1 == e2 && cache.size() == 1, "cache hit avoids re-embed");

    const std::string path = "/tmp/thoth_cdir_cache_test.json";
    std::string err;
    expect(cache.saveToFile(path, &err), "cache save");
    Thoth::CDirectionPilot::EmbeddingCache cache2(&provider);
    expect(cache2.loadFromFile(path, &err) && cache2.size() == 1, "cache load");
    expect(cache2.getOrEmbed("cache me") == e1, "loaded cache returns same vector");
    std::remove(path.c_str());

    const auto gjson = Thoth::CDirectionPilot::productionGoalJson("do X");
    expect(gjson.find("\"schema_version\":2") != std::string::npos
               && gjson.find("\"type\":\"goal\"") != std::string::npos
               && gjson.find("do X") != std::string::npos,
           "F1 production G JSON shape");
    const auto cjson = Thoth::CDirectionPilot::productionStubCJson("do X");
    expect(cjson.find("\"completed_steps_summary\":\"none\"") != std::string::npos
               && cjson.find("\"known_blockers\":\"none\"") != std::string::npos,
           "F2 production stub C JSON shape");
}

void testExecutePathSyntheticArmsAndReporting() {
    auto problem = makeSyntheticProblem();
    Thoth::CDirectionPilot::HashEmbedProvider provider(32);

    // Direct arm scoring: fixed alpha ~0.5; P0 non-directional; stage0 P2≡P1
    Thoth::CDirectionPilot::EmbeddingCache cache(&provider);
    const auto G = cache.getOrEmbed(problem.goal);
    const auto Q = cache.getOrEmbed(problem.query);
    std::vector<std::vector<float>> chunks;
    for (const auto& ch : problem.chunks) {
        chunks.push_back(cache.getOrEmbed(ch.text));
    }
    EmbeddingEngine tfidf(EmbeddingEngine::Method::TfIdf);
    for (const auto& ch : problem.chunks) {
        tfidf.updateVocabulary(ch.text);
    }
    tfidf.updateVocabulary(problem.query);

    const auto& st0 = problem.stages[0];
    const auto& st1 = problem.stages[1];
    auto p0 = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st1.labels, Q, chunks, G,
        Thoth::CDirectionPilot::emptyCurrentEmbedding(), true, true, &tfidf,
        problem.query);
    expect(std::fabs(p0.alpha) < 1e-5f, "P0 query-only alpha is zero");
    expect(p0.h1_metric_valid, "P0 H1 metric valid at stage with MISSING");

    auto p1_s0 = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st0.labels, Q, chunks, G,
        Thoth::CDirectionPilot::emptyCurrentEmbedding(), true, false, &tfidf,
        problem.query);
    auto p2_s0 = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st0.labels, Q, chunks, G,
        Thoth::CDirectionPilot::emptyCurrentEmbedding(), true, false, &tfidf,
        problem.query);
    expect(std::fabs(p1_s0.alpha - 0.5f) < 1e-4f, "P1 fixed-alpha == 0.5");
    expect(p1_s0.ranked_ids == p2_s0.ranked_ids
               && std::fabs(p1_s0.missing_ndcg - p2_s0.missing_ndcg) < 1e-6f,
           "stage0 P2 identical to P1 (zero-C)");

    const auto C1 = cache.getOrEmbed(st1.c_text);
    auto p1_s1 = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st1.labels, Q, chunks, G,
        Thoth::CDirectionPilot::emptyCurrentEmbedding(), true, false, &tfidf,
        problem.query);
    auto p2_s1 = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st1.labels, Q, chunks, G, C1, true, false, &tfidf, problem.query);
    expect(std::fabs(p2_s1.alpha - 0.5f) < 1e-4f, "P2 fixed-alpha == 0.5");
    expect(p1_s1.h1_metric_valid && p2_s1.h1_metric_valid,
           "stage1 H1 metric valid under stage-specific labels");

    // Stage-specific labels: same ranking under terminal (no MISSING) → vacuous 0
    auto terminal = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, problem.stages[2].labels, Q, chunks, G, C1, true, false, &tfidf,
        problem.query);
    expect(!terminal.h1_metric_valid && terminal.missing_ndcg == 0.0f,
           "terminal stage not H1-valid");

    // Adaptive phase-2 path reports production alpha (not forced 0.5)
    auto p2_adapt = Thoth::CDirectionPilot::scoreDirectionalArm(
        problem, st1.labels, Q, chunks, G, C1, false, false, &tfidf, problem.query);
    expect(p2_adapt.alpha >= 0.0f && p2_adapt.alpha <= 1.0f,
           "phase2 adaptive alpha in [0,1]");

    // Norm-matched random injection
    const auto D_p2 = GragScorer::compute_direction(G, C1);
    const auto unit = Thoth::CDirectionPilot::randomUnitDirection(
        G.size(), Thoth::CDirectionPilot::kRandomSeeds[0]);
    const auto matched = Thoth::CDirectionPilot::matchDirectionNorm(D_p2, unit);
    auto p5 = Thoth::CDirectionPilot::scoreInjectedDirection(
        problem, st1.labels, Q, chunks, matched, true, &tfidf, problem.query);
    expect(std::fabs(p5.alpha - 0.5f) < 1e-4f, "P5 fixed-alpha after norm match");

    // Full execute path on synthetic fixture (no locked pack mutation)
    const std::string out_path = "/tmp/thoth_cdir_execute_test.jsonl";
    const std::string cache_path = "/tmp/thoth_cdir_execute_cache.json";
    Thoth::CDirectionPilot::ExecuteOptions opts;
    opts.fixture_dir = "unused";
    opts.output_jsonl = out_path;
    opts.cache_path = cache_path;
    opts.verify_manifest = false;
    opts.run_phase1 = true;
    opts.run_phase2 = true;
    opts.run_formatting_appendix = true;

    std::vector<Thoth::CDirectionPilot::ProblemFixture> problems = {problem};
    const auto summary =
        Thoth::CDirectionPilot::runPilotExecute(provider, opts, problems);
    expect(summary.ok && summary.error.empty(), "synthetic execute ok");
    expect(summary.problems_scored == 1, "one synthetic problem scored");
    expect(summary.arm_rows_written > 10, "JSONL includes all registered arms");
    expect(summary.backend == "hash_mock", "execute records mock backend");
    expect(!summary.phase1_h1.decision.empty(), "H1 primary decision label present");
    expect(summary.phase2_alpha_saturation_rate >= 0.0f
               && summary.phase2_alpha_saturation_rate <= 1.0f,
           "phase2 alpha saturation rate reported");

    std::ifstream in(out_path);
    expect(static_cast<bool>(in), "jsonl readable");
    std::string line;
    bool saw_p0 = false, saw_p1 = false, saw_p2 = false, saw_p3 = false;
    bool saw_p4 = false, saw_p5 = false, saw_f1 = false, saw_f2 = false;
    bool saw_h1_delta = false, saw_h4_rnd = false, saw_summary = false;
    bool saw_h3 = false, saw_phase2 = false, saw_weights = false;
    while (std::getline(in, line)) {
        if (line.find("\"arm\":\"P0\"") != std::string::npos) {
            saw_p0 = true;
        }
        if (line.find("\"arm\":\"P1\"") != std::string::npos) {
            saw_p1 = true;
        }
        if (line.find("\"arm\":\"P2\"") != std::string::npos) {
            saw_p2 = true;
        }
        if (line.find("\"arm\":\"P3\"") != std::string::npos) {
            saw_p3 = true;
        }
        if (line.find("\"arm\":\"P4\"") != std::string::npos) {
            saw_p4 = true;
        }
        if (line.find("\"arm\":\"P5_seed_101\"") != std::string::npos) {
            saw_p5 = true;
        }
        if (line.find("F1_plain_G") != std::string::npos) {
            saw_f1 = true;
        }
        if (line.find("F2_stub_C") != std::string::npos) {
            saw_f2 = true;
        }
        if (line.find("h1_stage_delta") != std::string::npos) {
            saw_h1_delta = true;
        }
        if (line.find("h4_random_summary") != std::string::npos) {
            saw_h4_rnd = true;
        }
        if (line.find("summary_h1") != std::string::npos) {
            saw_summary = true;
        }
        if (line.find("h3_geometry") != std::string::npos) {
            saw_h3 = true;
        }
        if (line.find("phase2_adaptive_alpha") != std::string::npos) {
            saw_phase2 = true;
        }
        if (line.find("weight_fingerprint") != std::string::npos
            && line.find("\"matched_self\":true") != std::string::npos) {
            saw_weights = true;
        }
    }
    expect(saw_p0 && saw_p1 && saw_p2 && saw_p3 && saw_p4 && saw_p5,
           "JSONL covers P0–P5 arms");
    expect(saw_f1 && saw_f2, "JSONL covers formatting appendix F1/F2");
    expect(saw_h1_delta && saw_summary, "JSONL H1 deltas + aggregate summary");
    expect(saw_h4_rnd && saw_h3 && saw_phase2 && saw_weights,
           "JSONL H3/H4/phase2/weights diagnostics");

    std::remove(out_path.c_str());
    std::remove(cache_path.c_str());
}

} // namespace

int main() {
    testManifestIntegrity();
    testStageTransitionsAndTerminalExclusion();
    testFixedAlphaRescalePreservesCosine();
    testMatchedPrimaryWeights();
    testDeterministicRandomControls();
    testMissingNdcgAndStats();
    testBootstrapCiDoesNotCollapseForPowerOfTwoN();
    testEmptyCurrentInjectionContract();
    testHashEmbedCacheAndProductionJson();
    testExecutePathSyntheticArmsAndReporting();

    std::cout << "c_direction_pilot_tests failures=" << g_failures << "\n";
    return g_failures == 0 ? 0 : 1;
}
